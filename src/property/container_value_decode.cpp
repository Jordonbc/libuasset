// SPDX-License-Identifier: MPL-2.0

#include "property/container_value_encode.h"

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <string>
#include <utility>

#include "core/numeric_types.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "property/container_value_wire.h"
#include "property/numeric_scalar_codec.h"
#include "property/properties.h"
#include "property/soft_path_decoded_internal.h"

namespace libuasset::container_detail {
namespace {

/** Decodes one complete container value with bounded node/string budgets. */
class Decoder {
  public:
    Decoder(const Context& context, std::span<const std::uint8_t> input)
        : context_(context), input_(input), reader_(input, context.swapped),
          archive_(reader_, make_archive_context(context)),
          limits_(context.package != nullptr ? context.package->limits : ParseLimits{}) {}

    ValueResult<Value> decode(const TypeSpec& type) {
        Value root;
        const Status status = read_value(type, 0U, root);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (!reader_.at_end()) {
            return std::unexpected(malformed("Unexpected bytes after the container value"));
        }
        return root;
    }

  private:
    Error malformed(const char* message) const {
        return container_error(ErrorCategory::malformed_property, message, reader_.position(),
                               true);
    }

    Error unsupported(const char* message) const {
        return container_error(ErrorCategory::unsupported_operation, message, reader_.position(),
                               true);
    }

    Status count_node() {
        if (!container_node_available(nodes_, context_.limits)) {
            return std::unexpected(unsupported("Container layout exceeds the node budget"));
        }
        ++nodes_;
        return {};
    }

    ValueResult<std::int32_t> read_count(bool allow_replace, const char* context) {
        std::int32_t count = 0;
        if (!archive_.i32(count)) {
            return std::unexpected(malformed(context));
        }
        if (allow_replace && is_replace_sentinel(count)) {
            return count;
        }
        if (!container_count_fits(count, context_.limits, nodes_)) {
            return std::unexpected(malformed(context));
        }
        return count;
    }

    Value raw_slice(std::uint64_t start, std::uint64_t end) const {
        Value value;
        value.has_raw = true;
        if (end < start || end > input_.size()) {
            value.has_raw = false;
            return value;
        }
        const std::span<const std::uint8_t> bytes =
            input_.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start));
        value.raw.assign(bytes.begin(), bytes.end());
        return value;
    }

    Status read_value(const TypeSpec& type, std::size_t depth, Value& out) {
        if (depth > context_.limits.max_depth) {
            return std::unexpected(malformed("Container value nesting exceeds the depth limit"));
        }
        const Status node_status = count_node();
        if (!node_status)
            return node_status;
        out.kind = type.kind;
        out.flags = 0U;
        out.member_flags = 0U;
        switch (type.kind) {
        case ContainerValueKind::array:
            return read_array(type, depth, out);
        case ContainerValueKind::set:
            return read_set(type, depth, out);
        case ContainerValueKind::map:
            return read_map(type, depth, out);
        case ContainerValueKind::optional:
            return read_optional(type, depth, out);
        default:
            return read_leaf(type, out);
        }
    }

    bool override_runtime(const TypeSpec& type, bool& include_shadowed) const {
        if (context_.package == nullptr)
            return false;
        const std::int32_t ue5 = context_.package->summary.versions.ue5;
        if (ue5 < ue5_version::kPropertyTagExtension)
            return false;
        include_shadowed = override_shadowed_available(ue5, type);
        return true;
    }

    Status read_override_array(const TypeSpec& type, std::size_t depth, bool include_shadowed,
                               Value& out) {
        const ValueResult<std::int32_t> replaced =
            read_count(true, "Override array replacement count is invalid");
        if (!replaced)
            return std::unexpected(replaced.error());
        if (*replaced >= 0) {
            for (std::int32_t index = 0; index < *replaced; ++index) {
                Value child;
                Status status = read_value(type.children[0], depth + 1U, child);
                if (!status)
                    return status;
                child.member_flags = 0U;
                out.children.push_back(std::move(child));
            }
            return {};
        }
        out.flags |= GValueFlagOverrideDelta;
        for (std::uint32_t section : GOverrideArrayDeltaSections) {
            if (section == GValueFlagOverrideShadowed && !include_shadowed)
                continue;
            const ValueResult<std::int32_t> count =
                read_count(false, "Override array section count is invalid");
            if (!count)
                return std::unexpected(count.error());
            for (std::int32_t index = 0; index < *count; ++index) {
                Value child;
                Status status = read_value(type.children[0], depth + 1U, child);
                if (!status)
                    return status;
                child.member_flags = section;
                out.children.push_back(std::move(child));
            }
        }
        return {};
    }

    Status read_array(const TypeSpec& type, std::size_t depth, Value& out) {
        if (is_override_record(type)) {
            bool include_shadowed = false;
            if (!override_runtime(type, include_shadowed)) {
                return std::unexpected(
                    unsupported("Override records require a supported package version context"));
            }
            return read_override_array(type, depth, include_shadowed, out);
        }
        const ValueResult<std::int32_t> count = read_count(false, "Array element count is invalid");
        if (!count)
            return std::unexpected(count.error());
        if (has_legacy_inner_tag(type)) {
            if (context_.package == nullptr) {
                return std::unexpected(
                    unsupported("Legacy array inner tags require a package context"));
            }
            if (legacy_inner_tag_version_mismatch(context_.package->summary.versions.ue4,
                                                  context_.package->summary.versions.ue5)) {
                return std::unexpected(
                    unsupported("Legacy array inner tag does not match the package version gates"));
            }
            Diagnostics diagnostics;
            const VersionView versions(context_.package->summary.versions,
                                       context_.package->summary.custom_versions);
            ValueResult<TaggedPropertyTag> inner = parse_single_legacy_property_tag(
                reader_, versions, context_.package->names, limits_, diagnostics);
            if (!inner) {
                return std::unexpected(malformed("Legacy array inner tag is malformed"));
            }
            if (inner->root_type_name != type.children[0].type_name || !inner->has_value_bytes) {
                return std::unexpected(
                    malformed("Legacy array inner tag does not match the element type"));
            }
            if (inner->value_size > reader_.remaining()) {
                return std::unexpected(
                    malformed("Legacy array inner tag size exceeds the value region"));
            }
            const std::uint64_t elements_start = reader_.position();
            for (std::int32_t index = 0; index < *count; ++index) {
                Value child;
                const Status status = read_value(type.children[0], depth + 1U, child);
                if (!status)
                    return status;
                out.children.push_back(std::move(child));
            }
            if (reader_.position() - elements_start !=
                static_cast<std::uint64_t>(inner->value_size)) {
                return std::unexpected(
                    malformed("Legacy array inner tag size does not match its elements region"));
            }
            return {};
        }
        if (context_.package != nullptr &&
            legacy_array_struct_requires_inner_tag(context_.package->summary.versions.ue4,
                                                   context_.package->summary.versions.ue5, type)) {
            return std::unexpected(
                unsupported("Legacy array of structs requires the inner tag form"));
        }
        for (std::int32_t index = 0; index < *count; ++index) {
            Value child;
            Status status = read_value(type.children[0], depth + 1U, child);
            if (!status)
                return status;
            out.children.push_back(std::move(child));
        }
        return {};
    }

    Status read_set(const TypeSpec& type, std::size_t depth, Value& out) {
        const ValueResult<std::int32_t> removals =
            read_count(false, "Set removal count is invalid");
        if (!removals)
            return std::unexpected(removals.error());
        for (std::int32_t index = 0; index < *removals; ++index) {
            Value child;
            Status status = read_value(type.children[0], depth + 1U, child);
            if (!status)
                return status;
            child.member_flags = GValueFlagSetRemoval;
            out.children.push_back(std::move(child));
        }
        const ValueResult<std::int32_t> elements =
            read_count(false, "Set element count is invalid");
        if (!elements)
            return std::unexpected(elements.error());
        for (std::int32_t index = 0; index < *elements; ++index) {
            Value child;
            Status status = read_value(type.children[0], depth + 1U, child);
            if (!status)
                return status;
            child.member_flags = 0U;
            out.children.push_back(std::move(child));
        }
        return {};
    }

    Status read_map_pair(const TypeSpec& type, std::size_t depth, std::uint32_t pair_flags,
                         Value& out) {
        Value pair;
        pair.kind = ContainerValueKind::map_pair;
        pair.member_flags = pair_flags;
        pair.children.resize(2U);
        Status status = read_value(type.children[0], depth + 1U, pair.children[0]);
        if (!status)
            return status;
        status = read_value(type.children[1], depth + 1U, pair.children[1]);
        if (!status)
            return status;
        pair.children[0].member_flags = 0U;
        pair.children[1].member_flags = 0U;
        out = std::move(pair);
        return {};
    }

    Status read_map(const TypeSpec& type, std::size_t depth, Value& out) {
        if (is_override_record(type)) {
            bool include_shadowed = false;
            if (!override_runtime(type, include_shadowed)) {
                return std::unexpected(
                    unsupported("Override records require a supported package version context"));
            }
            const ValueResult<std::int32_t> replaced =
                read_count(true, "Override map replacement count is invalid");
            if (!replaced)
                return std::unexpected(replaced.error());
            if (*replaced >= 0) {
                for (std::int32_t index = 0; index < *replaced; ++index) {
                    Value pair;
                    Status status = read_map_pair(type, depth, 0U, pair);
                    if (!status)
                        return status;
                    out.children.push_back(std::move(pair));
                }
                return {};
            }
            out.flags |= GValueFlagOverrideDelta;
            const ValueResult<std::int32_t> removed =
                read_count(false, "Override map removal count is invalid");
            if (!removed)
                return std::unexpected(removed.error());
            for (std::int32_t index = 0; index < *removed; ++index) {
                Value key;
                Status status = read_value(type.children[0], depth + 1U, key);
                if (!status)
                    return status;
                key.member_flags = GOverrideMapRemovalFlags;
                out.children.push_back(std::move(key));
            }
            for (std::uint32_t section : GOverrideMapDeltaSections) {
                if (section == GValueFlagOverrideShadowed && !include_shadowed)
                    continue;
                const ValueResult<std::int32_t> count =
                    read_count(false, "Override map section count is invalid");
                if (!count)
                    return std::unexpected(count.error());
                for (std::int32_t index = 0; index < *count; ++index) {
                    const Status pair_status = count_node();
                    if (!pair_status)
                        return pair_status;
                    Value pair;
                    Status status = read_map_pair(type, depth, section, pair);
                    if (!status)
                        return status;
                    out.children.push_back(std::move(pair));
                }
            }
            return {};
        }
        const ValueResult<std::int32_t> removals =
            read_count(true, "Map key removal count is invalid");
        if (!removals)
            return std::unexpected(removals.error());
        if (is_replace_sentinel(*removals)) {
            out.flags |= GValueFlagMapReplaceSentinel;
        } else {
            for (std::int32_t index = 0; index < *removals; ++index) {
                Value key;
                Status status = read_value(type.children[0], depth + 1U, key);
                if (!status)
                    return status;
                key.member_flags = GValueFlagMapRemoval;
                out.children.push_back(std::move(key));
            }
        }
        const ValueResult<std::int32_t> entries = read_count(false, "Map entry count is invalid");
        if (!entries)
            return std::unexpected(entries.error());
        for (std::int32_t index = 0; index < *entries; ++index) {
            const Status pair_status = count_node();
            if (!pair_status)
                return pair_status;
            Value pair;
            Status status = read_map_pair(type, depth, 0U, pair);
            if (!status)
                return status;
            out.children.push_back(std::move(pair));
        }
        return {};
    }

    Status read_legacy_optional_child(const TypeSpec& inner, std::size_t depth, Value& out) {
        if (context_.package == nullptr) {
            return std::unexpected(
                unsupported("Legacy optional inner tags require a package context"));
        }
        // Decoding reports a malformed modern-tag layout; encoding attributes the same gate to
        // unsupported_version, matching each direction's baseline error category.
        if (context_.package->summary.versions.ue5 >= ue5_version::kPropertyTagCompleteTypeName) {
            return std::unexpected(
                malformed("Legacy optional inner tag is not valid for modern UE5 tags"));
        }
        Diagnostics diagnostics;
        const VersionView versions(context_.package->summary.versions,
                                   context_.package->summary.custom_versions);
        ValueResult<TaggedPropertyTag> inner_tag = parse_single_legacy_property_tag(
            reader_, versions, context_.package->names, limits_, diagnostics);
        if (!inner_tag) {
            return std::unexpected(malformed("Legacy optional inner tag is malformed"));
        }
        if (inner_tag->root_type_name != inner.type_name) {
            return std::unexpected(
                malformed("Legacy optional inner tag does not match the inner type"));
        }
        if (inner.kind == ContainerValueKind::boolean) {
            if (inner_tag->has_value_bytes || inner_tag->size != 0) {
                return std::unexpected(
                    malformed("Legacy optional bool inner tag has unexpected value bytes"));
            }
            const Status child_count_status = count_node();
            if (!child_count_status)
                return child_count_status;
            out = Value{};
            out.kind = ContainerValueKind::boolean;
            out.boolean = inner_tag->legacy_bool_value ? 1U : 0U;
            return {};
        }
        if (!inner_tag->has_value_bytes || inner_tag->value_size > reader_.remaining()) {
            return std::unexpected(
                malformed("Legacy optional inner tag size exceeds the value region"));
        }
        const std::uint64_t inner_start = reader_.position();
        const Status status = read_value(inner, depth + 1U, out);
        if (!status)
            return status;
        if (reader_.position() - inner_start != static_cast<std::uint64_t>(inner_tag->value_size)) {
            return std::unexpected(
                malformed("Legacy optional inner value did not consume its tag Size"));
        }
        return {};
    }

    Status read_legacy_option_property(const TypeSpec& type, std::size_t depth, Value& out) {
        if (context_.package == nullptr) {
            return std::unexpected(
                unsupported("Legacy OptionProperty conversion requires a package context"));
        }
        const std::int32_t version = legacy_option_property_version(*context_.package);
        if (version < custom_version::kLegacyFOptionPropertyBeforeCustomVersionWasAdded ||
            version > custom_version::kLegacyFOptionPropertyLatest) {
            return std::unexpected(
                unsupported("Legacy OptionProperty custom version is outside 0..3"));
        }
        const TypeSpec& inner = type.children[0];
        if (version < custom_version::kLegacyFOptionPropertyAlwaysSavingIsSetForFObjectProperty &&
            legacy_option_property_non_nullable(version, inner)) {
            Value child;
            const Status status = read_value(inner, depth + 1U, child);
            if (!status)
                return status;
            out.children.push_back(std::move(child));
            return {};
        }
        bool present = false;
        if (!archive_.bool32(present)) {
            return std::unexpected(
                malformed("OptionProperty presence must be the archive boolean 0 or 1"));
        }
        if (version < custom_version::kLegacyFOptionPropertyConditionalSerializeValue) {
            Value child;
            const Status status = read_value(inner, depth + 1U, child);
            if (!status)
                return status;
            if (present) {
                out.children.push_back(std::move(child));
            }
            return {};
        }
        if (!present) {
            return {};
        }
        Value child;
        const Status status = read_value(inner, depth + 1U, child);
        if (!status)
            return status;
        out.children.push_back(std::move(child));
        return {};
    }

    Status read_optional(const TypeSpec& type, std::size_t depth, Value& out) {
        if ((type.flags & GStepFlagLegacyOptionProperty) != 0U) {
            return read_legacy_option_property(type, depth, out);
        }
        bool present = false;
        if (!archive_.bool32(present)) {
            return std::unexpected(
                malformed("Optional presence must be the archive boolean 0 or 1"));
        }
        if (!present)
            return {};
        if (has_legacy_inner_tag(type)) {
            Value child;
            const Status status = read_legacy_optional_child(type.children[0], depth, child);
            if (!status)
                return status;
            out.children.push_back(std::move(child));
            return {};
        }
        Value child;
        const Status status = read_value(type.children[0], depth + 1U, child);
        if (!status)
            return status;
        child.member_flags = 0U;
        out.children.push_back(std::move(child));
        return {};
    }

    Status read_leaf(const TypeSpec& type, Value& out) {
        const std::uint64_t start = reader_.position();
        switch (type.kind) {
        case ContainerValueKind::numeric: {
            const NumericType* numeric = numeric_type(type.numeric_kind);
            if (numeric == nullptr) {
                return std::unexpected(unsupported("Unknown numeric container leaf kind"));
            }
            const ValueResult<std::span<const std::uint8_t>> encoded =
                reader_.read_span(numeric->width);
            if (!encoded) {
                return std::unexpected(malformed("Truncated numeric container leaf"));
            }
            const ValueResult<NumericValue> decoded =
                decode_container_numeric(*numeric, context_.swapped, *encoded);
            if (!decoded) {
                return std::unexpected(malformed("Invalid numeric container leaf"));
            }
            out.numeric = *decoded;
            out.has_raw = true;
            out.raw.assign(encoded->begin(), encoded->end());
            return {};
        }
        case ContainerValueKind::boolean: {
            std::uint8_t byte = 0U;
            if (!reader_.read_u8(byte) || !is_valid_nested_bool_byte(byte)) {
                return std::unexpected(malformed("Nested BoolProperty must be one byte 0 or 1"));
            }
            out.boolean = byte;
            out.has_raw = true;
            out.raw.push_back(byte);
            return {};
        }
        case ContainerValueKind::byte: {
            if (!is_byte_enum(type)) {
                std::uint8_t byte = 0U;
                if (!reader_.read_u8(byte)) {
                    return std::unexpected(malformed("Truncated byte container leaf"));
                }
                out.byte = byte;
                out.has_raw = true;
                out.raw.push_back(byte);
                return {};
            }
            [[fallthrough]];
        }
        case ContainerValueKind::name:
        case ContainerValueKind::enum_value: {
            const ContainerNameLeafRead named = read_container_name_leaf(archive_, context_);
            if (!named.valid()) {
                return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                       named.message, named.offset, true));
            }
            out.name = named.name;
            const Value raw = raw_slice(start, reader_.position());
            out.has_raw = raw.has_raw;
            out.raw = raw.raw;
            return {};
        }
        case ContainerValueKind::fstring: {
            if (!container_string_count_available(string_count_, context_.limits)) {
                return std::unexpected(
                    unsupported("Container FString count exceeds the entry budget"));
            }
            const ValueResult<FString> parsed = reader_.read_fstring(limits_);
            if (!parsed) {
                return std::unexpected(malformed("Invalid FString container leaf"));
            }
            const std::uint64_t encoded_size = reader_.position() - start;
            if (!container_string_wire_available(string_wire_, encoded_size, context_.limits)) {
                return std::unexpected(
                    unsupported("Aggregate container FString bytes exceed the budget"));
            }
            ++string_count_;
            string_wire_ += encoded_size;
            const Value raw = raw_slice(start, reader_.position());
            out.has_raw = raw.has_raw;
            out.raw = raw.raw;
            return {};
        }
        case ContainerValueKind::object: {
            if (context_.package == nullptr || context_.package->byte_swapped != context_.swapped) {
                return std::unexpected(
                    malformed("Object container leaf requires a matching package context"));
            }
            std::int32_t index = 0;
            if (!archive_.i32(index)) {
                return std::unexpected(malformed("Truncated object container leaf"));
            }
            if (!package_index_tables_fit_int32(*context_.package)) {
                return std::unexpected(unsupported("Package tables exceed supported range"));
            }
            const PackageIndexClassification classified =
                classify_package_index_for(*context_.package, index);
            if (!classified.valid) {
                return std::unexpected(malformed("Object package index is out of range"));
            }
            out.package_index = index;
            const Value raw = raw_slice(start, reader_.position());
            out.has_raw = raw.has_raw;
            out.raw = raw.raw;
            return {};
        }
        case ContainerValueKind::soft_path:
            return read_soft_path(out, start);
        case ContainerValueKind::structure:
            return read_struct(type, out, start);
        default:
            return std::unexpected(unsupported("Unhandled container leaf kind"));
        }
    }

    Status read_soft_path(Value& out, std::uint64_t start) {
        if (context_.package == nullptr || context_.package->byte_swapped != context_.swapped) {
            return std::unexpected(malformed("Soft path leaf requires a matching package context"));
        }
        const std::int32_t declared = context_.package->summary.soft_object_paths_count;
        const std::size_t entries = context_.package->soft_object_paths.entries.size();
        if (declared < 0 || static_cast<std::size_t>(declared) != entries) {
            return std::unexpected(malformed("Soft object path table count is inconsistent"));
        }
        if (entries > 0U) {
            std::int32_t index = 0;
            if (!archive_.i32(index) || index < 0 || static_cast<std::size_t>(index) >= entries) {
                return std::unexpected(malformed("Soft path index is outside the table"));
            }
            const Value raw = raw_slice(start, reader_.position());
            out.has_raw = raw.has_raw;
            out.raw = raw.raw;
            return {};
        }
        const VersionView versions(context_.package->summary.versions,
                                   context_.package->summary.custom_versions);
        if (!soft_path_detail::inline_soft_path_utf8_versions(versions)) {
            return std::unexpected(
                unsupported("Inline soft paths require modern two-FName UTF-8 versions"));
        }
        NameRef package_name{};
        NameRef asset_name{};
        if (!reader_.read_name_ref(package_name) || !reader_.read_name_ref(asset_name)) {
            return std::unexpected(malformed("Truncated inline soft path names"));
        }
        const Status package_ok = context_.package->names.validate_reference(package_name, limits_);
        const Status asset_ok = context_.package->names.validate_reference(asset_name, limits_);
        if (!package_ok || !asset_ok) {
            return std::unexpected(malformed("Inline soft path name is outside the table"));
        }
        std::int32_t length = 0;
        if (!archive_.i32(length) || length < 0) {
            return std::unexpected(malformed("Inline soft path length is invalid"));
        }
        const ValueResult<std::span<const std::uint8_t>> subpath =
            reader_.read_span(static_cast<std::uint64_t>(length));
        if (!subpath) {
            return std::unexpected(malformed("Inline soft path bytes are truncated"));
        }
        if (!subpath->empty()) {
            const std::string_view text(reinterpret_cast<const char*>(subpath->data()),
                                        subpath->size());
            if (!utf8_to_utf16(text)) {
                return std::unexpected(malformed("Inline soft path subpath is not valid UTF-8"));
            }
        }
        const Value raw = raw_slice(start, reader_.position());
        out.has_raw = raw.has_raw;
        out.raw = raw.raw;
        return {};
    }

    Status read_struct(const TypeSpec& type, Value& out, std::uint64_t start) {
        if (type.struct_codec.decode == nullptr) {
            return std::unexpected(
                unsupported("Struct-valued container decoding requires a struct decode hook"));
        }
        const std::uint8_t* data = context_handle_data(reader_.position());
        const std::size_t remaining = static_cast<std::size_t>(reader_.remaining());
        std::size_t consumed = 0U;
        const Status status = type.struct_codec.decode(
            type.struct_codec.user, context_.handle, context_.swapped ? 1U : 0U,
            type.struct_codec.schema, data, remaining, &consumed);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (consumed > remaining) {
            return std::unexpected(malformed("Struct decode hook consumed past the value region"));
        }
        if (consumed > 0U && !reader_.skip(consumed)) {
            return std::unexpected(malformed("Struct element is truncated"));
        }
        const Value raw = raw_slice(start, reader_.position());
        out.has_raw = raw.has_raw;
        out.raw = raw.raw;
        return {};
    }

    const std::uint8_t* context_handle_data(std::uint64_t position) const {
        if (input_.empty())
            return nullptr;
        return input_.data() +
               static_cast<std::size_t>(std::min<std::uint64_t>(position, input_.size()));
    }

    Context context_;
    std::span<const std::uint8_t> input_;
    BinaryReader reader_;
    LoadArchive archive_;
    ParseLimits limits_;
    std::size_t nodes_ = 0U;
    std::size_t string_count_ = 0U;
    std::uint64_t string_wire_ = 0U;
};

} // namespace

ValueResult<Value> decode_value(const TypeSpec& type, std::span<const std::uint8_t> bytes,
                                const Context& context) {
    if (bytes.size() > context.limits.max_value_bytes) {
        return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                               "Container value exceeds the byte budget"));
    }
    if (schema_needs_package(type) && context.package == nullptr) {
        return std::unexpected(container_error(
            ErrorCategory::invalid_argument,
            "Container schema requires a package context for validation or version gates"));
    }
    return Decoder(context, bytes).decode(type);
}

} // namespace libuasset::container_detail
