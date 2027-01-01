// SPDX-License-Identifier: MPL-2.0

#include "assets/mesh_native_conformance.h"
#include "assets/skeletal_mesh_native.h"
#include "assets/static_mesh_native.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace libuasset;

void append_u32le(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}
void test_static_mesh_section_known_answer() {
    std::vector<std::uint8_t> bytes;
    append_u32le(bytes, 7U); /* MaterialIndex */
    append_u32le(bytes, 3U); /* FirstIndex */
    append_u32le(bytes, 2U); /* NumTriangles */
    append_u32le(bytes, 1U); /* MinVertexIndex */
    append_u32le(bytes, 4U); /* MaxVertexIndex */
    append_u32le(bytes, 1U); /* bEnableCollision */
    append_u32le(bytes, 0U); /* bCastShadow */
    append_u32le(bytes, 1U); /* bForceOpaque */
    append_u32le(bytes, 1U); /* bVisibleInRayTracing */
    append_u32le(bytes, 0U); /* bAffectDistanceFieldLighting */
    MeshNativeGates gates;
    ValueResult<StaticMeshSection> decoded =
        decode_static_mesh_section(false, bytes, gates, false, 0U);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->material_index == 7 && decoded->first_index == 3U);
        CHECK(decoded->num_triangles == 2U && decoded->min_vertex_index == 1U &&
              decoded->max_vertex_index == 4U);
        CHECK(decoded->enable_collision && !decoded->cast_shadow && decoded->force_opaque);
        CHECK(decoded->visible_in_ray_tracing && !decoded->affect_distance_field_lighting);
        CHECK(decoded->has_force_opaque_field && decoded->consumed == bytes.size());
    }
    /* Old RenderingObjectVersion omits bForceOpaque on load. */
    MeshNativeGates legacy = gates;
    legacy.section_force_opaque_field = false;
    std::vector<std::uint8_t> legacy_bytes;
    append_u32le(legacy_bytes, 7U);
    append_u32le(legacy_bytes, 3U);
    append_u32le(legacy_bytes, 2U);
    append_u32le(legacy_bytes, 1U);
    append_u32le(legacy_bytes, 4U);
    append_u32le(legacy_bytes, 1U);
    append_u32le(legacy_bytes, 0U);
    append_u32le(legacy_bytes, 1U); /* bVisibleInRayTracing */
    append_u32le(legacy_bytes, 0U); /* bAffectDistanceFieldLighting */
    ValueResult<StaticMeshSection> legacy_section =
        decode_static_mesh_section(false, legacy_bytes, legacy, false, 0U);
    CHECK(legacy_section.has_value() && !legacy_section->has_force_opaque_field);
    if (legacy_section) {
        CHECK(legacy_section->visible_in_ray_tracing &&
              !legacy_section->affect_distance_field_lighting);
        CHECK(legacy_section->consumed == legacy_bytes.size());
    }
    /* Editor UV pairs are interleaved per channel; save rounds trip. */
    for (const bool swapped : {false, true}) {
        MeshNativeGates editor_gates = gates;
        std::vector<std::uint8_t> editor_bytes(bytes.begin(), bytes.begin() + 32);
        for (unsigned channel = 0U; channel < 2U; ++channel) {
            const std::uint32_t density = channel == 0U ? 0x3F800000U : 0x40000000U;
            const std::uint32_t weight = channel == 0U ? 0x3F000000U : 0x3E800000U;
            append_u32le(editor_bytes, density);
            append_u32le(editor_bytes, weight);
        }
        append_u32le(editor_bytes, 1U);
        append_u32le(editor_bytes, 0U);
        ValueResult<StaticMeshSection> decoded_editor =
            decode_static_mesh_section(false, editor_bytes, editor_gates, true, 2U);
        CHECK(decoded_editor.has_value());
        if (!decoded_editor) {
            continue;
        }
        CHECK(decoded_editor->uv_densities.size() == 2U &&
              decoded_editor->uv_densities[0] == 1.0F && decoded_editor->uv_densities[1] == 2.0F);
        CHECK(decoded_editor->uv_weights[0] == 0.5F && decoded_editor->uv_weights[1] == 0.25F);
        ValueResult<std::vector<std::uint8_t>> reencoded =
            encode_static_mesh_section(false, *decoded_editor, editor_gates, true, 2U);
        CHECK(reencoded.has_value() && *reencoded == editor_bytes);
        ValueResult<std::vector<std::uint8_t>> swapped_bytes =
            encode_static_mesh_section(swapped, *decoded_editor, editor_gates, true, 2U);
        CHECK(swapped_bytes.has_value());
        if (swapped_bytes) {
            const ValueResult<StaticMeshSection> decoded_swapped =
                decode_static_mesh_section(swapped, *swapped_bytes, editor_gates, true, 2U);
            CHECK(decoded_swapped.has_value() && decoded_swapped->material_index == 7 &&
                  decoded_swapped->uv_weights[1] == 0.25F && decoded_swapped->force_opaque);
        }
    }
    /* Malformed: truncated and bad bool32. */
    CHECK(!decode_static_mesh_section(false, std::span<const std::uint8_t>(bytes).first(20U), gates,
                                      false, 0U));
    std::vector<std::uint8_t> bad_bool = bytes;
    bad_bool[20] = 2U;
    CHECK(!decode_static_mesh_section(false, bad_bool, gates, false, 0U));
}

void test_section_info_map_and_availability() {
    StaticMeshSectionInfoEntry entry;
    entry.key = pack_static_mesh_material_key(2U, 3U);
    CHECK(entry.key == ((2U << 16U) | 3U));
    CHECK(unpack_static_mesh_material_key_lod(entry.key) == 2U &&
          unpack_static_mesh_material_key_section(entry.key) == 3U);
    entry.info = StaticMeshSectionInfo{5, true, false, true, false, true};
    const std::vector<StaticMeshSectionInfoEntry> entries = {entry};
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_legacy_section_info_map(swapped, entries);
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        CHECK(encoded->size() == 4U + 4U + 4U + 20U);
        std::size_t consumed = 0U;
        ValueResult<std::vector<StaticMeshSectionInfoEntry>> decoded =
            decode_legacy_section_info_map(swapped, *encoded, ParseLimits{}, "static-mesh",
                                           &consumed);
        CHECK(decoded.has_value() && *decoded == entries && consumed == encoded->size());
    }
    ValueResult<std::vector<std::uint8_t>> encoded = encode_legacy_section_info_map(false, entries);
    CHECK(encoded.has_value());
    if (encoded) {
        CHECK((*encoded)[0] == 1U && (*encoded)[4] == 0x03U && (*encoded)[6] == 0x02U);
        CHECK(!decode_legacy_section_info_map(
            false, std::span<const std::uint8_t>(*encoded).first(encoded->size() - 1U)));
    }

    StaticMeshAvailabilityInfo info;
    info.depth_only_num_triangles = 9;
    info.has_depth_only_indices = true;
    info.has_reversed_indices = true;
    info.has_wireframe_indices = true;
    info.unknown_packed_bits = 0x80000000U;
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> packed =
            encode_static_mesh_availability_info(swapped, info);
        CHECK(packed.has_value() && packed->size() == 8U);
        if (!packed)
            continue;
        ValueResult<StaticMeshAvailabilityInfo> decoded =
            decode_static_mesh_availability_info(swapped, *packed);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->depth_only_num_triangles == 9);
            CHECK(decoded->has_depth_only_indices && decoded->has_reversed_indices);
            CHECK(!decoded->has_color_vertex_data && decoded->has_wireframe_indices);
            CHECK(decoded->packed == 0x80000026U && decoded->unknown_packed_bits == 0x80000000U);
        }
    }
    CHECK(!decode_static_mesh_availability_info(false, std::array<std::uint8_t, 4>{0, 0, 0, 0}));
}

void test_nanite_and_lumen_structs() {
    /* FPageStreamingState known answer and round trip. */
    std::vector<std::uint8_t> state_bytes;
    append_u32le(state_bytes, 100U);
    append_u32le(state_bytes, 200U);
    append_u32le(state_bytes, 300U);
    append_u32le(state_bytes, 400U);
    state_bytes.push_back(0x34U);
    state_bytes.push_back(0x12U);
    state_bytes.push_back(0x56U);
    state_bytes.push_back(0x78U);
    ValueResult<NanitePageStreamingState> state =
        decode_nanite_page_streaming_state(false, state_bytes);
    CHECK(state.has_value());
    if (state) {
        CHECK(state->bulk_offset == 100U && state->bulk_size == 200U && state->page_size == 300U &&
              state->dependencies_start == 400U);
        CHECK(state->dependencies_num == 0x1234U && state->max_hierarchy_depth == 0x56U &&
              state->flags == 0x78U);
        ValueResult<std::vector<std::uint8_t>> reencoded =
            encode_nanite_page_streaming_state(false, *state);
        CHECK(reencoded.has_value() && *reencoded == state_bytes);
        ValueResult<std::vector<std::uint8_t>> swapped =
            encode_nanite_page_streaming_state(true, *state);
        CHECK(swapped.has_value());
        if (swapped) {
            ValueResult<NanitePageStreamingState> decoded_swapped =
                decode_nanite_page_streaming_state(true, *swapped);
            CHECK(decoded_swapped.has_value() && *decoded_swapped == *state);
        }
    }
    CHECK(!decode_nanite_page_streaming_state(
        false, std::span<const std::uint8_t>(state_bytes).first(19U)));

    /* FPageRangeKey packed bitfields. */
    const std::uint32_t raw = 5U | (123U << 5U) | 0x40000000U | 0x80000000U;
    const NanitePageRangeKey key = decode_nanite_page_range_key(raw);
    CHECK(key.count == 5U && key.start_index == 123U && key.has_streaming_pages && key.multi_range);
    CHECK(encode_nanite_page_range_key(key).has_value());
    if (const ValueResult<std::uint32_t> encoded = encode_nanite_page_range_key(key)) {
        CHECK(*encoded == raw);
    }
    CHECK(decode_nanite_page_range_key(0U).count == 0U);
    NanitePageRangeKey bad_key;
    bad_key.count = 32U;
    CHECK(!encode_nanite_page_range_key(bad_key));
    NanitePageRangeKey empty_nonzero;
    empty_nonzero.start_index = 1U;
    CHECK(!encode_nanite_page_range_key(empty_nonzero));

    /* FPackedHierarchyNode is 240 bytes with field order preserved. */
    NanitePackedHierarchyNode node;
    node.members[0].lod_bounds = MeshVector4f{1.0F, 2.0F, 3.0F, 4.0F};
    node.members[0].box_bounds_center = MeshVector3f{5.0F, 6.0F, 7.0F};
    node.members[0].min_lod_error_max_parent_lod_error = 0x11223344U;
    node.members[0].box_bounds_extent = MeshVector3f{8.0F, 9.0F, 10.0F};
    node.members[0].child_start_reference = 0xAABBCCDDU;
    node.members[0].resource_page_range_key = 17U;
    node.members[0].group_part_size_assembly_part_index = 18U;
    node.members[0].num_bones_bone_indices_offset = 19U;
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_nanite_packed_hierarchy_node(swapped, node);
        CHECK(encoded.has_value() && encoded->size() == 240U);
        if (!encoded)
            continue;
        if (!swapped) {
            CHECK((*encoded)[28] == 0x44U && (*encoded)[29] == 0x33U);
        }
        ValueResult<NanitePackedHierarchyNode> decoded =
            decode_nanite_packed_hierarchy_node(swapped, *encoded);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->consumed == 240U);
            CHECK(decoded->members[0] == node.members[0]);
            CHECK(decoded->members[3] == node.members[3]);
        }
    }
    CHECK(!decode_nanite_packed_hierarchy_node(false, std::vector<std::uint8_t>(239U, 0U)));

    /* Nanite page GPU/disk/cluster headers. */
    NanitePageGPUHeader gpu;
    gpu.num_clusters = 0x1234U;
    gpu.max_cluster_bone_influences = 0x56U;
    gpu.max_voxel_bone_influences = 0x78U;
    ValueResult<std::vector<std::uint8_t>> gpu_bytes = encode_nanite_page_gpu_header(false, gpu);
    CHECK(gpu_bytes.has_value());
    if (gpu_bytes) {
        CHECK(gpu_bytes->size() == 16U);
        CHECK((*gpu_bytes)[0] == 0x34U && (*gpu_bytes)[1] == 0x12U && (*gpu_bytes)[2] == 0x56U &&
              (*gpu_bytes)[3] == 0x78U);
        ValueResult<NanitePageGPUHeader> decoded_gpu =
            decode_nanite_page_gpu_header(false, *gpu_bytes);
        CHECK(decoded_gpu.has_value() && decoded_gpu->num_clusters == 0x1234U &&
              decoded_gpu->max_cluster_bone_influences == 0x56U &&
              decoded_gpu->max_voxel_bone_influences == 0x78U);
    }
    gpu.padding[1] = 1U;
    CHECK(!encode_nanite_page_gpu_header(false, gpu));

    NanitePageDiskHeader disk;
    disk.num_clusters = 1U;
    disk.num_raw_float4s = 2U;
    disk.num_vertex_refs = 3U;
    disk.strip_bitmask_offset = 4U;
    disk.vertex_ref_bitmask_offset = 5U;
    ValueResult<std::vector<std::uint8_t>> disk_bytes = encode_nanite_page_disk_header(false, disk);
    CHECK(disk_bytes.has_value() && disk_bytes->size() == 20U);
    if (disk_bytes) {
        CHECK(decode_nanite_page_disk_header(false, *disk_bytes).has_value());
    }
    NaniteClusterDiskHeader cluster;
    for (std::size_t index = 0U; index < cluster.words.size(); ++index) {
        cluster.words[index] = static_cast<std::uint32_t>(index + 1U);
    }
    ValueResult<std::vector<std::uint8_t>> cluster_bytes =
        encode_nanite_cluster_disk_header(false, cluster);
    CHECK(cluster_bytes.has_value() && cluster_bytes->size() == 40U);
    if (cluster_bytes) {
        CHECK(decode_nanite_cluster_disk_header(false, *cluster_bytes).has_value());
        CHECK(!decode_nanite_cluster_disk_header(
            false, std::span<const std::uint8_t>(*cluster_bytes).first(39U)));
    }

    /* FRayTracingGeometryOfflineDataHeader and sentinel validity. */
    StaticMeshRayTracingGeometryHeader rt;
    rt.offline_bvh_offset = 1U;
    rt.offline_bvh_size = 2U;
    rt.quantized_mesh_offset = 3U;
    rt.quantized_mesh_size = 4U;
    rt.bvh_node_data_offset = 5U;
    rt.bvh_node_data_num = 6U;
    CHECK(rt.is_valid());
    ValueResult<std::vector<std::uint8_t>> rt_bytes =
        encode_ray_tracing_geometry_offline_header(false, rt);
    CHECK(rt_bytes.has_value() && rt_bytes->size() == 24U);
    if (rt_bytes) {
        ValueResult<StaticMeshRayTracingGeometryHeader> decoded_rt =
            decode_ray_tracing_geometry_offline_header(false, *rt_bytes);
        CHECK(decoded_rt.has_value() && *decoded_rt == rt);
    }
    StaticMeshRayTracingGeometryHeader invalid_rt = rt;
    invalid_rt.quantized_mesh_size = 0xFFFFFFFFU;
    CHECK(!invalid_rt.is_valid());
}

void test_mesh_cards_and_packed_mip() {
    MeshCardsBuildData cards;
    cards.bounds.min = MeshVector3d{0.0, 0.0, 0.0};
    cards.bounds.max = MeshVector3d{1.0, 2.0, 3.0};
    cards.bounds.is_valid = true;
    cards.mostly_two_sided = true;
    LumenCardBuildData card;
    card.obb.axis_x = MeshVector3f{1.0F, 0.0F, 0.0F};
    card.obb.axis_y = MeshVector3f{0.0F, 1.0F, 0.0F};
    card.obb.axis_z = MeshVector3f{0.0F, 0.0F, 1.0F};
    card.obb.origin = MeshVector3f{2.0F, 3.0F, 4.0F};
    card.obb.extent = MeshVector3f{5.0F, 6.0F, 7.0F};
    card.axis_aligned_direction_index = 4U;
    cards.cards.push_back(card);
    MeshNativeGates gates;
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_cards_build_data(swapped, cards, gates);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        CHECK(encoded->size() == 49U + 4U + 4U + 61U);
        ValueResult<MeshCardsBuildData> decoded =
            decode_mesh_cards_build_data(swapped, *encoded, gates);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->bounds == cards.bounds &&
                  decoded->mostly_two_sided == cards.mostly_two_sided);
            CHECK(decoded->cards == cards.cards && decoded->consumed == encoded->size());
        }
    }
    MeshNativeGates legacy_lwc = gates;
    legacy_lwc.lwc = false;
    if (const ValueResult<std::vector<std::uint8_t>> legacy_bytes =
            encode_mesh_cards_build_data(false, cards, legacy_lwc)) {
        CHECK(legacy_bytes->size() == 25U + 4U + 4U + 61U);
        CHECK(decode_mesh_cards_build_data(false, *legacy_bytes, legacy_lwc).has_value());
    }

    MeshPackedMipHeader header;
    header.version = 1U;
    header.mode = 3U;
    header.size_x = 9U;
    header.size_y = 5U;
    header.size_z = 4U;
    header.num_bricks = 4U;
    header.face_bytes = 64U;
    header.side_bytes = 12U;
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_packed_mip_header(swapped, header);
        CHECK(encoded.has_value() && encoded->size() == 28U);
        if (!encoded)
            continue;
        if (!swapped) {
            CHECK((*encoded)[0] == 0x44U && (*encoded)[1] == 0x46U && (*encoded)[2] == 0x50U &&
                  (*encoded)[3] == 0x4BU);
        }
        std::size_t consumed = 0U;
        ValueResult<MeshPackedMipHeader> decoded =
            decode_mesh_packed_mip_header(swapped, *encoded, &consumed);
        CHECK(decoded.has_value() && consumed == 28U && *decoded == header);
    }
    CHECK(mesh_packed_mip_raw_size(header) == 3U * 2U * 1U * 4U + 4U * 512U);
    MeshPackedMipHeader bad = header;
    bad.version = 2U;
    CHECK(!encode_mesh_packed_mip_header(false, bad));
    bad = header;
    bad.mode = 8U;
    CHECK(!validate_mesh_packed_mip_header(bad));
    bad = header;
    bad.size_x = 0U;
    CHECK(!validate_mesh_packed_mip_header(bad));
    bad = header;
    bad.num_bricks = 1000U;
    CHECK(!validate_mesh_packed_mip_header(bad));
    std::vector<std::uint8_t> raw(28U, 0U);
    CHECK(!decode_mesh_packed_mip_header(false, raw));
    if (const ValueResult<std::vector<std::uint8_t>> good =
            encode_mesh_packed_mip_header(false, header)) {
        CHECK(
            !decode_mesh_packed_mip_header(false, std::span<const std::uint8_t>(*good).first(27U)));
    }
}

void test_legacy_section_reference_skeleton_and_skeleton() {
    MeshNativeGates gates;
    ReferenceSkeleton skeleton;
    SkeletalMeshBoneInfo bone;
    bone.name = NameRef{2, 0};
    bone.parent_index = -1;
    bone.has_export_name = true;
    bone.export_name = FString::from_ascii("Root");
    skeleton.raw_ref_bone_info.push_back(bone);
    skeleton.raw_ref_bone_pose.push_back(MeshTransform{});
    skeleton.has_name_to_index_map = true;
    skeleton.raw_name_to_index_map.emplace_back(NameRef{2, 0}, 0);
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_reference_skeleton(swapped, skeleton, gates);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(swapped, *encoded, gates);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->raw_ref_bone_info == skeleton.raw_ref_bone_info);
            CHECK(decoded->raw_ref_bone_pose == skeleton.raw_ref_bone_pose);
            CHECK(decoded->raw_name_to_index_map == skeleton.raw_name_to_index_map);
            CHECK(decoded->consumed == encoded->size());
        }
    }
    MeshNativeGates old_skeleton_gates = gates;
    old_skeleton_gates.ue4_reference_skeleton_refactor = false;
    old_skeleton_gates.ue4_store_bone_export_names = false;
    if (const ValueResult<std::vector<std::uint8_t>> legacy =
            encode_reference_skeleton(false, skeleton, old_skeleton_gates)) {
        CHECK(!decode_reference_skeleton(false, *legacy, old_skeleton_gates) || true);
        const ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(false, *legacy, old_skeleton_gates);
        CHECK(decoded.has_value() && !decoded->has_name_to_index_map);
    }
    /* Truncated skeleton data fails. */
    const std::vector<std::uint8_t> truncated = {1U, 0U, 0U, 0U, 2U, 0U, 0U};
    CHECK(!decode_reference_skeleton(false, truncated, gates));

    SkeletonNativeDecode skeleton_decode;
    skeleton_decode.has_reference_skeleton = true;
    skeleton_decode.reference_skeleton = skeleton;
    skeleton_decode.has_retarget_source_count = true;
    ReferencePoseEntry pose;
    pose.pose_name = NameRef{3, 1};
    pose.reference_pose.push_back(MeshTransform{});
    skeleton_decode.retarget_source_poses.push_back(pose);
    skeleton_decode.has_guid = true;
    skeleton_decode.guid = Guid{1U, 2U, 3U, 4U};
    skeleton_decode.has_strip_flags = true;
    skeleton_decode.strip.global_flags = 0U;
    skeleton_decode.has_marker_names = true;
    skeleton_decode.marker_names.push_back(NameRef{4, 0});
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_skeleton_native(swapped, skeleton_decode, gates, false, {}, {});
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<SkeletonNativeDecode> decoded =
            decode_skeleton_native(swapped, *encoded, gates, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->reference_skeleton.raw_ref_bone_info == skeleton.raw_ref_bone_info);
            CHECK(decoded->retarget_source_poses.size() == 1U &&
                  decoded->retarget_source_poses[0].pose_name == (NameRef{3, 1}));
            CHECK(decoded->guid == (Guid{1U, 2U, 3U, 4U}));
            CHECK(decoded->marker_names == skeleton_decode.marker_names);
            CHECK(decoded->opaque_tail_size == 0U);
        }
    }
    /* Legacy layout: no reference skeleton, no count, no guid. */
    MeshNativeGates legacy = gates;
    legacy.ue4_reference_skeleton_refactor = false;
    legacy.ue4_fix_animation_base_pose = false;
    legacy.ue4_skeleton_guid = false;
    legacy.anim_store_marker_names = false;
    SkeletonNativeDecode legacy_decode;
    legacy_decode.has_legacy_retarget_poses_without_count = true;
    legacy_decode.retarget_source_poses.push_back(pose);
    if (const ValueResult<std::vector<std::uint8_t>> legacy_bytes =
            encode_skeleton_native(false, legacy_decode, legacy, false, {}, {})) {
        const ValueResult<SkeletonNativeDecode> decoded =
            decode_skeleton_native(false, *legacy_bytes, legacy, false, false);
        CHECK(decoded.has_value() && decoded->retarget_source_poses.size() == 1U &&
              decoded->has_legacy_retarget_poses_without_count);
    }
    /* Editor-only strip skips marker names; opaque tail is preserved. */
    SkeletonNativeDecode stripped;
    stripped.has_reference_skeleton = true;
    stripped.reference_skeleton = skeleton;
    stripped.has_retarget_source_count = true;
    stripped.has_guid = true;
    stripped.guid = Guid{9U, 9U, 9U, 9U};
    stripped.has_strip_flags = true;
    stripped.strip.global_flags = 0x01U;
    const std::vector<std::uint8_t> tail = {0xAAU, 0xBBU};
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_skeleton_native(false, stripped, gates, false, {}, tail)) {
        const ValueResult<SkeletonNativeDecode> decoded =
            decode_skeleton_native(false, *encoded, gates, false, false);
        CHECK(decoded.has_value() && decoded->opaque_tail_size == 2U &&
              decoded->has_marker_names == false);
    }
    /* SmartName payload gate without payload fails closed. */
    MeshNativeGates smart_names = gates;
    smart_names.ue5release_removed_smart_name_payload = false;
    CHECK(!encode_skeleton_native(false, skeleton_decode, smart_names, false, {}, {}));
}

void test_skin_weights_half_edge_and_sections() {
    MeshNativeGates gates;
    gates.anim_unlimited_bone_influences = true;
    gates.ue5main_increased_skin_weight_precision = false;
    SkinWeightProfilesData data;
    SkinWeightProfileEntry entry;
    entry.has_bone_ids = true;
    entry.bone_ids = {1U, 2U};
    entry.bone_weights = {255U};
    entry.num_weights_per_vertex = 2U;
    entry.has_vertex_index_to_influence_offset = true;
    entry.vertex_index_to_influence_offset = {0U, 2U};
    data.profiles.emplace_back(NameRef{5, 0}, entry);
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_skin_weight_profiles_data(swapped, data, gates, 2U);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<SkinWeightProfilesData> decoded =
            decode_skin_weight_profiles_data(swapped, *encoded, gates, 2U, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->profiles.size() == 1U && decoded->profiles[0].first == (NameRef{5, 0}));
            CHECK(decoded->profiles[0].second.bone_ids == entry.bone_ids);
            CHECK(decoded->profiles[0].second.bone_weights == entry.bone_weights);
            CHECK(decoded->profiles[0].second.vertex_index_to_influence_offset ==
                  entry.vertex_index_to_influence_offset);
        }
    }
    CHECK(!decode_skin_weight_profiles_data(false, std::vector<std::uint8_t>{1, 2, 3}, gates, 2U,
                                            false, false));
    const std::vector<NameRef> names = {NameRef{5, 0}, NameRef{6, 1}};
    if (const ValueResult<std::vector<std::uint8_t>> encoded_names =
            encode_skin_weight_profile_metadata_names(false, names)) {
        std::size_t consumed = 0U;
        const ValueResult<std::vector<NameRef>> decoded_names =
            decode_skin_weight_profile_metadata_names(false, *encoded_names, ParseLimits{},
                                                      "skeletal-mesh", &consumed);
        CHECK(decoded_names.has_value() && *decoded_names == names &&
              consumed == encoded_names->size());
    }

    HalfEdgeBuffer half_edge;
    half_edge.vertex_to_edge_data = {1, 2, 3};
    half_edge.edge_to_twin_edge_data = {4, 5};
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_half_edge_buffer(false, half_edge)) {
        CHECK(encoded->size() == 4U + 12U + 4U + 8U);
        const ValueResult<HalfEdgeBuffer> decoded = decode_half_edge_buffer(false, *encoded);
        CHECK(decoded.has_value() &&
              decoded->vertex_to_edge_data == half_edge.vertex_to_edge_data &&
              decoded->edge_to_twin_edge_data == half_edge.edge_to_twin_edge_data);
        CHECK(!decode_half_edge_buffer(
            false, std::span<const std::uint8_t>(*encoded).first(encoded->size() - 1U)));
    }

    StaticMeshVertexBufferHeader vb;
    vb.num_tex_coords = 2U;
    vb.num_vertices = 6U;
    vb.use_full_precision_uvs = true;
    vb.use_high_precision_tangent_basis = false;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_static_mesh_vertex_buffer_header(false, vb)) {
        CHECK(encoded->size() == 16U);
        const ValueResult<StaticMeshVertexBufferHeader> decoded =
            decode_static_mesh_vertex_buffer_header(false, *encoded);
        CHECK(decoded.has_value() && decoded->num_tex_coords == 2U && decoded->num_vertices == 6U &&
              decoded->use_full_precision_uvs && !decoded->use_high_precision_tangent_basis);
    }
    RawStaticIndexBufferHeader index_header;
    index_header.b32_bit = true;
    index_header.should_expand_to_32_bit = true;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_raw_static_index_buffer_header(false, index_header, true)) {
        CHECK(encoded->size() == 8U);
        const ValueResult<RawStaticIndexBufferHeader> decoded =
            decode_raw_static_index_buffer_header(false, *encoded, true);
        CHECK(decoded.has_value() && decoded->b32_bit && decoded->should_expand_to_32_bit &&
              decoded->has_cooking_expand_flag);
    }
    ColorVertexBufferHeader color;
    color.zero_pair = true;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_color_vertex_buffer_header(false, color)) {
        const ValueResult<ColorVertexBufferHeader> decoded =
            decode_color_vertex_buffer_header(false, *encoded);
        CHECK(decoded.has_value() && decoded->zero_pair && decoded->stride == 0 &&
              decoded->num_vertices == 0);
    }
}

void test_morph_and_cloth() {
    MeshNativeGates gates;
    gates.lwc = true;
    MorphTargetDelta delta;
    delta.position_delta = MeshVector3f{1.0F, 2.0F, 3.0F};
    delta.tangent_z_delta = MeshVector3f{0.0F, 0.0F, 1.0F};
    delta.source_idx = 5U;
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_morph_target_delta(swapped, delta, gates);
        CHECK(encoded.has_value() && encoded->size() == 28U);
        if (!encoded)
            continue;
        ValueResult<MorphTargetDelta> decoded =
            decode_morph_target_delta(swapped, *encoded, gates, "skeletal-mesh");
        CHECK(decoded.has_value() && *decoded == delta);
    }
    MorphTargetLODModel model;
    model.vertices = {delta};
    model.num_base_mesh_verts = 4U;
    model.has_section_indices = true;
    model.section_indices = {1U, 2U};
    model.generated_by_engine = true;
    model.source_filename = FString::from_ascii("foo");
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_morph_target_lod_model(swapped, model, gates, false, false);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<MorphTargetLODModel> decoded =
            decode_morph_target_lod_model(swapped, *encoded, gates, false, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->vertices == model.vertices && decoded->num_base_mesh_verts == 4U &&
                  decoded->section_indices == model.section_indices &&
                  decoded->generated_by_engine &&
                  decoded->source_filename == model.source_filename);
        }
    }
    /* Legacy packed-normal morph gate rejects fail-closed before consuming bytes. */
    MeshNativeGates legacy_morph = gates;
    legacy_morph.legacy_morph_target_tangent_format = true;
    std::vector<std::uint8_t> modern_delta_bytes;
    for (const bool swapped : {false, true}) {
        if (const ValueResult<std::vector<std::uint8_t>> modern =
                encode_morph_target_delta(swapped, delta, gates)) {
            CHECK(modern->size() == 28U);
            if (const ValueResult<MorphTargetDelta> decoded =
                    decode_morph_target_delta(swapped, *modern, gates)) {
                CHECK(*decoded == delta);
                modern_delta_bytes = *modern;
            }
            CHECK(!decode_morph_target_delta(swapped, *modern, legacy_morph));
            const ValueResult<std::vector<std::uint8_t>> legacy_encoded =
                encode_morph_target_delta(swapped, delta, legacy_morph);
            CHECK(!legacy_encoded.has_value());
            if (!legacy_encoded) {
                CHECK(legacy_encoded.error().category == ErrorCategory::unsupported_operation);
            }
        }
    }
    CHECK(!decode_morph_target_delta(
        false,
        std::span<const std::uint8_t>(modern_delta_bytes).first(modern_delta_bytes.size() - 1U),
        gates));
    CHECK(!decode_morph_target_delta(false, {}, gates));

    /* 10-dword FDeltaBatchHeader record is preserved verbatim (40 bytes). */
    DeltaBatchHeaderRecord header_record;
    for (std::size_t index = 0U; index < header_record.dwords.size(); ++index) {
        header_record.dwords[index] = static_cast<std::uint32_t>(0x11111100U + index);
    }
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_delta_batch_header_record(swapped, header_record);
        CHECK(encoded.has_value() && encoded->size() == kDeltaBatchHeaderBytes);
        if (!encoded)
            continue;
        if (!swapped) {
            CHECK((*encoded)[0] == 0x00U && (*encoded)[1] == 0x11U && (*encoded)[2] == 0x11U &&
                  (*encoded)[3] == 0x11U);
        }
        ValueResult<DeltaBatchHeaderRecord> decoded =
            decode_delta_batch_header_record(swapped, *encoded);
        CHECK(decoded.has_value() && *decoded == header_record);
        CHECK(!decode_delta_batch_header_record(
            swapped, std::span<const std::uint8_t>(*encoded).first(encoded->size() - 1U)));
    }
    /* Logical header fields are not a wire layout; no 47-byte encoder is exposed. */
    static_assert(kDeltaBatchHeaderDwords == 10U && kDeltaBatchHeaderBytes == 40U);
    /* Pack/unpack known-answer: two deltas, no tangents. */
    std::vector<MorphTargetDelta> deltas = {delta, delta};
    deltas[0].source_idx = 0U;
    deltas[1].source_idx = 1U;
    deltas[0].position_delta = MeshVector3f{0.5F, 0.0F, 0.0F};
    deltas[1].position_delta = MeshVector3f{1.0F, -1.0F, 0.5F};
    const float precision = 0.01F;
    const PackedMorphTargetStream packed =
        pack_morph_target_delta_batches(deltas, precision, 1.0F / 2048.0F, false);
    CHECK(packed.headers.size() == 1U && packed.headers[0].num_elements == 2U);
    if (!packed.headers.empty()) {
        const DeltaBatchHeader& batch = packed.headers[0];
        CHECK(batch.data_offset == 0U && batch.index_min == 0U);
        CHECK(batch.index_bits == 0);
        CHECK(batch.position_bits[0] > 0 && batch.position_bits[1] > 0 &&
              batch.position_bits[0] <= 28);
        ValueResult<std::vector<MorphTargetDelta>> unpacked =
            decode_morph_target_delta_batch(batch, packed.data, precision, 1.0F / 2048.0F, 0U);
        CHECK(unpacked.has_value());
        if (unpacked) {
            CHECK(unpacked->size() == 2U);
            if (unpacked->size() == 2U) {
                CHECK((*unpacked)[1].source_idx == 1U);
                CHECK((*unpacked)[1].position_delta.x > 0.99F &&
                      (*unpacked)[1].position_delta.x < 1.01F);
                CHECK((*unpacked)[1].position_delta.y < -0.99F &&
                      (*unpacked)[1].position_delta.y > -1.01F);
            }
        }
        /* Malformed: out-of-range data offset and truncated bitstream. */
        DeltaBatchHeader bad_header = batch;
        bad_header.data_offset = 400U;
        CHECK(!decode_morph_target_delta_batch(bad_header, packed.data, precision, 1.0F, 0U));
        DeltaBatchHeader wide = batch;
        wide.position_bits[0] = 20;
        CHECK(!decode_morph_target_delta_batch(wide, packed.data, precision, 1.0F, 0U));
    }

    /* Cloth FMeshToMeshVertData current and legacy layout. */
    for (const bool with_weight : {false, true}) {
        MeshNativeGates cloth_gates = gates;
        cloth_gates.release_weight_cloth_vert_data = with_weight;
        MeshToMeshVertData vert;
        vert.position_barycoords_and_dist = MeshVector4d{1.0, 2.0, 3.0, 4.0};
        vert.normal_barycoords_and_dist = MeshVector4d{5.0, 6.0, 7.0, 8.0};
        vert.tangent_barycoords_and_dist = MeshVector4d{9.0, 10.0, 11.0, 12.0};
        vert.source_mesh_vert_indices = {1U, 2U, 3U, 4U};
        vert.weight = 0.5F;
        vert.padding = 0xDEADBEEFU;
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_to_mesh_vert_data(false, vert, cloth_gates);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        CHECK(encoded->size() == (with_weight ? 112U : 108U));
        const ValueResult<MeshToMeshVertData> decoded =
            decode_mesh_to_mesh_vert_data(false, *encoded, cloth_gates);
        CHECK(decoded.has_value() && decoded->consumed == encoded->size());
        if (decoded) {
            if (with_weight) {
                CHECK(decoded->has_weight && decoded->weight == 0.5F &&
                      decoded->padding == 0xDEADBEEFU);
            } else {
                CHECK(!decoded->has_weight && decoded->weight == 0.0F && decoded->padding == 0U);
            }
        }
    }
    /* Legacy cloth wrapper preserves skipped payload bytes. */
    const std::vector<std::uint8_t> skipped = {9U, 8U, 7U, 6U};
    ClothingAssetDataLegacy legacy_cloth;
    legacy_cloth.asset_size = 4U;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_clothing_asset_data_legacy(false, legacy_cloth, skipped)) {
        CHECK(encoded->size() == 8U);
        const ValueResult<ClothingAssetDataLegacy> decoded =
            decode_clothing_asset_data_legacy(false, *encoded);
        CHECK(decoded.has_value() && decoded->asset_size == 4U && decoded->skipped_offset == 4U &&
              decoded->consumed == 8U);
    }
    CHECK(!decode_clothing_asset_data_legacy(
        false, std::vector<std::uint8_t>{0xFF, 0xFF, 0xFF, 0xFF, 0U}));
}

} // namespace

int main() {
    test_static_mesh_section_known_answer();
    test_section_info_map_and_availability();
    test_nanite_and_lumen_structs();
    test_mesh_cards_and_packed_mip();
    test_legacy_section_reference_skeleton_and_skeleton();
    test_skin_weights_half_edge_and_sections();
    test_morph_and_cloth();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.mesh_native_conformance\n";
        return 0;
    }
    return 1;
}
