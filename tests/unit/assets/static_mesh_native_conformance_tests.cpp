// SPDX-License-Identifier: MPL-2.0

#include "assets/static_mesh_native.h"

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

void test_lod_prefix_round_trip_and_gates() {
    MeshNativeGates gates;
    StaticMeshLODResourcesPrefix prefix;
    prefix.strip.global_flags = 0x04U;
    prefix.strip.class_flags = 0x01U;
    StaticMeshSection section;
    section.material_index = 2;
    section.first_index = 0U;
    section.num_triangles = 12U;
    section.min_vertex_index = 0U;
    section.max_vertex_index = 8U;
    section.enable_collision = true;
    section.cast_shadow = true;
    section.force_opaque = false;
    section.visible_in_ray_tracing = true;
    section.affect_distance_field_lighting = true;
    prefix.sections.push_back(section);
    prefix.source_mesh_bounds.origin = MeshVector3d{1.0, 2.0, 3.0};
    prefix.source_mesh_bounds.box_extent = MeshVector3d{4.0, 5.0, 6.0};
    prefix.source_mesh_bounds.sphere_radius = 7.0;
    prefix.max_deviation = 0.25F;
    prefix.is_lod_cooked_out = true;
    prefix.inlined = false;
    const std::vector<std::uint8_t> tail = {0x11U, 0x22U, 0x33U};
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_static_mesh_lod_resources_prefix(swapped, prefix, gates, false, 0U, false, tail);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<StaticMeshLODResourcesPrefix> decoded =
            decode_static_mesh_lod_resources_prefix(swapped, *encoded, gates, false, 0U, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->strip.global_flags == 0x04U && decoded->strip.class_flags == 0x01U);
            CHECK(decoded->sections.size() == 1U && decoded->sections[0].material_index == 2 &&
                  decoded->sections[0].num_triangles == 12U);
            CHECK(decoded->source_mesh_bounds.sphere_radius == 7.0 &&
                  decoded->max_deviation == 0.25F);
            CHECK(decoded->is_lod_cooked_out && !decoded->inlined);
            CHECK(decoded->opaque_tail_size == tail.size());
            CHECK(decoded->consumed + decoded->opaque_tail_size == encoded->size());
        }
    }
    /* Invalid UTF/count and truncated sections fail closed. */
    const std::array<std::uint8_t, 3> tiny = {0U, 0U, 1U};
    CHECK(!decode_static_mesh_lod_resources_prefix(false, tiny, gates, false, 0U, false));
    CHECK(!encode_static_mesh_lod_resources_prefix(false, prefix, gates, false, 0U, true, tail));
    /* Legacy LWC layout uses 28-byte bounds. */
    MeshNativeGates pre_lwc = gates;
    pre_lwc.lwc = false;
    if (const ValueResult<std::vector<std::uint8_t>> legacy =
            encode_static_mesh_lod_resources_prefix(false, prefix, pre_lwc, false, 0U, false, {})) {
        const ValueResult<StaticMeshLODResourcesPrefix> decoded =
            decode_static_mesh_lod_resources_prefix(false, *legacy, pre_lwc, false, 0U, false);
        CHECK(decoded.has_value() && decoded->source_mesh_bounds.origin.x > 0.99 &&
              decoded->source_mesh_bounds.origin.x < 1.01);
    }
}

void test_mesh_description_bulk_wrapper_gates() {
    MeshNativeGates gates;
    MeshDescriptionBulkDataInfo info;
    info.ue_version = 522;
    info.licensee_ue_version = 0;
    info.custom_versions.set(Guid{1U, 2U, 3U, 4U}, 9);
    info.bulk_data_updated = true;
    info.has_editor_bulk = true;
    info.editor_bulk.flags = editor_bulk_flags::kStoredInPackageTrailer;
    info.editor_bulk.payload_size = 16;
    info.has_guid = true;
    info.guid = Guid{0xAAU, 0xBBU, 0xCCU, 0xDDU};
    info.guid_is_hash = true;
    const std::vector<std::uint8_t> tail = {0xDEU, 0xADU};
    for (const bool swapped : {false, true}) {
        ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_description_bulk_data(swapped, info, gates, tail);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;
        ValueResult<MeshDescriptionBulkDataInfo> decoded =
            decode_mesh_description_bulk_data(swapped, *encoded, gates, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->ue_version == 522 && decoded->licensee_ue_version == 0);
            CHECK(decoded->custom_versions.size() == 1U &&
                  decoded->custom_versions.version(Guid{1U, 2U, 3U, 4U}) == 9);
            CHECK(decoded->bulk_data_updated && !decoded->legacy_virtualized_branch);
            CHECK(decoded->has_editor_bulk &&
                  decoded->editor_bulk.flags == editor_bulk_flags::kStoredInPackageTrailer &&
                  decoded->editor_bulk.payload_size == 16);
            CHECK(decoded->has_guid && decoded->guid == info.guid);
            CHECK(decoded->has_guid_is_hash && decoded->guid_is_hash);
            CHECK(decoded->opaque_tail_size == tail.size());
        }
    }
    /* Inline payload bytes are refused fail-closed. */
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_description_bulk_data(false, info, gates, {})) {
        CHECK(!decode_mesh_description_bulk_data(false, *encoded, gates, true));
    }
    /* Old Editor guid gate omits FGuid; Enterprise hash gate omits bool. */
    MeshNativeGates legacy = gates;
    legacy.mesh_description_bulk_data_guid = false;
    legacy.mesh_description_guid_is_hash = false;
    info.has_guid = false;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_description_bulk_data(false, info, legacy, {})) {
        const ValueResult<MeshDescriptionBulkDataInfo> decoded =
            decode_mesh_description_bulk_data(false, *encoded, legacy, false);
        CHECK(decoded.has_value() && !decoded->has_guid && !decoded->has_guid_is_hash);
    }
    info.has_guid = true;
    /* Legacy virtualized branch with generic FByteBulkData record. */
    MeshNativeGates old_bulk = gates;
    old_bulk.legacy_virtualized_bulk_guid_branch = true;
    old_bulk.mesh_description_legacy_virtualization = true;
    old_bulk.mesh_description_bulk_data_guid = true;
    old_bulk.mesh_description_guid_is_hash = true;
    MeshDescriptionBulkDataInfo legacy_info;
    legacy_info.ue_version = 500;
    legacy_info.has_legacy_bulk = true;
    legacy_info.legacy_bulk.placement = BulkPlacement::end_of_package;
    legacy_info.legacy_bulk.flags = 0U;
    legacy_info.legacy_bulk.size_on_disk = 0;
    legacy_info.legacy_bulk.offset = 0;
    legacy_info.serialized_old_data_types = true;
    legacy_info.has_guid = true;
    legacy_info.guid = Guid{5U, 6U, 7U, 8U};
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_description_bulk_data(false, legacy_info, old_bulk, {})) {
        const ValueResult<MeshDescriptionBulkDataInfo> decoded =
            decode_mesh_description_bulk_data(false, *encoded, old_bulk, false);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->legacy_virtualized_branch && decoded->legacy_temp_bulk);
            CHECK(decoded->has_legacy_bulk && decoded->serialized_old_data_types);
            CHECK(decoded->has_guid && decoded->guid == legacy_info.guid);
        }
    }
    /* Mid branch uses editor bulk with legacy unique-guid gate. */
    MeshNativeGates mid_bulk = gates;
    mid_bulk.legacy_virtualized_bulk_guid_branch = true;
    mid_bulk.mesh_description_legacy_virtualization = false;
    if (const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_mesh_description_bulk_data(false, info, mid_bulk, {})) {
        const ValueResult<MeshDescriptionBulkDataInfo> decoded =
            decode_mesh_description_bulk_data(false, *encoded, mid_bulk, false);
        CHECK(decoded.has_value() && decoded->legacy_virtualized_branch &&
              !decoded->legacy_temp_bulk && decoded->has_editor_bulk);
    }
    CHECK(!decode_mesh_description_bulk_data(false, std::array<std::uint8_t, 4>{0, 0, 0, 0}, gates,
                                             false));
}

} // namespace

int main() {
    test_lod_prefix_round_trip_and_gates();
    test_mesh_description_bulk_wrapper_gates();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.assets.static_mesh_native_conformance\n";
        return 0;
    }
    return 1;
}
