// SPDX-License-Identifier: MPL-2.0

#include "assets/skeletal_mesh_native.h"

#include <array>
#include <cstdint>
#include <iostream>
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

void test_reference_skeleton_gates_and_malformed() {
    MeshNativeGates gates;
    ReferenceSkeleton skeleton;
    SkeletalMeshBoneInfo root;
    root.name = NameRef{1, 0};
    root.parent_index = -1;
    root.has_export_name = true;
    root.export_name = FString::from_ascii("Root");
    SkeletalMeshBoneInfo child;
    child.name = NameRef{2, 1};
    child.parent_index = 0;
    child.has_export_name = true;
    child.export_name = FString::empty();
    skeleton.raw_ref_bone_info = {root, child};
    MeshTransform pose;
    pose.translation = MeshVector3d{1.0, 2.0, 3.0};
    pose.rotation = MeshQuat{0.0, 0.0, 0.0, 1.0};
    skeleton.raw_ref_bone_pose = {pose};
    skeleton.has_name_to_index_map = true;
    skeleton.raw_name_to_index_map = {{NameRef{1, 0}, 0}, {NameRef{2, 1}, 1}};
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_reference_skeleton(swapped, skeleton, gates, true);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(swapped, *encoded, gates, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->raw_ref_bone_info == skeleton.raw_ref_bone_info);
            CHECK(decoded->raw_ref_bone_pose == skeleton.raw_ref_bone_pose);
            CHECK(decoded->has_name_to_index_map &&
                  decoded->raw_name_to_index_map == skeleton.raw_name_to_index_map);
            CHECK(decoded->consumed == encoded->size());
        }
    }
    /* Cooking/filtered omits ExportName even when gate is set. */
    MeshNativeGates cooking = gates;
    cooking.cooking_or_filtered = true;
    skeleton.raw_ref_bone_info[0].has_export_name = true;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_reference_skeleton(false, skeleton, cooking, true)) {
        const ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(false, *encoded, cooking, true);
        CHECK(decoded.has_value() && !decoded->raw_ref_bone_info[0].has_export_name);
    }
    /* Exporting names gate false never reads ExportName. */
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_reference_skeleton(false, skeleton, gates, false)) {
        const ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(false, *encoded, gates, false);
        CHECK(decoded.has_value() && !decoded->raw_ref_bone_info[0].has_export_name);
    }
    /* Pre-refactor skips RawNameToIndexMap. */
    MeshNativeGates pre = gates;
    pre.ue4_reference_skeleton_refactor = false;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_reference_skeleton(false, skeleton, pre, true)) {
        const ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(false, *encoded, pre, true);
        CHECK(decoded.has_value() && !decoded->has_name_to_index_map);
    }
    /* LWC/pre-LWC transform widths and round trip. */
    MeshNativeGates old = gates;
    old.lwc = false;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_reference_skeleton(false, skeleton, old, false)) {
        const ValueResult<ReferenceSkeleton> decoded =
            decode_reference_skeleton(false, *encoded, old, false);
        CHECK(decoded.has_value() && decoded->raw_ref_bone_pose[0].translation.x == 1.0);
    }
    /* Truncation, negative count, bad bools. */
    std::vector<std::uint8_t> bad = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
    CHECK(!decode_reference_skeleton(false, bad, gates));
    const std::array<std::uint8_t, 1> one = {0U};
    CHECK(!decode_reference_skeleton(false, one, gates));
}

void test_reference_pose_tail() {
    MeshNativeGates gates;
    ReferencePoseEntry entry;
    entry.pose_name = NameRef{4, 2};
    entry.reference_pose.push_back(MeshTransform{});
    const std::vector<std::uint8_t> source_tail = {0x10U, 0x20U, 0x30U};
    ValueResult<std::vector<std::uint8_t>> encoded =
        encode_reference_pose(false, entry, gates, true, source_tail);
    CHECK(encoded.has_value());
    if (!encoded)
        return;
    ValueResult<ReferencePoseEntry> decoded = decode_reference_pose(false, *encoded, gates, true);
    CHECK(decoded.has_value());
    if (decoded) {
        CHECK(decoded->pose_name == (NameRef{4, 2}));
        CHECK(decoded->reference_pose.size() == 1U);
        CHECK(decoded->consumed + source_tail.size() == encoded->size());
    }
    if (const ValueResult<std::vector<std::uint8_t>> without_tail =
            encode_reference_pose(false, entry, gates, false, {})) {
        const ValueResult<ReferencePoseEntry> decoded_no_tail =
            decode_reference_pose(false, *without_tail, gates, false);
        CHECK(decoded_no_tail.has_value() && decoded_no_tail->consumed == without_tail->size());
    }
}

void test_skin_weight_profile_precision_gates() {
    MeshNativeGates gates;
    gates.anim_unlimited_bone_influences = false;
    gates.ue5main_increased_skin_weight_precision = false;
    SkinWeightProfileEntry entry;
    entry.has_bone_ids = true;
    entry.bone_ids = {1U, 2U};
    entry.bone_weights = {128U};
    entry.num_weights_per_vertex = 2U;
    entry.vertex_index_to_influence_offset = {0U};
    ValueResult<std::vector<std::uint8_t>> encoded =
        encode_skin_weight_profile_entry(false, entry, gates, 2U);
    CHECK(encoded.has_value());
    if (encoded) {
        /* count(4)+2 narrow bone bytes + count(4)+1 weight byte + u32 + count(4)+u32. */
        CHECK(encoded->size() == 23U);
        const ValueResult<SkinWeightProfileEntry> decoded =
            decode_skin_weight_profile_entry(false, *encoded, gates, 2U, true, true);
        CHECK(decoded.has_value() && decoded->bone_ids == entry.bone_ids &&
              decoded->bone_weights == entry.bone_weights);
    }
    /* Narrow bone ids reject values above 255. */
    entry.bone_ids = {300U};
    CHECK(!encode_skin_weight_profile_entry(false, entry, gates, 1U));
    /* Legacy byte-index gate without byte-width gate fails closed. */
    MeshNativeGates mixed = gates;
    mixed.anim_unlimited_bone_influences = false;
    CHECK(decode_skin_weight_profile_entry(false, std::array<std::uint8_t, 25>{0}, mixed, 2U, false,
                                           false)
              .has_value() == false);
    /* Increased precision uses 2-byte weights. */
    MeshNativeGates wide = gates;
    wide.anim_unlimited_bone_influences = true;
    wide.ue5main_increased_skin_weight_precision = true;
    entry = SkinWeightProfileEntry{};
    entry.has_bone_ids = true;
    entry.bone_ids = {1U};
    entry.bone_weights = {50000U};
    if (const ValueResult<std::vector<std::uint8_t>> wide_bytes =
            encode_skin_weight_profile_entry(false, entry, wide, 1U)) {
        const ValueResult<SkinWeightProfileEntry> decoded =
            decode_skin_weight_profile_entry(false, *wide_bytes, wide, 1U, false, false);
        CHECK(decoded.has_value() && decoded->bone_weights == entry.bone_weights);
    }
    /* Profile metadata name list round trip and truncation. */
    const std::vector<NameRef> names = {NameRef{1, 0}, NameRef{2, 0}, NameRef{3, 0}};
    if (const ValueResult<std::vector<std::uint8_t>> encoded_names =
            encode_skin_weight_profile_metadata_names(false, names)) {
        CHECK(!decode_skin_weight_profile_metadata_names(
            false,
            std::span<const std::uint8_t>(*encoded_names).first(encoded_names->size() - 1U)));
    }
}

void test_lod_render_prefix_and_morph_gates() {
    SkeletalMeshLODRenderDataPrefix prefix;
    prefix.is_lod_cooked_out = true;
    prefix.inlined = false;
    const std::vector<std::uint8_t> tail = {0x42U, 0x43U, 0x44U};
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_skeletal_mesh_lod_render_data_prefix(swapped, prefix, tail);
        CHECK(encoded.has_value() && encoded->size() == 11U);
        if (!encoded)
            continue;
        ValueResult<SkeletalMeshLODRenderDataPrefix> decoded =
            decode_skeletal_mesh_lod_render_data_prefix(swapped, *encoded);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->is_lod_cooked_out && !decoded->inlined &&
                  decoded->opaque_tail_size == 3U && decoded->consumed == 8U);
        }
    }
    const std::array<std::uint8_t, 2> short_bytes = {0U, 0U};
    CHECK(!decode_skeletal_mesh_lod_render_data_prefix(false, short_bytes));

    MeshNativeGates gates;
    MorphTargetLODModel model;
    MorphTargetDelta delta;
    delta.position_delta = MeshVector3f{1.0F, 0.0F, 0.0F};
    delta.source_idx = 3U;
    model.vertices = {delta};
    model.num_base_mesh_verts = 4U;
    model.section_indices = {1U};
    model.source_filename = FString::from_ascii("src");
    /* Editor version omits section indices when gate false. */
    MeshNativeGates no_sections = gates;
    no_sections.editor_morph_target_section_indices = false;
    model.has_num_vertices = true;
    model.num_vertices = 9U;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_morph_target_lod_model(false, model, no_sections, true, true)) {
        const ValueResult<MorphTargetLODModel> decoded =
            decode_morph_target_lod_model(false, *encoded, no_sections, true, true);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->has_num_vertices && decoded->num_vertices == 9U);
            CHECK(!decoded->has_section_indices && decoded->section_indices.empty());
            CHECK(decoded->vertices.size() == 1U && decoded->vertices[0].source_idx == 3U);
        }
    }
    /* Truncated delta list fails. */
    CHECK(!decode_morph_target_lod_model(false, std::array<std::uint8_t, 7>{1, 0, 0, 0, 0, 0, 0},
                                         gates, false, false));
    /* NumBaseMeshVerts is a signed int32: negative decode and >INT32_MAX encode fail. */
    {
        MorphTargetLODModel zero_model;
        zero_model.num_base_mesh_verts = 0U;
        zero_model.source_filename = FString::empty();
        const ValueResult<std::vector<std::uint8_t>> zero_encoded =
            encode_morph_target_lod_model(false, zero_model, gates, false, false);
        CHECK(zero_encoded.has_value() && zero_encoded->size() >= 8U);
        if (zero_encoded) {
            for (const bool swapped : {false, true}) {
                const ValueResult<std::vector<std::uint8_t>> encoded =
                    encode_morph_target_lod_model(swapped, zero_model, gates, false, false);
                CHECK(encoded.has_value());
                if (!encoded)
                    continue;
                std::vector<std::uint8_t> negative = *encoded;
                negative[4] = 0xFFU;
                negative[5] = 0xFFU;
                negative[6] = 0xFFU;
                negative[7] = 0xFFU;
                CHECK(!decode_morph_target_lod_model(swapped, negative, gates, false, false));
            }
        }
        MorphTargetLODModel overflow;
        overflow.num_base_mesh_verts = 0x80000000U;
        overflow.source_filename = FString::empty();
        CHECK(!encode_morph_target_lod_model(false, overflow, gates, false, false));
        MorphTargetLODModel max_value;
        max_value.num_base_mesh_verts = 0x7FFFFFFFU;
        max_value.source_filename = FString::empty();
        CHECK(encode_morph_target_lod_model(false, max_value, gates, false, false).has_value());
    }
    /* Legacy packed-normal morph gate fails closed before reading any delta. */
    MeshNativeGates legacy_morph = gates;
    legacy_morph.legacy_morph_target_tangent_format = true;
    MorphTargetLODModel gate_model;
    gate_model.vertices = {delta};
    gate_model.num_base_mesh_verts = 1U;
    gate_model.source_filename = FString::empty();
    if (const ValueResult<std::vector<std::uint8_t>> modern =
            encode_morph_target_lod_model(false, gate_model, gates, false, false)) {
        const ValueResult<MorphTargetLODModel> legacy_decoded =
            decode_morph_target_lod_model(false, *modern, legacy_morph, false, false);
        CHECK(!legacy_decoded.has_value());
        if (!legacy_decoded) {
            CHECK(legacy_decoded.error().category == ErrorCategory::unsupported_operation);
        }
        const ValueResult<std::vector<std::uint8_t>> legacy_encoded =
            encode_morph_target_lod_model(false, gate_model, legacy_morph, false, false);
        CHECK(!legacy_encoded.has_value());
        if (!legacy_encoded) {
            CHECK(legacy_encoded.error().category == ErrorCategory::unsupported_operation);
        }
        /* Zero-vertex models also fail closed on the legacy gate. */
        MorphTargetLODModel empty_model;
        empty_model.num_base_mesh_verts = 0U;
        empty_model.source_filename = FString::empty();
        if (const ValueResult<std::vector<std::uint8_t>> modern_empty =
                encode_morph_target_lod_model(false, empty_model, gates, false, false)) {
            const ValueResult<MorphTargetLODModel> legacy_empty_decoded =
                decode_morph_target_lod_model(false, *modern_empty, legacy_morph, false, false);
            CHECK(!legacy_empty_decoded.has_value());
            if (!legacy_empty_decoded) {
                CHECK(legacy_empty_decoded.error().category ==
                      ErrorCategory::unsupported_operation);
            }
        } else {
            CHECK(false);
        }
        const ValueResult<std::vector<std::uint8_t>> legacy_empty_encoded =
            encode_morph_target_lod_model(false, empty_model, legacy_morph, false, false);
        CHECK(!legacy_empty_encoded.has_value());
        if (!legacy_empty_encoded) {
            CHECK(legacy_empty_encoded.error().category == ErrorCategory::unsupported_operation);
        }
    } else {
        CHECK(false);
    }
    /* Wire header record is exactly 10 dwords and preserves unknown bits. */
    DeltaBatchHeaderRecord record;
    for (std::size_t index = 0U; index < record.dwords.size(); ++index) {
        record.dwords[index] = static_cast<std::uint32_t>(0xFFFFFFF0U + index);
    }
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_delta_batch_header_record(false, record)) {
        CHECK(encoded->size() == 40U);
        const ValueResult<DeltaBatchHeaderRecord> decoded =
            decode_delta_batch_header_record(false, *encoded);
        CHECK(decoded.has_value() && *decoded == record);
        CHECK(!decode_delta_batch_header_record(
            false, std::span<const std::uint8_t>(*encoded).first(39U)));
    } else {
        CHECK(false);
    }
}

} // namespace

int main() {
    test_reference_skeleton_gates_and_malformed();
    test_reference_pose_tail();
    test_skin_weight_profile_precision_gates();
    test_lod_render_prefix_and_morph_gates();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.skeletal_mesh_native_conformance\n";
        return 0;
    }
    return 1;
}
