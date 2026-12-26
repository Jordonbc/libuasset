#include "property/container_value_encode.h"

#include <array>
#include <limits>
#include <memory>
#include <string_view>

#include "core/numeric_types.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"
#include "property/name_property_codec.h"

namespace libuasset::container_detail {
namespace {

using c_api_detail::GNamePropertyWireBytes;
using c_api_detail::name_property_index_exists;
using c_api_detail::numeric_type;
using c_api_detail::write_validated_bare_name_property;

constexpr std::size_t GCountWidth = sizeof(std::int32_t);
constexpr std::size_t GNumericMaxWidth = sizeof(std::uint64_t);
constexpr std::int32_t GReplaceSentinel = -1;

/** Checks whether a name reference exists when a package supplies the table. */
Status require_name(const Context& context, NameRef ref) {
    if (context.package == nullptr) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "A package is required for name validation"));
    }
    if (context.package->byte_swapped != context.swapped) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Package byte order does not match output order"));
    }
    if (!name_property_index_exists(*context.package, ref.index)) {
        return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                               "Name or enum index is outside the package table"));
    }
    return {};
}

/** Encodes one complete value tree using shared budget accounting. */
class Encoder {
  public:
    explicit Encoder(const Context& context) : context_(context) {}

    ValueResult<std::vector<std::uint8_t>> encode(const TypeSpec& type, const Value& value) {
        BinaryWriter writer(context_.swapped);
        const Status status = write_value(type, value, writer, 0U);
        if (!status) {
            return std::unexpected(status.error());
        }
        return writer.take_bytes();
    }

  private:
    Status consume(std::size_t bytes) {
        if (consumed_ > context_.limits.max_value_bytes ||
            bytes > context_.limits.max_value_bytes - consumed_) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Encoded container exceeds the byte budget"));
        }
        consumed_ += bytes;
        return {};
    }

    Status append(BinaryWriter& writer, std::span<const std::uint8_t> bytes, bool counted = false) {
        if (!counted) {
            const Status status = consume(bytes.size());
            if (!status)
                return status;
        }
        writer.write_bytes(bytes);
        return {};
    }

    Status write_i32(BinaryWriter& writer, std::int32_t value) {
        const Status status = consume(GCountWidth);
        if (!status)
            return status;
        writer.write_i32(value);
        return {};
    }

    Status write_bool32(BinaryWriter& writer, bool value) {
        const Status status = consume(GCountWidth);
        if (!status)
            return status;
        writer.write_bool32(value);
        return {};
    }

    Status write_name(BinaryWriter& writer, NameRef ref) {
        const Status checked = require_name(context_, ref);
        if (!checked)
            return checked;
        std::array<std::uint8_t, GNamePropertyWireBytes> bytes{};
        write_validated_bare_name_property(*context_.package, {ref.index, ref.number}, bytes);
        return append(writer, bytes);
    }

    Status count_node() {
        if (node_count_ >= context_.limits.max_nodes) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Container node count exceeds the node budget"));
        }
        ++node_count_;
        return {};
    }

    Status check_count(std::size_t count) {
        if (count > context_.limits.max_container_elements ||
            count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Container element count exceeds its budget"));
        }
        return {};
    }

    Status write_leaf(const TypeSpec& type, const Value& value, BinaryWriter& writer) {
        if (value.has_raw) {
            return append(writer, value.raw);
        }
        switch (type.kind) {
        case UASSET_TYPED_CONTAINER_NUMERIC: {
            if (value.numeric.kind != type.numeric_kind) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Numeric value kind does not match schema"));
            }
            const c_api_detail::NumericType* numeric = numeric_type(type.numeric_kind);
            if (numeric == nullptr) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Unknown numeric leaf kind"));
            }
            std::array<std::uint8_t, GNumericMaxWidth> bytes{};
            if (uasset_numeric_encode(&value.numeric, context_.swapped ? 1U : 0U, bytes.data(),
                                  numeric->width, nullptr) != UASSET_OK) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Invalid numeric value"));
            }
            return append(writer, {bytes.data(), numeric->width});
        }
        case UASSET_TYPED_CONTAINER_BOOL: {
            if (value.boolean > 1U) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Nested BoolProperty must be zero or one"));
            }
            return append(writer, {&value.boolean, 1U});
        }
        case UASSET_TYPED_CONTAINER_BYTE: {
            if ((type.flags & UASSET_TYPED_CONTAINER_STEP_BYTE_ENUM) != 0U) {
                return write_name(writer, value.name);
            }
            const std::uint8_t byte = value.byte;
            return append(writer, {&byte, 1U});
        }
        case UASSET_TYPED_CONTAINER_NAME:
        case UASSET_TYPED_CONTAINER_ENUM:
            return write_name(writer, value.name);
        case UASSET_TYPED_CONTAINER_FSTRING: {
            if (value.fstring == nullptr) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Missing FString value"));
            }
            if (string_count_ >= context_.limits.max_strings) {
                return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                       "Container FString count exceeds budget"));
            }
            std::uint8_t* encoded = nullptr;
            std::size_t size = 0U;
            const uasset_status status = uasset_fstring_encode(value.fstring, context_.swapped ? 1U : 0U,
                                                       &encoded, &size, nullptr);
            std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> owner(encoded,
                                                                              uasset_buffer_release);
            if (status != UASSET_OK) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument, "Invalid FString value"));
            }
            if (size > context_.limits.max_string_wire - string_wire_) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Aggregate encoded FString bytes exceed the budget"));
            }
            ++string_count_;
            string_wire_ += size;
            return append(writer, {owner.get(), size});
        }
        case UASSET_TYPED_CONTAINER_OBJECT: {
            if (context_.package == nullptr || context_.package->byte_swapped != context_.swapped) {
                return std::unexpected(
                    container_error(ErrorCategory::invalid_argument,
                                    "Object references require a package context"));
            }
            const std::int64_t export_count =
                static_cast<std::int64_t>(context_.package->exports.entries().size());
            const std::int64_t import_count =
                static_cast<std::int64_t>(context_.package->imports.entries().size());
            if (export_count > std::numeric_limits<std::int32_t>::max() ||
                import_count > std::numeric_limits<std::int32_t>::max()) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Package tables exceed supported index range"));
            }
            const PackageIndexClassification classified =
                classify_package_index(value.package_index, static_cast<std::int32_t>(export_count),
                                       static_cast<std::int32_t>(import_count));
            if (!classified.valid) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Object package index is out of range"));
            }
            return write_i32(writer, value.package_index);
        }
        case UASSET_TYPED_CONTAINER_SOFT_PATH:
            return write_soft_path(value, writer);
        case UASSET_TYPED_CONTAINER_STRUCT:
            return write_struct(type, value, writer);
        default:
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Unhandled container leaf kind"));
        }
    }

    Status write_soft_path(const Value& value, BinaryWriter& writer) {
        if (context_.package == nullptr || context_.package->byte_swapped != context_.swapped) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Soft paths require a package context"));
        }
        if (value.soft_path == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Missing soft path value"));
        }
        const uasset_typed_container_soft_path_value& path = *value.soft_path;
        const std::int32_t declared = context_.package->summary.soft_object_paths_count;
        const std::size_t entries = context_.package->soft_object_paths.entries.size();
        if (declared < 0 || static_cast<std::size_t>(declared) != entries) {
            return std::unexpected(container_error(ErrorCategory::malformed_property,
                                                   "Soft object path table count is inconsistent"));
        }
        if (entries > 0U) {
            if (path.table_index < 0 || static_cast<std::size_t>(path.table_index) >= entries) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Soft path table index is out of range"));
            }
            return write_i32(writer, path.table_index);
        }
        const VersionView versions(context_.package->summary.versions,
                                   context_.package->summary.custom_versions);
        if (!versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
            !versions.custom_at_least(kFortniteMainBranchObjectVersionKey,
                                      custom_version::kFortniteMainSoftObjectPathUtf8SubPaths)) {
            return std::unexpected(container_error(
                ErrorCategory::unsupported_version,
                "Inline soft paths require modern two-FName UTF-8 subpath versions"));
        }
        if (path.table_index != -1) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Inline soft path cannot use a table index"));
        }
        if (path.sub_path_length >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(container_error(ErrorCategory::unsupported_operation,
                                                   "Soft path subpath exceeds its byte budget"));
        }
        Status status = write_name(writer, {path.package_name.index, path.package_name.number});
        if (!status)
            return status;
        status = write_name(writer, {path.asset_name.index, path.asset_name.number});
        if (!status)
            return status;
        const std::string_view subpath(
            path.sub_path == nullptr ? "" : reinterpret_cast<const char*>(path.sub_path),
            path.sub_path_length);
        if (!subpath.empty()) {
            const ValueResult<std::u16string> validated = utf8_to_utf16(subpath);
            if (!validated) {
                return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                       "Soft path subpath is not valid UTF-8"));
            }
        }
        status = write_i32(writer, static_cast<std::int32_t>(path.sub_path_length));
        if (!status)
            return status;
        return append(writer, {path.sub_path, path.sub_path_length});
    }

    Status write_struct(const TypeSpec& type, const Value& value, BinaryWriter& writer) {
        if (value.structure == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Missing struct element value"));
        }
        const uasset_typed_container_struct_value& structure = *value.structure;
        if (structure.data != nullptr) {
            return append(writer, {structure.data, structure.size});
        }
        if (type.struct_codec == nullptr || type.struct_codec->encode == nullptr) {
            return std::unexpected(
                container_error(ErrorCategory::unsupported_operation,
                                "Struct element requires explicit bytes or an encode hook"));
        }
        const std::uint8_t* data = nullptr;
        std::size_t size = 0U;
        const uasset_status status = type.struct_codec->encode(
            type.struct_codec->user, context_.handle, context_.swapped ? 1U : 0U,
            type.struct_codec->schema, structure.context, &data, &size, nullptr);
        if (status != UASSET_OK || (size > 0U && data == nullptr)) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument, "Struct encode hook failed"));
        }
        return append(writer, {data, size});
    }

    Status write_map_pair(const TypeSpec& type, const Value& pair, BinaryWriter& writer,
                          std::size_t depth) {
        if (pair.kind != UASSET_TYPED_CONTAINER_MAP_PAIR || pair.children.size() != 2U) {
            return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                   "Map entry must be a pair with key and value"));
        }
        const Status node_status = count_node();
        if (!node_status)
            return node_status;
        Status status = write_value(type.children[0], pair.children[0], writer, depth + 1U);
        if (!status)
            return status;
        return write_value(type.children[1], pair.children[1], writer, depth + 1U);
    }

    Status write_override_sections_array(const TypeSpec& type, const Value& value,
                                         BinaryWriter& writer, std::size_t depth,
                                         bool include_shadowed) {
        const std::uint32_t sections[4] = {
            UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED, UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED,
            UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED, UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED};
        for (std::uint32_t section : sections) {
            if (section == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED && !include_shadowed) {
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
            Status status = write_i32(writer, static_cast<std::int32_t>(matching.size()));
            if (!status)
                return status;
            for (const Value* child : matching) {
                status = write_value(type.children[0], *child, writer, depth + 1U);
                if (!status)
                    return status;
            }
        }
        return {};
    }

    Status write_override_sections_map(const TypeSpec& type, const Value& value,
                                       BinaryWriter& writer, std::size_t depth,
                                       bool include_shadowed) {
        const std::uint32_t sections[4] = {
            UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED, UASSET_TYPED_CONTAINER_NODE_OVERRIDE_MODIFIED,
            UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED, UASSET_TYPED_CONTAINER_NODE_OVERRIDE_ADDED};
        for (std::uint32_t section : sections) {
            if (section == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED && !include_shadowed) {
                continue;
            }
            std::vector<const Value*> matching;
            for (const Value& child : value.children) {
                if (section == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED) {
                    if (child.kind == UASSET_TYPED_CONTAINER_MAP_PAIR)
                        continue;
                    if (child.member_flags == (UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL |
                                               UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED)) {
                        matching.push_back(&child);
                    }
                } else if (child.kind == UASSET_TYPED_CONTAINER_MAP_PAIR &&
                           child.member_flags == section) {
                    matching.push_back(&child);
                }
            }
            const Status count_status = check_count(matching.size());
            if (!count_status)
                return count_status;
            Status status = write_i32(writer, static_cast<std::int32_t>(matching.size()));
            if (!status)
                return status;
            for (const Value* child : matching) {
                if (section == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_REMOVED) {
                    status = write_value(type.children[0], *child, writer, depth + 1U);
                } else {
                    status = write_map_pair(type, *child, writer, depth);
                }
                if (!status)
                    return status;
            }
        }
        return {};
    }

    Status write_array(const TypeSpec& type, const Value& value, BinaryWriter& writer,
                       std::size_t depth) {
        const bool override_mode = (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U;
        if (override_mode) {
            if (context_.package == nullptr) {
                return std::unexpected(container_error(
                    ErrorCategory::invalid_argument, "Override records require a package context"));
            }
            const std::int32_t ue5 = context_.package->summary.versions.ue5;
            if (ue5 < ue5_version::kPropertyTagExtension) {
                return std::unexpected(container_error(
                    ErrorCategory::unsupported_version,
                    "Override records require the property tag extension generation"));
            }
            const bool include_shadowed =
                ue5 >= ue5_version::kOsSubObjectShadowSerialization &&
                (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED) == 0U;
            const bool delta = (value.flags & UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA) != 0U;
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
                Status status = write_i32(writer, static_cast<std::int32_t>(replaced.size()));
                if (!status)
                    return status;
                for (const Value* child : replaced) {
                    status = write_value(type.children[0], *child, writer, depth + 1U);
                    if (!status)
                        return status;
                }
                return {};
            }
            for (const Value& child : value.children) {
                if (child.member_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED &&
                    !include_shadowed) {
                    return std::unexpected(container_error(
                        ErrorCategory::invalid_argument,
                        "Shadowed override elements are not available for this version"));
                }
            }
            Status status = write_i32(writer, GReplaceSentinel);
            if (!status)
                return status;
            return write_override_sections_array(type, value, writer, depth, include_shadowed);
        }
        const Status count_status = check_count(value.children.size());
        if (!count_status)
            return count_status;
        Status status = write_i32(writer, static_cast<std::int32_t>(value.children.size()));
        if (!status)
            return status;
        const bool legacy_tag = (type.flags & UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG) != 0U;
        if (legacy_tag) {
            if (context_.package == nullptr) {
                return std::unexpected(
                    container_error(ErrorCategory::unsupported_operation,
                                    "Legacy array inner tags require a package context"));
            }
            if (context_.package->summary.versions.ue5 >=
                    ue5_version::kPropertyTagCompleteTypeName ||
                context_.package->summary.versions.ue4 < ue4_version::kInnerArrayTagInfo) {
                return std::unexpected(container_error(
                    ErrorCategory::unsupported_version,
                    "Legacy array inner tag does not match the package version gates"));
            }
            BinaryWriter elements(context_.swapped);
            for (const Value& child : value.children) {
                const Status child_status =
                    write_value(type.children[0], child, elements, depth + 1U);
                if (!child_status)
                    return child_status;
            }
            const ValueResult<std::vector<std::uint8_t>> tag = build_legacy_tag(
                type.children[0], nullptr, type.legacy_tag, context_, elements.bytes().size());
            if (!tag)
                return std::unexpected(tag.error());
            status = append(writer, *tag);
            if (!status)
                return status;
            return append(writer, elements.bytes(), true);
        }
        if (context_.package != nullptr &&
            context_.package->summary.versions.ue5 < ue5_version::kPropertyTagCompleteTypeName &&
            context_.package->summary.versions.ue4 >= ue4_version::kInnerArrayTagInfo &&
            type.children[0].kind == UASSET_TYPED_CONTAINER_STRUCT) {
            return std::unexpected(
                container_error(ErrorCategory::unsupported_operation,
                                "Legacy array of structs requires the inner tag descriptor"));
        }
        for (const Value& child : value.children) {
            status = write_value(type.children[0], child, writer, depth + 1U);
            if (!status)
                return status;
        }
        return {};
    }

    Status write_set(const TypeSpec& type, const Value& value, BinaryWriter& writer,
                     std::size_t depth) {
        std::vector<const Value*> removals;
        std::vector<const Value*> elements;
        for (const Value& child : value.children) {
            if (child.member_flags == UASSET_TYPED_CONTAINER_NODE_SET_REMOVAL)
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
        status = write_i32(writer, static_cast<std::int32_t>(removals.size()));
        if (!status)
            return status;
        for (const Value* child : removals) {
            status = write_value(type.children[0], *child, writer, depth + 1U);
            if (!status)
                return status;
        }
        status = write_i32(writer, static_cast<std::int32_t>(elements.size()));
        if (!status)
            return status;
        for (const Value* child : elements) {
            status = write_value(type.children[0], *child, writer, depth + 1U);
            if (!status)
                return status;
        }
        return {};
    }

    Status write_map(const TypeSpec& type, const Value& value, BinaryWriter& writer,
                     std::size_t depth) {
        const bool override_mode = (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_RECORD) != 0U;
        if (override_mode) {
            if (context_.package == nullptr) {
                return std::unexpected(container_error(
                    ErrorCategory::invalid_argument, "Override records require a package context"));
            }
            const std::int32_t ue5 = context_.package->summary.versions.ue5;
            if (ue5 < ue5_version::kPropertyTagExtension) {
                return std::unexpected(container_error(
                    ErrorCategory::unsupported_version,
                    "Override records require the property tag extension generation"));
            }
            const bool include_shadowed =
                ue5 >= ue5_version::kOsSubObjectShadowSerialization &&
                (type.flags & UASSET_TYPED_CONTAINER_STEP_OVERRIDE_OMIT_SHADOWED) == 0U;
            const bool delta = (value.flags & UASSET_TYPED_CONTAINER_NODE_OVERRIDE_DELTA) != 0U;
            if (!delta) {
                std::vector<const Value*> replaced;
                for (const Value& child : value.children) {
                    if (child.kind != UASSET_TYPED_CONTAINER_MAP_PAIR || child.member_flags != 0U) {
                        return std::unexpected(container_error(
                            ErrorCategory::invalid_argument,
                            "Replacement override map requires pairs with no delta flags"));
                    }
                    replaced.push_back(&child);
                }
                const Status count_status = check_count(replaced.size());
                if (!count_status)
                    return count_status;
                Status status = write_i32(writer, static_cast<std::int32_t>(replaced.size()));
                if (!status)
                    return status;
                for (const Value* child : replaced) {
                    status = write_map_pair(type, *child, writer, depth);
                    if (!status)
                        return status;
                }
                return {};
            }
            for (const Value& child : value.children) {
                if (child.kind == UASSET_TYPED_CONTAINER_MAP_PAIR &&
                    child.member_flags == UASSET_TYPED_CONTAINER_NODE_OVERRIDE_SHADOWED &&
                    !include_shadowed) {
                    return std::unexpected(container_error(
                        ErrorCategory::invalid_argument,
                        "Shadowed override map entries are not available for this version"));
                }
            }
            Status status = write_i32(writer, GReplaceSentinel);
            if (!status)
                return status;
            return write_override_sections_map(type, value, writer, depth, include_shadowed);
        }
        std::vector<const Value*> removals;
        std::vector<const Value*> pairs;
        for (const Value& child : value.children) {
            if (child.kind == UASSET_TYPED_CONTAINER_MAP_PAIR) {
                if (child.member_flags != 0U) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Standard map pair cannot carry flags"));
                }
                pairs.push_back(&child);
            } else {
                if (child.member_flags != UASSET_TYPED_CONTAINER_NODE_MAP_REMOVAL) {
                    return std::unexpected(container_error(ErrorCategory::invalid_argument,
                                                           "Map removal key has invalid flags"));
                }
                removals.push_back(&child);
            }
        }
        const bool sentinel = (value.flags & UASSET_TYPED_CONTAINER_NODE_MAP_REPLACE_SENTINEL) != 0U;
        if (sentinel && !removals.empty()) {
            return std::unexpected(
                container_error(ErrorCategory::invalid_argument,
                                "Map replacement sentinel cannot have removal keys"));
        }
        Status status;
        if (sentinel) {
            status = write_i32(writer, GReplaceSentinel);
            if (!status)
                return status;
        } else {
            status = check_count(removals.size());
            if (!status)
                return status;
            status = write_i32(writer, static_cast<std::int32_t>(removals.size()));
            if (!status)
                return status;
            for (const Value* child : removals) {
                status = write_value(type.children[0], *child, writer, depth + 1U);
                if (!status)
                    return status;
            }
        }
        status = check_count(pairs.size());
        if (!status)
            return status;
        status = write_i32(writer, static_cast<std::int32_t>(pairs.size()));
        if (!status)
            return status;
        for (const Value* child : pairs) {
            status = write_map_pair(type, *child, writer, depth);
            if (!status)
                return status;
        }
        return {};
    }

    Status write_optional(const TypeSpec& type, const Value& value, BinaryWriter& writer,
                          std::size_t depth) {
        const bool legacy_tag = (type.flags & UASSET_TYPED_CONTAINER_STEP_LEGACY_INNER_TAG) != 0U;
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
        Status status = write_bool32(writer, present);
        if (!status)
            return status;
        if (!present)
            return {};
        if (!legacy_tag) {
            return write_value(type.children[0], value.children[0], writer, depth + 1U);
        }
        const Value& child = value.children[0];
        if (type.children[0].kind == UASSET_TYPED_CONTAINER_BOOL) {
            const ValueResult<std::vector<std::uint8_t>> tag =
                build_legacy_tag(type.children[0], &child, type.legacy_tag, context_, 0U);
            if (!tag)
                return std::unexpected(tag.error());
            return append(writer, *tag);
        }
        BinaryWriter inner(context_.swapped);
        const Status child_status = write_value(type.children[0], child, inner, depth + 1U);
        if (!child_status)
            return child_status;
        const ValueResult<std::vector<std::uint8_t>> tag = build_legacy_tag(
            type.children[0], nullptr, type.legacy_tag, context_, inner.bytes().size());
        if (!tag)
            return std::unexpected(tag.error());
        status = append(writer, *tag);
        if (!status)
            return status;
        return append(writer, inner.bytes(), true);
    }

    Status write_value(const TypeSpec& type, const Value& value, BinaryWriter& writer,
                       std::size_t depth) {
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
        case UASSET_TYPED_CONTAINER_ARRAY:
            return write_array(type, value, writer, depth);
        case UASSET_TYPED_CONTAINER_SET:
            return write_set(type, value, writer, depth);
        case UASSET_TYPED_CONTAINER_MAP:
            return write_map(type, value, writer, depth);
        case UASSET_TYPED_CONTAINER_OPTIONAL:
            return write_optional(type, value, writer, depth);
        default:
            return write_leaf(type, value, writer);
        }
    }

    Context context_;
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

} // namespace libuasset::container_detail
