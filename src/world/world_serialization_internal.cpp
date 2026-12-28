// SPDX-License-Identifier: MPL-2.0

#include "world/world_serialization_internal.h"

#include <limits>
#include <string>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "world/world_package_reference.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "world-serialization";
constexpr std::uint32_t GWorldModeLoading = 0U;
constexpr std::uint32_t GWorldModeNonLoading = 1U;
constexpr std::uint32_t GWorldModeLegacyEditors = 2U;
constexpr std::uint32_t GWpModeNormal = 0U;
constexpr std::uint32_t GWpModePie = 1U;
constexpr std::size_t GMaxRefs = 1U << 20;

/** Builds a structured world serialization error. */
Error world_error(ErrorCategory category, const std::string& message, const char* path,
                  const char* limit) {
    Error error = make_error(category, message, GSection);
    error.path = path;
    error.limit = limit;
    return error;
}

/** Validates an FString before serialization. */
Status validate_fstring(const FString& value, std::size_t max_characters, const char* field) {
    if (value.encoded_as_zero_length && !value.is_semantically_empty()) {
        return std::unexpected(world_error(ErrorCategory::malformed_property,
                                           std::string(field) + " canonical empty flag disagrees "
                                                                "with non-empty payload",
                                           field, "consistent-fstring"));
    }
    const std::size_t units = value.stored_character_units();
    if (units > max_characters ||
        (value.is_wide() &&
         units > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 1U) ||
        (!value.is_wide() &&
         units > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 1U)) {
        return std::unexpected(world_error(ErrorCategory::malformed_property,
                                           std::string(field) + " exceeds string limits", field,
                                           "string-limit"));
    }
    return {};
}

} // namespace

ValueResult<std::vector<std::uint8_t>>
encode_world_native_prefix(const Package& package, std::uint32_t archive_mode,
                           std::int32_t persistent_level, std::span<const std::int32_t> level_refs,
                           std::int32_t current_level, const FString& url) {
    if (archive_mode == GWorldModeLegacyEditors) {
        return std::unexpected(world_error(ErrorCategory::unsupported_operation,
                                           "Legacy UWorld EditorViews layout is not specified",
                                           "World.ArchiveMode", "loading|non-loading"));
    }
    if (archive_mode != GWorldModeLoading && archive_mode != GWorldModeNonLoading) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorld archive mode value is invalid",
                                           "World.ArchiveMode", "0|1"));
    }
    Status ref = validate_world_package_reference(package, persistent_level,
                                                  "UWorld PersistentLevel", GSection,
                                                  "UWorld PersistentLevel", "valid-package-index");
    if (!ref) {
        return std::unexpected(ref.error());
    }
    BinaryWriter writer(package.byte_swapped);
    writer.write_i32(persistent_level);
    if (archive_mode == GWorldModeLoading) {
        if (!level_refs.empty() || !url.is_semantically_empty()) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "UWorld loading/saving mode carries no Levels array or URL",
                            "World.LoadingMode", "persistent-level-only"));
        }
        if (package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset) ==
            false) {
            return std::unexpected(
                world_error(ErrorCategory::unsupported_operation,
                            "UWorld loading/saving prefix requires UE5 script offsets",
                            "World.ArchiveMode", "ue5-script-offsets"));
        }
        return writer.take_bytes();
    }
    const std::size_t max_refs = bounded_limit(effective_max_entries(package.limits), GMaxRefs);
    if (level_refs.size() > max_refs ||
        level_refs.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(world_error(ErrorCategory::malformed_structure,
                                           "UWorld Levels array exceeds limits", "World.Levels",
                                           "count-limit"));
    }
    for (const std::int32_t level_ref : level_refs) {
        ref = validate_world_package_reference(
            package, level_ref, "UWorld Levels reference", GSection, "UWorld Levels reference",
            "valid-package-index");
        if (!ref) {
            return std::unexpected(ref.error());
        }
    }
    ref = validate_world_package_reference(package, current_level, "UWorld CurrentLevel",
                                           GSection, "UWorld CurrentLevel",
                                           "valid-package-index");
    if (!ref) {
        return std::unexpected(ref.error());
    }
    const Status url_status =
        validate_fstring(url, package.limits.max_string_characters, "World.URL");
    if (!url_status) {
        return std::unexpected(url_status.error());
    }
    writer.write_i32(static_cast<std::int32_t>(level_refs.size()));
    for (const std::int32_t level_ref : level_refs) {
        writer.write_i32(level_ref);
    }
    writer.write_i32(current_level);
    const Status written = writer.write_fstring(url);
    if (!written) {
        return std::unexpected(world_error(ErrorCategory::malformed_property,
                                           "UWorld URL FString could not be serialized",
                                           "World.URL", "string-limit"));
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_world_partition_native_prefix(const Package& package, std::uint32_t archive_mode,
                                     bool is_cooked, std::int32_t streaming_policy_ref,
                                     bool include_streaming_policy_on_cook_gate,
                                     std::int32_t external_data_layer_manager_ref,
                                     std::span<const FString> generated_names, bool is_pie) {
    if (archive_mode != GWpModeNormal && archive_mode != GWpModePie) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorldPartition archive mode value is invalid",
                                           "WorldPartition.ArchiveMode", "0|1"));
    }
    BinaryWriter writer(package.byte_swapped);
    if (archive_mode == GWpModeNormal) {
        if (!generated_names.empty() || is_pie || external_data_layer_manager_ref != 0) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "UWorldPartition normal mode cannot carry PIE-only fields",
                            "WorldPartition.NormalMode", "cooked-only"));
        }
        writer.write_bool32(is_cooked);
        if (is_cooked && include_streaming_policy_on_cook_gate) {
            const Status ref = validate_world_package_reference(
                package, streaming_policy_ref, "WorldPartition StreamingPolicy", GSection,
                "WorldPartition StreamingPolicy", "valid-package-index");
            if (!ref) {
                return std::unexpected(ref.error());
            }
            writer.write_i32(streaming_policy_ref);
        } else if (streaming_policy_ref != 0) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "StreamingPolicy reference requires cooked policy gate",
                            "WorldPartition.StreamingPolicy", "absent-without-gate"));
        }
        return writer.take_bytes();
    }
    Status ref = validate_world_package_reference(
        package, external_data_layer_manager_ref, "WorldPartition ExternalDataLayerManager",
        GSection, "WorldPartition ExternalDataLayerManager", "valid-package-index");
    if (!ref) {
        return std::unexpected(ref.error());
    }
    ref = validate_world_package_reference(package, streaming_policy_ref,
                                           "WorldPartition StreamingPolicy", GSection,
                                           "WorldPartition StreamingPolicy",
                                           "valid-package-index");
    if (!ref) {
        return std::unexpected(ref.error());
    }
    const std::size_t max_names = bounded_limit(effective_max_entries(package.limits), GMaxRefs);
    if (generated_names.size() > max_names ||
        generated_names.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(world_error(ErrorCategory::malformed_structure,
                                           "GeneratedLevelStreamingPackageNames exceeds limits",
                                           "WorldPartition.GeneratedNames", "count-limit"));
    }
    for (const FString& name : generated_names) {
        const Status valid = validate_fstring(name, package.limits.max_string_characters,
                                              "WorldPartition.GeneratedLevelStreamingPackageName");
        if (!valid) {
            return std::unexpected(valid.error());
        }
    }
    writer.write_i32(external_data_layer_manager_ref);
    writer.write_i32(streaming_policy_ref);
    writer.write_i32(static_cast<std::int32_t>(generated_names.size()));
    for (const FString& name : generated_names) {
        const Status written = writer.write_fstring(name);
        if (!written) {
            return std::unexpected(
                world_error(ErrorCategory::malformed_property,
                            "GeneratedLevelStreamingPackageName FString could not be serialized",
                            "WorldPartition.GeneratedNames", "string-limit"));
        }
    }
    writer.write_bool32(is_pie);
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_wp_runtime_cell_data_prefix(bool swapped, const FString& debug_name) {
    const Status valid = validate_fstring(debug_name, std::size_t{1} << 20, "CellDebugName");
    if (!valid) {
        return std::unexpected(valid.error());
    }
    BinaryWriter writer(swapped);
    const Status written = writer.write_fstring(debug_name);
    if (!written) {
        return std::unexpected(world_error(ErrorCategory::malformed_property,
                                           "CellDebugName FString could not be serialized",
                                           "CellDebugName", "string-limit"));
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_wp_cell_streaming_data(const Package& package, const FString& package_name,
                              const SoftObjectPath& world_asset) {
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    if (!versions.ue5_at_least(ue5_version::kSoftObjectPathRemoveAssetPathFNames) ||
        !versions.soft_object_path_utf8_subpaths() ||
        !versions.soft_object_path_trailing_nuls_maintained()) {
        return std::unexpected(world_error(
            ErrorCategory::unsupported_version,
            "Cell streaming data soft-path encoding requires UE5 1007+ and FortniteMain 193+",
            "WorldPartition.CellStreamingData", "ue5>=1007|fmb>=193"));
    }
    const Status valid = validate_fstring(package_name, package.limits.max_string_characters,
                                          "WorldPartition.CellStreamingData.PackageName");
    if (!valid) {
        return std::unexpected(valid.error());
    }
    if (!package.names.is_valid_index(world_asset.package_name.index) ||
        !package.names.is_valid_index(world_asset.asset_name.index)) {
        return std::unexpected(
            world_error(ErrorCategory::invalid_argument,
                        "Cell streaming data soft-path FName lies outside the package name table",
                        "WorldPartition.CellStreamingData.WorldAsset", "valid-name-index"));
    }
    BinaryWriter writer(package.byte_swapped);
    const Status written = writer.write_fstring(package_name);
    if (!written) {
        return std::unexpected(
            world_error(ErrorCategory::malformed_property,
                        "Cell streaming data package name could not be serialized",
                        "WorldPartition.CellStreamingData.PackageName", "string-limit"));
    }
    const Status path_written = write_soft_object_path(writer, world_asset, versions);
    if (!path_written) {
        return std::unexpected(path_written.error());
    }
    return writer.take_bytes();
}

ValueResult<WpCellStreamingDataDecoded>
decode_wp_cell_streaming_data(const Package& package, BinaryReader& reader) {
const ParseLimits& limits = package.limits;
ValueResult<FString> package_name = reader.read_fstring(limits);
if (!package_name) {
return std::unexpected(package_name.error());
}
const VersionView versions(package.summary.versions, package.summary.custom_versions);
Diagnostics diagnostics;
ValueResult<SoftObjectPath> world_asset =
read_soft_object_path(reader, versions, package.names, limits, diagnostics);
if (!world_asset) {
return std::unexpected(world_asset.error());
}
WpCellStreamingDataDecoded decoded;
decoded.package_name = package_name->to_utf8();
decoded.world_asset = format_soft_object_path(package, *world_asset);
decoded.consumed = static_cast<std::size_t>(reader.position());
return decoded;
}

ValueResult<std::vector<std::uint8_t>>
encode_wp_cell_object_mapping(const WpCellMappingEncoding& mapping) {
    if (mapping.package == nullptr || mapping.container_rotation == nullptr ||
        mapping.container_translation == nullptr || mapping.container_scale == nullptr ||
        mapping.editor_rotation == nullptr || mapping.editor_translation == nullptr ||
        mapping.editor_scale == nullptr) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "Mapping input fields are required",
                                           "WorldPartition.CellObjectMapping", "required"));
    }
    const std::array<NameRef, 9> all_names{mapping.package_name,         mapping.path_name,
                                           mapping.base_class_package,   mapping.base_class_name,
                                           mapping.native_class_package, mapping.native_class_name,
                                           mapping.container_package,    mapping.world_package,
                                           mapping.loaded_path};
    for (const NameRef& name : all_names) {
        if (!mapping.package->names.is_valid_index(name.index)) {
            return std::unexpected(world_error(
                ErrorCategory::malformed_property, "Cell object mapping FName is out of range",
                "WorldPartition.CellObjectMapping", "valid-name-index"));
        }
    }
    if (mapping.property_override_count >
        static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            world_error(ErrorCategory::malformed_structure, "PropertyOverrides count exceeds int32",
                        "WorldPartition.CellObjectMapping.PropertyOverrides", "int32-maximum"));
    }
    const bool wide =
        mapping.package->summary.versions.ue5_at_least(ue5_version::kLargeWorldCoordinates);
    BinaryWriter writer(mapping.package->byte_swapped);
    writer.write_name_ref(mapping.package_name);
    writer.write_name_ref(mapping.path_name);
    writer.write_name_ref(mapping.base_class_package);
    writer.write_name_ref(mapping.base_class_name);
    writer.write_name_ref(mapping.native_class_package);
    writer.write_name_ref(mapping.native_class_name);
    writer.write_guid(Guid{mapping.container_id_words[0], mapping.container_id_words[1],
                           mapping.container_id_words[2], mapping.container_id_words[3]});
    const auto write_transform = [&writer, wide](const double* rotation, const double* translation,
                                                 const double* scale) {
        for (std::size_t index = 0U; index < 4U; ++index) {
            if (wide)
                writer.write_f64(rotation[index]);
            else
                writer.write_f32(static_cast<float>(rotation[index]));
        }
        for (std::size_t index = 0U; index < 3U; ++index) {
            if (wide)
                writer.write_f64(translation[index]);
            else
                writer.write_f32(static_cast<float>(translation[index]));
        }
        for (std::size_t index = 0U; index < 3U; ++index) {
            if (wide)
                writer.write_f64(scale[index]);
            else
                writer.write_f32(static_cast<float>(scale[index]));
        }
    };
    write_transform(mapping.container_rotation, mapping.container_translation,
                    mapping.container_scale);
    write_transform(mapping.editor_rotation, mapping.editor_translation, mapping.editor_scale);
    writer.write_name_ref(mapping.container_package);
    writer.write_name_ref(mapping.world_package);
    writer.write_guid(
        Guid{mapping.actor_instance_guid_words[0], mapping.actor_instance_guid_words[1],
             mapping.actor_instance_guid_words[2], mapping.actor_instance_guid_words[3]});
    writer.write_name_ref(mapping.loaded_path);
    writer.write_bool32(mapping.is_editor_only);
    writer.write_i32(static_cast<std::int32_t>(mapping.property_override_count));
    writer.write_bytes(mapping.opaque_override_bytes);
    return writer.take_bytes();
}

} // namespace libuasset
