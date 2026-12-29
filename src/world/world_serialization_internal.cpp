// SPDX-License-Identifier: MPL-2.0

#include "world/world_serialization_internal.h"

#include <limits>
#include <span>
#include <string>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package_tables.h"
#include "world/world_package_reference.h"
#include "world/world_prefix_layout.h"

namespace libuasset {
namespace {

using world_prefix_layout::GLevelRefBytes;
using world_prefix_layout::GMaxEntries;
using world_prefix_layout::GMaxGeneratedNames;
using world_prefix_layout::GMaxLevelRefs;
using world_prefix_layout::GWorldArchiveModeLegacyEditors;
using world_prefix_layout::GWorldArchiveModeLoadingSaving;
using world_prefix_layout::GWorldArchiveModeNonLoading;
using world_prefix_layout::GWorldPartitionArchiveModeNormal;
using world_prefix_layout::GWorldPartitionArchiveModePie;
using world_prefix_layout::GWorldSerializationSection;

constexpr const char* GSection = GWorldSerializationSection;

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
    if (world_prefix_layout::world_mode_is_legacy_editors(archive_mode)) {
        return std::unexpected(world_error(ErrorCategory::unsupported_operation,
                                           "Legacy UWorld EditorViews layout is not specified",
                                           "World.ArchiveMode", "loading|non-loading"));
    }
    if (!world_prefix_layout::world_mode_is_loading(archive_mode) &&
        !world_prefix_layout::world_mode_is_non_loading(archive_mode)) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorld archive mode value is invalid",
                                           "World.ArchiveMode", "0|1"));
    }
    Status ref =
        validate_world_package_reference(package, persistent_level, "UWorld PersistentLevel",
                                         GSection, "UWorld PersistentLevel", "valid-package-index");
    if (!ref) {
        return std::unexpected(ref.error());
    }
    const bool loading = world_prefix_layout::world_mode_is_loading(archive_mode);
    if (loading) {
        if (!level_refs.empty() || !url.is_semantically_empty()) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "UWorld loading/saving mode carries no Levels array or URL",
                            "World.LoadingMode", "persistent-level-only"));
        }
        if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
            return std::unexpected(
                world_error(ErrorCategory::unsupported_operation,
                            "UWorld loading/saving prefix requires UE5 script offsets",
                            "World.ArchiveMode", "ue5-script-offsets"));
        }
    } else {
        const std::size_t max_refs =
            bounded_limit(effective_max_entries(package.limits), GMaxLevelRefs);
        if (level_refs.size() > max_refs ||
            level_refs.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(world_error(ErrorCategory::malformed_structure,
                                               "UWorld Levels array exceeds limits", "World.Levels",
                                               "count-limit"));
        }
        for (const std::int32_t level_ref : level_refs) {
            ref = validate_world_package_reference(package, level_ref, "UWorld Levels reference",
                                                   GSection, "UWorld Levels reference",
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
    }
    world_prefix_layout::WorldNativePrefixRecord<std::span<const std::int32_t>,
                                                 std::span<const char>>
        wire;
    wire.persistent_level = persistent_level;
    wire.levels = level_refs;
    wire.current_level = current_level;
    wire.url = url;
    SerializationContext context = world_prefix_layout::make_context(package.limits);
    BinaryWriter writer(package.byte_swapped);
    SaveArchive archive(writer, context);
    const auto no_validation = [](std::int32_t) -> Status { return {}; };
    const Status status = world_prefix_layout::transfer_world_native_prefix(
        archive, wire, archive_mode, no_validation);
    if (!status) {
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
    if (!world_prefix_layout::world_partition_mode_is_normal(archive_mode) &&
        !world_prefix_layout::world_partition_mode_is_pie(archive_mode)) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorldPartition archive mode value is invalid",
                                           "WorldPartition.ArchiveMode", "0|1"));
    }
    if (world_prefix_layout::world_partition_mode_is_normal(archive_mode)) {
        if (!generated_names.empty() || is_pie || external_data_layer_manager_ref != 0) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "UWorldPartition normal mode cannot carry PIE-only fields",
                            "WorldPartition.NormalMode", "cooked-only"));
        }
        if (is_cooked && include_streaming_policy_on_cook_gate) {
            const Status ref = validate_world_package_reference(
                package, streaming_policy_ref, "WorldPartition StreamingPolicy", GSection,
                "WorldPartition StreamingPolicy", "valid-package-index");
            if (!ref) {
                return std::unexpected(ref.error());
            }
        } else if (streaming_policy_ref != 0) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "StreamingPolicy reference requires cooked policy gate",
                            "WorldPartition.StreamingPolicy", "absent-without-gate"));
        }
    } else {
        Status ref = validate_world_package_reference(
            package, external_data_layer_manager_ref, "WorldPartition ExternalDataLayerManager",
            GSection, "WorldPartition ExternalDataLayerManager", "valid-package-index");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        ref = validate_world_package_reference(
            package, streaming_policy_ref, "WorldPartition StreamingPolicy", GSection,
            "WorldPartition StreamingPolicy", "valid-package-index");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        const std::size_t max_names =
            bounded_limit(effective_max_entries(package.limits), GMaxGeneratedNames);
        if (generated_names.size() > max_names ||
            generated_names.size() >
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(world_error(ErrorCategory::malformed_structure,
                                               "GeneratedLevelStreamingPackageNames exceeds limits",
                                               "WorldPartition.GeneratedNames", "count-limit"));
        }
        for (const FString& name : generated_names) {
            const Status valid =
                validate_fstring(name, package.limits.max_string_characters,
                                 "WorldPartition.GeneratedLevelStreamingPackageName");
            if (!valid) {
                return std::unexpected(valid.error());
            }
        }
    }
    world_prefix_layout::WorldPartitionPrefixRecord<std::span<const FString>, std::span<const char>>
        wire;
    wire.archive_mode = archive_mode;
    wire.is_cooked = is_cooked;
    wire.streaming_policy_ref = streaming_policy_ref;
    wire.include_streaming_policy_on_cook_gate = include_streaming_policy_on_cook_gate;
    wire.external_data_layer_manager_ref = external_data_layer_manager_ref;
    wire.generated_names = generated_names;
    wire.is_pie = is_pie;
    SerializationContext context = world_prefix_layout::make_context(package.limits);
    BinaryWriter writer(package.byte_swapped);
    SaveArchive archive(writer, context);
    const auto no_validation = [](std::int32_t) -> Status { return {}; };
    const Status status =
        world_prefix_layout::transfer_world_partition_prefix(archive, wire, no_validation);
    if (!status) {
        return std::unexpected(
            world_error(ErrorCategory::malformed_property,
                        "GeneratedLevelStreamingPackageName FString could not be serialized",
                        "WorldPartition.GeneratedNames", "string-limit"));
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_wp_runtime_cell_data_prefix(bool swapped, const FString& debug_name) {
    const Status valid = validate_fstring(
        debug_name, world_prefix_layout::GMaxCellDebugNameCharacters, "CellDebugName");
    if (!valid) {
        return std::unexpected(valid.error());
    }
    world_prefix_layout::RuntimeCellDataPrefixWire wire;
    wire.debug_name = debug_name;
    SerializationContext context = world_prefix_layout::make_context(ParseLimits{});
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, context);
    const Status status = world_prefix_layout::transfer_runtime_cell_data_prefix(archive, wire);
    if (!status) {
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

ValueResult<WpCellStreamingDataDecoded> decode_wp_cell_streaming_data(const Package& package,
                                                                      BinaryReader& reader) {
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
    world_prefix_layout::RuntimeCellMappingWire wire;
    wire.package_name = mapping.package_name;
    wire.path = mapping.path_name;
    wire.base_class_package_name = mapping.base_class_package;
    wire.base_class_name = mapping.base_class_name;
    wire.native_class_package_name = mapping.native_class_package;
    wire.native_class_name = mapping.native_class_name;
    wire.container_id_words = mapping.container_id_words;
    for (std::size_t index = 0U; index < 4U; ++index) {
        wire.container_rotation[index] = mapping.container_rotation[index];
        wire.editor_parent_rotation[index] = mapping.editor_rotation[index];
    }
    for (std::size_t index = 0U; index < 3U; ++index) {
        wire.container_translation[index] = mapping.container_translation[index];
        wire.container_scale[index] = mapping.container_scale[index];
        wire.editor_parent_translation[index] = mapping.editor_translation[index];
        wire.editor_parent_scale[index] = mapping.editor_scale[index];
    }
    wire.container_package = mapping.container_package;
    wire.world_package = mapping.world_package;
    wire.actor_instance_guid_words = mapping.actor_instance_guid_words;
    wire.loaded_path = mapping.loaded_path;
    wire.is_editor_only = mapping.is_editor_only;
    wire.property_override_count = mapping.property_override_count;
    wire.opaque_override_bytes = mapping.opaque_override_bytes;
    SerializationContext context = world_prefix_layout::make_context(mapping.package->limits);
    BinaryWriter writer(mapping.package->byte_swapped);
    SaveArchive archive(writer, context);
    const Status status = world_prefix_layout::transfer_runtime_cell_mapping(
        archive, *mapping.package, wire, GSection);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

} // namespace libuasset
