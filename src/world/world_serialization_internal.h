// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_tables.h"

namespace libuasset {

/**
 * Structured UWorld native layout encoding input.
 *
 * Non-persistent fields are emitted only for archive_mode 1
 * (!loading && !saving); loading/saving mode rejects non-empty non-persistent
 * fields. ExtraReferencedObjects and StreamingLevels are always emitted in
 * spec order before the optional PIE-duplicate tail.
 */
struct WorldNativeEncodeInput {
    std::uint32_t archive_mode = 0U;
    std::uint32_t flags = 0U;
    std::int32_t persistent_level = 0;
    std::int32_t legacy_savegame_summary_ref = 0;
    std::span<const std::int32_t> levels;
    std::int32_t current_level = 0;
    const FString* url = nullptr;
    std::int32_t net_driver = 0;
    std::span<const std::int32_t> line_batchers;
    std::int32_t physics_field = 0;
    std::int32_t game_state = 0;
    std::int32_t authority_game_mode = 0;
    std::int32_t network_manager = 0;
    std::int32_t navigation_system = 0;
    std::int32_t avoidance_manager = 0;
    std::span<const std::int32_t> extra_referenced_objects;
    std::span<const std::int32_t> streaming_levels;
    std::int32_t pie_origin_location[3] = {0, 0, 0};
    std::int32_t pie_requested_origin_location[3] = {0, 0, 0};
    const FString* pie_original_world_name = nullptr;
    /** Raw bytes after CurrentLevel (FURL and following non-persistent fields). */
    std::span<const std::uint8_t> opaque_tail;
};

/** Encodes the full UWorld native layout for the selected archive mode and flags. */
ValueResult<std::vector<std::uint8_t>>
encode_world_native_prefix_full(const Package& package, const WorldNativeEncodeInput& input);

/** Structured ULevel native encoding input up to the opaque precomputed/nav tail. */
struct LevelNativeEncodeInput {
    std::uint32_t flags = 0U;
    std::span<const std::int32_t> actors;
    FString url;
    std::int32_t model = 0;
    std::span<const std::int32_t> model_components;
    std::int32_t level_script_blueprint = 0;
    std::int32_t level_script_actor = 0;
    std::int32_t nav_list_start = 0;
    std::int32_t nav_list_end = 0;
    std::span<const std::uint8_t> opaque_tail;
};

/** Encodes the ULevel native sequence; unsupported legacy gates fail closed. */
ValueResult<std::vector<std::uint8_t>> encode_level_native(const Package& package,
                                                           const LevelNativeEncodeInput& input);

/**
 * Encodes one UWorld native/legacy prefix using the caller's archive mode.
 *
 * Loading/saving mode emits PersistentLevel (4 bytes). Non-loading mode emits
 * PersistentLevel, Levels reference array, CurrentLevel and URL FString. The
 * legacy EditorViews mode is refused. All package references are validated
 * against the package tables and URL must be a well-formed FString.
 *
 * @param package Package supplying byte order, versions and reference bounds.
 * @param archive_mode 0 loading/saving, 1 non-loading, 2 unsupported legacy.
 * @param persistent_level PersistentLevel package index.
 * @param level_refs Levels reference array for non-loading mode.
 * @param current_level CurrentLevel package index for non-loading mode.
 * @param url URL FString for non-loading mode.
 * @return Encoded prefix bytes or a structured error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_world_native_prefix(const Package& package, std::uint32_t archive_mode,
                           std::int32_t persistent_level, std::span<const std::int32_t> level_refs,
                           std::int32_t current_level, const FString& url);

/**
 * Encodes one UWorldPartition native serializer prefix for a caller-selected
 * archive branch.
 *
 * Normal mode emits bCooked (generic bool) and, when bCooked and the caller
 * gate is set, StreamingPolicy reference. PIE-duplicate mode emits
 * ExternalDataLayerManager, StreamingPolicy, GeneratedLevelStreamingPackageNames
 * FString array and bIsPIE. All references and strings are validated; no
 * trailing opaque bytes are emitted.
 *
 * @param package Package supplying byte order, limits and reference bounds.
 * @param archive_mode 0 normal, 1 PIE duplicate.
 * @param is_cooked bCooked for normal mode.
 * @param streaming_policy_ref StreamingPolicy reference.
 * @param include_streaming_policy_on_cook_gate Gate enabling cooked policy.
 * @param external_data_layer_manager_ref PIE ExternalDataLayerManager reference.
 * @param generated_names PIE GeneratedLevelStreamingPackageNames.
 * @param is_pie PIE bIsPIE flag.
 * @return Encoded native prefix or a structured error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_world_partition_native_prefix(const Package& package, std::uint32_t archive_mode,
                                     bool is_cooked, std::int32_t streaming_policy_ref,
                                     bool include_streaming_policy_on_cook_gate,
                                     std::int32_t external_data_layer_manager_ref,
                                     std::span<const FString> generated_names, bool is_pie);

/**
 * Encodes one World Partition runtime cell-data native prefix (DebugName).
 */
ValueResult<std::vector<std::uint8_t>>
encode_wp_runtime_cell_data_prefix(bool swapped, const FString& debug_name);

/**
 * Encodes FWorldPartitionRuntimeCellObjectMapping through bIsEditorOnly and
 * the PropertyOverrides count, followed by caller-supplied opaque override
 * bytes. Element overrides remain opaque until their layout is specified.
 */
/** One structured FWorldPartitionRuntimeCellPropertyOverride encoding entry. */
struct WpCellPropertyOverrideEncoding {
    std::array<std::uint32_t, 4> owner_container_id_words{};
    FString asset_path;
    NameRef package_name{};
    std::span<const std::array<std::uint32_t, 4>> container_path;
};

struct WpCellMappingEncoding {
    const Package* package = nullptr;
    NameRef package_name{};
    NameRef path_name{};
    NameRef base_class_package{};
    NameRef base_class_name{};
    NameRef native_class_package{};
    NameRef native_class_name{};
    std::array<std::uint32_t, 4> container_id_words{};
    const double* container_rotation = nullptr;
    const double* container_translation = nullptr;
    const double* container_scale = nullptr;
    const double* editor_rotation = nullptr;
    const double* editor_translation = nullptr;
    const double* editor_scale = nullptr;
    NameRef container_package{};
    NameRef world_package{};
    std::array<std::uint32_t, 4> actor_instance_guid_words{};
    NameRef loaded_path{};
    bool is_editor_only = false;
    std::uint32_t property_override_count = 0U;
    std::span<const WpCellPropertyOverrideEncoding> property_overrides;
    std::span<const std::uint8_t> opaque_override_bytes;
};
ValueResult<std::vector<std::uint8_t>>
encode_wp_cell_object_mapping(const WpCellMappingEncoding& mapping);

/**
 * Encodes FWorldPartitionRuntimeCellStreamingData: PackageName FString plus
 * FSoftObjectPath using package versions/name table.
 */
ValueResult<std::vector<std::uint8_t>>
encode_wp_cell_streaming_data(const Package& package, const FString& package_name,
                              const SoftObjectPath& world_asset);

struct WpCellStreamingDataDecoded {
    std::string package_name;
    std::string world_asset;
    std::size_t consumed = 0U;
};

/** Decodes FWorldPartitionRuntimeCellStreamingData from a package-bound stream. */
ValueResult<WpCellStreamingDataDecoded> decode_wp_cell_streaming_data(const Package& package,
                                                                      BinaryReader& reader);

} // namespace libuasset
