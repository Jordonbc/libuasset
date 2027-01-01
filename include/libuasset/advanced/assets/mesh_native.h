// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_MESH_NATIVE_H
#define LIBUASSET_ADVANCED_ASSETS_MESH_NATIVE_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DFPK packed distance-field mip fixed 28-byte header.
 *
 * The packed residual payload that follows is opaque and is not decoded or
 * validated beyond header dimensions and brick-count bounds.
 */
typedef struct uasset_mesh_packed_mip_header {
    /** Size of this structure in bytes; set to sizeof(uasset_mesh_packed_mip_header). */
    uint32_t struct_size;
    /** DFPK version (must be 1). */
    uint8_t version;
    /** Prediction mode 0..7. */
    uint8_t mode;
    /** Reserved header word 0, preserved verbatim. */
    uint16_t reserved0;
    /** Volume X dimension (1..1024). */
    uint16_t size_x;
    /** Volume Y dimension (1..1024). */
    uint16_t size_y;
    /** Volume Z dimension (1..1024). */
    uint16_t size_z;
    /** Reserved header word 1, preserved verbatim. */
    uint16_t reserved1;
    /** Brick count (<= NumCells). */
    uint32_t num_bricks;
    /** Face residual byte count, preserved verbatim. */
    uint32_t face_bytes;
    /** Side residual byte count, preserved verbatim. */
    uint32_t side_bytes;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_mesh_packed_mip_header;

/**
 * Decodes the 28-byte DFPK header; payload bytes remain opaque.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success; struct_size must be
 *            zero or sizeof(uasset_mesh_packed_mip_header).
 * @param out_consumed Required destination receiving the consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_mesh_packed_mip_header_decode(uint8_t swapped, const uint8_t* data,
                                                              size_t size,
                                                              uasset_mesh_packed_mip_header* out,
                                                              size_t* out_consumed,
                                                              uasset_error* error);

/**
 * Encodes the 28-byte DFPK header after validating fields.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param header Non-NULL header record; struct_size must equal sizeof(*header).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured validation/encode failure status.
 */
UASSET_API uasset_status
uasset_mesh_packed_mip_header_encode(uint8_t swapped, const uasset_mesh_packed_mip_header* header,
                                     uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Validates DFPK header version, mode, dimensions and brick bounds.
 *
 * @param header Non-NULL header record to validate.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured validation failure status.
 */
UASSET_API uasset_status uasset_mesh_packed_mip_header_validate(
    const uasset_mesh_packed_mip_header* header, uasset_error* error);

/** Decoded FStaticMeshSection; UV density/weights are bounded to 8 channels. */
typedef struct uasset_static_mesh_section_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** MaterialIndex int32. */
    int32_t material_index;
    /** FirstIndex uint32. */
    uint32_t first_index;
    /** NumTriangles uint32. */
    uint32_t num_triangles;
    /** MinVertexIndex uint32. */
    uint32_t min_vertex_index;
    /** MaxVertexIndex uint32. */
    uint32_t max_vertex_index;
    /** Nonzero bEnableCollision. */
    uint8_t enable_collision;
    /** Nonzero bCastShadow. */
    uint8_t cast_shadow;
    /** Nonzero bForceOpaque. */
    uint8_t force_opaque;
    /** Nonzero when the bForceOpaque field was present for the supplied gate. */
    uint8_t has_force_opaque_field;
    /** Nonzero bVisibleInRayTracing. */
    uint8_t visible_in_ray_tracing;
    /** Nonzero bAffectDistanceFieldLighting. */
    uint8_t affect_distance_field_lighting;
    /** Nonzero when editor UV density/weight pairs were decoded. */
    uint8_t has_editor_uv_data;
    /** Number of editor UV channels 0..8. */
    uint8_t uv_channel_count;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Per-UV-channel UVDensities float values. */
    float uv_densities[8];
    /** Per-UV-channel Weights float values. */
    float uv_weights[8];
    /** Bytes consumed by the section. */
    uint64_t consumed;
} uasset_static_mesh_section_info;

/**
 * Decodes FStaticMeshSection in documented field order.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param has_force_opaque_field Nonzero when the bForceOpaque field is present.
 * @param editor_uv_data Nonzero when editor UV density/weight pairs follow.
 * @param uv_channel_count Editor UV channel count (0..8).
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_static_mesh_section_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t has_force_opaque_field,
    uint8_t editor_uv_data, uint32_t uv_channel_count, uasset_static_mesh_section_info* out,
    uasset_error* error);

/**
 * Encodes FStaticMeshSection; saves always emit bForceOpaque.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param section Non-NULL section record; struct_size must equal sizeof(*section).
 * @param editor_uv_data Nonzero when editor UV density/weight pairs are emitted.
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_static_mesh_section_encode(
    uint8_t swapped, const uasset_static_mesh_section_info* section, uint8_t editor_uv_data,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Decoded SerializeAvailabilityInfo (depth-only triangle count and packed flags byte word). */
typedef struct uasset_static_mesh_availability_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** DepthOnlyNumTriangles int32. */
    int32_t depth_only_num_triangles;
    /** Raw packed uint32 flags word including unknown bits. */
    uint32_t packed;
    /** Bits outside the documented 0..5 flags. */
    uint32_t unknown_packed_bits;
    /** Nonzero legacy adjacency info bit 0. */
    uint8_t legacy_adjacency_info;
    /** Nonzero bit 1 has depth-only indices. */
    uint8_t has_depth_only_indices;
    /** Nonzero bit 2 has reversed indices. */
    uint8_t has_reversed_indices;
    /** Nonzero bit 3 has reversed depth-only indices. */
    uint8_t has_reversed_depth_only_indices;
    /** Nonzero bit 4 has color vertex data. */
    uint8_t has_color_vertex_data;
    /** Nonzero bit 5 has wireframe indices. */
    uint8_t has_wireframe_indices;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_static_mesh_availability_info;

/**
 * Decodes depth-only triangle count and packed availability flags.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success.
 * @param out_consumed Required destination receiving the consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_static_mesh_availability_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_static_mesh_availability_info* out,
    size_t* out_consumed, uasset_error* error);

/**
 * Encodes depth-only triangle count and packed availability flags.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param info Non-NULL availability record; struct_size must equal sizeof(*info).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_static_mesh_availability_encode(
    uint8_t swapped, const uasset_static_mesh_availability_info* info, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** FRayTracingGeometryOfflineDataHeader: six uint32 words (24 bytes). */
typedef struct uasset_ray_tracing_geometry_offline_header {
    /** Size of this structure in bytes; set to sizeof(...). */
    uint32_t struct_size;
    /** OfflineBVHOffset. */
    uint32_t offline_bvh_offset;
    /** OfflineBVHSize. */
    uint32_t offline_bvh_size;
    /** QuantizedMeshOffset. */
    uint32_t quantized_mesh_offset;
    /** QuantizedMeshSize. */
    uint32_t quantized_mesh_size;
    /** BVHNodeDataOffset. */
    uint32_t bvh_node_data_offset;
    /** BVHNodeDataNum. */
    uint32_t bvh_node_data_num;
} uasset_ray_tracing_geometry_offline_header;

/**
 * Decodes the 24-byte ray-tracing offline data header.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success.
 * @param out_consumed Required destination receiving the consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_ray_tracing_geometry_offline_header_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_ray_tracing_geometry_offline_header* out, size_t* out_consumed, uasset_error* error);

/**
 * Encodes the 24-byte ray-tracing offline data header.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param header Non-NULL header record; struct_size must equal sizeof(*header).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_ray_tracing_geometry_offline_header_encode(
    uint8_t swapped, const uasset_ray_tracing_geometry_offline_header* header, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** FPageStreamingState: 20 bytes. */
typedef struct uasset_nanite_page_streaming_state {
    /** Size of this structure in bytes; set to sizeof(...). */
    uint32_t struct_size;
    /** BulkOffset. */
    uint32_t bulk_offset;
    /** BulkSize. */
    uint32_t bulk_size;
    /** PageSize. */
    uint32_t page_size;
    /** DependenciesStart. */
    uint32_t dependencies_start;
    /** DependenciesNum. */
    uint16_t dependencies_num;
    /** MaxHierarchyDepth. */
    uint8_t max_hierarchy_depth;
    /** Flags. */
    uint8_t flags;
} uasset_nanite_page_streaming_state;

/**
 * Decodes FPageStreamingState (20 bytes).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success.
 * @param out_consumed Required destination receiving the consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_nanite_page_streaming_state_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_nanite_page_streaming_state* out,
    size_t* out_consumed, uasset_error* error);

/**
 * Encodes FPageStreamingState (20 bytes).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param state Non-NULL state record; struct_size must equal sizeof(*state).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_nanite_page_streaming_state_encode(
    uint8_t swapped, const uasset_nanite_page_streaming_state* state, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Decodes the packed FPageRangeKey uint32 into fields.
 *
 * @param raw Packed FPageRangeKey word.
 * @param out_count Required output receiving the range count.
 * @param out_start_index Required output receiving the start index.
 * @param out_has_streaming_pages Required output receiving the flag bit.
 * @param out_multi_range Required output receiving the multi-range flag bit.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null outputs or an
 *         out-of-range count.
 */
UASSET_API uasset_status uasset_nanite_page_range_key_decode(uint32_t raw, uint8_t* out_count,
                                                             uint32_t* out_start_index,
                                                             uint8_t* out_has_streaming_pages,
                                                             uint8_t* out_multi_range,
                                                             uasset_error* error);

/**
 * Encodes FPageRangeKey fields into the packed uint32.
 *
 * @param count Range count field value.
 * @param start_index Start index field value.
 * @param has_streaming_pages Flag bit value.
 * @param multi_range Multi-range flag bit value.
 * @param out_raw Required output receiving the packed word.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for null output or invalid
 *         field values.
 */
UASSET_API uasset_status uasset_nanite_page_range_key_encode(uint8_t count, uint32_t start_index,
                                                             uint8_t has_streaming_pages,
                                                             uint8_t multi_range, uint32_t* out_raw,
                                                             uasset_error* error);

/** One FPackedHierarchyNode member (60 bytes). */
typedef struct uasset_nanite_hierarchy_node_member {
    /** FVector4f LODBounds. */
    float lod_bounds[4];
    /** FVector3f BoxBoundsCenter. */
    float box_bounds_center[3];
    /** MinLODError_MaxParentLODError packed word. */
    uint32_t min_lod_error_max_parent_lod_error;
    /** FVector3f BoxBoundsExtent. */
    float box_bounds_extent[3];
    /** ChildStartReference packed dword. */
    uint32_t child_start_reference;
    /** ResourcePageRangeKey packed dword. */
    uint32_t resource_page_range_key;
    /** GroupPartSize_AssemblyPartIndex packed dword. */
    uint32_t group_part_size_assembly_part_index;
    /** NumBones_BoneIndicesOffset packed dword. */
    uint32_t num_bones_bone_indices_offset;
} uasset_nanite_hierarchy_node_member;

/** FPackedHierarchyNode: 4 members, 240 bytes. */
typedef struct uasset_nanite_packed_hierarchy_node {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Four packed hierarchy members. */
    uasset_nanite_hierarchy_node_member members[4];
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Bytes consumed (240). */
    uint64_t consumed;
} uasset_nanite_packed_hierarchy_node;

/**
 * Decodes FPackedHierarchyNode (240 bytes).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_nanite_packed_hierarchy_node_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_nanite_packed_hierarchy_node* out,
    uasset_error* error);

/**
 * Encodes FPackedHierarchyNode (240 bytes).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param node Non-NULL node record; struct_size must equal sizeof(*node).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_nanite_packed_hierarchy_node_encode(
    uint8_t swapped, const uasset_nanite_packed_hierarchy_node* node, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** FMorphTargetDelta: PositionDelta, TangentZDelta, SourceIdx (28 bytes). */
typedef struct uasset_skeletal_morph_delta {
    /** Size of this structure in bytes; set to sizeof(...). */
    uint32_t struct_size;
    /** PositionDelta FVector3f. */
    float position_delta[3];
    /** TangentZDelta FVector3f. */
    float tangent_z_delta[3];
    /** SourceIdx uint32. */
    uint32_t source_idx;
} uasset_skeletal_morph_delta;

/**
 * Decodes the current FMorphTargetDelta layout (28 bytes; legacy packed normal rejected).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success.
 * @param out_consumed Required destination receiving the consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_skeletal_morph_delta_decode(uint8_t swapped, const uint8_t* data,
                                                            size_t size,
                                                            uasset_skeletal_morph_delta* out,
                                                            size_t* out_consumed,
                                                            uasset_error* error);

/**
 * Encodes the current FMorphTargetDelta layout (legacy packed normal rejected).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param delta Non-NULL delta record; struct_size must equal sizeof(*delta).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status
uasset_skeletal_morph_delta_encode(uint8_t swapped, const uasset_skeletal_morph_delta* delta,
                                   uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * FDeltaBatchHeader 10-dword (40-byte) opaque wire record.
 *
 * The specification gives the logical field order and NumBatchHeaderDwords=10
 * but not the packed bit positions, so the record is preserved verbatim as
 * ten uint32 dwords without logical field decoding.
 */
typedef struct uasset_skeletal_delta_batch_header_record {
    /** Size of this structure in bytes; set to sizeof(...). */
    uint32_t struct_size;
    /** Ten raw uint32 dwords in wire order including unknown packed bits. */
    uint32_t dwords[10];
} uasset_skeletal_delta_batch_header_record;

/**
 * Decodes the 10-dword FDeltaBatchHeader record verbatim (40 bytes).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Non-NULL destination overwritten on success.
 * @param out_consumed Required destination receiving the consumed byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_skeletal_delta_batch_header_record_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_skeletal_delta_batch_header_record* out, size_t* out_consumed, uasset_error* error);

/**
 * Encodes the 10-dword FDeltaBatchHeader record verbatim (40 bytes).
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param record Non-NULL record; struct_size must equal sizeof(*record).
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_skeletal_delta_batch_header_record_encode(
    uint8_t swapped, const uasset_skeletal_delta_batch_header_record* record, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** FMeshToMeshVertData current/legacy cloth vertex mapping. */
typedef struct uasset_mesh_to_mesh_vert_data {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** PositionBaryCoordsAndDist FVector4. */
    double position_barycoords_and_dist[4];
    /** NormalBaryCoordsAndDist FVector4. */
    double normal_barycoords_and_dist[4];
    /** TangentBaryCoordsAndDist FVector4. */
    double tangent_barycoords_and_dist[4];
    /** SourceMeshVertIndices[4] uint16. */
    uint16_t source_mesh_vert_indices[4];
    /** Nonzero when the newer float Weight field was present. */
    uint8_t has_weight;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** float Weight when has_weight is nonzero. */
    float weight;
    /** Padding uint32 preserved verbatim. */
    uint32_t padding;
    /** Bytes consumed by the record. */
    uint64_t consumed;
} uasset_mesh_to_mesh_vert_data;

/**
 * Decodes FMeshToMeshVertData; requires the LWC layout.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param weight_field_present Nonzero when the newer float Weight field is present.
 * @param out Non-NULL destination overwritten on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured decode failure status.
 */
UASSET_API uasset_status uasset_mesh_to_mesh_vert_data_decode(uint8_t swapped, const uint8_t* data,
                                                              size_t size,
                                                              uint8_t weight_field_present,
                                                              uasset_mesh_to_mesh_vert_data* out,
                                                              uasset_error* error);

/**
 * Encodes FMeshToMeshVertData; requires the LWC layout.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Non-NULL record; struct_size must equal sizeof(*data).
 * @param weight_field_present Nonzero when the newer float Weight field is emitted.
 * @param out_data Required output receiving the owned buffer; unchanged on error.
 * @param out_size Required output receiving the byte count; unchanged on error.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/invalid arguments,
 *         or a structured encode failure status.
 */
UASSET_API uasset_status uasset_mesh_to_mesh_vert_data_encode(
    uint8_t swapped, const uasset_mesh_to_mesh_vert_data* data, uint8_t weight_field_present,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_MESH_NATIVE_H */
