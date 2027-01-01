// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_asset_part_b.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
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

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void putf(std::vector<std::uint8_t>& out, float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(out, bits);
}

void put64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void put_fstring_ascii(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::strlen(text);
    if (length == 0U) {
        put32(out, 0U);
        return;
    }
    put32(out, static_cast<std::uint32_t>(length + 1U));
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

std::vector<std::uint8_t> minimal_bulk(std::uint32_t flags, std::int32_t elements,
                                       std::int32_t size, std::int64_t offset) {
    std::vector<std::uint8_t> out;
    put32(out, flags);
    put32(out, static_cast<std::uint32_t>(elements));
    put32(out, static_cast<std::uint32_t>(size));
    put64(out, static_cast<std::uint64_t>(offset));
    return out;
}

void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void expect_classified(const char* path, std::uint32_t section, uasset_plugin_part_b_kind kind) {
    uasset_plugin_part_b_class_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify(path, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.section == section);
    CHECK(info.kind == static_cast<std::uint32_t>(kind));
}

void test_classification(void) {
    expect_classified("/Script/RigVM.RigVM", 23, UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/RigVM.RigVMLink", 23, UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("/Script/GeometryCache.GeometryCacheTrack", 23,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("/Script/GeometryCache.GeometryCacheTrackStreamable", 23,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("/Script/HairStrands.GroomCache", 23,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("/Script/ApexDestruction.DestructibleMesh", 23,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("/Script/USDCore.UsdAssetCache2", 23,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/ComputeFramework.ComputeGraph", 23,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/InstancedActors.InstancedActorsManager", 23,
                      UASSET_PLUGIN_PART_B_KIND_STRUCTURED_ARCHIVE);
    expect_classified("/Script/GoogleARCore.GoogleARCoreAugmentedImageDatabase", 23,
                      UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC);
    expect_classified("/Script/FusionPatch.FusionPatch", 23,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/ReplicationGraph.ReplicationGraph", 23,
                      UASSET_PLUGIN_PART_B_KIND_REGISTRY_ONLY);
    expect_classified("/Script/CommonUI.CommonTextBlock", 23,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/DisplayCluster.DisplayClusterScreenComponent", 23,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/MovieScene.MovieSceneCinePrestreamingSection", 24,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/MovieRenderPipeline.MovieGraphQuickRenderModeSettings", 24,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/CustomizableObject.CustomizableObject", 25,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/CustomizableObject.ModelStreamableData", 25,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/CustomizableObject.CustomizableObjectInstance", 25,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/CustomizableObject.CustomizableObjectNodeMaterial", 25,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/CustomizableObject.CustomizableObjectNodeAnyEditorNode", 25,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/TextureGraph.TG_Node", 26,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/TextureGraph.TG_Expression", 26,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/TextureGraph.FTG_Material", 26,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);

    expect_classified("/Script/ScriptPlugin.ScriptBlueprintGeneratedClass", 27,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);

    expect_classified("/Script/ControlRig.RigHierarchy", 29,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/ControlRig.FRigCompactTransform", 29,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("/Script/ControlRig.RigHierarchyController", 29,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/ControlRig.ControlRigBlueprintGeneratedClass", 29,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/ControlRig.ControlRigTestData", 29,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/ControlRig.AnimGraphNode_ControlRig", 29,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/IKRig.IKRigDefinition", 30,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/IKRig.PinBoneOp", 30, UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("IKRigDefinition", 30, UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("UIKRigDefinition", 30, UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/OptimusCore.OptimusDeformer", 31,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/OptimusCore.OptimusComputeGraph", 31,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/MLDeformer.MLDeformerMorphModel", 32,
                      UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE);
    expect_classified("/Script/MLDeformer.NearestNeighborModel", 32,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);

    expect_classified("/Script/LiveLink.LiveLinkComponentController", 33,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/LiveLink.LiveLinkUAssetRecording", 33,
                      UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC);
    expect_classified("/Script/LiveLink.FLiveLinkHubBulkData", 33,
                      UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC);

    expect_classified("/Script/AnimationWarping.RootMotionModifier_Warp", 34,
                      UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP);
    expect_classified("/Script/ACLPlugin.AnimationCompressionLibraryDatabase", 34,
                      UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC);

    expect_classified("/Script/GeneSplicer.GenePoolAsset", 35,
                      UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC);
    expect_classified("/Script/RigLogic.DNAAsset", 35, UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC);

    expect_classified("/Script/PoseSearch.PoseSearchDatabase", 36,
                      UASSET_PLUGIN_PART_B_KIND_STRUCTURED_ARCHIVE);
    expect_classified("/Script/PoseSearch.SearchIndex", 36,
                      UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD);
    expect_classified("PoseSearchDatabase", 36, UASSET_PLUGIN_PART_B_KIND_STRUCTURED_ARCHIVE);

    uasset_plugin_part_b_class_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify("/Script/Unknown.Thing", &info, nullptr) == UASSET_OK);
    CHECK(info.section == 0U && info.kind == UASSET_PLUGIN_PART_B_KIND_UNKNOWN &&
          info.capabilities == UASSET_PLUGIN_PART_B_CAP_NONE);

    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_plugin_part_b_classify("/Script/RigVM.RigVMLink", &info, nullptr) == UASSET_OK);
    CHECK(info.codec == UASSET_PLUGIN_PART_B_CODEC_RIGVM_LINK && info.has_executable_codec == 1U &&
          info.has_opaque_block == 0U);
    CHECK(uasset_plugin_part_b_classify("/Script/RigVM.RigVM", &info, nullptr) == UASSET_OK);
    CHECK(info.has_executable_codec == 0U && info.has_opaque_block == 1U);
    CHECK(uasset_plugin_part_b_classify("/Script/ACLPlugin.AnimationCompressionLibraryDatabase",
                                        &info, nullptr) == UASSET_OK);
    CHECK(info.has_external_codec == 1U &&
          info.codec == UASSET_PLUGIN_PART_B_CODEC_ACL_DATABASE_FRAMING);
    CHECK(uasset_plugin_part_b_classify(nullptr, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_part_b_classify("/Script/RigVM.RigVMLink", nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_rigvm_link(void) {
    std::vector<std::uint8_t> wire;
    put_fstring_ascii(wire, "Source.Pin");
    put32(wire, 0U); // empty target path
    uasset_plugin_part_b_rigvm_link link;
    std::memset(&link, 0, sizeof(link));
    CHECK(uasset_plugin_part_b_rigvm_link_decode(0U, wire.data(), wire.size(), &link, nullptr) ==
          UASSET_OK);
    CHECK(link.struct_size == sizeof(link) && link.consumed == wire.size());
    CHECK(link.source_pin_path.length == 10U &&
          std::memcmp(link.source_pin_path.data, "Source.Pin", 10U) == 0);
    CHECK(link.target_pin_path.length == 0U);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_rigvm_link_encode(0U, &link, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_rigvm_link_release(&link);
    uasset_plugin_part_b_rigvm_link_release(&link);
    uasset_plugin_part_b_rigvm_link_release(nullptr);

    // Truncated string and missing trailing bytes fail closed.
    std::vector<std::uint8_t> truncated(wire.begin(), wire.begin() + 5U);
    CHECK(uasset_plugin_part_b_rigvm_link_decode(0U, truncated.data(), truncated.size(), &link,
                                                 nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> missing_target;
    put_fstring_ascii(missing_target, "OnlyOne");
    CHECK(uasset_plugin_part_b_rigvm_link_decode(0U, missing_target.data(), missing_target.size(),
                                                 &link,
                                                 nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    // Validate helper uses the same codec.
    size_t consumed = 0U;
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVMLink", 0U, 0U, wire.data(), wire.size(),
                                        &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == wire.size());
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVMLink", 0U, 0U, truncated.data(),
                                        truncated.size(), &consumed,
                                        nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVM", 0U, 0U, wire.data(), wire.size(),
                                        &consumed, nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_plugin_part_b_validate("/Script/Unknown.Thing", 0U, 0U, wire.data(), wire.size(),
                                        &consumed, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_plugin_part_b_validate("/Script/RigVM.RigVMLink", 0U, 0x80000000U, wire.data(),
                                        wire.size(), &consumed,
                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

void test_geometry_track(void) {
    std::vector<std::uint8_t> wire;
    put32(wire, 1U);
    for (unsigned i = 0; i < 16U; ++i) {
        putf(wire, static_cast<float>(i));
    }
    put32(wire, 2U);
    putf(wire, 0.25F);
    putf(wire, 0.75F);
    put32(wire, 3U);

    uasset_plugin_part_b_geometry_track track;
    std::memset(&track, 0, sizeof(track));
    CHECK(uasset_plugin_part_b_geometry_track_decode(0U, wire.data(), wire.size(), &track,
                                                     nullptr) == UASSET_OK);
    CHECK(track.matrix_sample_count == 1U && track.matrix_sample_time_count == 2U &&
          track.material_count == 3U && track.consumed == wire.size());
    CHECK(track.matrix_samples[15] == 15.0F && track.matrix_sample_times[1] == 0.75F);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_geometry_track_encode(0U, &track, &encoded, &encoded_size,
                                                     nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_geometry_track_release(&track);
    uasset_plugin_part_b_geometry_track_release(nullptr);

    std::vector<std::uint8_t> truncated(wire.begin(), wire.end() - 4U);
    CHECK(uasset_plugin_part_b_geometry_track_decode(0U, truncated.data(), truncated.size(), &track,
                                                     nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> negative;
    put32(negative, 0xFFFFFFFFU);
    CHECK(uasset_plugin_part_b_geometry_track_decode(0U, negative.data(), negative.size(), &track,
                                                     nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<std::uint8_t> huge;
    put32(huge, 1000000U);
    CHECK(uasset_plugin_part_b_geometry_track_decode(0U, huge.data(), huge.size(), &track,
                                                     nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_streamable_track(void) {
    std::vector<std::uint8_t> wire;
    put32(wire, 1U);
    append(wire, minimal_bulk(0x400U, 2, 5, 128));
    put32(wire, 7U);
    putf(wire, 0.5F);
    putf(wire, 1.5F);
    put32(wire, 1U); // samples
    putf(wire, 2.5F);
    for (unsigned i = 0; i < 6U; ++i) {
        putf(wire, static_cast<float>(i + 1U));
    }
    put32(wire, 11U);
    put32(wire, 12U);
    put32(wire, 1U); // visibility
    putf(wire, -1.0F);
    putf(wire, 4.0F);
    put32(wire, 1U);

    uasset_plugin_part_b_geometry_track_streamable track;
    std::memset(&track, 0, sizeof(track));
    CHECK(uasset_plugin_part_b_geometry_track_streamable_decode(0U, wire.data(), wire.size(),
                                                                &track, nullptr) == UASSET_OK);
    CHECK(track.chunk_count == 1U && track.sample_count == 1U &&
          track.visibility_sample_count == 1U && track.consumed == wire.size());
    CHECK(track.chunks[0].data_size == 7 && track.chunks[0].first_frame == 0.5F &&
          track.chunks[0].last_frame == 1.5F && track.chunks[0].bulk.flags == 0x400U &&
          track.chunks[0].bulk.element_count == 2 && track.chunks[0].bulk.size_on_disk == 5 &&
          track.chunks[0].bulk.offset == 128);
    CHECK(track.samples[0].sample_time == 2.5F && track.samples[0].bounding_box[5] == 6.0F &&
          track.samples[0].num_vertices == 11 && track.samples[0].num_indices == 12);
    CHECK(track.visibility_samples[0].range_min == -1.0F &&
          track.visibility_samples[0].range_max == 4.0F &&
          track.visibility_samples[0].visible == 1U);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_geometry_track_streamable_encode(0U, &track, &encoded, &encoded_size,
                                                                nullptr) == UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_geometry_track_streamable_release(&track);
    uasset_plugin_part_b_geometry_track_streamable_release(nullptr);

    // Truncated bulk metadata and invalid bool32.
    std::vector<std::uint8_t> truncated(wire.begin(), wire.begin() + 6U);
    CHECK(uasset_plugin_part_b_geometry_track_streamable_decode(
              0U, truncated.data(), truncated.size(), &track, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_groom_cache(void) {
    std::vector<std::uint8_t> wire;
    put32(wire, 1U);
    put32(wire, 16U);
    put32(wire, 3U);
    append(wire, minimal_bulk(0x400U, 1, 16, 64));

    uasset_plugin_part_b_groom_cache cache;
    std::memset(&cache, 0, sizeof(cache));
    CHECK(uasset_plugin_part_b_groom_cache_decode(0U, wire.data(), wire.size(), &cache, nullptr) ==
          UASSET_OK);
    CHECK(cache.chunk_count == 1U && cache.consumed == wire.size());
    CHECK(cache.chunks[0].data_size == 16 && cache.chunks[0].frame_index == 3 &&
          cache.chunks[0].bulk.size_on_disk == 16 && cache.chunks[0].bulk.offset == 64);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_groom_cache_encode(0U, &cache, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    CHECK(encoded_size == wire.size() && std::memcmp(encoded, wire.data(), wire.size()) == 0);
    uasset_buffer_release(encoded);
    uasset_plugin_part_b_groom_cache_release(&cache);
    uasset_plugin_part_b_groom_cache_release(nullptr);

    std::vector<std::uint8_t> negative;
    put32(negative, 0xFFFFFFFFU);
    CHECK(uasset_plugin_part_b_groom_cache_decode(0U, negative.data(), negative.size(), &cache,
                                                  nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_destructible(void) {
    std::vector<std::uint8_t> load_wire;
    put32(load_wire, 8U);
    load_wire.insert(load_wire.end(), {'N', 'O', '_', 'A', 'P', 'E', 'X', '\0'});
    put32(load_wire, 3U);
    load_wire.insert(load_wire.end(), {0x11U, 0x22U, 0x33U});
    put32(load_wire, 2U);
    load_wire.insert(load_wire.end(), {0x44U, 0x55U});
    load_wire.push_back(0x99U); // trailing unrelated byte

    uasset_plugin_part_b_destructible_mesh mesh;
    std::memset(&mesh, 0, sizeof(mesh));
    CHECK(uasset_plugin_part_b_destructible_mesh_decode(0U, 1U, load_wire.data(), load_wire.size(),
                                                        &mesh, nullptr) == UASSET_OK);
    CHECK(mesh.name_blob.size == 8U && mesh.name_blob.offset == 4U);
    CHECK(mesh.asset_blob.size == 3U && mesh.asset_blob.offset == 16U);
    CHECK(mesh.has_collision_blob == 1U && mesh.collision_blob.size == 2U &&
          mesh.collision_blob.offset == 23U);
    CHECK(mesh.consumed == 25U);

    // Without the collision gate only two blobs are consumed.
    std::memset(&mesh, 0, sizeof(mesh));
    CHECK(uasset_plugin_part_b_destructible_mesh_decode(0U, 0U, load_wire.data(), load_wire.size(),
                                                        &mesh, nullptr) == UASSET_OK);
    CHECK(mesh.has_collision_blob == 0U && mesh.consumed == 19U);

    std::uint8_t* canonical = nullptr;
    std::size_t canonical_size = 0U;
    CHECK(uasset_plugin_part_b_destructible_mesh_encode_save(0U, 1U, &canonical, &canonical_size,
                                                             nullptr) == UASSET_OK);
    CHECK(canonical_size == 20U);
    std::vector<std::uint8_t> canonical_bytes(canonical, canonical + canonical_size);
    uasset_buffer_release(canonical);
    CHECK(canonical_bytes[0] == 8U && canonical_bytes[4] == 'N' && canonical_bytes[11] == 0U);
    std::memset(&mesh, 0, sizeof(mesh));
    CHECK(uasset_plugin_part_b_destructible_mesh_decode(
              0U, 1U, canonical_bytes.data(), canonical_bytes.size(), &mesh, nullptr) == UASSET_OK);
    CHECK(mesh.name_blob.size == 8U && mesh.asset_blob.size == 0U &&
          mesh.collision_blob.size == 0U && mesh.consumed == canonical_bytes.size());

    std::vector<std::uint8_t> truncated(load_wire.begin(), load_wire.begin() + 6U);
    CHECK(uasset_plugin_part_b_destructible_mesh_decode(0U, 1U, truncated.data(), truncated.size(),
                                                        &mesh, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    // Fracture settings blob wrapper round-trip.
    uasset_plugin_part_b_blob_range range;
    std::memset(&range, 0, sizeof(range));
    size_t consumed = 0U;
    std::vector<std::uint8_t> fracture;
    put32(fracture, 3U);
    fracture.insert(fracture.end(), {1U, 2U, 3U});
    CHECK(uasset_plugin_part_b_destructible_fracture_settings_decode(
              0U, fracture.data(), fracture.size(), &range, &consumed, nullptr) == UASSET_OK);
    CHECK(range.size == 3U && range.offset == 4U && consumed == fracture.size());
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    const std::uint8_t raw[] = {1U, 2U, 3U};
    CHECK(uasset_plugin_part_b_destructible_fracture_settings_encode(
              0U, raw, sizeof(raw), &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == fracture.size() &&
          std::memcmp(encoded, fracture.data(), fracture.size()) == 0);
    uasset_buffer_release(encoded);
}

void test_control_rig_helpers(void) {
    // Compact transform state coverage: 0, 1 (single scale), 2 (vector scale),
    // 3 (rotation only), and 11 (position + rotation + scale).
    for (unsigned state : {0U, 1U, 2U, 3U, 11U}) {
        uasset_plugin_part_b_compact_transform transform;
        std::memset(&transform, 0, sizeof(transform));
        transform.struct_size = sizeof(transform);
        transform.state = static_cast<uint8_t>(state);
        transform.has_position = state >= 6U ? 1U : 0U;
        const unsigned remainder = state % 6U;
        transform.has_rotation = remainder >= 3U ? 1U : 0U;
        transform.single_scale_x = (remainder % 3U) == 1U ? 1U : 0U;
        transform.has_scale = (remainder % 3U) != 0U ? 1U : 0U;
        transform.position[0] = 1.0F;
        transform.position[1] = 2.0F;
        transform.position[2] = 3.0F;
        transform.rotation[0] = 0.0F;
        transform.rotation[1] = 0.0F;
        transform.rotation[2] = 0.0F;
        transform.rotation[3] = 1.0F;
        if (transform.has_scale != 0U) {
            transform.scale[0] = 2.0F;
            transform.scale[1] = transform.single_scale_x ? 2.0F : 3.0F;
            transform.scale[2] = transform.single_scale_x ? 2.0F : 4.0F;
        } else {
            transform.scale[0] = 1.0F;
            transform.scale[1] = 1.0F;
            transform.scale[2] = 1.0F;
        }
        std::uint8_t* encoded = nullptr;
        std::size_t encoded_size = 0U;
        CHECK(uasset_plugin_part_b_control_rig_compact_transform_encode(
                  0U, 1U, &transform, &encoded, &encoded_size, nullptr) == UASSET_OK);
        uasset_plugin_part_b_compact_transform decoded;
        std::memset(&decoded, 0, sizeof(decoded));
        CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode(
                  0U, 1U, 0U, encoded, encoded_size, &decoded, nullptr) == UASSET_OK);
        CHECK(decoded.state == state && decoded.consumed == encoded_size &&
              decoded.has_position == transform.has_position &&
              decoded.has_rotation == transform.has_rotation &&
              decoded.has_scale == transform.has_scale &&
              decoded.single_scale_x == transform.single_scale_x);
        if (transform.has_scale != 0U) {
            CHECK(decoded.scale[0] == transform.scale[0] &&
                  decoded.scale[1] == transform.scale[1] && decoded.scale[2] == transform.scale[2]);
        } else {
            CHECK(decoded.scale[0] == 1.0F && decoded.scale[1] == 1.0F && decoded.scale[2] == 1.0F);
        }
        if (state == 0U) {
            CHECK(encoded_size == 1U && encoded[0] == 0U);
        }
        if (state == 1U) {
            CHECK(encoded_size == 5U && encoded[0] == 1U);
        }
        if (state == 11U) {
            CHECK(encoded_size == 1U + 12U + 16U + 12U);
        }
        uasset_buffer_release(encoded);
    }

    // Non-compact store forces state 12 plus the full FTransform (81 bytes current).
    uasset_plugin_part_b_compact_transform transform;
    std::memset(&transform, 0, sizeof(transform));
    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_encode(
              0U, 0U, &transform, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == 81U && encoded[0] == 12U);
    uasset_plugin_part_b_compact_transform full;
    std::memset(&full, 0, sizeof(full));
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode(
              0U, 1U, 0U, encoded, encoded_size, &full, nullptr) == UASSET_OK);
    CHECK(full.state == 12U && full.full_transform == 1U && full.consumed == 81U);
    std::memset(&full, 0, sizeof(full));
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode(
              0U, 1U, 1U, encoded + 1U, encoded_size - 1U, &full, nullptr) == UASSET_OK);
    CHECK(full.state == 12U && full.full_transform == 1U && full.consumed == 80U);
    uasset_buffer_release(encoded);
    const std::uint8_t state13[] = {13U};
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode(
              0U, 1U, 0U, state13, sizeof(state13), &transform, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_plugin_part_b_control_rig_compact_transform_decode(
              0U, 1U, 0U, nullptr, 0U, &transform, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);

    // Limit enabled.
    const std::uint8_t limit_wire[] = {1U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    uasset_plugin_part_b_control_limit_enabled limit;
    std::memset(&limit, 0, sizeof(limit));
    CHECK(uasset_plugin_part_b_control_rig_limit_enabled_decode(0U, limit_wire, sizeof(limit_wire),
                                                                &limit, nullptr) == UASSET_OK);
    CHECK(limit.minimum == 1U && limit.maximum == 0U && limit.consumed == 8U);
    const std::uint8_t bad_bool[] = {2U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
    CHECK(uasset_plugin_part_b_control_rig_limit_enabled_decode(
              0U, bad_bool, sizeof(bad_bool), &limit, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);

    // Hierarchy settings nine-field record (36 bytes).
    uasset_plugin_part_b_control_rig_hierarchy_settings settings;
    std::memset(&settings, 0, sizeof(settings));
    settings.struct_size = sizeof(settings);
    settings.control_rig_version = 42;
    settings.is_serializing_to_package = 1U;
    settings.use_compressed_archive = 1U;
    settings.store_compact_transforms = 1U;
    settings.serialize_local_transform = 1U;
    settings.serialize_global_transform = 0U;
    settings.serialize_initial_transform = 1U;
    settings.serialize_current_transform = 0U;
    settings.serialization_phase = 1;
    CHECK(uasset_plugin_part_b_control_rig_hierarchy_settings_encode(
              0U, &settings, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == 36U);
    uasset_plugin_part_b_control_rig_hierarchy_settings decoded_settings;
    std::memset(&decoded_settings, 0, sizeof(decoded_settings));
    CHECK(uasset_plugin_part_b_control_rig_hierarchy_settings_decode(
              0U, encoded, encoded_size, &decoded_settings, nullptr) == UASSET_OK);
    CHECK(decoded_settings.control_rig_version == 42 &&
          decoded_settings.is_serializing_to_package == 1U &&
          decoded_settings.store_compact_transforms == 1U &&
          decoded_settings.serialize_initial_transform == 1U &&
          decoded_settings.serialize_current_transform == 0U &&
          decoded_settings.serialization_phase == 1 && decoded_settings.consumed == 36U);
    CHECK(uasset_plugin_part_b_control_rig_hierarchy_settings_decode(0U, encoded, encoded_size - 1U,
                                                                     &decoded_settings, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_buffer_release(encoded);

    // Metadata header Name + int32 type with opaque payload boundary.
    std::vector<std::uint8_t> metadata;
    put32(metadata, 7U);
    put32(metadata, 2U);
    put32(metadata, 5U);
    metadata.insert(metadata.end(), {0xAAU, 0xBBU, 0xCCU, 0xDDU});
    uasset_plugin_part_b_control_rig_metadata_header header;
    std::memset(&header, 0, sizeof(header));
    CHECK(uasset_plugin_part_b_control_rig_metadata_header_decode(
              0U, metadata.data(), metadata.size(), &header, nullptr) == UASSET_OK);
    CHECK(header.name.index == 7 && header.name.number == 2 && header.type == 5 &&
          header.consumed == 12U && header.opaque_offset == 12U && header.opaque_size == 4U);
    CHECK(uasset_plugin_part_b_control_rig_metadata_header_encode(
              0U, &header, &encoded, &encoded_size, nullptr) == UASSET_OK);
    CHECK(encoded_size == 12U && std::memcmp(encoded, metadata.data(), 12U) == 0);
    uasset_buffer_release(encoded);
    CHECK(uasset_plugin_part_b_control_rig_metadata_header_decode(
              0U, metadata.data(), 11U, &header, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

} // namespace

int main() {
    test_classification();
    test_rigvm_link();
    test_geometry_track();
    test_streamable_track();
    test_groom_cache();
    test_destructible();
    test_control_rig_helpers();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.plugin_asset_serializers_part_b\n";
        return 0;
    }
    std::cerr << GFailures << " plugin Part B check(s) failed\n";
    return 1;
}
