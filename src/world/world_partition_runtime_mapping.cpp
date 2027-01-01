// SPDX-License-Identifier: MPL-2.0

#include "world/world_partition_runtime_mapping.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/tagged_stream_writer.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "wp-runtime-mapping";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GNameBytes = 8U;
constexpr std::size_t GNodeBytes = 12U;
constexpr std::int32_t GMaxEntries = 1 << 20;

Error mapping_error(ErrorCategory category, std::string message, const char* path = nullptr,
                    const char* limit = nullptr) {
    Error error = make_error(category, std::move(message), GSection);
    if (path != nullptr) {
        error.path = path;
    }
    if (limit != nullptr) {
        error.limit = limit;
    }
    return error;
}

Status require_modern(const Package& package) {
    if (!package.summary.versions.ue5_at_least(ue5_version::kPropertyTagCompleteTypeName)) {
        return std::unexpected(mapping_error(
            ErrorCategory::unsupported_operation,
            "Runtime cell mapping tagged struct requires UE5 complete type-name tags (>= 1012)",
            "WorldPartition.RuntimeCellObjectMapping.Version", "ue5>=1012"));
    }
    if ((package.summary.package_flags & package_flags::kCooked) != 0U ||
        (package.summary.package_flags & package_flags::kFilterEditorOnly) != 0U) {
        return std::unexpected(mapping_error(
            ErrorCategory::unsupported_operation,
            "Runtime cell mapping struct is editor-only and absent from cooked/filtered packages",
            "WorldPartition.RuntimeCellObjectMapping.EditorOnly", "editor-uncooked"));
    }
    return {};
}

NameRef find_name(const Package& package, std::string_view text, bool required = true) {
    if (required) {
        for (std::int32_t index = 0; index < static_cast<std::int32_t>(package.names.size());
             ++index) {
            const ValueResult<std::string> resolved = package.names.resolve_utf8({index, 0});
            if (resolved && *resolved == text) {
                return {index, 0};
            }
        }
        return {-1, 0};
    }
    return {0, 0};
}

NameRef require_name(const Package& package, const char* text) {
    return find_name(package, text, true);
}

Status validate_name(const Package& package, NameRef ref) {
    return package.names.validate_reference(ref, package.limits);
}

TypeNameNode leaf_node(NameRef name) {
    TypeNameNode node;
    node.name = name;
    node.inner_count = 0;
    return node;
}

TypeNameNode struct_type_node(const Package& package, const char* short_name, const char* outer,
                              const char* path) {
    TypeNameNode root = leaf_node(require_name(package, "StructProperty"));
    if (root.name.index < 0 || !package.names.is_valid_index(root.name.index)) {
        return root;
    }
    TypeNameNode child;
    child.name = require_name(package, short_name);
    child.inner_count = 1;
    if (child.name.index < 0) {
        return root;
    }
    TypeNameNode outer_node = leaf_node(require_name(package, outer));
    if (outer_node.name.index < 0) {
        return root;
    }
    child.children.push_back(outer_node);
    root.inner_count = 1;
    root.children.push_back(child);
    (void)path;
    return root;
}

TypeNameNode array_of_struct_type_node(const Package& package, const char* short_name,
                                       const char* outer, const char* path) {
    TypeNameNode root = leaf_node(require_name(package, "ArrayProperty"));
    if (root.name.index < 0 || !package.names.is_valid_index(root.name.index)) {
        return root;
    }
    TypeNameNode inner = struct_type_node(package, short_name, outer, path);
    if (inner.name.index < 0 || !package.names.is_valid_index(inner.name.index)) {
        return TypeNameNode{};
    }
    root.inner_count = 1;
    root.children.push_back(std::move(inner));
    return root;
}

bool leaf_type_matches(const TaggedPropertyTag& tag, std::string_view type) {
    return tag.modern && tag.type_tree.size() == 1U && tag.type_tree[0].name_text == type &&
           tag.type_tree[0].inner_count == 0 && tag.type_tree[0].children.empty();
}

bool struct_type_matches(const TaggedPropertyTag& tag, std::string_view short_name) {
    if (!tag.modern || tag.type_tree.size() != 1U) {
        return false;
    }
    const TypeNameNode& root = tag.type_tree[0];
    if (root.name_text != "StructProperty" || root.children.size() != 1U) {
        return false;
    }
    const TypeNameNode& child = root.children[0];
    return child.name_text == short_name && !child.children.empty();
}

bool array_of_struct_type_matches(const TaggedPropertyTag& tag, std::string_view short_name) {
    if (!tag.modern || tag.type_tree.size() != 1U) {
        return false;
    }
    const TypeNameNode& root = tag.type_tree[0];
    if (root.name_text != "ArrayProperty" || root.children.size() != 1U) {
        return false;
    }
    const TypeNameNode& inner = root.children[0];
    return inner.name_text == "StructProperty" && inner.children.size() == 1U &&
           inner.children[0].name_text == short_name && !inner.children[0].children.empty();
}

Status validate_common_tag(const TaggedPropertyTag& tag, const char* section) {
    if (!tag.modern || tag.terminator) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping field tag is not a modern property tag",
                                             section));
    }
    if (tag.has_array_index || tag.has_property_guid || tag.has_extensions ||
        tag.has_unknown_flags || tag.skipped_serialize) {
        return std::unexpected(mapping_error(
            ErrorCategory::unsupported_operation,
            "Mapping field tag carries unsupported index/GUID/extension/skip metadata", section));
    }
    return {};
}

Status tag_bytes_span(const TaggedPropertyStream& stream, const TaggedPropertyTag& tag,
                      std::span<const std::uint8_t>& out, const char* section) {
    if (!tag.has_value_bytes || tag.value_offset > stream.raw.size() ||
        tag.value_size > stream.raw.size() - static_cast<std::size_t>(tag.value_offset)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping field value region is out of bounds",
                                             section));
    }
    out = std::span<const std::uint8_t>(stream.raw.data() + tag.value_offset,
                                        static_cast<std::size_t>(tag.value_size));
    if (tag.value_offset != tag.tag_offset + tag.tag_size && stream.raw.empty()) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping field value does not follow its tag",
                                             section));
    }
    return {};
}

Status decode_name_field(const Package& package, const TaggedPropertyStream& stream,
                         const TaggedPropertyTag& tag, NameRef& out, const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!leaf_type_matches(tag, "NameProperty") || tag.has_binary_or_native_serialize ||
        tag.bool_true) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping FName field is not a plain NameProperty tag",
                                             section));
    }
    std::span<const std::uint8_t> bytes;
    status = tag_bytes_span(stream, tag, bytes, section);
    if (!status) {
        return status;
    }
    if (bytes.size() != GNameBytes) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping NameProperty value is not eight bytes",
                                             section));
    }
    BinaryReader reader(bytes, package.byte_swapped);
    if (!reader.read_name_ref(out)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping FName reference is truncated", section));
    }
    return validate_name(package, out);
}

Status decode_guid_field(const Package& package, const TaggedPropertyStream& stream,
                         const TaggedPropertyTag& tag, std::array<std::uint32_t, 4>& out,
                         const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!struct_type_matches(tag, "Guid") || !tag.has_binary_or_native_serialize || tag.bool_true) {
        return std::unexpected(
            mapping_error(ErrorCategory::malformed_property,
                          "Mapping FGuid field is not a native StructProperty(Guid) tag", section));
    }
    std::span<const std::uint8_t> bytes;
    status = tag_bytes_span(stream, tag, bytes, section);
    if (!status) {
        return status;
    }
    if (bytes.size() != GGuidBytes) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping FGuid value is not sixteen bytes", section));
    }
    BinaryReader reader(bytes, package.byte_swapped);
    Guid guid{};
    if (!reader.read_guid(guid)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping FGuid value is truncated", section));
    }
    out = {guid.a, guid.b, guid.c, guid.d};
    return {};
}

Status decode_bool_field(const TaggedPropertyStream& stream, const TaggedPropertyTag& tag,
                         bool& out, const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!leaf_type_matches(tag, "BoolProperty") || tag.has_binary_or_native_serialize) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping bIsEditorOnly is not a BoolProperty tag",
                                             section));
    }
    if (tag.has_value_bytes || tag.size != 0) {
        return std::unexpected(mapping_error(
            ErrorCategory::malformed_property,
            "Tagged BoolProperty must carry its value in the tag flag with zero value bytes",
            section));
    }
    (void)stream;
    out = tag.bool_true;
    return {};
}

Status decode_fstring_field(const Package& package, const TaggedPropertyStream& stream,
                            const TaggedPropertyTag& tag, FString& out, const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!leaf_type_matches(tag, "StrProperty") || tag.has_binary_or_native_serialize ||
        tag.bool_true) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping AssetPath is not a StrProperty tag",
                                             section));
    }
    std::span<const std::uint8_t> bytes;
    status = tag_bytes_span(stream, tag, bytes, section);
    if (!status) {
        return status;
    }
    BinaryReader reader(bytes, package.byte_swapped);
    const ValueResult<FString> parsed = reader.read_fstring(package.limits);
    if (!parsed || reader.remaining() != 0U) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping FString property value is malformed",
                                             section));
    }
    out = *parsed;
    return {};
}

Status parse_nested_exact(const Package& package, std::span<const std::uint8_t> bytes,
                          TaggedPropertyStream& out, const char* section) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(bytes, false, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, true);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->consumed_size != bytes.size()) {
        return std::unexpected(mapping_error(
            ErrorCategory::malformed_property,
            "Nested tagged struct struct value does not consume its exact value region", section));
    }
    if (parsed->has_root_class_control) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Nested struct stream has a root class-control byte",
                                             section));
    }
    out = std::move(*parsed);
    return {};
}

Status decode_asset_path_field(const Package& package, const TaggedPropertyStream& stream,
                               const TaggedPropertyTag& tag, NameRef& package_name,
                               NameRef& asset_name, const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!struct_type_matches(tag, "TopLevelAssetPath") || tag.has_binary_or_native_serialize ||
        tag.bool_true) {
        return std::unexpected(mapping_error(
            ErrorCategory::malformed_property,
            "Mapping FTopLevelAssetPath field is not a tagged StructProperty", section));
    }
    std::span<const std::uint8_t> bytes;
    status = tag_bytes_span(stream, tag, bytes, section);
    if (!status) {
        return status;
    }
    TaggedPropertyStream nested;
    status = parse_nested_exact(package, bytes, nested, section);
    if (!status) {
        return status;
    }
    std::set<std::string> seen;
    for (const TaggedPropertyTag& field : nested.properties) {
        if (field.terminator) {
            continue;
        }
        if (!seen.insert(field.name_text).second) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Duplicate TopLevelAssetPath field", section));
        }
        if (field.name_text == "PackageName") {
            status = decode_name_field(package, nested, field, package_name, section);
        } else if (field.name_text == "AssetName") {
            status = decode_name_field(package, nested, field, asset_name, section);
        } else {
            return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                 "Unknown TopLevelAssetPath field tag", section));
        }
        if (!status) {
            return status;
        }
    }
    return {};
}

Status decode_transform_field(const Package& package, const TaggedPropertyStream& stream,
                              const TaggedPropertyTag& tag, double rotation[4],
                              double translation[3], double scale[3], const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!struct_type_matches(tag, "Transform") || tag.has_binary_or_native_serialize ||
        tag.bool_true) {
        return std::unexpected(
            mapping_error(ErrorCategory::malformed_property,
                          "Mapping FTransform field is not a tagged StructProperty", section));
    }
    std::span<const std::uint8_t> bytes;
    status = tag_bytes_span(stream, tag, bytes, section);
    if (!status) {
        return status;
    }
    rotation[0] = 0.0;
    rotation[1] = 0.0;
    rotation[2] = 0.0;
    rotation[3] = 1.0;
    for (std::size_t i = 0U; i < 3U; ++i) {
        translation[i] = 0.0;
        scale[i] = 1.0;
    }
    TaggedPropertyStream nested;
    status = parse_nested_exact(package, bytes, nested, section);
    if (!status) {
        return status;
    }
    const bool wide = package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    std::set<std::string> seen;
    for (const TaggedPropertyTag& field : nested.properties) {
        if (field.terminator) {
            continue;
        }
        if (!seen.insert(field.name_text).second) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Duplicate FTransform field", section));
        }
        status = validate_common_tag(field, section);
        if (!status) {
            return status;
        }
        if (!field.has_binary_or_native_serialize) {
            return std::unexpected(
                mapping_error(ErrorCategory::malformed_property,
                              "FTransform members must be native StructProperty fields", section));
        }
        std::span<const std::uint8_t> value;
        status = tag_bytes_span(nested, field, value, section);
        if (!status) {
            return status;
        }
        std::size_t floats = 0U;
        double* target = nullptr;
        if (field.name_text == "Rotation") {
            if (!struct_type_matches(field, "Quat")) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "FTransform Rotation is not FQuat", section));
            }
            floats = 4U;
            target = rotation;
        } else if (field.name_text == "Translation" || field.name_text == "Scale3D") {
            if (!struct_type_matches(field, "Vector")) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "FTransform vector member is not FVector",
                                                     section));
            }
            floats = 3U;
            target = field.name_text == "Translation" ? translation : scale;
        } else {
            return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                 "Unknown FTransform member tag", section));
        }
        const std::size_t width = wide ? sizeof(double) : sizeof(float);
        if (value.size() != floats * width) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "FTransform member value width is invalid",
                                                 section));
        }
        BinaryReader reader(value, package.byte_swapped);
        for (std::size_t index = 0U; index < floats; ++index) {
            if (wide) {
                if (!reader.read_f64(target[index])) {
                    return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                         "FTransform member is truncated",
                                                         section));
                }
            } else {
                float number = 0.0F;
                if (!reader.read_f32(number)) {
                    return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                         "FTransform member is truncated",
                                                         section));
                }
                target[index] = static_cast<double>(number);
            }
        }
    }
    return {};
}

Status decode_overrides_field(const Package& package, const TaggedPropertyStream& stream,
                              const TaggedPropertyTag& tag,
                              std::vector<RuntimeCellTaggedOverride>& out, std::uint32_t& count_out,
                              const char* section) {
    Status status = validate_common_tag(tag, section);
    if (!status) {
        return status;
    }
    if (!array_of_struct_type_matches(tag, "WorldPartitionRuntimeCellPropertyOverride") ||
        tag.has_binary_or_native_serialize || tag.bool_true) {
        return std::unexpected(mapping_error(
            ErrorCategory::malformed_property,
            "PropertyOverrides is not a tagged ArrayProperty of cell property overrides", section));
    }
    std::span<const std::uint8_t> bytes;
    status = tag_bytes_span(stream, tag, bytes, section);
    if (!status) {
        return status;
    }
    BinaryReader reader(bytes, package.byte_swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "PropertyOverrides array count is truncated",
                                             section));
    }
    const std::size_t max_entries =
        bounded_limit(effective_max_entries(package.limits), static_cast<std::size_t>(GMaxEntries));
    if (count < 0 || static_cast<std::uint64_t>(count) > max_entries) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_property,
                                                   "PropertyOverrides array count is invalid",
                                                   GSection, "property_overrides", max_entries));
    }
    count_out = static_cast<std::uint32_t>(count);
    out.clear();
    out.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining(bytes.data() + reader.position(),
                                                      static_cast<std::size_t>(reader.remaining()));
        TaggedPropertyStream nested;
        const VersionView versions(package.summary.versions, package.summary.custom_versions);
        Diagnostics diagnostics;
        ValueResult<TaggedPropertyStream> parsed =
            parse_tagged_property_stream(remaining, false, versions, package.names, package.limits,
                                         diagnostics, package.byte_swapped, true);
        if (!parsed || parsed->consumed_size > reader.remaining()) {
            return std::unexpected(mapping_error(
                ErrorCategory::malformed_property,
                "PropertyOverrides element tagged stream is malformed or truncated", section));
        }
        std::uint64_t consumed = parsed->consumed_size;
        nested = std::move(*parsed);
        RuntimeCellTaggedOverride entry;
        std::set<std::string> seen;
        for (const TaggedPropertyTag& field : nested.properties) {
            if (field.terminator) {
                continue;
            }
            if (!seen.insert(field.name_text).second) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "Duplicate cell property override field",
                                                     section));
            }
            if (field.name_text == "OwnerContainerID") {
                status = decode_guid_field(package, nested, field, entry.owner_container_id_words,
                                           section);
            } else if (field.name_text == "AssetPath") {
                status = decode_fstring_field(package, nested, field, entry.asset_path, section);
                if (status) {
                    entry.asset_path_text = entry.asset_path.to_utf8();
                }
            } else if (field.name_text == "PackageName") {
                status = decode_name_field(package, nested, field, entry.package_name, section);
            } else if (field.name_text == "ContainerPath") {
                status = validate_common_tag(field, section);
                if (!status) {
                    return status;
                }
                if (!array_of_struct_type_matches(field, "Guid") ||
                    field.has_binary_or_native_serialize) {
                    return std::unexpected(mapping_error(
                        ErrorCategory::malformed_property,
                        "ContainerPath is not an ArrayProperty of native FGuid", section));
                }
                std::span<const std::uint8_t> path_bytes;
                status = tag_bytes_span(nested, field, path_bytes, section);
                if (!status) {
                    return status;
                }
                BinaryReader path_reader(path_bytes, package.byte_swapped);
                std::int32_t path_count = 0;
                if (!path_reader.read_i32(path_count) || path_count < 0 ||
                    static_cast<std::uint64_t>(path_count) > max_entries ||
                    static_cast<std::uint64_t>(path_count) * GGuidBytes > path_reader.remaining()) {
                    return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                         "ContainerPath array is invalid",
                                                         section));
                }
                entry.container_path.reserve(static_cast<std::size_t>(path_count));
                for (std::int32_t path_index = 0; path_index < path_count; ++path_index) {
                    Guid guid{};
                    if (!path_reader.read_guid(guid)) {
                        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                             "ContainerPath FGuid is truncated",
                                                             section));
                    }
                    entry.container_path.push_back({guid.a, guid.b, guid.c, guid.d});
                }
                status = {};
            } else {
                return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                     "Unknown cell property override field",
                                                     section));
            }
            if (!status) {
                return status;
            }
        }
        const Status skip = reader.skip(consumed);
        if (!skip) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "PropertyOverrides element exceeds array bounds",
                                                 section));
        }
        out.push_back(std::move(entry));
    }
    if (reader.remaining() != 0U) {
        return std::unexpected(mapping_error(
            ErrorCategory::malformed_property,
            "PropertyOverrides array has trailing bytes after its elements", section));
    }
    return {};
}

Status decode_mapping_stream(const Package& package, std::span<const std::uint8_t> bytes,
                             RuntimeCellMappingTaggedDecodeResult& out, bool parse_overrides,
                             const char* section) {
    Status status = require_modern(package);
    if (!status) {
        return status;
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    Diagnostics diagnostics;
    ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(bytes, false, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, true);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (parsed->has_root_class_control) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Runtime cell mapping struct has root class control",
                                             section));
    }
    if (parsed->consumed_size > bytes.size()) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Runtime cell mapping stream exceeds its input",
                                             section));
    }
    RuntimeCellTaggedMapping mapping;
    std::set<std::string> seen;
    bool has_overrides = false;
    for (const TaggedPropertyTag& field : parsed->properties) {
        if (field.terminator) {
            continue;
        }
        if (!seen.insert(field.name_text).second) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Duplicate runtime cell mapping field", section));
        }
        if (field.name_text == "Package") {
            status = decode_name_field(package, *parsed, field, mapping.package_name, section);
        } else if (field.name_text == "Path") {
            status = decode_name_field(package, *parsed, field, mapping.path, section);
        } else if (field.name_text == "BaseClass") {
            status =
                decode_asset_path_field(package, *parsed, field, mapping.base_class_package_name,
                                        mapping.base_class_name, section);
        } else if (field.name_text == "NativeClass") {
            status =
                decode_asset_path_field(package, *parsed, field, mapping.native_class_package_name,
                                        mapping.native_class_name, section);
        } else if (field.name_text == "ContainerID") {
            status =
                decode_guid_field(package, *parsed, field, mapping.container_id_words, section);
        } else if (field.name_text == "ContainerTransform") {
            status = decode_transform_field(package, *parsed, field, mapping.container_rotation,
                                            mapping.container_translation, mapping.container_scale,
                                            section);
        } else if (field.name_text == "EditorOnlyParentTransform") {
            status = decode_transform_field(package, *parsed, field, mapping.editor_parent_rotation,
                                            mapping.editor_parent_translation,
                                            mapping.editor_parent_scale, section);
        } else if (field.name_text == "ContainerPackage") {
            status = decode_name_field(package, *parsed, field, mapping.container_package, section);
        } else if (field.name_text == "WorldPackage") {
            status = decode_name_field(package, *parsed, field, mapping.world_package, section);
        } else if (field.name_text == "ActorInstanceGuid") {
            status = decode_guid_field(package, *parsed, field, mapping.actor_instance_guid_words,
                                       section);
        } else if (field.name_text == "LoadedPath") {
            status = decode_name_field(package, *parsed, field, mapping.loaded_path, section);
        } else if (field.name_text == "bIsEditorOnly") {
            status = decode_bool_field(*parsed, field, mapping.is_editor_only, section);
        } else if (field.name_text == "PropertyOverrides") {
            has_overrides = true;
            status = validate_common_tag(field, section);
            if (!status) {
                return status;
            }
            if (!array_of_struct_type_matches(field, "WorldPartitionRuntimeCellPropertyOverride") ||
                field.has_binary_or_native_serialize || field.bool_true) {
                return std::unexpected(
                    mapping_error(ErrorCategory::malformed_property,
                                  "PropertyOverrides is not a tagged ArrayProperty", section));
            }
            if (parse_overrides) {
                status = decode_overrides_field(package, *parsed, field, mapping.property_overrides,
                                                out.property_override_count, section);
            } else {
                std::span<const std::uint8_t> value_bytes;
                status = tag_bytes_span(*parsed, field, value_bytes, section);
                if (status) {
                    BinaryReader reader(value_bytes, package.byte_swapped);
                    std::int32_t count = 0;
                    if (!reader.read_i32(count) || count < 0 ||
                        static_cast<std::uint64_t>(count) > GMaxEntries) {
                        status = std::unexpected(
                            mapping_error(ErrorCategory::malformed_property,
                                          "PropertyOverrides array count is invalid", section));
                    } else {
                        out.property_override_count = static_cast<std::uint32_t>(count);
                    }
                }
            }
        } else {
            return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                 "Unknown runtime cell mapping field tag",
                                                 section));
        }
        if (!status) {
            return status;
        }
    }
    if (!has_overrides) {
        out.property_override_count = 0U;
    }
    out.mapping = std::move(mapping);
    out.consumed = static_cast<std::size_t>(parsed->consumed_size);
    out.opaque_tail_offset = out.consumed;
    out.opaque_tail_size = bytes.size() - out.consumed;
    return {};
}

/** Appends a property entry to a TaggedStreamInput with descriptor and value bytes. */
void add_entry(TaggedStreamInput& input, PropertyTagDescriptor descriptor,
               std::vector<std::uint8_t> value) {
    descriptor.legacy_type = {};
    descriptor.legacy_inner_type = {};
    descriptor.legacy_value_type = {};
    descriptor.legacy_struct_name = {};
    descriptor.legacy_enum_name = {};
    PropertyEntryInput entry;
    entry.tag = std::move(descriptor);
    entry.value = std::move(value);
    input.entries.push_back(std::move(entry));
}

Status add_name_entry(const Package& package, TaggedStreamInput& input, const char* field_name,
                      NameRef value) {
    PropertyTagDescriptor descriptor;
    descriptor.name = require_name(package, field_name);
    descriptor.legacy_type = require_name(package, "NameProperty");
    const NameRef type = require_name(package, "NameProperty");
    if (descriptor.name.index < 0 || type.index < 0) {
        return std::unexpected(mapping_error(
            ErrorCategory::invalid_argument,
            std::string("Missing NameProperty tag name in package name table for ") + field_name,
            field_name));
    }
    descriptor.type_tree = leaf_node(type);
    if (!validate_name(package, value)) {
        return validate_name(package, value);
    }
    BinaryWriter writer(package.byte_swapped);
    writer.write_name_ref(value);
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    add_entry(input, std::move(descriptor), std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    return {};
}

Status add_guid_entry(const Package& package, TaggedStreamInput& input, const char* field_name,
                      const std::array<std::uint32_t, 4>& words) {
    PropertyTagDescriptor descriptor;
    descriptor.name = require_name(package, field_name);
    descriptor.legacy_type = require_name(package, "StructProperty");
    descriptor.legacy_struct_name = require_name(package, "Guid");
    const bool names_ok = descriptor.name.index >= 0 && descriptor.legacy_type.index >= 0 &&
                          descriptor.legacy_struct_name.index >= 0;
    if (!names_ok) {
        return std::unexpected(mapping_error(
            ErrorCategory::invalid_argument,
            std::string("Missing FGuid tag names in package name table for ") + field_name,
            field_name));
    }
    descriptor.type_tree = struct_type_node(package, "Guid", "/Script/CoreUObject", field_name);
    if (descriptor.type_tree.name.index < 0 ||
        !package.names.is_valid_index(descriptor.type_tree.name.index)) {
        return std::unexpected(mapping_error(
            ErrorCategory::invalid_argument,
            std::string("Missing FGuid type/outer names in package name table for ") + field_name,
            field_name));
    }
    descriptor.binary_or_native_serialize = true;
    BinaryWriter writer(package.byte_swapped);
    writer.write_guid(Guid{words[0], words[1], words[2], words[3]});
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    add_entry(input, std::move(descriptor), std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    return {};
}

Status encode_asset_path_stream(const Package& package, NameRef package_name, NameRef asset_name,
                                std::vector<std::uint8_t>& out, const char* section) {
    TaggedStreamInput nested;
    Status status = add_name_entry(package, nested, "PackageName", package_name);
    if (!status) {
        return status;
    }
    status = add_name_entry(package, nested, "AssetName", asset_name);
    if (!status) {
        return status;
    }
    const PropertyTagEncodingContext context{&package, nullptr};
    const ValueResult<std::vector<std::uint8_t>> encoded = encode_tagged_stream(nested, context);
    if (!encoded) {
        return std::unexpected(
            mapping_error(encoded.error().category, encoded.error().message, section));
    }
    out = *encoded;
    return {};
}

Status encode_transform_stream(const Package& package, const double rotation[4],
                               const double translation[3], const double scale[3],
                               std::vector<std::uint8_t>& out, const char* section) {
    const bool wide = package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    TaggedStreamInput transform_input;
    auto add_member = [&](const char* field, const char* struct_name, const double* values,
                          std::size_t count) -> Status {
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, field);
        descriptor.legacy_type = require_name(package, "StructProperty");
        descriptor.legacy_struct_name = require_name(package, struct_name);
        if (descriptor.name.index < 0 || descriptor.legacy_type.index < 0 ||
            descriptor.legacy_struct_name.index < 0) {
            return std::unexpected(mapping_error(
                ErrorCategory::invalid_argument,
                std::string("Missing FTransform member tag names for ") + field, field));
        }
        descriptor.type_tree = struct_type_node(package, struct_name, "/Script/CoreUObject", field);
        if (descriptor.type_tree.name.index < 0 ||
            !package.names.is_valid_index(descriptor.type_tree.name.index)) {
            return std::unexpected(mapping_error(
                ErrorCategory::invalid_argument,
                std::string("Missing FTransform member type names for ") + field, field));
        }
        descriptor.binary_or_native_serialize = true;
        BinaryWriter writer(package.byte_swapped);
        for (std::size_t index = 0U; index < count; ++index) {
            if (wide) {
                writer.write_f64(values[index]);
            } else {
                writer.write_f32(static_cast<float>(values[index]));
            }
        }
        const std::vector<std::uint8_t> bytes = writer.take_bytes();
        add_entry(transform_input, std::move(descriptor),
                  std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        return {};
    };
    Status status = add_member("Rotation", "Quat", rotation, 4U);
    if (!status) {
        return status;
    }
    status = add_member("Translation", "Vector", translation, 3U);
    if (!status) {
        return status;
    }
    status = add_member("Scale3D", "Vector", scale, 3U);
    if (!status) {
        return status;
    }
    const PropertyTagEncodingContext context{&package, nullptr};
    const ValueResult<std::vector<std::uint8_t>> encoded =
        encode_tagged_stream(transform_input, context);
    if (!encoded) {
        return std::unexpected(
            mapping_error(encoded.error().category, encoded.error().message, section));
    }
    out = *encoded;
    return {};
}

Status encode_overrides_field_value(const Package& package,
                                    std::span<const RuntimeCellTaggedOverride> overrides,
                                    std::vector<std::uint8_t>& out, const char* section) {
    BinaryWriter writer(package.byte_swapped);
    if (overrides.size() > GMaxEntries) {
        return std::unexpected(bounded_limit_error(
            ErrorCategory::invalid_argument, "PropertyOverrides count exceeds limit", GSection,
            "property_overrides", static_cast<std::size_t>(GMaxEntries)));
    }
    writer.write_i32(static_cast<std::int32_t>(overrides.size()));
    const PropertyTagEncodingContext context{&package, nullptr};
    for (const RuntimeCellTaggedOverride& override_entry : overrides) {
        TaggedStreamInput nested;
        Status status = add_guid_entry(package, nested, "OwnerContainerID",
                                       override_entry.owner_container_id_words);
        if (!status) {
            return status;
        }
        {
            PropertyTagDescriptor descriptor;
            descriptor.name = require_name(package, "AssetPath");
            descriptor.legacy_type = require_name(package, "StrProperty");
            const NameRef type = require_name(package, "StrProperty");
            if (descriptor.name.index < 0 || type.index < 0) {
                return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                     "Missing StrProperty tag names for AssetPath",
                                                     "AssetPath"));
            }
            descriptor.type_tree = leaf_node(type);
            BinaryWriter text_writer(package.byte_swapped);
            if (!text_writer.write_fstring(override_entry.asset_path)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "Property override AssetPath encoding failed",
                                                     section));
            }
            const std::vector<std::uint8_t> bytes = text_writer.take_bytes();
            add_entry(nested, std::move(descriptor),
                      std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        }
        status = add_name_entry(package, nested, "PackageName", override_entry.package_name);
        if (!status) {
            return status;
        }
        {
            PropertyTagDescriptor descriptor;
            descriptor.name = require_name(package, "ContainerPath");
            descriptor.legacy_type = require_name(package, "ArrayProperty");
            descriptor.legacy_inner_type = require_name(package, "StructProperty");
            const NameRef array_type = require_name(package, "ArrayProperty");
            const NameRef struct_type = require_name(package, "StructProperty");
            const NameRef guid_type = require_name(package, "Guid");
            const NameRef core_outer = require_name(package, "/Script/CoreUObject");
            if (descriptor.name.index < 0 || array_type.index < 0 || struct_type.index < 0 ||
                guid_type.index < 0 || core_outer.index < 0) {
                return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                     "Missing ContainerPath array tag names",
                                                     "ContainerPath"));
            }
            descriptor.type_tree =
                array_of_struct_type_node(package, "Guid", "/Script/CoreUObject", "ContainerPath");
            if (descriptor.type_tree.name.index < 0 ||
                !package.names.is_valid_index(descriptor.type_tree.name.index)) {
                return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                     "Missing ContainerPath type names",
                                                     "ContainerPath"));
            }
            BinaryWriter path_writer(package.byte_swapped);
            if (override_entry.container_path.size() > GMaxEntries) {
                return std::unexpected(bounded_limit_error(
                    ErrorCategory::invalid_argument, "ContainerPath count exceeds limit", GSection,
                    "container_path", static_cast<std::size_t>(GMaxEntries)));
            }
            path_writer.write_i32(static_cast<std::int32_t>(override_entry.container_path.size()));
            for (const std::array<std::uint32_t, 4>& words : override_entry.container_path) {
                path_writer.write_guid(Guid{words[0], words[1], words[2], words[3]});
            }
            const std::vector<std::uint8_t> bytes = path_writer.take_bytes();
            add_entry(nested, std::move(descriptor),
                      std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
        }
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_tagged_stream(nested, context);
        if (!encoded) {
            return std::unexpected(
                mapping_error(encoded.error().category, encoded.error().message, section));
        }
        writer.write_bytes(*encoded);
    }
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    out.assign(bytes.begin(), bytes.end());
    return {};
}

} // namespace

namespace {

struct NoAllocTag {
    NameRef name{};
    NameRef type_names[4]{};
    std::int32_t type_inner[4]{};
    std::size_t type_nodes = 0U;
    std::int32_t size = 0;
    std::uint8_t flags = 0U;
    std::uint64_t value_offset = 0U;
    std::uint64_t value_size = 0U;
    bool terminator = false;
    bool binary = false;
    bool bool_true = false;
};

bool name_is(const Package& package, NameRef ref, const char* text) {
    if (ref.number != 0) {
        return false;
    }
    const NameEntry* entry = package.names.get(ref.index);
    if (entry == nullptr) {
        return false;
    }
    const FString& value = entry->name;
    const std::size_t length = std::char_traits<char>::length(text);
    if (value.is_wide()) {
        if (value.utf16.size() != length) {
            return false;
        }
        for (std::size_t i = 0U; i < length; ++i) {
            if (static_cast<char>(value.utf16[i]) != text[i]) {
                return false;
            }
        }
        return true;
    }
    return value.ansi.size() == length && value.ansi.compare(0U, length, text) == 0;
}

bool tag_leaf_is(const Package& package, const NoAllocTag& tag, const char* type) {
    (void)package;
    return tag.type_nodes == 1U && tag.type_inner[0] == 0 &&
           name_is(package, tag.type_names[0], type);
}

bool tag_struct_is(const Package& package, const NoAllocTag& tag, const char* short_name) {
    return tag.type_nodes == 3U && name_is(package, tag.type_names[0], "StructProperty") &&
           tag.type_inner[0] == 1 && name_is(package, tag.type_names[1], short_name) &&
           tag.type_inner[1] == 1 && tag.type_inner[2] == 0;
}

bool tag_array_struct_is(const Package& package, const NoAllocTag& tag, const char* short_name) {
    return tag.type_nodes == 4U && name_is(package, tag.type_names[0], "ArrayProperty") &&
           tag.type_inner[0] == 1 && name_is(package, tag.type_names[1], "StructProperty") &&
           tag.type_inner[1] == 1 && name_is(package, tag.type_names[2], short_name) &&
           tag.type_inner[2] == 1 && tag.type_inner[3] == 0;
}

Status parse_noalloc_tag(BinaryReader& reader, const Package& package, NoAllocTag& out,
                         const char* section) {
    out = NoAllocTag{};
    if (!reader.read_name_ref(out.name)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping tag name is truncated", section));
    }
    const Status name_valid = validate_name(package, out.name);
    if (!name_valid) {
        return name_valid;
    }
    if (package.names.is_none(out.name)) {
        out.terminator = true;
        return {};
    }
    std::int32_t remaining = 1;
    while (remaining > 0) {
        NameRef type_name;
        std::int32_t inner = 0;
        if (!reader.read_name_ref(type_name) || !reader.read_i32(inner)) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Mapping type tree is truncated", section));
        }
        const Status type_valid = validate_name(package, type_name);
        if (!type_valid) {
            return type_valid;
        }
        if (inner < 0 || out.type_nodes >= 64U) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Mapping type tree is invalid", section));
        }
        if (out.type_nodes < 4U) {
            out.type_names[out.type_nodes] = type_name;
            out.type_inner[out.type_nodes] = inner;
        }
        ++out.type_nodes;
        remaining += inner - 1;
    }
    if (!reader.read_i32(out.size) || out.size < 0) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping tag size is invalid", section));
    }
    std::uint8_t flags = 0U;
    if (!reader.read_u8(flags)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping tag flags are truncated", section));
    }
    if ((flags & static_cast<std::uint8_t>(~(0x08U | 0x10U))) != 0U) {
        return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                             "Mapping tag carries unsupported flags/extensions",
                                             section));
    }
    out.flags = flags;
    out.binary = (flags & 0x08U) != 0U;
    out.bool_true = (flags & 0x10U) != 0U;
    out.value_offset = reader.position();
    const bool is_bool = name_is(package, out.type_names[0], "BoolProperty");
    if (is_bool) {
        if (out.size != 0) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "BoolProperty tag has an unexpected value region",
                                                 section));
        }
        out.value_size = 0U;
        return {};
    }
    if (out.size < 0 || static_cast<std::uint64_t>(out.size) > reader.remaining()) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping tag value exceeds its stream", section));
    }
    out.value_size = static_cast<std::uint64_t>(out.size);
    const Status skip = reader.skip(out.value_size);
    if (!skip) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping tag value is truncated", section));
    }
    return {};
}

Status noalloc_name_value(const Package& package, std::span<const std::uint8_t> value, NameRef& out,
                          const char* section) {
    if (value.size() != GNameBytes) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping NameProperty value is not eight bytes",
                                             section));
    }
    BinaryReader reader(value, package.byte_swapped);
    if (!reader.read_name_ref(out)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Mapping FName is truncated", section));
    }
    return validate_name(package, out);
}

Status noalloc_asset_path_value(const Package& package, std::span<const std::uint8_t> value,
                                NameRef& package_name, NameRef& asset_name, const char* section) {
    BinaryReader reader(value, package.byte_swapped);
    bool seen_package = false;
    bool seen_asset = false;
    while (true) {
        NoAllocTag tag;
        const Status parsed = parse_noalloc_tag(reader, package, tag, section);
        if (!parsed) {
            return parsed;
        }
        if (tag.terminator) {
            break;
        }
        if (name_is(package, tag.name, "PackageName")) {
            if (seen_package || !tag_leaf_is(package, tag, "NameProperty") || tag.binary ||
                tag.bool_true || tag.value_offset + tag.value_size > value.size() ||
                tag.value_offset + tag.value_size > reader.position()) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "TopLevelAssetPath PackageName tag is invalid",
                                                     section));
            }
            const Status status =
                noalloc_name_value(package,
                                   value.subspan(static_cast<std::size_t>(tag.value_offset),
                                                 static_cast<std::size_t>(tag.value_size)),
                                   package_name, section);
            if (!status) {
                return status;
            }
            seen_package = true;
        } else if (name_is(package, tag.name, "AssetName")) {
            if (seen_asset || !tag_leaf_is(package, tag, "NameProperty") || tag.binary ||
                tag.bool_true || tag.value_offset + tag.value_size > value.size() ||
                tag.value_offset + tag.value_size > reader.position()) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "TopLevelAssetPath AssetName tag is invalid",
                                                     section));
            }
            const Status status =
                noalloc_name_value(package,
                                   value.subspan(static_cast<std::size_t>(tag.value_offset),
                                                 static_cast<std::size_t>(tag.value_size)),
                                   asset_name, section);
            if (!status) {
                return status;
            }
            seen_asset = true;
        } else {
            return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                 "Unknown TopLevelAssetPath field tag", section));
        }
    }
    if (reader.position() != value.size()) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "TopLevelAssetPath stream has trailing bytes",
                                             section));
    }
    return {};
}

Status noalloc_transform_value(const Package& package, std::span<const std::uint8_t> value,
                               double rotation[4], double translation[3], double scale[3],
                               const char* section) {
    rotation[0] = 0.0;
    rotation[1] = 0.0;
    rotation[2] = 0.0;
    rotation[3] = 1.0;
    for (std::size_t i = 0U; i < 3U; ++i) {
        translation[i] = 0.0;
        scale[i] = 1.0;
    }
    const bool wide = package.summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    BinaryReader reader(value, package.byte_swapped);
    bool seen_rot = false;
    bool seen_trans = false;
    bool seen_scale = false;
    while (true) {
        NoAllocTag tag;
        const Status parsed = parse_noalloc_tag(reader, package, tag, section);
        if (!parsed) {
            return parsed;
        }
        if (tag.terminator) {
            break;
        }
        double* target = nullptr;
        std::size_t count = 0U;
        const char* struct_name = nullptr;
        bool* seen = nullptr;
        if (name_is(package, tag.name, "Rotation")) {
            target = rotation;
            count = 4U;
            struct_name = "Quat";
            seen = &seen_rot;
        } else if (name_is(package, tag.name, "Translation")) {
            target = translation;
            count = 3U;
            struct_name = "Vector";
            seen = &seen_trans;
        } else if (name_is(package, tag.name, "Scale3D")) {
            target = scale;
            count = 3U;
            struct_name = "Vector";
            seen = &seen_scale;
        } else {
            return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                 "Unknown FTransform member tag", section));
        }
        if (*seen || !tag_struct_is(package, tag, struct_name) || !tag.binary || tag.bool_true ||
            tag.value_offset + tag.value_size > value.size() ||
            tag.value_offset + tag.value_size > reader.position()) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "FTransform member tag is invalid", section));
        }
        const std::size_t width = wide ? sizeof(double) : sizeof(float);
        if (tag.value_size != count * width) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "FTransform member width is invalid", section));
        }
        BinaryReader numbers(value.subspan(static_cast<std::size_t>(tag.value_offset),
                                           static_cast<std::size_t>(tag.value_size)),
                             package.byte_swapped);
        for (std::size_t i = 0U; i < count; ++i) {
            if (wide) {
                if (!numbers.read_f64(target[i])) {
                    return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                         "FTransform member is truncated",
                                                         section));
                }
            } else {
                float number = 0.0F;
                if (!numbers.read_f32(number)) {
                    return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                         "FTransform member is truncated",
                                                         section));
                }
                target[i] = static_cast<double>(number);
            }
        }
        *seen = true;
    }
    if (reader.position() != value.size()) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "FTransform stream has trailing bytes", section));
    }
    return {};
}

} // namespace

ValueResult<RuntimeCellMappingTaggedView>
decode_wp_runtime_cell_mapping_view(const Package& package, std::span<const std::uint8_t> bytes,
                                    const char* section) {
    const Status modern = require_modern(package);
    if (!modern) {
        return std::unexpected(modern.error());
    }
    RuntimeCellMappingTaggedView view;
    BinaryReader reader(bytes, package.byte_swapped);
    bool seen[13] = {};
    while (true) {
        NoAllocTag tag;
        const Status parsed = parse_noalloc_tag(reader, package, tag, section);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        if (tag.terminator) {
            break;
        }
        const std::span<const std::uint8_t> value(bytes.data() + tag.value_offset,
                                                  static_cast<std::size_t>(tag.value_size));
        const auto mark_seen = [&](std::size_t index) -> Status {
            if (seen[index]) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "Duplicate runtime cell mapping field",
                                                     section));
            }
            seen[index] = true;
            return {};
        };
        Status status;
        if (name_is(package, tag.name, "Package")) {
            status = mark_seen(0U);
            if (status &&
                (!tag_leaf_is(package, tag, "NameProperty") || tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "Package field tag is invalid", section));
            }
            if (status)
                status = noalloc_name_value(package, value, view.package_name, section);
        } else if (name_is(package, tag.name, "Path")) {
            status = mark_seen(1U);
            if (status &&
                (!tag_leaf_is(package, tag, "NameProperty") || tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "Path field tag is invalid", section));
            }
            if (status)
                status = noalloc_name_value(package, value, view.path, section);
        } else if (name_is(package, tag.name, "BaseClass")) {
            status = mark_seen(2U);
            if (status && (!tag_struct_is(package, tag, "TopLevelAssetPath") || tag.binary ||
                           tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "BaseClass field tag is invalid", section));
            }
            if (status) {
                status = noalloc_asset_path_value(package, value, view.base_class_package_name,
                                                  view.base_class_name, section);
            }
        } else if (name_is(package, tag.name, "NativeClass")) {
            status = mark_seen(3U);
            if (status && (!tag_struct_is(package, tag, "TopLevelAssetPath") || tag.binary ||
                           tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "NativeClass field tag is invalid", section));
            }
            if (status) {
                status = noalloc_asset_path_value(package, value, view.native_class_package_name,
                                                  view.native_class_name, section);
            }
        } else if (name_is(package, tag.name, "ContainerID")) {
            status = mark_seen(4U);
            if (status && (!tag_struct_is(package, tag, "Guid") || !tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ContainerID field tag is invalid", section));
            }
            if (value.size() != GGuidBytes) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ContainerID value width is invalid",
                                                     section));
            }
            BinaryReader guid_reader(value, package.byte_swapped);
            Guid guid{};
            if (!guid_reader.read_guid(guid)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ContainerID is truncated", section));
            }
            view.container_id_words = {guid.a, guid.b, guid.c, guid.d};
        } else if (name_is(package, tag.name, "ContainerTransform")) {
            status = mark_seen(5U);
            if (status &&
                (!tag_struct_is(package, tag, "Transform") || tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ContainerTransform field tag is invalid",
                                                     section));
            }
            if (status) {
                status = noalloc_transform_value(package, value, view.container_rotation,
                                                 view.container_translation, view.container_scale,
                                                 section);
            }
        } else if (name_is(package, tag.name, "EditorOnlyParentTransform")) {
            status = mark_seen(6U);
            if (status &&
                (!tag_struct_is(package, tag, "Transform") || tag.binary || tag.bool_true)) {
                return std::unexpected(
                    mapping_error(ErrorCategory::malformed_property,
                                  "EditorOnlyParentTransform field tag is invalid", section));
            }
            if (status) {
                status = noalloc_transform_value(package, value, view.editor_parent_rotation,
                                                 view.editor_parent_translation,
                                                 view.editor_parent_scale, section);
            }
        } else if (name_is(package, tag.name, "ContainerPackage")) {
            status = mark_seen(7U);
            if (status &&
                (!tag_leaf_is(package, tag, "NameProperty") || tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ContainerPackage field tag is invalid",
                                                     section));
            }
            if (status) {
                status = noalloc_name_value(package, value, view.container_package, section);
            }
        } else if (name_is(package, tag.name, "WorldPackage")) {
            status = mark_seen(8U);
            if (status &&
                (!tag_leaf_is(package, tag, "NameProperty") || tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "WorldPackage field tag is invalid", section));
            }
            if (status)
                status = noalloc_name_value(package, value, view.world_package, section);
        } else if (name_is(package, tag.name, "ActorInstanceGuid")) {
            status = mark_seen(9U);
            if (status && (!tag_struct_is(package, tag, "Guid") || !tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ActorInstanceGuid field tag is invalid",
                                                     section));
            }
            if (value.size() != GGuidBytes) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ActorInstanceGuid width is invalid",
                                                     section));
            }
            BinaryReader guid_reader(value, package.byte_swapped);
            Guid guid{};
            if (!guid_reader.read_guid(guid)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "ActorInstanceGuid is truncated", section));
            }
            view.actor_instance_guid_words = {guid.a, guid.b, guid.c, guid.d};
        } else if (name_is(package, tag.name, "LoadedPath")) {
            status = mark_seen(10U);
            if (status &&
                (!tag_leaf_is(package, tag, "NameProperty") || tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "LoadedPath field tag is invalid", section));
            }
            if (status)
                status = noalloc_name_value(package, value, view.loaded_path, section);
        } else if (name_is(package, tag.name, "bIsEditorOnly")) {
            status = mark_seen(11U);
            if (status && (!tag_leaf_is(package, tag, "BoolProperty") || tag.binary)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "bIsEditorOnly field tag is invalid",
                                                     section));
            }
            view.is_editor_only = tag.bool_true;
        } else if (name_is(package, tag.name, "PropertyOverrides")) {
            status = mark_seen(12U);
            if (status &&
                (!tag_array_struct_is(package, tag, "WorldPartitionRuntimeCellPropertyOverride") ||
                 tag.binary || tag.bool_true)) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "PropertyOverrides field tag is invalid",
                                                     section));
            }
            if (value.size() < 4U) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "PropertyOverrides count is truncated",
                                                     section));
            }
            BinaryReader count_reader(value, package.byte_swapped);
            std::int32_t count = 0;
            if (!count_reader.read_i32(count) || count < 0 || count > GMaxEntries) {
                return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                     "PropertyOverrides count is invalid",
                                                     section));
            }
            view.property_override_count = static_cast<std::uint32_t>(count);
        } else {
            return std::unexpected(mapping_error(ErrorCategory::unsupported_operation,
                                                 "Unknown runtime cell mapping field tag",
                                                 section));
        }
        if (!status) {
            return std::unexpected(status.error());
        }
        if (tag.value_offset + tag.value_size > bytes.size() ||
            tag.value_offset + tag.value_size > reader.position()) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Mapping field value exceeds stream", section));
        }
    }
    if (reader.position() > bytes.size()) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Runtime cell mapping stream exceeds input", section));
    }
    view.consumed = static_cast<std::size_t>(reader.position());
    view.opaque_tail_offset = view.consumed;
    view.opaque_tail_size = bytes.size() - view.consumed;
    return view;
}

ValueResult<RuntimeCellMappingTaggedDecodeResult>
decode_wp_runtime_cell_mapping_tagged(const Package& package, std::span<const std::uint8_t> bytes,
                                      const char* section, bool parse_overrides) {
    RuntimeCellMappingTaggedDecodeResult result;
    const Status status = decode_mapping_stream(package, bytes, result, parse_overrides, section);
    if (!status) {
        return std::unexpected(status.error());
    }
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_wp_runtime_cell_mapping_tagged(
    const Package& package, const RuntimeCellTaggedMapping& mapping, const char* section) {
    Status status = require_modern(package);
    if (!status) {
        return std::unexpected(status.error());
    }
    TaggedStreamInput stream;
    status = add_name_entry(package, stream, "Package", mapping.package_name);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = add_name_entry(package, stream, "Path", mapping.path);
    if (!status) {
        return std::unexpected(status.error());
    }
    {
        std::vector<std::uint8_t> value;
        status = encode_asset_path_stream(package, mapping.base_class_package_name,
                                          mapping.base_class_name, value, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, "BaseClass");
        descriptor.legacy_type = require_name(package, "StructProperty");
        descriptor.legacy_struct_name = require_name(package, "TopLevelAssetPath");
        if (descriptor.name.index < 0 || descriptor.legacy_type.index < 0 ||
            descriptor.legacy_struct_name.index < 0) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing BaseClass tag names", "BaseClass"));
        }
        descriptor.type_tree =
            struct_type_node(package, "TopLevelAssetPath", "/Script/CoreUObject", "BaseClass");
        if (descriptor.type_tree.name.index < 0 ||
            !package.names.is_valid_index(descriptor.type_tree.name.index)) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing BaseClass type/outer names",
                                                 "BaseClass"));
        }
        add_entry(stream, std::move(descriptor), std::move(value));
    }
    {
        std::vector<std::uint8_t> value;
        status = encode_asset_path_stream(package, mapping.native_class_package_name,
                                          mapping.native_class_name, value, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, "NativeClass");
        descriptor.legacy_type = require_name(package, "StructProperty");
        descriptor.legacy_struct_name = require_name(package, "TopLevelAssetPath");
        if (descriptor.name.index < 0 || descriptor.legacy_type.index < 0 ||
            descriptor.legacy_struct_name.index < 0) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing NativeClass tag names", "NativeClass"));
        }
        descriptor.type_tree =
            struct_type_node(package, "TopLevelAssetPath", "/Script/CoreUObject", "NativeClass");
        if (descriptor.type_tree.name.index < 0 ||
            !package.names.is_valid_index(descriptor.type_tree.name.index)) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing NativeClass type/outer names",
                                                 "NativeClass"));
        }
        add_entry(stream, std::move(descriptor), std::move(value));
    }
    status = add_guid_entry(package, stream, "ContainerID", mapping.container_id_words);
    if (!status) {
        return std::unexpected(status.error());
    }
    {
        std::vector<std::uint8_t> value;
        status = encode_transform_stream(package, mapping.container_rotation,
                                         mapping.container_translation, mapping.container_scale,
                                         value, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, "ContainerTransform");
        descriptor.legacy_type = require_name(package, "StructProperty");
        descriptor.legacy_struct_name = require_name(package, "Transform");
        if (descriptor.name.index < 0 || descriptor.legacy_type.index < 0 ||
            descriptor.legacy_struct_name.index < 0) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing ContainerTransform tag names",
                                                 "ContainerTransform"));
        }
        descriptor.type_tree =
            struct_type_node(package, "Transform", "/Script/CoreUObject", "ContainerTransform");
        if (descriptor.type_tree.name.index < 0 ||
            !package.names.is_valid_index(descriptor.type_tree.name.index)) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing ContainerTransform type/outer names",
                                                 "ContainerTransform"));
        }
        add_entry(stream, std::move(descriptor), std::move(value));
    }
    {
        std::vector<std::uint8_t> value;
        status = encode_transform_stream(package, mapping.editor_parent_rotation,
                                         mapping.editor_parent_translation,
                                         mapping.editor_parent_scale, value, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, "EditorOnlyParentTransform");
        descriptor.legacy_type = require_name(package, "StructProperty");
        descriptor.legacy_struct_name = require_name(package, "Transform");
        if (descriptor.name.index < 0 || descriptor.legacy_type.index < 0 ||
            descriptor.legacy_struct_name.index < 0) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing EditorOnlyParentTransform tag names",
                                                 "EditorOnlyParentTransform"));
        }
        descriptor.type_tree = struct_type_node(package, "Transform", "/Script/CoreUObject",
                                                "EditorOnlyParentTransform");
        if (descriptor.type_tree.name.index < 0 ||
            !package.names.is_valid_index(descriptor.type_tree.name.index)) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing EditorOnlyParentTransform type names",
                                                 "EditorOnlyParentTransform"));
        }
        add_entry(stream, std::move(descriptor), std::move(value));
    }
    status = add_name_entry(package, stream, "ContainerPackage", mapping.container_package);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = add_name_entry(package, stream, "WorldPackage", mapping.world_package);
    if (!status) {
        return std::unexpected(status.error());
    }
    status =
        add_guid_entry(package, stream, "ActorInstanceGuid", mapping.actor_instance_guid_words);
    if (!status) {
        return std::unexpected(status.error());
    }
    status = add_name_entry(package, stream, "LoadedPath", mapping.loaded_path);
    if (!status) {
        return std::unexpected(status.error());
    }
    {
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, "bIsEditorOnly");
        descriptor.legacy_type = require_name(package, "BoolProperty");
        const NameRef type = require_name(package, "BoolProperty");
        if (descriptor.name.index < 0 || type.index < 0) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing bIsEditorOnly BoolProperty names",
                                                 "bIsEditorOnly"));
        }
        descriptor.type_tree = leaf_node(type);
        descriptor.bool_true = mapping.is_editor_only;
        add_entry(stream, std::move(descriptor), {});
    }
    {
        std::vector<std::uint8_t> value;
        status = encode_overrides_field_value(package, mapping.property_overrides, value, section);
        if (!status) {
            return std::unexpected(status.error());
        }
        PropertyTagDescriptor descriptor;
        descriptor.name = require_name(package, "PropertyOverrides");
        descriptor.legacy_type = require_name(package, "ArrayProperty");
        descriptor.legacy_inner_type = require_name(package, "StructProperty");
        if (descriptor.name.index < 0 || descriptor.legacy_type.index < 0 ||
            descriptor.legacy_inner_type.index < 0) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing PropertyOverrides tag names",
                                                 "PropertyOverrides"));
        }
        descriptor.type_tree =
            array_of_struct_type_node(package, "WorldPartitionRuntimeCellPropertyOverride",
                                      "/Script/Engine", "PropertyOverrides");
        if (descriptor.type_tree.name.index < 0 ||
            !package.names.is_valid_index(descriptor.type_tree.name.index)) {
            return std::unexpected(mapping_error(ErrorCategory::invalid_argument,
                                                 "Missing PropertyOverrides type/outer names",
                                                 "PropertyOverrides"));
        }
        add_entry(stream, std::move(descriptor), std::move(value));
    }
    const PropertyTagEncodingContext context{&package, nullptr};
    const ValueResult<std::vector<std::uint8_t>> encoded = encode_tagged_stream(stream, context);
    if (!encoded) {
        return std::unexpected(
            mapping_error(encoded.error().category, encoded.error().message, section));
    }
    return *encoded;
}

ValueResult<std::vector<RuntimeCellTaggedMapping>>
decode_wp_runtime_cell_packages_tagged(const Package& package, std::span<const std::uint8_t> bytes,
                                       const char* section) {
    Status status = require_modern(package);
    if (!status) {
        return std::unexpected(status.error());
    }
    BinaryReader reader(bytes, package.byte_swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Packages array count is truncated", section));
    }
    const std::size_t max_entries =
        bounded_limit(effective_max_entries(package.limits), static_cast<std::size_t>(GMaxEntries));
    if (count < 0 || static_cast<std::uint64_t>(count) > max_entries) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_property,
                                                   "Packages array count is invalid", GSection,
                                                   "packages", max_entries));
    }
    std::vector<RuntimeCellTaggedMapping> out;
    out.reserve(static_cast<std::size_t>(count));
    for (std::int32_t index = 0; index < count; ++index) {
        const std::span<const std::uint8_t> remaining(bytes.data() + reader.position(),
                                                      static_cast<std::size_t>(reader.remaining()));
        const ValueResult<RuntimeCellMappingTaggedDecodeResult> decoded =
            decode_wp_runtime_cell_mapping_tagged(package, remaining, section, true);
        if (!decoded || decoded->consumed == 0U || decoded->consumed > reader.remaining()) {
            return std::unexpected(
                mapping_error(ErrorCategory::malformed_property,
                              "Packages element tagged stream is malformed or truncated", section));
        }
        const Status skip = reader.skip(decoded->consumed);
        if (!skip) {
            return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                                 "Packages element exceeds array bounds", section));
        }
        out.push_back(decoded->mapping);
    }
    if (reader.remaining() != 0U) {
        return std::unexpected(mapping_error(ErrorCategory::malformed_property,
                                             "Packages array has trailing bytes after elements",
                                             section));
    }
    return out;
}

ValueResult<std::vector<std::uint8_t>>
encode_wp_runtime_cell_packages_tagged(const Package& package,
                                       std::span<const RuntimeCellTaggedMapping> packages,
                                       const char* section) {
    Status status = require_modern(package);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (packages.size() > GMaxEntries) {
        return std::unexpected(
            bounded_limit_error(ErrorCategory::invalid_argument, "Packages count exceeds limit",
                                GSection, "packages", static_cast<std::size_t>(GMaxEntries)));
    }
    BinaryWriter writer(package.byte_swapped);
    writer.write_i32(static_cast<std::int32_t>(packages.size()));
    for (const RuntimeCellTaggedMapping& mapping : packages) {
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_wp_runtime_cell_mapping_tagged(package, mapping, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    const std::vector<std::uint8_t> bytes = writer.take_bytes();
    return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
}

} // namespace libuasset
