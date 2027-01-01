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
encode_world_native_prefix_full(const Package& package, const WorldNativeEncodeInput& input) {
    if (world_prefix_layout::world_mode_is_legacy_editors(input.archive_mode)) {
        return std::unexpected(world_error(ErrorCategory::unsupported_operation,
                                           "Legacy UWorld EditorViews layout is not specified",
                                           "World.ArchiveMode", "loading|non-loading"));
    }
    if (!world_prefix_layout::world_mode_is_loading(input.archive_mode) &&
        !world_prefix_layout::world_mode_is_non_loading(input.archive_mode)) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorld archive mode value is invalid",
                                           "World.ArchiveMode", "0|1"));
    }
    if ((input.flags & ~world_prefix_layout::GWorldNativeFlagKnownFlags) != 0U) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorld native flag bits are invalid", "World.Flags",
                                           "known"));
    }
    const bool loading = world_prefix_layout::world_mode_is_loading(input.archive_mode);
    const bool pie = (input.flags & world_prefix_layout::GWorldNativeFlagPieDuplicate) != 0U;
    const auto validate_ref = [&](std::int32_t ref, const char* label, const char* path) -> Status {
        return validate_world_package_reference(package, ref, label, GSection, path,
                                                "valid-package-index");
    };
    Status ref =
        validate_ref(input.persistent_level, "UWorld PersistentLevel", "World.PersistentLevel");
    if (!ref) {
        return std::unexpected(ref.error());
    }
    if ((input.flags & world_prefix_layout::GWorldNativeFlagLegacyEditorViews) != 0U) {
        return std::unexpected(world_error(ErrorCategory::unsupported_operation,
                                           "Legacy FLevelViewportInfo layout is not specified",
                                           "World.LegacyEditorViews", "unspecified"));
    }
    if ((input.flags & world_prefix_layout::GWorldNativeFlagLegacySavegameSummary) != 0U) {
        ref = validate_ref(input.legacy_savegame_summary_ref, "UWorld legacy savegame summary",
                           "World.LegacySavegameSummary");
        if (!ref) {
            return std::unexpected(ref.error());
        }
    }
    const auto check_array = [&](std::span<const std::int32_t> refs, const char* label,
                                 const char* path) -> Status {
        const std::size_t max_refs =
            bounded_limit(effective_max_entries(package.limits), GMaxLevelRefs);
        if (refs.size() > max_refs ||
            refs.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(world_error(ErrorCategory::malformed_structure,
                                               std::string(label) + " array exceeds limits", path,
                                               "count-limit"));
        }
        for (const std::int32_t value : refs) {
            const Status valid = validate_ref(value, label, path);
            if (!valid) {
                return valid;
            }
        }
        return {};
    };
    const bool has_non_persistent_payload =
        !input.levels.empty() || input.current_level != 0 ||
        (input.url != nullptr && !input.url->is_semantically_empty()) || input.net_driver != 0 ||
        !input.line_batchers.empty() || input.physics_field != 0 || input.game_state != 0 ||
        input.authority_game_mode != 0 || input.network_manager != 0 ||
        input.navigation_system != 0 || input.avoidance_manager != 0 || !input.opaque_tail.empty();
    if (loading) {
        if (has_non_persistent_payload) {
            return std::unexpected(
                world_error(ErrorCategory::invalid_argument,
                            "UWorld loading/saving mode carries no non-persistent fields",
                            "World.LoadingMode", "non-persistent-absent"));
        }
        if (!package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset)) {
            return std::unexpected(
                world_error(ErrorCategory::unsupported_operation,
                            "UWorld loading/saving prefix requires UE5 script offsets",
                            "World.ArchiveMode", "ue5-script-offsets"));
        }
    } else {
        ref = check_array(input.levels, "UWorld Levels reference", "World.Levels");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        ref = validate_ref(input.current_level, "UWorld CurrentLevel", "World.CurrentLevel");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        if ((input.url != nullptr && !input.url->is_semantically_empty()) ||
            input.net_driver != 0 || !input.line_batchers.empty() || input.physics_field != 0 ||
            input.game_state != 0 || input.authority_game_mode != 0 || input.network_manager != 0 ||
            input.navigation_system != 0 || input.avoidance_manager != 0 ||
            !input.extra_referenced_objects.empty() || !input.streaming_levels.empty()) {
            return std::unexpected(world_error(
                ErrorCategory::unsupported_operation,
                "UWorld FURL and following non-persistent fields have no verified wire codec; "
                "supply them as opaque_tail bytes",
                "World.URL", "opaque-tail-required"));
        }
    }
    if (loading) {
        ref = check_array(input.extra_referenced_objects, "UWorld ExtraReferencedObjects reference",
                          "World.ExtraReferencedObjects");
        if (!ref) {
            return std::unexpected(ref.error());
        }
        ref = check_array(input.streaming_levels, "UWorld StreamingLevels reference",
                          "World.StreamingLevels");
        if (!ref) {
            return std::unexpected(ref.error());
        }
    }
    if (pie) {
        if (input.pie_original_world_name == nullptr) {
            return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                               "UWorld PIE OriginalWorldName is required",
                                               "World.OriginalWorldName", "required"));
        }
        const Status name_status =
            validate_fstring(*input.pie_original_world_name, package.limits.max_string_characters,
                             "World.OriginalWorldName");
        if (!name_status) {
            return std::unexpected(name_status.error());
        }
    } else if (input.pie_origin_location[0] != 0 || input.pie_origin_location[1] != 0 ||
               input.pie_origin_location[2] != 0 || input.pie_requested_origin_location[0] != 0 ||
               input.pie_requested_origin_location[1] != 0 ||
               input.pie_requested_origin_location[2] != 0 ||
               (input.pie_original_world_name != nullptr &&
                !input.pie_original_world_name->is_semantically_empty())) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "UWorld PIE fields require the PIE-duplicate gate",
                                           "World.PIE", "gate-required"));
    }
    BinaryWriter writer(package.byte_swapped);
    const auto write_ref = [&](std::int32_t value) { writer.write_i32(value); };
    const auto write_array = [&](std::span<const std::int32_t> refs) {
        writer.write_i32(static_cast<std::int32_t>(refs.size()));
        for (const std::int32_t value : refs) {
            writer.write_i32(value);
        }
    };
    write_ref(input.persistent_level);
    if ((input.flags & world_prefix_layout::GWorldNativeFlagLegacySavegameSummary) != 0U) {
        write_ref(input.legacy_savegame_summary_ref);
    }
    if (!loading) {
        write_array(input.levels);
        write_ref(input.current_level);
        for (const std::uint8_t byte : input.opaque_tail) {
            writer.write_u8(byte);
        }
        return writer.take_bytes();
    }
    write_array(input.extra_referenced_objects);
    write_array(input.streaming_levels);
    if (pie) {
        for (std::size_t index = 0U; index < 3U; ++index) {
            writer.write_i32(input.pie_origin_location[index]);
        }
        for (std::size_t index = 0U; index < 3U; ++index) {
            writer.write_i32(input.pie_requested_origin_location[index]);
        }
        (void)writer.write_fstring(*input.pie_original_world_name);
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_world_native_prefix(const Package& package, std::uint32_t archive_mode,
                           std::int32_t persistent_level, std::span<const std::int32_t> level_refs,
                           std::int32_t current_level, const FString& url) {
    WorldNativeEncodeInput input;
    if (archive_mode == world_prefix_layout::GWorldArchiveModeLoadingSaving &&
        (!level_refs.empty() || current_level != 0 || !url.is_semantically_empty())) {
        return std::unexpected(
            world_error(ErrorCategory::invalid_argument,
                        "UWorld loading/saving mode carries no non-persistent fields",
                        "World.LoadingMode", "non-persistent-absent"));
    }
    input.archive_mode = archive_mode;
    input.persistent_level = persistent_level;
    input.levels = archive_mode == world_prefix_layout::GWorldArchiveModeNonLoading
                       ? level_refs
                       : std::span<const std::int32_t>();
    input.current_level = current_level;
    if (archive_mode == world_prefix_layout::GWorldArchiveModeNonLoading) {
        input.url = &url;
    } else if (!url.is_semantically_empty() ||
               archive_mode == world_prefix_layout::GWorldArchiveModeLoadingSaving) {
        input.url = &url;
    }
    return encode_world_native_prefix_full(package, input);
}

ValueResult<std::vector<std::uint8_t>> encode_level_native(const Package& package,
                                                           const LevelNativeEncodeInput& input) {
    if ((input.flags & ~world_prefix_layout::GLevelNativeFlagKnownFlags) != 0U) {
        return std::unexpected(world_error(ErrorCategory::invalid_argument,
                                           "ULevel native flag bits are invalid", "Level.Flags",
                                           "known"));
    }
    if ((input.flags & world_prefix_layout::GLevelNativeFlagLegacyTransArray) != 0U) {
        return std::unexpected(
            world_error(ErrorCategory::unsupported_operation,
                        "Legacy ULevel TTransArray actor layout is not specified", "Level.Actors",
                        "unspecified"));
    }
    if ((input.flags & world_prefix_layout::GLevelNativeFlagLegacyLoadBlocks) != 0U) {
        return std::unexpected(
            world_error(ErrorCategory::unsupported_operation,
                        "Legacy ULevel texture-streaming/light/tile load blocks are not specified",
                        "Level.LegacyBlocks", "unspecified"));
    }
    const auto validate_array = [&](std::span<const std::int32_t> refs, const char* label,
                                    const char* path) -> Status {
        const std::size_t max_refs =
            bounded_limit(effective_max_entries(package.limits), GMaxLevelRefs);
        if (refs.size() > max_refs ||
            refs.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(world_error(ErrorCategory::malformed_structure,
                                               std::string(label) + " array exceeds limits", path,
                                               "count-limit"));
        }
        for (const std::int32_t value : refs) {
            const Status valid = validate_world_package_reference(package, value, label, GSection,
                                                                  path, "valid-package-index");
            if (!valid) {
                return valid;
            }
        }
        return {};
    };
    Status status = validate_array(input.actors, "ULevel Actors reference", "Level.Actors");
    if (!status) {
        return std::unexpected(status.error());
    }
    if (!input.url.is_semantically_empty() || input.model != 0 || !input.model_components.empty() ||
        input.level_script_blueprint != 0 || input.level_script_actor != 0 ||
        input.nav_list_start != 0 || input.nav_list_end != 0) {
        return std::unexpected(world_error(
            ErrorCategory::unsupported_operation,
            "ULevel FURL and following fields have no verified wire codec; supply them as "
            "opaque_tail bytes",
            "Level.URL", "opaque-tail-required"));
    }
    BinaryWriter writer(package.byte_swapped);
    const auto write_array = [&](std::span<const std::int32_t> values) {
        writer.write_i32(static_cast<std::int32_t>(values.size()));
        for (const std::int32_t value : values) {
            writer.write_i32(value);
        }
    };
    write_array(input.actors);
    for (const std::uint8_t byte : input.opaque_tail) {
        writer.write_u8(byte);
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
    for (const WpCellPropertyOverrideEncoding& entry : mapping.property_overrides) {
        world_prefix_layout::RuntimeCellPropertyOverrideWire converted;
        converted.owner_container_id_words = entry.owner_container_id_words;
        converted.asset_path = entry.asset_path;
        converted.package_name = entry.package_name;
        converted.container_path.assign(entry.container_path.begin(), entry.container_path.end());
        wire.property_overrides.push_back(std::move(converted));
    }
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
