// SPDX-License-Identifier: MPL-2.0

#include "property/container_value_encode.h"

#include <array>
#include <deque>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "core/numeric_types.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "format/serialization_archive.h"
#include "package/package_lookup.h"
#include "package/package_tables.h"
#include "property/container_value_wire.h"
#include "property/name_property_codec.h"
#include "property/numeric_scalar_codec.h"
#include "property/soft_path_decoded_internal.h"

namespace libuasset::container_detail {
namespace {

constexpr const char* GUnarySection = "container-authoring";

Error unary_invalid(std::string message) {
    return make_error(ErrorCategory::invalid_argument, std::move(message), GUnarySection);
}

Error unary_unsupported(std::string message) {
    return make_error(ErrorCategory::unsupported_operation, std::move(message), GUnarySection);
}

bool is_unary_container(ContainerValueKind kind) noexcept {
    return is_unary_container_kind(kind);
}

/** Validates the complete unary schema, including empty values. */
Status validate_unary_schema(std::span<const UnaryContainerSchemaStep> schema, bool swapped,
                             const Package* name_package) {
    for (std::size_t index = 0U; index < schema.size() - 1U; ++index) {
        if (!is_unary_container(schema[index].kind) ||
            schema[index].numeric_kind != NumericKind::none) {
            return std::unexpected(unary_invalid("Only Array and Optional may have an inner type"));
        }
    }
    const UnaryContainerSchemaStep& leaf = schema.back();
    if (leaf.kind == ContainerValueKind::numeric) {
        if (numeric_type(leaf.numeric_kind) == nullptr)
            return std::unexpected(unary_invalid("Unknown numeric leaf kind"));
        return {};
    }
    if (leaf.numeric_kind != NumericKind::none)
        return std::unexpected(unary_invalid("Non-numeric step has a numeric kind"));
    switch (leaf.kind) {
    case ContainerValueKind::boolean:
    case ContainerValueKind::fstring:
        return {};
    case ContainerValueKind::name:
        if (name_package == nullptr || name_package->byte_swapped != swapped) {
            return std::unexpected(
                unary_invalid("FName schema needs a package with matching byte order"));
        }
        return {};
    default:
        return std::unexpected(unary_invalid("Schema needs a supported terminal leaf"));
    }
}

/** Converts the unary schema into the shared recursive type model. */
Status build_unary_type(std::span<const UnaryContainerSchemaStep> schema, std::size_t& cursor,
                        TypeSpec& out) {
    if (cursor >= schema.size()) {
        return std::unexpected(unary_invalid("Container schema is truncated"));
    }
    const UnaryContainerSchemaStep step = schema[cursor++];
    out.kind = step.kind;
    out.numeric_kind = step.numeric_kind;
    if (is_unary_container(step.kind)) {
        TypeSpec child;
        const Status status = build_unary_type(schema, cursor, child);
        if (!status)
            return status;
        out.children.push_back(std::move(child));
    }
    return {};
}

/** Converts flat pre-order nodes into the shared value tree. */
Status build_unary_value(const TypeSpec& type, std::span<const UnaryContainerValueNode> nodes,
                         std::size_t& cursor, Value& out) {
    if (cursor >= nodes.size()) {
        return std::unexpected(unary_invalid("Container is missing a value node"));
    }
    const UnaryContainerValueNode node = nodes[cursor++];
    if (node.kind != type.kind) {
        return std::unexpected(unary_invalid("Value node kind does not match the schema"));
    }
    out.kind = node.kind;
    if (is_unary_container(node.kind)) {
        if (node.child_count > nodes.size() - cursor) {
            return std::unexpected(unary_invalid("Container count exceeds its remaining nodes"));
        }
        if (node.kind == ContainerValueKind::optional && node.child_count > 1U) {
            return std::unexpected(unary_invalid("Optional requires exactly zero or one child"));
        }
        for (std::uint32_t index = 0U; index < node.child_count; ++index) {
            Value child;
            const Status status = build_unary_value(type.children[0], nodes, cursor, child);
            if (!status)
                return status;
            out.children.push_back(std::move(child));
        }
        return {};
    }
    if (node.child_count != 0U) {
        return std::unexpected(unary_invalid("Leaf node cannot contain children"));
    }
    switch (type.kind) {
    case ContainerValueKind::numeric:
        if (node.numeric.kind != type.numeric_kind) {
            return std::unexpected(unary_invalid("Numeric value kind does not exactly match"));
        }
        out.numeric = node.numeric;
        return {};
    case ContainerValueKind::boolean:
        if (node.boolean > 1U) {
            return std::unexpected(unary_invalid("Nested BoolProperty must be zero or one"));
        }
        out.boolean = node.boolean;
        return {};
    case ContainerValueKind::name:
        out.name = node.name;
        return {};
    case ContainerValueKind::fstring:
        if (node.fstring.empty()) {
            return std::unexpected(unary_invalid("Missing FString value"));
        }
        out.fstring = node.fstring;
        return {};
    default:
        return std::unexpected(unary_invalid("Unhandled container leaf kind"));
    }
}

/** Shared name-leaf wire width used for budget preflight before writing. */
constexpr std::size_t GContainerNameWireWidth = property_detail::GNamePropertyWireBytes;

/** Encodes one complete value tree using shared budget accounting. */
class Encoder {
  public:
    explicit Encoder(const Context& context)
        : context_(context), context_archive_(make_archive_context(context)) {}

    ValueResult<std::vector<std::uint8_t>> encode(const TypeSpec& type, const Value& value) {
        BinaryWriter writer(context_.swapped);
        SaveArchive archive(writer, context_archive_);
        writer_ = &writer;
        archive_ = &archive;
        const Status status = write_value(type, value, 0U);
        if (!status) {
            return std::unexpected(status.error());
        }
        return writer.take_bytes();
    }

  private:
    /** Runs writes into a reused child buffer and returns the buffer state for reordering. */
    Status write_into_child_buffer(const TypeSpec& child_type, std::span<const Value> children,
                                   std::size_t depth) {
        child_writer_stack_.emplace_back(context_.swapped);
        BinaryWriter& child_writer = child_writer_stack_.back();
        SaveArchive child_archive(child_writer, context_archive_);
        BinaryWriter* const saved_writer = writer_;
        SaveArchive* const saved_archive = archive_;
        writer_ = &child_writer;
        archive_ = &child_archive;
        Status status;
        for (const Value& child : children) {
            status = write_value(child_type, child, depth);
            if (!status)
                break;
        }
        writer_ = saved_writer;
        archive_ = saved_archive;
        return status;
    }

    /** Returns the most recent child buffer written by write_into_child_buffer. */
    const BinaryWriter& last_child_writer() const noexcept {
        return child_writer_stack_.back();
    }

    /** Pops the most recent child buffer after its bytes are appended. */
    void release_child_buffer() noexcept {
        child_writer_stack_.pop_back();
    }

    Status consume(std::size_t bytes) {
        if (consumed_ > context_.limits.max_value_bytes ||
            bytes > context_.limits.max_value_bytes - consumed_) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Encoded container exceeds the byte budget"));
        }
        consumed_ += bytes;
        return {};
    }

    Status append(std::span<const std::uint8_t> bytes, bool counted = false) {
        if (!counted) {
            const Status status = consume(bytes.size());
            if (!status)
                return status;
        }
        return archive_->bytes(bytes);
    }

    Status write_i32(std::int32_t value) {
        const Status status = consume(GContainerCountWidth);
        if (!status)
            return status;
        return archive_->i32(value);
    }

    Status write_bool32(bool value) {
        const Status status = consume(GContainerCountWidth);
        if (!status)
            return status;
        return archive_->bool32(value);
    }

    Status write_name(NameRef ref) {
        const Status checked = validate_container_name_leaf(context_, ref);
        if (!checked)
            return checked;
        const Status budget = consume(GContainerNameWireWidth);
        if (!budget)
            return budget;
        const Status status = write_container_name_leaf(*archive_, context_, ref);
        if (!status)
            return status;
        return {};
    }

    Status count_node() {
        if (!container_node_available(node_count_, context_.limits)) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Container node count exceeds the node budget"));
        }
        ++node_count_;
        return {};
    }

    Status check_count(std::size_t count) {
        if (!encode_count_fits(count, context_.limits)) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Container element count exceeds its budget"));
        }
        return {};
    }

    /** Validates the override-record context and version gate, reporting shadow availability. */
    Status check_override_envelope(const TypeSpec& type, bool& include_shadowed) const {
        if (context_.package == nullptr) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Override records require a package context"));
        }
        const std::int32_t ue5 = context_.package->summary.versions.ue5;
        if (ue5 < ue5_version::kPropertyTagExtension) {
            return std::unexpected(
                container_error(ErrorCategory::unsupported_version,
                                "Override records require the property tag extension generation"));
        }
        include_shadowed = override_shadowed_available(ue5, type);
        return {};
    }

    Status write_leaf(const TypeSpec& type, const Value& value) {
        if (value.has_raw) {
            return append(value.raw);
        }
        switch (type.kind) {
        case ContainerValueKind::numeric: {
            if (value.numeric.kind != type.numeric_kind) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Numeric value kind does not match schema"));
            }
            const NumericType* numeric = numeric_type(type.numeric_kind);
            if (numeric == nullptr) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Unknown numeric leaf kind"));
            }
            std::array<std::uint8_t, GContainerNumericMaxWidth> bytes{};
            const Status encoded =
                encode_container_numeric(*numeric, context_.swapped, value.numeric, bytes);
            if (!encoded) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Invalid numeric value"));
            }
            return append({bytes.data(), numeric->width});
        }
        case ContainerValueKind::boolean: {
            if (!is_valid_nested_bool_byte(value.boolean)) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Nested BoolProperty must be zero or one"));
            }
            return append({&value.boolean, 1U});
        }
        case ContainerValueKind::byte: {
            if (is_byte_enum(type)) {
                return write_name(value.name);
            }
            const std::uint8_t byte = value.byte;
            return append({&byte, 1U});
        }
        case ContainerValueKind::name:
        case ContainerValueKind::enum_value:
            return write_name(value.name);
        case ContainerValueKind::fstring: {
            if (value.fstring.empty()) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Missing FString value"));
            }
            if (!container_string_count_available(string_count_, context_.limits)) {
                return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                       "Container FString count exceeds budget"));
            }
            if (!container_string_wire_available(string_wire_, value.fstring.size(),
                                                 context_.limits)) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Aggregate encoded FString bytes exceed the budget"));
            }
            ++string_count_;
            string_wire_ += value.fstring.size();
            return append(value.fstring);
        }
        case ContainerValueKind::object: {
            if (context_.package == nullptr || context_.package->byte_swapped != context_.swapped) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument,
                                    "Object references require a package context"));
            }
            if (!package_index_tables_fit_int32(*context_.package)) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Package tables exceed supported index range"));
            }
            const PackageIndexClassification classified =
                classify_package_index_for(*context_.package, value.package_index);
            if (!classified.valid) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Object package index is out of range"));
            }
            return write_i32(value.package_index);
        }
        case ContainerValueKind::soft_path:
            return write_soft_path(value);
        case ContainerValueKind::structure:
            return write_struct(type, value);
        default:
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Unhandled container leaf kind"));
        }
    }

    Status write_soft_path(const Value& value) {
        if (context_.package == nullptr || context_.package->byte_swapped != context_.swapped) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Soft paths require a package context"));
        }
        const std::int32_t path_table_index = value.soft_path_table_index;
        const NameRef package_name = value.soft_path_package_name;
        const NameRef asset_name = value.soft_path_asset_name;
        const std::span<const std::uint8_t> sub_path = value.soft_path_sub_path;
        const std::int32_t declared = context_.package->summary.soft_object_paths_count;
        const std::size_t entries = context_.package->soft_object_paths.entries.size();
        if (declared < 0 || static_cast<std::size_t>(declared) != entries) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "Soft object path table count is inconsistent"));
        }
        if (entries > 0U) {
            if (path_table_index < 0 || static_cast<std::size_t>(path_table_index) >= entries) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Soft path table index is out of range"));
            }
            return write_i32(path_table_index);
        }
        const VersionView versions(context_.package->summary.versions,
                                   context_.package->summary.custom_versions);
        if (!soft_path_detail::inline_soft_path_utf8_versions(versions)) {
            return std::unexpected(container_error(
                ErrorCategory::unsupported_version,
                "Inline soft paths require modern two-FName UTF-8 subpath versions"));
        }
        if (path_table_index != -1) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Inline soft path cannot use a table index"));
        }
        if (sub_path.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Soft path subpath exceeds its byte budget"));
        }
        Status status = write_name(package_name);
        if (!status)
            return status;
        status = write_name(asset_name);
        if (!status)
            return status;
        const std::string_view subpath(reinterpret_cast<const char*>(sub_path.data()),
                                       sub_path.size());

        if (!subpath.empty()) {
            const ValueResult<std::u16string> validated = utf8_to_utf16(subpath);
            if (!validated) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Soft path subpath is not valid UTF-8"));
            }
        }
        status = write_i32(static_cast<std::int32_t>(sub_path.size()));
        if (!status)
            return status;
        return append(sub_path);
    }

    Status write_struct(const TypeSpec& type, const Value& value) {
        if (!value.struct_data.empty()) {
            return append(value.struct_data);
        }
        if (type.struct_codec.encode == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::unsupported_operation,
                                "Struct element requires explicit bytes or an encode hook"));
        }
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        const Status status = type.struct_codec.encode(
            type.struct_codec.user, context_.handle, context_.swapped ? 1U : 0U,
            type.struct_codec.schema, value.struct_context, &data, &size);
        if (!status) {
            return std::unexpected(status.error());
        }
        if (size > 0U && data == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Struct encode hook failed"));
        }
        return append({data, size});
    }

    Status write_map_pair(const TypeSpec& type, const Value& pair, std::size_t depth) {
        if (pair.kind != ContainerValueKind::map_pair || pair.children.size() != 2U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Map entry must be a pair with key and value"));
        }
        const Status node_status = count_node();
        if (!node_status)
            return node_status;
        Status status = write_value(type.children[0], pair.children[0], depth + 1U);
        if (!status)
            return status;
        return write_value(type.children[1], pair.children[1], depth + 1U);
    }

    Status write_override_sections_array(const TypeSpec& type, const Value& value,
                                         std::size_t depth, bool include_shadowed) {
        for (std::uint32_t section : GOverrideArrayDeltaSections) {
            if (section == GValueFlagOverrideShadowed && !include_shadowed) {
                continue;
            }
            std::vector<const Value*> matching;
            for (const Value& child : value.children) {
                if (child.member_flags == section)
                    matching.push_back(&child);
            }
            const Status count_status = check_count(matching.size());
            if (!count_status)
                return count_status;
            Status status = write_i32(static_cast<std::int32_t>(matching.size()));
            if (!status)
                return status;
            for (const Value* child : matching) {
                status = write_value(type.children[0], *child, depth + 1U);
                if (!status)
                    return status;
            }
        }
        return {};
    }

    Status write_override_sections_map(const TypeSpec& type, const Value& value, std::size_t depth,
                                       bool include_shadowed) {
        for (std::uint32_t section : GOverrideArrayDeltaSections) {
            if (section == GValueFlagOverrideShadowed && !include_shadowed) {
                continue;
            }
            std::vector<const Value*> matching;
            for (const Value& child : value.children) {
                if (section == GValueFlagOverrideRemoved) {
                    if (child.kind == ContainerValueKind::map_pair)
                        continue;
                    if (child.member_flags == GOverrideMapRemovalFlags) {
                        matching.push_back(&child);
                    }
                } else if (child.kind == ContainerValueKind::map_pair &&
                           child.member_flags == section) {
                    matching.push_back(&child);
                }
            }
            const Status count_status = check_count(matching.size());
            if (!count_status)
                return count_status;
            Status status = write_i32(static_cast<std::int32_t>(matching.size()));
            if (!status)
                return status;
            for (const Value* child : matching) {
                if (section == GValueFlagOverrideRemoved) {
                    status = write_value(type.children[0], *child, depth + 1U);
                } else {
                    status = write_map_pair(type, *child, depth);
                }
                if (!status)
                    return status;
            }
        }
        return {};
    }

    Status write_array(const TypeSpec& type, const Value& value, std::size_t depth) {
        if (is_override_record(type)) {
            bool include_shadowed = false;
            const Status envelope = check_override_envelope(type, include_shadowed);
            if (!envelope)
                return envelope;
            const bool delta = (value.flags & GValueFlagOverrideDelta) != 0U;
            if (!delta) {
                std::vector<const Value*> replaced;
                for (const Value& child : value.children) {
                    if (child.member_flags != 0U) {
                        return std::unexpected(container_error(
                            ErrorCategory::invalid_argument,
                            "Replacement override array elements cannot carry delta flags"));
                    }
                    replaced.push_back(&child);
                }
                const Status count_status = check_count(replaced.size());
                if (!count_status)
                    return count_status;
                Status status = write_i32(static_cast<std::int32_t>(replaced.size()));
                if (!status)
                    return status;
                for (const Value* child : replaced) {
                    status = write_value(type.children[0], *child, depth + 1U);
                    if (!status)
                        return status;
                }
                return {};
            }
            for (const Value& child : value.children) {
                if (child.member_flags == GValueFlagOverrideShadowed && !include_shadowed) {
                    return std::unexpected(container_error(
                        ErrorCategory::invalid_argument,
                        "Shadowed override elements are not available for this version"));
                }
            }
            Status status = write_i32(GContainerReplaceSentinel);
            if (!status)
                return status;
            return write_override_sections_array(type, value, depth, include_shadowed);
        }
        const Status count_status = check_count(value.children.size());
        if (!count_status)
            return count_status;
        Status status = write_i32(static_cast<std::int32_t>(value.children.size()));
        if (!status)
            return status;
        if (has_legacy_inner_tag(type)) {
            if (context_.package == nullptr) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Legacy array inner tags require a package context"));
            }
            if (legacy_inner_tag_version_mismatch(context_.package->summary.versions.ue4,
                                                  context_.package->summary.versions.ue5)) {
                return std::unexpected(container_error(
                    ErrorCategory::unsupported_version,
                    "Legacy array inner tag does not match the package version gates"));
            }
            const Status child_status =
                write_into_child_buffer(type.children[0], value.children, depth + 1U);
            if (!child_status) {
                release_child_buffer();
                return child_status;
            }
            const ValueResult<std::vector<std::uint8_t>> tag = build_legacy_tag(
                type.children[0], nullptr, type, context_, last_child_writer().bytes().size());
            if (!tag) {
                release_child_buffer();
                return std::unexpected(tag.error());
            }
            status = append(*tag);
            if (!status) {
                release_child_buffer();
                return status;
            }
            status = append(last_child_writer().bytes(), true);
            release_child_buffer();
            return status;
        }
        if (context_.package != nullptr &&
            legacy_array_struct_requires_inner_tag(context_.package->summary.versions.ue4,
                                                   context_.package->summary.versions.ue5, type)) {
            return std::unexpected(
                container_error(ErrorCategory::unsupported_operation,
                                "Legacy array of structs requires the inner tag descriptor"));
        }
        for (const Value& child : value.children) {
            status = write_value(type.children[0], child, depth + 1U);
            if (!status)
                return status;
        }
        return {};
    }

    Status write_set(const TypeSpec& type, const Value& value, std::size_t depth) {
        std::vector<const Value*> removals;
        std::vector<const Value*> elements;
        for (const Value& child : value.children) {
            if (child.member_flags == GValueFlagSetRemoval)
                removals.push_back(&child);
            else if (child.member_flags == 0U)
                elements.push_back(&child);
            else
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Set element has invalid flags"));
        }
        Status status = check_count(removals.size());
        if (!status)
            return status;
        status = check_count(elements.size());
        if (!status)
            return status;
        status = write_i32(static_cast<std::int32_t>(removals.size()));
        if (!status)
            return status;
        for (const Value* child : removals) {
            status = write_value(type.children[0], *child, depth + 1U);
            if (!status)
                return status;
        }
        status = write_i32(static_cast<std::int32_t>(elements.size()));
        if (!status)
            return status;
        for (const Value* child : elements) {
            status = write_value(type.children[0], *child, depth + 1U);
            if (!status)
                return status;
        }
        return {};
    }

    Status write_map(const TypeSpec& type, const Value& value, std::size_t depth) {
        if (is_override_record(type)) {
            bool include_shadowed = false;
            const Status envelope = check_override_envelope(type, include_shadowed);
            if (!envelope)
                return envelope;
            const bool delta = (value.flags & GValueFlagOverrideDelta) != 0U;
            if (!delta) {
                std::vector<const Value*> replaced;
                for (const Value& child : value.children) {
                    if (child.kind != ContainerValueKind::map_pair || child.member_flags != 0U) {
                        return std::unexpected(container_error(
                            ErrorCategory::invalid_argument,
                            "Replacement override map requires pairs with no delta flags"));
                    }
                    replaced.push_back(&child);
                }
                const Status count_status = check_count(replaced.size());
                if (!count_status)
                    return count_status;
                Status status = write_i32(static_cast<std::int32_t>(replaced.size()));
                if (!status)
                    return status;
                for (const Value* child : replaced) {
                    status = write_map_pair(type, *child, depth);
                    if (!status)
                        return status;
                }
                return {};
            }
            for (const Value& child : value.children) {
                if (child.kind == ContainerValueKind::map_pair &&
                    child.member_flags == GValueFlagOverrideShadowed && !include_shadowed) {
                    return std::unexpected(container_error(
                        ErrorCategory::invalid_argument,
                        "Shadowed override map entries are not available for this version"));
                }
            }
            Status status = write_i32(GContainerReplaceSentinel);
            if (!status)
                return status;
            return write_override_sections_map(type, value, depth, include_shadowed);
        }
        std::vector<const Value*> removals;
        std::vector<const Value*> pairs;
        for (const Value& child : value.children) {
            if (child.kind == ContainerValueKind::map_pair) {
                if (child.member_flags != 0U) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Standard map pair cannot carry flags"));
                }
                pairs.push_back(&child);
            } else {
                if (child.member_flags != GValueFlagMapRemoval) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Map removal key has invalid flags"));
                }
                removals.push_back(&child);
            }
        }
        const bool sentinel = (value.flags & GValueFlagMapReplaceSentinel) != 0U;
        if (sentinel && !removals.empty()) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument,
                                "Map replacement sentinel cannot have removal keys"));
        }
        Status status;
        if (sentinel) {
            status = write_i32(GContainerReplaceSentinel);
            if (!status)
                return status;
        } else {
            status = check_count(removals.size());
            if (!status)
                return status;
            status = write_i32(static_cast<std::int32_t>(removals.size()));
            if (!status)
                return status;
            for (const Value* child : removals) {
                status = write_value(type.children[0], *child, depth + 1U);
                if (!status)
                    return status;
            }
        }
        status = check_count(pairs.size());
        if (!status)
            return status;
        status = write_i32(static_cast<std::int32_t>(pairs.size()));
        if (!status)
            return status;
        for (const Value* child : pairs) {
            status = write_map_pair(type, *child, depth);
            if (!status)
                return status;
        }
        return {};
    }

    Status write_optional(const TypeSpec& type, const Value& value, std::size_t depth) {
        if ((type.flags & GStepFlagLegacyOptionProperty) != 0U) {
            return std::unexpected(container_error(
                ErrorCategory::unsupported_operation,
                "Legacy OptionProperty is a read-only conversion boundary and cannot be written"));
        }
        const bool legacy_tag = has_legacy_inner_tag(type);
        const bool present = !value.children.empty();
        if (present && value.children.size() != 1U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Optional requires zero or one child"));
        }
        if (legacy_tag) {
            if (context_.package == nullptr) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Legacy optional inner tags require a package context"));
            }
            // Encoding attributes this gate to unsupported_version; decoding reports the same
            // modern-tag layout as malformed_property to match each direction's baseline.
            if (context_.package->summary.versions.ue5 >=
                ue5_version::kPropertyTagCompleteTypeName) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_version,
                                    "Legacy optional inner tag is not valid for modern UE5 tags"));
            }
        } else if (present && context_.package != nullptr &&
                   context_.package->summary.versions.ue5 <
                       ue5_version::kPropertyTagCompleteTypeName) {
            return std::unexpected(
                container_error(ErrorCategory::unsupported_operation,
                                "Legacy optional present values require the inner tag descriptor"));
        }
        Status status = write_bool32(present);
        if (!status)
            return status;
        if (!present)
            return {};
        if (!legacy_tag) {
            return write_value(type.children[0], value.children[0], depth + 1U);
        }
        const Value& child = value.children[0];
        if (type.children[0].kind == ContainerValueKind::boolean) {
            const ValueResult<std::vector<std::uint8_t>> tag =
                build_legacy_tag(type.children[0], &child, type, context_, 0U);
            if (!tag)
                return std::unexpected(tag.error());
            return append(*tag);
        }
        const std::span<const Value> single_child(&child, 1U);
        const Status child_status =
            write_into_child_buffer(type.children[0], single_child, depth + 1U);
        if (!child_status) {
            release_child_buffer();
            return child_status;
        }
        const ValueResult<std::vector<std::uint8_t>> tag = build_legacy_tag(
            type.children[0], nullptr, type, context_, last_child_writer().bytes().size());
        if (!tag) {
            release_child_buffer();
            return std::unexpected(tag.error());
        }
        status = append(*tag);
        if (!status) {
            release_child_buffer();
            return status;
        }
        status = append(last_child_writer().bytes(), true);
        release_child_buffer();
        return status;
    }

    Status write_value(const TypeSpec& type, const Value& value, std::size_t depth) {
        if (depth > context_.limits.max_depth) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Container nesting exceeds supported depth"));
        }
        const Status node_status = count_node();
        if (!node_status)
            return node_status;
        if (value.kind != type.kind) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Container value kind does not match schema"));
        }
        switch (type.kind) {
        case ContainerValueKind::array:
            return write_array(type, value, depth);
        case ContainerValueKind::set:
            return write_set(type, value, depth);
        case ContainerValueKind::map:
            return write_map(type, value, depth);
        case ContainerValueKind::optional:
            return write_optional(type, value, depth);
        default:
            return write_leaf(type, value);
        }
    }

    Context context_;
    SerializationContext context_archive_;
    BinaryWriter* writer_ = nullptr;
    SaveArchive* archive_ = nullptr;
    // Deque keeps each child writer's address stable across nested legacy envelopes, so an
    // outer SaveArchive pointer remains valid when an inner envelope pushes another child.
    std::deque<BinaryWriter> child_writer_stack_;
    std::size_t consumed_ = 0U;
    std::size_t node_count_ = 0U;
    std::size_t string_count_ = 0U;
    std::uint64_t string_wire_ = 0U;
};
} // namespace

ValueResult<std::vector<std::uint8_t>> encode_value(const TypeSpec& type, const Value& value,
                                                    const Context& context) {
    if (schema_needs_package(type) && context.package == nullptr) {
        return std::unexpected(container_error(
            ErrorCategory::invalid_argument,
            "Container schema requires a package context for validation or version gates"));
    }
    return Encoder(context).encode(type, value);
}

ValueResult<std::vector<std::uint8_t>>
encode_unary_container(std::span<const UnaryContainerSchemaStep> schema,
                       std::span<const UnaryContainerValueNode> nodes, bool byte_swapped,
                       const Package* name_package) {
    if (schema.size() < 2U || nodes.empty()) {
        return std::unexpected(
            unary_invalid("Missing container schema, nodes or output, or invalid byte order"));
    }
    const ParseLimits limits = name_package != nullptr ? name_package->limits : ParseLimits{};
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GDefaultMaxContainerDepth ? configured_depth : GDefaultMaxContainerDepth;
    const std::size_t configured_nodes = effective_max_value_nodes(limits);
    const std::size_t max_nodes =
        configured_nodes < GDefaultMaxContainerNodes ? configured_nodes : GDefaultMaxContainerNodes;
    if (schema.size() > max_depth + 1U || nodes.size() > max_nodes) {
        return std::unexpected(
            unary_unsupported("Container exceeds the schema depth or value node budget"));
    }
    const Status validated = validate_unary_schema(schema, byte_swapped, name_package);
    if (!validated)
        return std::unexpected(validated.error());
    TypeSpec type;
    std::size_t schema_cursor = 0U;
    const Status type_status = build_unary_type(schema, schema_cursor, type);
    if (!type_status)
        return std::unexpected(type_status.error());
    if (schema_cursor != schema.size())
        return std::unexpected(unary_invalid("Extra container schema steps"));
    Value value;
    std::size_t node_cursor = 0U;
    const Status value_status = build_unary_value(type, nodes, node_cursor, value);
    if (!value_status)
        return std::unexpected(value_status.error());
    if (node_cursor != nodes.size())
        return std::unexpected(unary_invalid("Extra nodes follow the container value"));
    Context context = make_context(name_package, byte_swapped);
    context.limits.max_nodes = GDefaultMaxContainerNodes;
    context.limits.max_depth = GDefaultMaxContainerDepth;
    context.limits.max_value_bytes = GDefaultMaxContainerBytes;
    context.limits.max_strings = GDefaultMaxContainerStrings;
    context.limits.max_string_wire = GDefaultMaxContainerStringWire;
    const ValueResult<std::vector<std::uint8_t>> encoded = encode_value(type, value, context);
    if (!encoded) {
        const bool limit = encoded.error().category == ErrorCategory::unsupported_operation;
        return std::unexpected(limit ? unary_unsupported(encoded.error().message)
                                     : unary_invalid(encoded.error().message));
    }
    return *encoded;
}

} // namespace libuasset::container_detail
