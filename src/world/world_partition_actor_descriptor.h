// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "world/world_partition_versions.h"

namespace libuasset {

/** FUE5MainStreamObjectVersion thresholds used by actor descriptor decoding. */
constexpr std::int32_t GUe5MainDataLayersGate = 8;
constexpr std::int32_t GUe5MainActorLabelGate = 22;
constexpr std::int32_t GUe5MainArchivePersistentGate = 23;
constexpr std::int32_t GUe5MainHlodInfoGate = 27;
constexpr std::int32_t GUe5MainRemoveBoundsRelevantGate = 75;
constexpr std::int32_t GUe5MainActorAndClassPathsGate = 88;

/** One decoded component descriptor init entry. */
struct WpComponentInit {
    NameRef type_package;
    NameRef type_asset;
    NameRef name;
};

/** Decoded FName or FTopLevelAssetPath reference components. */
struct WpAssetPathRef {
    NameRef package_name;
    NameRef asset_name;
    bool has_package_name = false;
};

/** Decoded direct FSoftObjectPath components (names + UTF-8 subpath). */
struct WpSoftPathRef {
    NameRef package_name;
    NameRef asset_name;
    bool present = false;
    bool has_package_name = false;
    bool has_asset_name = false;
};

/** Decoded native FTransform value (Rotation FQuat, Translation, Scale3D). */
struct WpTransform {
    double rotation[4] = {};
    double translation[3] = {};
    double scale[3] = {};
};

/** Decoded FWorldPartitionRelativeBounds record. */
struct WpRelativeBounds {
    double center[3] = {};
    double rotation[4] = {};
    double extents[3] = {};
    bool is_valid = false;
};

/** Bounds representation selected by the stored gates. */
enum class WpBoundsForm : std::uint32_t {
    none = 0,
    vector3f_location_extent = 1,
    validity_plus_vectors = 2,
    fbox_runtime_editor = 3,
    relative_runtime_editor = 4
};

/** Descriptor field where decoding stopped due to unspecified framing. */
enum class WpStopField : std::uint32_t {
    none = 0,
    property_pairs_map = 1,
    component_payloads = 2,
    unknown_tail = 3
};

/** Decoded World Partition actor descriptor fields (private record). */
struct WpActorDescriptorInfo {
    bool has_default_actor_desc = false;
    bool is_default_actor_desc = false;
    bool has_base_class = false;
    bool base_class_is_top_level_asset_path = false;
    bool has_native_class = false;
    bool native_class_is_top_level_asset_path = false;
    bool has_guid = false;
    bool has_discarded_guid = false;
    WpAssetPathRef base_class;
    WpAssetPathRef native_class;
    std::array<std::uint32_t, 4> guid_words{};
    std::array<std::uint32_t, 4> discarded_guid_words{};
    bool has_transform = false;
    bool transform_is_relative = false;
    bool has_spatially_loaded = false;
    bool spatially_loaded_is_enum = false;
    bool spatially_loaded = false;
    std::uint8_t spatially_loaded_enum_raw = 0U;
    bool has_actor_is_editor_only = false;
    bool actor_is_editor_only = false;
    bool has_actor_is_runtime_only = false;
    bool actor_is_runtime_only = false;
    bool has_discarded_level_bounds_relevant = false;
    bool discarded_level_bounds_relevant = false;
    bool has_uses_data_layer_asset = false;
    bool uses_data_layer_asset = false;
    bool has_hlod_relevant = false;
    bool hlod_relevant = false;
    bool has_hlod_layer = false;
    bool hlod_layer_is_soft_path = false;
    bool has_actor_package = false;
    bool has_actor_path = false;
    bool actor_path_is_soft_path = false;
    bool has_actor_label = false;
    bool has_folder_path = false;
    bool has_parent_actor = false;
    bool has_absolute_flags = false;
    bool absolute_location = false;
    bool absolute_rotation = false;
    bool absolute_scale = false;
    bool has_folder_guid = false;
    bool has_content_bundle_guid = false;
    bool content_bundle_guid_derived = false;
    bool has_main_world_only = false;
    bool main_world_only = false;
    bool has_listed_in_scene_outliner = false;
    bool listed_in_scene_outliner = false;
    bool has_external_data_layer_asset = false;
    bool has_runtime_grid = false;
    WpBoundsForm bounds_form = WpBoundsForm::none;
    NameRef runtime_grid;
    WpTransform transform;
    double bounds_runtime_location[3] = {};
    double bounds_runtime_extent[3] = {};
    double bounds_editor_min[3] = {};
    double bounds_editor_max[3] = {};
    bool has_editor_bounds_valid_flag = false;
    bool editor_bounds_valid = false;
    WpRelativeBounds bounds_runtime_relative;
    WpRelativeBounds bounds_editor_relative;
    NameRef actor_package;
    NameRef actor_path_name;
    WpSoftPathRef actor_path_soft;
    NameRef actor_label;
    NameRef hlod_layer_name;
    WpSoftPathRef hlod_layer_soft;
    NameRef folder_path;
    std::array<std::uint32_t, 4> parent_actor_words{};
    std::array<std::uint32_t, 4> folder_guid_words{};
    std::array<std::uint32_t, 4> content_bundle_guid_words{};
    WpSoftPathRef external_data_layer_asset;
    std::uint32_t reference_count = 0U;
    std::uint32_t editor_only_reference_count = 0U;
    std::uint32_t tag_count = 0U;
    std::uint32_t deprecated_layer_count = 0U;
    std::uint32_t data_layer_count = 0U;
    std::uint32_t component_init_count = 0U;
    std::uint64_t consumed_offset = 0U;
    std::uint64_t opaque_tail_offset = 0U;
    std::uint64_t opaque_tail_size = 0U;
    WpStopField stopped_at = WpStopField::none;
    bool has_component_payload_tail = false;
};

/** Opaque-handle backing state for decoded actor descriptors. */
struct WpActorDescriptorState {
    WpActorDescriptorInfo info;
    std::vector<std::array<std::uint32_t, 4>> references;
    std::vector<std::array<std::uint32_t, 4>> editor_only_references;
    std::vector<NameRef> tags;
    std::vector<NameRef> deprecated_layers;
    std::vector<NameRef> data_layers;
    std::vector<WpComponentInit> components;
    std::vector<WpAssetPathRef> component_base_classes;
    std::array<std::string, 3> soft_path_subpaths;
    std::string tail_reason;
    std::vector<std::uint8_t> opaque_tail;
};

/**
 * Decodes a World Partition actor descriptor payload.
 *
 * @param package Package supplying byte order and name validation.
 * @param data Descriptor payload bytes.
 * @param versions Explicit logical gate values.
 * @return Decoded state or structural error.
 */
ValueResult<WpActorDescriptorState>
decode_wp_actor_descriptor(const Package& package, std::span<const std::uint8_t> data,
                           const WorldPartitionVersions& versions);

} // namespace libuasset
