// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "assets/mesh_native_conformance.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"

namespace libuasset {

/** FMeshBoneInfo: Name, ParentIndex, optional legacy dummy color, optional ExportName. */
struct SkeletalMeshBoneInfo {
    NameRef name{};
    std::int32_t parent_index = 0;
    bool has_legacy_dummy_color = false;
    std::uint32_t legacy_dummy_color = 0U;
    bool has_export_name = false;
    FString export_name;
    friend bool operator==(const SkeletalMeshBoneInfo&, const SkeletalMeshBoneInfo&) = default;
};

/** FReferenceSkeleton native layout. */
struct ReferenceSkeleton {
    std::vector<SkeletalMeshBoneInfo> raw_ref_bone_info;
    std::vector<MeshTransform> raw_ref_bone_pose;
    bool has_name_to_index_map = false;
    std::vector<std::pair<NameRef, std::int32_t>> raw_name_to_index_map;
    std::size_t consumed = 0;
};

/** Decodes FReferenceSkeleton with REFERENCE_SKELETON_REFACTOR gating. */
ValueResult<ReferenceSkeleton> decode_reference_skeleton(bool swapped,
                                                         std::span<const std::uint8_t> bytes,
                                                         const MeshNativeGates& gates,
                                                         bool exporting_bone_names = true,
                                                         const ParseLimits& limits = ParseLimits{},
                                                         const char* section = "skeletal-mesh");

/** Encodes FReferenceSkeleton. */
ValueResult<std::vector<std::uint8_t>>
encode_reference_skeleton(bool swapped, const ReferenceSkeleton& skeleton,
                          const MeshNativeGates& gates, bool exporting_bone_names = true,
                          const ParseLimits& limits = ParseLimits{},
                          const char* section = "skeletal-mesh");

/** SerializeReferencePose entry. */
struct ReferencePoseEntry {
    NameRef pose_name{};
    std::vector<MeshTransform> reference_pose;
    std::vector<std::uint8_t> editor_source_tail;
    std::size_t consumed = 0;
};

/** Decodes one SerializeReferencePose entry; editor source tail bytes remain opaque. */
ValueResult<ReferencePoseEntry> decode_reference_pose(bool swapped,
                                                      std::span<const std::uint8_t> bytes,
                                                      const MeshNativeGates& gates,
                                                      bool has_editor_source_tail,
                                                      const ParseLimits& limits = ParseLimits{},
                                                      const char* section = "skeletal-mesh");

/** Encodes one SerializeReferencePose entry with preserved editor source tail bytes. */
ValueResult<std::vector<std::uint8_t>>
encode_reference_pose(bool swapped, const ReferencePoseEntry& entry, const MeshNativeGates& gates,
                      bool has_editor_source_tail, std::span<const std::uint8_t> editor_source_tail,
                      const ParseLimits& limits = ParseLimits{},
                      const char* section = "skeletal-mesh");

/** Decoded USkeleton post-Super fields with strip/guid/smartname gates. */
struct SkeletonNativeDecode {
    bool has_reference_skeleton = false;
    ReferenceSkeleton reference_skeleton;
    bool has_retarget_source_count = false;
    std::vector<ReferencePoseEntry> retarget_source_poses;
    bool has_legacy_retarget_poses_without_count = false;
    bool has_guid = false;
    Guid guid{};
    bool has_smart_name_payload = false;
    std::uint64_t smart_name_payload_offset = 0;
    bool has_strip_flags = false;
    MeshStripFlags strip;
    bool has_marker_names = false;
    std::vector<NameRef> marker_names;
    std::uint64_t opaque_tail_offset = 0;
    std::uint64_t opaque_tail_size = 0;
    std::size_t consumed = 0;
};

/** Decodes USkeleton post-Super fields; unresolved tails remain opaque. */
ValueResult<SkeletonNativeDecode>
decode_skeleton_native(bool swapped, std::span<const std::uint8_t> bytes,
                       const MeshNativeGates& gates, bool has_editor_source_tail,
                       bool has_smart_name_payload, const ParseLimits& limits = ParseLimits{},
                       const char* section = "skeletal-mesh");

/** Encodes USkeleton post-Super fields plus preserved opaque tail/payload bytes. */
ValueResult<std::vector<std::uint8_t>> encode_skeleton_native(
    bool swapped, const SkeletonNativeDecode& skeleton, const MeshNativeGates& gates,
    bool has_editor_source_tail, std::span<const std::uint8_t> smart_name_payload,
    std::span<const std::uint8_t> opaque_tail, const ParseLimits& limits = ParseLimits{},
    const char* section = "skeletal-mesh");

/** FSkeletonSkinWeightProfileEntry current and legacy layouts. */
struct SkinWeightProfileEntry {
    bool has_bone_ids = false;
    std::vector<std::uint16_t> bone_ids;
    std::vector<std::uint16_t> bone_weights;
    std::uint32_t num_weights_per_vertex = 0U;
    bool has_vertex_index_to_influence_offset = false;
    std::vector<std::uint32_t> vertex_index_to_influence_offset;
    bool has_legacy_override = false;
    std::int32_t legacy_overrides_info = 0;
    bool legacy_uses_byte_indices = false;
    bool legacy_uses_byte_weights = false;
    std::size_t consumed = 0;
};

/** Decodes one skin-weight profile entry; raw skin buffer element layouts are validated by flags.
 */
ValueResult<SkinWeightProfileEntry> decode_skin_weight_profile_entry(
    bool swapped, std::span<const std::uint8_t> bytes, const MeshNativeGates& gates,
    std::uint32_t max_influences, bool legacy_use_byte_indices, bool legacy_use_byte_weights,
    const ParseLimits& limits = ParseLimits{}, const char* section = "skeletal-mesh");

/** Encodes one skin-weight profile entry. */
ValueResult<std::vector<std::uint8_t>>
encode_skin_weight_profile_entry(bool swapped, const SkinWeightProfileEntry& entry,
                                 const MeshNativeGates& gates, std::uint32_t max_influences,
                                 const ParseLimits& limits = ParseLimits{},
                                 const char* section = "skeletal-mesh");

/** FSkinWeightProfilesData map plus SerializeMetaData name array. */
struct SkinWeightProfilesData {
    bool has_legacy_override_map = false;
    std::vector<std::pair<NameRef, SkinWeightProfileEntry>> profiles;
    bool has_metadata_names = false;
    std::vector<NameRef> metadata_names;
    std::size_t consumed = 0;
};

/** Decodes FSkinWeightProfilesData map (current or legacy load layout). */
ValueResult<SkinWeightProfilesData> decode_skin_weight_profiles_data(
    bool swapped, std::span<const std::uint8_t> bytes, const MeshNativeGates& gates,
    std::uint32_t max_influences, bool legacy_use_byte_indices, bool legacy_use_byte_weights,
    const ParseLimits& limits = ParseLimits{}, const char* section = "skeletal-mesh");

/** Encodes FSkinWeightProfilesData map. */
ValueResult<std::vector<std::uint8_t>>
encode_skin_weight_profiles_data(bool swapped, const SkinWeightProfilesData& data,
                                 const MeshNativeGates& gates, std::uint32_t max_influences,
                                 const ParseLimits& limits = ParseLimits{},
                                 const char* section = "skeletal-mesh");

/** Decodes the SerializeMetaData TArray<FName> profile-name list. */
ValueResult<std::vector<NameRef>> decode_skin_weight_profile_metadata_names(
    bool swapped, std::span<const std::uint8_t> bytes, const ParseLimits& limits = ParseLimits{},
    const char* section = "skeletal-mesh", std::size_t* out_consumed = nullptr);

/** Encodes the SerializeMetaData TArray<FName> profile-name list. */
ValueResult<std::vector<std::uint8_t>>
encode_skin_weight_profile_metadata_names(bool swapped, std::span<const NameRef> names,
                                          const ParseLimits& limits = ParseLimits{},
                                          const char* section = "skeletal-mesh");

/** FSkeletalMeshHalfEdgeBuffer: two int32 resource arrays. */
struct HalfEdgeBuffer {
    std::vector<std::int32_t> vertex_to_edge_data;
    std::vector<std::int32_t> edge_to_twin_edge_data;
    std::size_t consumed = 0;
};

/** Decodes FSkeletalMeshHalfEdgeBuffer. */
ValueResult<HalfEdgeBuffer> decode_half_edge_buffer(bool swapped,
                                                    std::span<const std::uint8_t> bytes,
                                                    const ParseLimits& limits = ParseLimits{},
                                                    const char* section = "skeletal-mesh");

/** Encodes FSkeletalMeshHalfEdgeBuffer. */
ValueResult<std::vector<std::uint8_t>>
encode_half_edge_buffer(bool swapped, const HalfEdgeBuffer& buffer,
                        const ParseLimits& limits = ParseLimits{},
                        const char* section = "skeletal-mesh");

/** FMorphTargetDelta: PositionDelta, TangentZDelta, SourceIdx. */
struct MorphTargetDelta {
    MeshVector3f position_delta;
    MeshVector3f tangent_z_delta;
    std::uint32_t source_idx = 0U;
    friend bool operator==(const MorphTargetDelta&, const MorphTargetDelta&) = default;
};

/** FDeltaBatchHeader logical fields recorded in the 10-dword codec record. */
struct DeltaBatchHeader {
    std::uint32_t data_offset = 0U;
    std::uint32_t num_elements = 0U;
    bool tangents = false;
    std::int8_t index_bits = 0;
    std::array<std::int8_t, 3> position_bits{};
    std::array<std::int8_t, 3> tangent_z_bits{};
    std::uint32_t index_min = 0U;
    MeshIntVector3 position_min;
    MeshIntVector3 tangent_z_min;
    friend bool operator==(const DeltaBatchHeader&, const DeltaBatchHeader&) = default;
};

/** NumBatchHeaderDwords constant from specification 21.2. */
inline constexpr std::size_t kDeltaBatchHeaderDwords = 10U;
/** NumBatchHeaderDwords * sizeof(uint32_t) = 40 bytes. */
inline constexpr std::size_t kDeltaBatchHeaderBytes = kDeltaBatchHeaderDwords * 4U;

/**
 * Opaque 10-dword FDeltaBatchHeader record.
 *
 * The field order is statically specified, but the bitfield positions inside
 * the 10 dwords are not; decoded logical fields are absent until derived.
 */
struct DeltaBatchHeaderRecord {
    std::array<std::uint32_t, kDeltaBatchHeaderDwords> dwords{};
    friend bool operator==(const DeltaBatchHeaderRecord&, const DeltaBatchHeaderRecord&) = default;
};

/** FMorphTargetLODModel fields and gates. */
struct MorphTargetLODModel {
    std::vector<MorphTargetDelta> vertices;
    bool has_num_vertices = false;
    std::uint32_t num_vertices = 0U;
    bool has_num_base_mesh_verts = false;
    std::uint32_t num_base_mesh_verts = 0U;
    bool has_section_indices = false;
    std::vector<std::uint32_t> section_indices;
    bool generated_by_engine = false;
    FString source_filename;
    std::size_t consumed = 0;
};

/**
 * Decodes FMorphTargetDelta. The pre-TANGENTZDELTA_FORMATCHANGE deprecated
 * packed-normal layout is rejected fail-closed before consuming bytes.
 */
ValueResult<MorphTargetDelta> decode_morph_target_delta(bool swapped,
                                                        std::span<const std::uint8_t> bytes,
                                                        const MeshNativeGates& gates,
                                                        const char* section = "skeletal-mesh");

/**
 * Encodes FMorphTargetDelta for the current layout; legacy packed-normal
 * encoding is rejected fail-closed.
 */
ValueResult<std::vector<std::uint8_t>>
encode_morph_target_delta(bool swapped, const MorphTargetDelta& delta, const MeshNativeGates& gates,
                          const char* section = "skeletal-mesh");

/** Decodes FMorphTargetLODModel with editor section/source-data gates. */
ValueResult<MorphTargetLODModel>
decode_morph_target_lod_model(bool swapped, std::span<const std::uint8_t> bytes,
                              const MeshNativeGates& gates, bool strip_cooked_source_data,
                              bool cooked, const ParseLimits& limits = ParseLimits{},
                              const char* section = "skeletal-mesh");

/** Encodes FMorphTargetLODModel with editor section/source-data gates. */
ValueResult<std::vector<std::uint8_t>>
encode_morph_target_lod_model(bool swapped, const MorphTargetLODModel& model,
                              const MeshNativeGates& gates, bool strip_cooked_source_data,
                              bool cooked, const ParseLimits& limits = ParseLimits{},
                              const char* section = "skeletal-mesh");

/**
 * Decodes the 10-dword (40-byte) FDeltaBatchHeader wire record.
 *
 * The wire record is preserved as opaque dwords because the specification
 * gives the field order and NumBatchHeaderDwords but not the packed bit
 * positions, so logical field decoding is not attempted.
 */
ValueResult<DeltaBatchHeaderRecord>
decode_delta_batch_header_record(bool swapped, std::span<const std::uint8_t> bytes,
                                 const char* section = "skeletal-mesh");

/** Encodes the 10-dword (40-byte) FDeltaBatchHeader wire record verbatim. */
ValueResult<std::vector<std::uint8_t>>
encode_delta_batch_header_record(bool swapped, const DeltaBatchHeaderRecord& record,
                                 const char* section = "skeletal-mesh");

/** Quantizes an FVector3f delta to the packed morph integer range. */
MeshIntVector3 quantize_morph_target_vector(const MeshVector3f& value, float precision) noexcept;

/** Quantizes and packs FMorphTargetDelta batches into logical headers + uint32 stream. */
struct PackedMorphTargetStream {
    std::vector<DeltaBatchHeader> headers;
    std::vector<std::uint32_t> data;
    float position_precision = 0.0F;
    float tangent_z_precision = 0.0F;
};

/**
 * Packs morph deltas into 64-element batches. Requires pre-sorted deltas and
 * records quantized logical header fields; zero deltas are dropped per spec.
 * The returned headers are not serialized; FDeltaBatchHeader wire packing is
 * only preserved by decode/encode_delta_batch_header_record.
 */
PackedMorphTargetStream pack_morph_target_delta_batches(std::span<const MorphTargetDelta> deltas,
                                                        float position_precision,
                                                        float tangent_z_precision, bool tangents);

/** Decodes one packed morph batch using logical header fields (LSB-first bitstream). */
ValueResult<std::vector<MorphTargetDelta>>
decode_morph_target_delta_batch(const DeltaBatchHeader& header, std::span<const std::uint32_t> data,
                                float position_precision, float tangent_z_precision,
                                std::uint32_t local_base, const char* section = "skeletal-mesh");

/** FMeshToMeshVertData old/new cloth layouts. */
struct MeshToMeshVertData {
    MeshVector4d position_barycoords_and_dist;
    MeshVector4d normal_barycoords_and_dist;
    MeshVector4d tangent_barycoords_and_dist;
    std::array<std::uint16_t, 4> source_mesh_vert_indices{};
    bool has_weight = false;
    float weight = 0.0F;
    std::uint32_t padding = 0U;
    std::size_t consumed = 0;
};

/** Decodes FMeshToMeshVertData with WeightFMeshToMeshVertData gate. */
ValueResult<MeshToMeshVertData>
decode_mesh_to_mesh_vert_data(bool swapped, std::span<const std::uint8_t> bytes,
                              const MeshNativeGates& gates, const char* section = "skeletal-mesh");

/** Encodes FMeshToMeshVertData. */
ValueResult<std::vector<std::uint8_t>>
encode_mesh_to_mesh_vert_data(bool swapped, const MeshToMeshVertData& data,
                              const MeshNativeGates& gates, const char* section = "skeletal-mesh");

/** Decoded FSkeletalMeshLODRenderData prefix (bIsLODCookedOut, bInlined). */
struct SkeletalMeshLODRenderDataPrefix {
    bool is_lod_cooked_out = false;
    bool inlined = false;
    std::uint64_t opaque_tail_offset = 0;
    std::uint64_t opaque_tail_size = 0;
    std::size_t consumed = 0;
};

/** Decodes the two generic bool32 fields at the start of FSkeletalMeshLODRenderData. */
ValueResult<SkeletalMeshLODRenderDataPrefix>
decode_skeletal_mesh_lod_render_data_prefix(bool swapped, std::span<const std::uint8_t> bytes,
                                            const char* section = "skeletal-mesh");

/** Encodes the FSkeletalMeshLODRenderData prefix plus preserved opaque tail. */
ValueResult<std::vector<std::uint8_t>> encode_skeletal_mesh_lod_render_data_prefix(
    bool swapped, const SkeletalMeshLODRenderDataPrefix& prefix,
    std::span<const std::uint8_t> opaque_tail, const char* section = "skeletal-mesh");

/** Legacy FClothingAssetData_Legacy: AssetSize + skipped bytes. */
struct ClothingAssetDataLegacy {
    std::uint32_t asset_size = 0U;
    std::uint64_t skipped_offset = 0U;
    std::size_t consumed = 0;
};

/** Decodes legacy clothing asset size and reports skipped payload span. */
ValueResult<ClothingAssetDataLegacy>
decode_clothing_asset_data_legacy(bool swapped, std::span<const std::uint8_t> bytes,
                                  const ParseLimits& limits = ParseLimits{},
                                  const char* section = "skeletal-mesh");

/** Encodes legacy clothing asset size with preserved skipped payload bytes. */
ValueResult<std::vector<std::uint8_t>> encode_clothing_asset_data_legacy(
    bool swapped, const ClothingAssetDataLegacy& data, std::span<const std::uint8_t> skipped_bytes,
    const ParseLimits& limits = ParseLimits{}, const char* section = "skeletal-mesh");

/** Decodes GPU FPositionVertexBuffer metadata (Stride, NumVertices). */
ValueResult<std::pair<std::uint32_t, std::uint32_t>>
decode_position_vertex_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                     const char* section = "skeletal-mesh");

/** Encodes GPU FPositionVertexBuffer metadata. */
ValueResult<std::vector<std::uint8_t>>
encode_position_vertex_buffer_header(bool swapped, std::uint32_t stride, std::uint32_t num_vertices,
                                     const char* section = "skeletal-mesh");

/** Decoded FStaticMeshVertexBuffer metadata. */
struct StaticMeshVertexBufferHeader {
    std::uint32_t num_tex_coords = 0U;
    std::uint32_t num_vertices = 0U;
    bool use_full_precision_uvs = false;
    bool use_high_precision_tangent_basis = false;
    std::size_t consumed = 0;
};

/** Decodes FStaticMeshVertexBuffer header fields. */
ValueResult<StaticMeshVertexBufferHeader>
decode_static_mesh_vertex_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                        const char* section = "skeletal-mesh");

/** Encodes FStaticMeshVertexBuffer header fields. */
ValueResult<std::vector<std::uint8_t>>
encode_static_mesh_vertex_buffer_header(bool swapped, const StaticMeshVertexBufferHeader& header,
                                        const char* section = "skeletal-mesh");

/** Decoded FColorVertexBuffer metadata. */
struct ColorVertexBufferHeader {
    std::int32_t stride = 0;
    std::int32_t num_vertices = 0;
    bool zero_pair = false;
    std::size_t consumed = 0;
};

/** Decodes editor/GPU FColorVertexBuffer metadata (zero-pair or stride/count). */
ValueResult<ColorVertexBufferHeader>
decode_color_vertex_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                  const char* section = "skeletal-mesh");

/** Encodes FColorVertexBuffer metadata. */
ValueResult<std::vector<std::uint8_t>>
encode_color_vertex_buffer_header(bool swapped, const ColorVertexBufferHeader& header,
                                  const char* section = "skeletal-mesh");

/** Decoded FRawStaticIndexBuffer metadata prefix. */
struct RawStaticIndexBufferHeader {
    bool has_b32_bit = false;
    bool b32_bit = false;
    bool has_cooking_expand_flag = false;
    bool should_expand_to_32_bit = false;
    std::size_t consumed = 0;
};

/** Decodes FRawStaticIndexBuffer b32Bit (+ cooking expand flag when cooked). */
ValueResult<RawStaticIndexBufferHeader>
decode_raw_static_index_buffer_header(bool swapped, std::span<const std::uint8_t> bytes,
                                      bool cooking, const char* section = "skeletal-mesh");

/** Encodes FRawStaticIndexBuffer metadata prefix. */
ValueResult<std::vector<std::uint8_t>>
encode_raw_static_index_buffer_header(bool swapped, const RawStaticIndexBufferHeader& header,
                                      bool cooking, const char* section = "skeletal-mesh");

} // namespace libuasset
