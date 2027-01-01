// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "assets/mesh_native_conformance.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "package/bulk_data.h"

namespace libuasset {

/** Decoded FStaticMeshSection with version-gated optional fields. */
struct StaticMeshSection {
    std::int32_t material_index = 0;
    std::uint32_t first_index = 0;
    std::uint32_t num_triangles = 0;
    std::uint32_t min_vertex_index = 0;
    std::uint32_t max_vertex_index = 0;
    bool enable_collision = false;
    bool cast_shadow = false;
    bool force_opaque = false;
    bool has_force_opaque_field = false;
    std::vector<float> uv_densities;
    std::vector<float> uv_weights;
    bool visible_in_ray_tracing = false;
    bool affect_distance_field_lighting = false;
    std::size_t consumed = 0;
};

/** Decodes FStaticMeshSection in documented field order. */
ValueResult<StaticMeshSection> decode_static_mesh_section(
    bool swapped, std::span<const std::uint8_t> bytes, const MeshNativeGates& gates,
    bool editor_uv_data, std::uint32_t uv_channel_count, const ParseLimits& limits = ParseLimits{},
    const char* section = "static-mesh");

/** Encodes FStaticMeshSection; saves always write bForceOpaque. */
ValueResult<std::vector<std::uint8_t>> encode_static_mesh_section(
    bool swapped, const StaticMeshSection& section, const MeshNativeGates& gates,
    bool editor_uv_data, std::uint32_t uv_channel_count, const ParseLimits& limits = ParseLimits{},
    const char* section_name = "static-mesh");

/** FMeshSectionInfo fields in documented order. */
struct StaticMeshSectionInfo {
    std::int32_t material_index = 0;
    bool enable_collision = false;
    bool cast_shadow = false;
    bool visible_in_ray_tracing = false;
    bool affect_distance_field_lighting = false;
    bool force_opaque = false;
    friend bool operator==(const StaticMeshSectionInfo&, const StaticMeshSectionInfo&) = default;
};

/** One legacy FMeshSectionInfoMap entry. */
struct StaticMeshSectionInfoEntry {
    std::uint32_t key = 0;
    StaticMeshSectionInfo info{};
    friend bool operator==(const StaticMeshSectionInfoEntry&,
                           const StaticMeshSectionInfoEntry&) = default;
};

/** Packs GetMeshMaterialKey(LODIndex, SectionIndex). */
std::uint32_t pack_static_mesh_material_key(std::uint16_t lod_index,
                                            std::uint16_t section_index) noexcept;
/** Unpacks the low 16-bit section index from a legacy key. */
std::uint16_t unpack_static_mesh_material_key_section(std::uint32_t key) noexcept;
/** Unpacks the high 16-bit LOD index from a legacy key. */
std::uint16_t unpack_static_mesh_material_key_lod(std::uint32_t key) noexcept;

/** Decodes legacy FMeshSectionInfoMap raw TMap<uint32, FMeshSectionInfo>. */
ValueResult<std::vector<StaticMeshSectionInfoEntry>> decode_legacy_section_info_map(
    bool swapped, std::span<const std::uint8_t> bytes, const ParseLimits& limits = ParseLimits{},
    const char* section = "static-mesh", std::size_t* out_consumed = nullptr);

/** Encodes legacy FMeshSectionInfoMap raw TMap<uint32, FMeshSectionInfo>. */
ValueResult<std::vector<std::uint8_t>>
encode_legacy_section_info_map(bool swapped, std::span<const StaticMeshSectionInfoEntry> entries,
                               const ParseLimits& limits = ParseLimits{},
                               const char* section = "static-mesh");

/** Decoded FStaticMeshLODResources prefix down to bInlined; remainder opaque. */
struct StaticMeshLODResourcesPrefix {
    MeshStripFlags strip;
    std::vector<StaticMeshSection> sections;
    MeshBoxSphereBounds source_mesh_bounds;
    float max_deviation = 0.0F;
    bool is_lod_cooked_out = false;
    bool inlined = false;
    std::uint64_t opaque_tail_offset = 0;
    std::uint64_t opaque_tail_size = 0;
    std::size_t consumed = 0;
};

/** Decodes FStripDataFlags, Sections, SourceMeshBounds, MaxDeviation, flags. */
ValueResult<StaticMeshLODResourcesPrefix> decode_static_mesh_lod_resources_prefix(
    bool swapped, std::span<const std::uint8_t> bytes, const MeshNativeGates& gates,
    bool editor_uv_data, std::uint32_t uv_channel_count, bool editor_wedge_map_present,
    const ParseLimits& limits = ParseLimits{}, const char* section = "static-mesh");

/** Encodes the decoded static-mesh LOD prefix plus preserved opaque tail. */
ValueResult<std::vector<std::uint8_t>> encode_static_mesh_lod_resources_prefix(
    bool swapped, const StaticMeshLODResourcesPrefix& prefix, const MeshNativeGates& gates,
    bool editor_uv_data, std::uint32_t uv_channel_count, bool editor_wedge_map_present,
    std::span<const std::uint8_t> opaque_tail, const ParseLimits& limits = ParseLimits{},
    const char* section = "static-mesh");

/** Decoded SerializeAvailabilityInfo metadata. */
struct StaticMeshAvailabilityInfo {
    std::int32_t depth_only_num_triangles = 0;
    std::uint32_t packed = 0;
    bool legacy_adjacency_info = false;
    bool has_depth_only_indices = false;
    bool has_reversed_indices = false;
    bool has_reversed_depth_only_indices = false;
    bool has_color_vertex_data = false;
    bool has_wireframe_indices = false;
    std::uint32_t unknown_packed_bits = 0U;
    std::size_t consumed = 0;
};

/** Decodes depth-only triangle count and packed availability flags (8 bytes). */
ValueResult<StaticMeshAvailabilityInfo>
decode_static_mesh_availability_info(bool swapped, std::span<const std::uint8_t> bytes,
                                     const char* section = "static-mesh");

/** Encodes depth-only triangle count and packed availability flags (8 bytes). */
ValueResult<std::vector<std::uint8_t>>
encode_static_mesh_availability_info(bool swapped, const StaticMeshAvailabilityInfo& info,
                                     const char* section = "static-mesh");

/** FRayTracingGeometryOfflineDataHeader: 6 x uint32 (24 bytes). */
struct StaticMeshRayTracingGeometryHeader {
    std::uint32_t offline_bvh_offset = 0U;
    std::uint32_t offline_bvh_size = 0U;
    std::uint32_t quantized_mesh_offset = 0U;
    std::uint32_t quantized_mesh_size = 0U;
    std::uint32_t bvh_node_data_offset = 0U;
    std::uint32_t bvh_node_data_num = 0U;
    /** True when all six words are not 0xFFFFFFFF. */
    bool is_valid() const noexcept;
    friend bool operator==(const StaticMeshRayTracingGeometryHeader&,
                           const StaticMeshRayTracingGeometryHeader&) = default;
};

/** Decodes the 24-byte ray-tracing offline data header. */
ValueResult<StaticMeshRayTracingGeometryHeader>
decode_ray_tracing_geometry_offline_header(bool swapped, std::span<const std::uint8_t> bytes,
                                           const char* section = "static-mesh");

/** Encodes the 24-byte ray-tracing offline data header. */
ValueResult<std::vector<std::uint8_t>>
encode_ray_tracing_geometry_offline_header(bool swapped,
                                           const StaticMeshRayTracingGeometryHeader& header,
                                           const char* section = "static-mesh");

/** FPageStreamingState: 20 bytes, field order per specification 21.2. */
struct NanitePageStreamingState {
    std::uint32_t bulk_offset = 0U;
    std::uint32_t bulk_size = 0U;
    std::uint32_t page_size = 0U;
    std::uint32_t dependencies_start = 0U;
    std::uint16_t dependencies_num = 0U;
    std::uint8_t max_hierarchy_depth = 0U;
    std::uint8_t flags = 0U;
    friend bool operator==(const NanitePageStreamingState&,
                           const NanitePageStreamingState&) = default;
};

/** Decodes FPageStreamingState (20 bytes). */
ValueResult<NanitePageStreamingState>
decode_nanite_page_streaming_state(bool swapped, std::span<const std::uint8_t> bytes,
                                   const char* section = "static-mesh");

/** Encodes FPageStreamingState (20 bytes). */
ValueResult<std::vector<std::uint8_t>>
encode_nanite_page_streaming_state(bool swapped, const NanitePageStreamingState& state,
                                   const char* section = "static-mesh");

/** Decoded FPageRangeKey packed uint32. */
struct NanitePageRangeKey {
    std::uint32_t raw = 0U;
    std::uint8_t count = 0U;
    std::uint32_t start_index = 0U;
    bool has_streaming_pages = false;
    bool multi_range = false;
    friend bool operator==(const NanitePageRangeKey&, const NanitePageRangeKey&) = default;
};

/** Decodes FPageRangeKey packed bitfields. */
NanitePageRangeKey decode_nanite_page_range_key(std::uint32_t raw) noexcept;
/** Encodes FPageRangeKey packed bitfields; rejects out-of-range count/start. */
ValueResult<std::uint32_t> encode_nanite_page_range_key(const NanitePageRangeKey& key,
                                                        const char* section = "static-mesh");

/** One FPackedHierarchyNode member (60 bytes). */
struct NaniteHierarchyNodeMember {
    MeshVector4f lod_bounds;
    MeshVector3f box_bounds_center;
    std::uint32_t min_lod_error_max_parent_lod_error = 0U;
    MeshVector3f box_bounds_extent;
    std::uint32_t child_start_reference = 0U;
    std::uint32_t resource_page_range_key = 0U;
    std::uint32_t group_part_size_assembly_part_index = 0U;
    std::uint32_t num_bones_bone_indices_offset = 0U;
    friend bool operator==(const NaniteHierarchyNodeMember&,
                           const NaniteHierarchyNodeMember&) = default;
};

/** FPackedHierarchyNode: 4 members, 240 bytes total. */
struct NanitePackedHierarchyNode {
    std::array<NaniteHierarchyNodeMember, 4> members;
    std::size_t consumed = 0;
    friend bool operator==(const NanitePackedHierarchyNode&,
                           const NanitePackedHierarchyNode&) = default;
};

/** Decodes FPackedHierarchyNode (240 bytes). */
ValueResult<NanitePackedHierarchyNode>
decode_nanite_packed_hierarchy_node(bool swapped, std::span<const std::uint8_t> bytes,
                                    const char* section = "static-mesh");

/** Encodes FPackedHierarchyNode (240 bytes). */
ValueResult<std::vector<std::uint8_t>>
encode_nanite_packed_hierarchy_node(bool swapped, const NanitePackedHierarchyNode& node,
                                    const char* section = "static-mesh");

/** FPageGPUHeader: packed cluster limits plus 3 zero padding words (16 bytes). */
struct NanitePageGPUHeader {
    std::uint32_t packed_word = 0U;
    std::uint16_t num_clusters = 0U;
    std::uint8_t max_cluster_bone_influences = 0U;
    std::uint8_t max_voxel_bone_influences = 0U;
    std::array<std::uint32_t, 3> padding{0U, 0U, 0U};
    friend bool operator==(const NanitePageGPUHeader&, const NanitePageGPUHeader&) = default;
};

/** Decodes FPageGPUHeader (16 bytes). */
ValueResult<NanitePageGPUHeader> decode_nanite_page_gpu_header(bool swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               const char* section = "static-mesh");
/** Encodes FPageGPUHeader (16 bytes). */
ValueResult<std::vector<std::uint8_t>>
encode_nanite_page_gpu_header(bool swapped, const NanitePageGPUHeader& header,
                              const char* section = "static-mesh");

/** FPageDiskHeader: 5 x uint32 (20 bytes). */
struct NanitePageDiskHeader {
    std::uint32_t num_clusters = 0U;
    std::uint32_t num_raw_float4s = 0U;
    std::uint32_t num_vertex_refs = 0U;
    std::uint32_t strip_bitmask_offset = 0U;
    std::uint32_t vertex_ref_bitmask_offset = 0U;
    friend bool operator==(const NanitePageDiskHeader&, const NanitePageDiskHeader&) = default;
};

/** Decodes FPageDiskHeader (20 bytes). */
ValueResult<NanitePageDiskHeader>
decode_nanite_page_disk_header(bool swapped, std::span<const std::uint8_t> bytes,
                               const char* section = "static-mesh");
/** Encodes FPageDiskHeader (20 bytes). */
ValueResult<std::vector<std::uint8_t>>
encode_nanite_page_disk_header(bool swapped, const NanitePageDiskHeader& header,
                               const char* section = "static-mesh");

/** FClusterDiskHeader: 10 x uint32 (40 bytes). */
struct NaniteClusterDiskHeader {
    std::array<std::uint32_t, 10> words{};
    friend bool operator==(const NaniteClusterDiskHeader&,
                           const NaniteClusterDiskHeader&) = default;
};

/** Decodes FClusterDiskHeader (40 bytes). */
ValueResult<NaniteClusterDiskHeader>
decode_nanite_cluster_disk_header(bool swapped, std::span<const std::uint8_t> bytes,
                                  const char* section = "static-mesh");
/** Encodes FClusterDiskHeader (40 bytes). */
ValueResult<std::vector<std::uint8_t>>
encode_nanite_cluster_disk_header(bool swapped, const NaniteClusterDiskHeader& header,
                                  const char* section = "static-mesh");

/** FLumenCardOBBf vector order AxisX, AxisY, AxisZ, Origin, Extent. */
struct LumenCardOBB {
    MeshVector3f axis_x;
    MeshVector3f axis_y;
    MeshVector3f axis_z;
    MeshVector3f origin;
    MeshVector3f extent;
    friend bool operator==(const LumenCardOBB&, const LumenCardOBB&) = default;
};

/** One FLumenCardBuildData entry: OBB plus AxisAlignedDirectionIndex byte. */
struct LumenCardBuildData {
    LumenCardOBB obb;
    std::uint8_t axis_aligned_direction_index = 0U;
    friend bool operator==(const LumenCardBuildData&, const LumenCardBuildData&) = default;
};

/** Decoded FMeshCardsBuildData. */
struct MeshCardsBuildData {
    MeshBox bounds;
    bool mostly_two_sided = false;
    std::vector<LumenCardBuildData> cards;
    std::size_t consumed = 0;
};

/** Decodes FMeshCardsBuildData. */
ValueResult<MeshCardsBuildData> decode_mesh_cards_build_data(
    bool swapped, std::span<const std::uint8_t> bytes, const MeshNativeGates& gates,
    const ParseLimits& limits = ParseLimits{}, const char* section = "static-mesh");

/** Encodes FMeshCardsBuildData. */
ValueResult<std::vector<std::uint8_t>> encode_mesh_cards_build_data(
    bool swapped, const MeshCardsBuildData& data, const MeshNativeGates& gates,
    const ParseLimits& limits = ParseLimits{}, const char* section = "static-mesh");

/** Decoded FMeshDescriptionBulkData wrapper prefix and selected bulk branch. */
struct MeshDescriptionBulkDataInfo {
    std::int32_t ue_version = 0;
    std::int32_t licensee_ue_version = 0;
    CustomVersionContainer custom_versions;
    bool bulk_data_updated = false;
    bool legacy_virtualized_branch = false;
    bool legacy_temp_bulk = false;
    bool has_legacy_bulk = false;
    BulkRecordInfo legacy_bulk;
    bool serialized_old_data_types = false;
    bool has_editor_bulk = false;
    EditorBulkDataInfo editor_bulk;
    bool has_guid = false;
    Guid guid{};
    bool has_guid_is_hash = false;
    bool guid_is_hash = false;
    std::uint64_t opaque_tail_offset = 0;
    std::uint64_t opaque_tail_size = 0;
    std::size_t consumed = 0;
};

/**
 * Decodes FMeshDescriptionBulkData wrapper fields through Guid/bGuidIsHash.
 * Inline payload bytes inside the bulk record are rejected fail-closed.
 */
ValueResult<MeshDescriptionBulkDataInfo>
decode_mesh_description_bulk_data(bool swapped, std::span<const std::uint8_t> bytes,
                                  const MeshNativeGates& gates, bool bulk_payload_bytes_present,
                                  const ParseLimits& limits = ParseLimits{},
                                  const char* section = "static-mesh");

/** Encodes FMeshDescriptionBulkData wrapper prefix plus preserved opaque tail. */
ValueResult<std::vector<std::uint8_t>> encode_mesh_description_bulk_data(
    bool swapped, const MeshDescriptionBulkDataInfo& info, const MeshNativeGates& gates,
    std::span<const std::uint8_t> opaque_tail, const ParseLimits& limits = ParseLimits{},
    const char* section = "static-mesh");

} // namespace libuasset
