// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "property/property_values.h"

namespace libuasset {

/** Private decoded loading/saving UWorld prefix. */
struct WorldPrefixDecode {
    std::int32_t persistent_level = 0;
    std::uint64_t script_end_offset = 0;
};

/** Private decoded ULevel Actors header plus its first actor reference offset. */
struct LevelActorsDecode {
    std::uint32_t actor_count = 0U;
    std::uint64_t actors_offset = 4U;
    std::uint64_t consumed = 0U;
};

/** Decodes the four-byte loading/saving UWorld prefix from the named export. */
ValueResult<WorldPrefixDecode> decode_world_prefix(const Package& package,
                                                   std::uint32_t export_index);

/** Optional UWorld native gate/archive flags (spec gate names without listed ordinals). */
inline constexpr std::uint32_t GWorldNativeFlagLegacyEditorViews = 0x1U;
inline constexpr std::uint32_t GWorldNativeFlagLegacySavegameSummary = 0x2U;
inline constexpr std::uint32_t GWorldNativeFlagPieDuplicate = 0x4U;
inline constexpr std::uint32_t GWorldNativeFlagPersistentSaveEditor = 0x8U;

/** Decoded full UWorld native layout; archive_mode 0 loading/saving, 1 non-loading. */
struct WorldNativePrefixDecoded {
    std::int32_t persistent_level = 0;
    std::int32_t current_level = 0;
    std::uint64_t native_end_offset = 0U;
    std::uint32_t flags = 0U;
    std::int32_t legacy_savegame_summary_ref = 0;
    std::vector<std::int32_t> levels;
    std::vector<std::int32_t> extra_referenced_objects;
    std::vector<std::int32_t> streaming_levels;
    std::string url;
    std::int32_t net_driver = 0;
    std::int32_t physics_field = 0;
    std::int32_t game_state = 0;
    std::int32_t authority_game_mode = 0;
    std::int32_t network_manager = 0;
    std::int32_t navigation_system = 0;
    std::int32_t avoidance_manager = 0;
    std::vector<std::int32_t> line_batchers;
    std::int32_t pie_origin_location[3] = {0, 0, 0};
    std::int32_t pie_requested_origin_location[3] = {0, 0, 0};
    std::string pie_original_world_name;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
};

ValueResult<WorldNativePrefixDecoded> decode_world_native_prefix(const Package& package,
                                                                 std::uint32_t export_index,
                                                                 std::uint32_t archive_mode,
                                                                 std::uint32_t flags = 0U);

/** Full ULevel native layout decode result (specified prefix plus opaque tail). */
struct LevelNativeDecoded {
    std::vector<std::int32_t> actors;
    std::string url;
    std::int32_t model = 0;
    std::vector<std::int32_t> model_components;
    std::int32_t level_script_blueprint = 0;
    std::int32_t level_script_actor = 0;
    std::int32_t nav_list_start = 0;
    std::int32_t nav_list_end = 0;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    std::uint64_t native_end_offset = 0U;
};

/** ULevel native archive flags for gate-directed branches. */
inline constexpr std::uint32_t GLevelNativeFlagLegacyTransArray = 0x1U;
inline constexpr std::uint32_t GLevelNativeFlagTransacting = 0x2U;
inline constexpr std::uint32_t GLevelNativeFlagPieDuplicate = 0x4U;
inline constexpr std::uint32_t GLevelNativeFlagLegacyLoadBlocks = 0x8U;
inline constexpr std::uint32_t GLevelNativeFlagFilterEditorOnly = 0x10U;

/**
 * Decodes the statically specified ULevel native sequence up to NavListEnd.
 * shortcut: PrecomputedVisibilityHandler/PrecomputedVolumeDistanceField, ActorFolders and
 * PlayFromHereActor tails are reported opaque because their field layouts are not specified;
 * upgrade when those layouts are verified.
 */
ValueResult<LevelNativeDecoded>
decode_level_native(const Package& package, std::uint32_t export_index, std::uint32_t flags = 0U);

/** Decodes one ULevel Actors reference array header and bounds. */
ValueResult<LevelActorsDecode> decode_level_actors(bool swapped,
                                                   std::span<const std::uint8_t> bytes);

/** Reads one actor reference from a decoded ULevel Actors array. */
ValueResult<std::int32_t> read_level_actor_ref(std::span<const std::uint8_t> bytes, bool swapped,
                                               std::uint32_t index);

/** Decodes an FActorInstanceGuid (two GUIDs) into eight words. */
ValueResult<std::array<std::uint32_t, 8>>
decode_actor_instance_guid(bool swapped, std::span<const std::uint8_t> bytes);

/** Decodes a LevelInstanceActorGuid (one GUID) into four words. */
ValueResult<std::array<std::uint32_t, 4>>
decode_level_instance_actor_guid(bool swapped, std::span<const std::uint8_t> bytes);

/** Applies the documented UE5 script-offset check for the four-byte prefix form. */
Status validate_world_prefix_offsets(const Package& package, std::uint32_t export_index);

/** Locates native fields after Super's script span and lazy-GUID marker. */
Status locate_object_native_start(const Package& package, const ExportEntry& entry,
                                  std::span<const std::uint8_t> payload, bool require_offsets,
                                  std::uint64_t& out_offset);

/** Resolves an export's class path and requires /Script/Engine.World. */
Status require_world_export(const Package& package, std::uint32_t export_index);

/** Reads one FName reference and validates it against the package name table. */
Status read_validated_name(BinaryReader& reader, const Package& package, NameRef& out);

/** Reads an FGuid as four public words. */
Status read_guid_words(BinaryReader& reader, std::uint32_t out_words[4]);

/** Reads count LWC-gated doubles (wide) or float32 values widened to double. */
Status read_lwc_floats(BinaryReader& reader, double* out, std::size_t count, bool wide);

/** Reads an FTransform (rotation quat, translation, scale) in package byte order. */
Status read_transform_wire(BinaryReader& reader, double rotation[4], double translation[3],
                           double scale[3], bool wide);

/** Decoded FWorldPartitionRuntimeCell DataLayers (bool flag plus name array). */
struct DataLayersWire {
    /** Stored DataLayers bool flag. */
    bool flag = false;
    /** Name references in stored order. */
    std::vector<NameRef> names;
};

/** Decoded FString wire prefix for the runtime cell data native prefix. */
struct RuntimeCellDataPrefixDecoded {
    /** Decoded debug name text. */
    std::string debug_name;
    /** Stored UTF-16/ANSI character unit count of the debug name. */
    std::int32_t debug_name_length = 0;
    /** Offset immediately after the FString. */
    std::uint64_t opaque_tail_offset = 0U;
    /** Bytes consumed by the FString. */
    std::size_t consumed = 0U;
};

/** Decodes the runtime cell data native prefix (DebugName FString). */
ValueResult<RuntimeCellDataPrefixDecoded>
decode_runtime_cell_data_prefix(bool swapped, std::span<const std::uint8_t> bytes);

/** Caller-specific diagnostics for DataLayers wire framing failures. */
struct DataLayersWireMessages {
    /** Message when the leading bool32 is truncated or invalid. */
    const char* bool_invalid = nullptr;
    /** Message when the array count or remaining bytes are invalid. */
    const char* array_invalid = nullptr;
    /** Message when one name reference is truncated. */
    const char* entry_truncated = nullptr;
};

/**
 * Decodes a DataLayers flag and name array.
 *
 * When `validate` is set each name reference is checked against the package
 * name table.
 */
ValueResult<DataLayersWire> decode_data_layers_wire(bool swapped,
                                                    std::span<const std::uint8_t> bytes,
                                                    const ParseLimits& limits, bool validate,
                                                    const NameTable* names, const char* limit_path,
                                                    const char* section,
                                                    const DataLayersWireMessages& messages);

/** Decoded FWorldPartitionRuntimeCellPropertyOverride entry. */
struct RuntimeCellPropertyOverrideDecoded {
    std::array<std::uint32_t, 4> owner_container_id_words{};
    std::string asset_path;
    NameRef package_name{};
    std::vector<std::array<std::uint32_t, 4>> container_path;
};

/** Decoded FWorldPartitionRuntimeCellObjectMapping prefix. */
struct RuntimeCellMappingDecoded {
    NameRef package_name{};
    NameRef path{};
    NameRef base_class_package_name{};
    NameRef base_class_name{};
    NameRef native_class_package_name{};
    NameRef native_class_name{};
    std::array<std::uint32_t, 4> container_id_words{};
    double container_rotation[4] = {0.0, 0.0, 0.0, 0.0};
    double container_translation[3] = {0.0, 0.0, 0.0};
    double container_scale[3] = {0.0, 0.0, 0.0};
    double editor_parent_rotation[4] = {0.0, 0.0, 0.0, 0.0};
    double editor_parent_translation[3] = {0.0, 0.0, 0.0};
    double editor_parent_scale[3] = {0.0, 0.0, 0.0};
    NameRef container_package{};
    NameRef world_package{};
    std::array<std::uint32_t, 4> actor_instance_guid_words{};
    NameRef loaded_path{};
    bool is_editor_only = false;
    std::uint32_t property_override_count = 0U;
    std::vector<RuntimeCellPropertyOverrideDecoded> property_overrides;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
};

/**
 * Decodes the runtime cell object mapping prefix through the
 * PropertyOverrides count and leaves the override bytes opaque.
 */
ValueResult<RuntimeCellMappingDecoded>
decode_runtime_cell_mapping(const Package& package, std::span<const std::uint8_t> bytes,
                            const char* section);

/** Decodes runtime cell object mapping including structured PropertyOverrides. */
ValueResult<RuntimeCellMappingDecoded>
decode_runtime_cell_mapping_overrides(const Package& package, std::span<const std::uint8_t> bytes,
                                      const char* section);

} // namespace libuasset
