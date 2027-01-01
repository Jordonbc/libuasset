// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/mesh_native.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (0)

static void put_le32(uint8_t* out, uint32_t value) {
    for (unsigned shift = 0; shift < 32U; shift += 8U) {
        out[shift / 8U] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void test_packed_mip_header(void) {
    uint8_t bytes[28] = {0};
    put_le32(bytes, 0x4B504644U);
    bytes[4] = 1U;
    bytes[5] = 2U;
    bytes[8] = 8U;  /* size_x */
    bytes[10] = 8U; /* size_y */
    bytes[12] = 8U; /* size_z */
    put_le32(bytes + 16, 4U);
    put_le32(bytes + 20, 16U);
    put_le32(bytes + 24, 8U);
    uasset_mesh_packed_mip_header info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 0U;
    CHECK(uasset_mesh_packed_mip_header_decode(0U, bytes, sizeof(bytes), &info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 28U && info.struct_size == sizeof(info));
    CHECK(info.version == 1U && info.mode == 2U && info.size_x == 8U && info.num_bricks == 4U);
    CHECK(uasset_mesh_packed_mip_header_validate(&info, NULL) == UASSET_OK);
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_mesh_packed_mip_header_encode(0U, &info, &encoded, &encoded_size, NULL) ==
          UASSET_OK);
    if (encoded != NULL) {
        CHECK(encoded_size == sizeof(bytes) && memcmp(encoded, bytes, sizeof(bytes)) == 0);
        uasset_buffer_release(encoded);
    }
    CHECK(uasset_mesh_packed_mip_header_decode(0U, bytes, 27U, &info, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    info.version = 9U;
    CHECK(uasset_mesh_packed_mip_header_validate(&info, NULL) == UASSET_ERROR_UNSUPPORTED_VERSION);
}

static void test_section_and_static_structs(void) {
    uint8_t section_bytes[40] = {0};
    put_le32(section_bytes, 7U);
    put_le32(section_bytes + 4, 3U);
    put_le32(section_bytes + 8, 2U);
    put_le32(section_bytes + 12, 1U);
    put_le32(section_bytes + 16, 4U);
    put_le32(section_bytes + 20, 1U);
    put_le32(section_bytes + 24, 0U);
    put_le32(section_bytes + 28, 1U);
    put_le32(section_bytes + 32, 1U);
    uasset_static_mesh_section_info section;
    memset(&section, 0, sizeof(section));
    CHECK(uasset_static_mesh_section_decode(0U, section_bytes, sizeof(section_bytes), 1U, 0U, 0U,
                                            &section, NULL) == UASSET_OK);
    CHECK(section.material_index == 7 && section.first_index == 3U && section.num_triangles == 2U &&
          section.min_vertex_index == 1U && section.max_vertex_index == 4U);
    CHECK(section.enable_collision == 1U && section.cast_shadow == 0U &&
          section.force_opaque == 1U && section.has_force_opaque_field == 1U);
    CHECK(section.visible_in_ray_tracing == 1U && section.consumed == 40U);
    CHECK(uasset_static_mesh_section_decode(0U, section_bytes, 20U, 1U, 0U, 0U, &section, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    uasset_static_mesh_availability_info availability;
    memset(&availability, 0, sizeof(availability));
    availability.struct_size = sizeof(availability);
    availability.depth_only_num_triangles = 12;
    availability.has_depth_only_indices = 1U;
    availability.has_wireframe_indices = 1U;
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_static_mesh_availability_encode(0U, &availability, &encoded, &encoded_size,
                                                 NULL) == UASSET_OK);
    if (encoded != NULL) {
        CHECK(encoded_size == 8U);
        uasset_static_mesh_availability_info decoded;
        memset(&decoded, 0, sizeof(decoded));
        size_t consumed = 0U;
        CHECK(uasset_static_mesh_availability_decode(0U, encoded, encoded_size, &decoded, &consumed,
                                                     NULL) == UASSET_OK);
        CHECK(consumed == 8U && decoded.depth_only_num_triangles == 12 &&
              decoded.has_depth_only_indices == 1U && decoded.has_wireframe_indices == 1U);
        uasset_buffer_release(encoded);
    }

    uint8_t rt_bytes[24] = {0};
    for (unsigned index = 0U; index < 6U; ++index) {
        put_le32(rt_bytes + index * 4U, index + 1U);
    }
    uasset_ray_tracing_geometry_offline_header rt;
    memset(&rt, 0, sizeof(rt));
    size_t consumed = 0U;
    CHECK(uasset_ray_tracing_geometry_offline_header_decode(0U, rt_bytes, sizeof(rt_bytes), &rt,
                                                            &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 24U && rt.offline_bvh_offset == 1U && rt.bvh_node_data_num == 6U);
}

static void test_nanite_and_range_key(void) {
    uint32_t raw = 0U;
    CHECK(uasset_nanite_page_range_key_encode(5U, 123U, 1U, 1U, &raw, NULL) == UASSET_OK);
    CHECK(raw == (5U | (123U << 5U) | 0x40000000U | 0x80000000U));
    uint8_t count = 0U;
    uint32_t start = 0U;
    uint8_t streaming = 0U;
    uint8_t multi = 0U;
    CHECK(uasset_nanite_page_range_key_decode(raw, &count, &start, &streaming, &multi, NULL) ==
          UASSET_OK);
    CHECK(count == 5U && start == 123U && streaming == 1U && multi == 1U);
    CHECK(uasset_nanite_page_range_key_encode(32U, 0U, 0U, 0U, &raw, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_nanite_page_streaming_state state;
    memset(&state, 0, sizeof(state));
    state.struct_size = sizeof(state);
    state.bulk_offset = 100U;
    state.bulk_size = 200U;
    state.page_size = 300U;
    state.dependencies_start = 400U;
    state.dependencies_num = 0x1234U;
    state.max_hierarchy_depth = 0x56U;
    state.flags = 0x78U;
    uint8_t expected[20] = {0};
    put_le32(expected, 100U);
    put_le32(expected + 4, 200U);
    put_le32(expected + 8, 300U);
    put_le32(expected + 12, 400U);
    expected[16] = 0x34U;
    expected[17] = 0x12U;
    expected[18] = 0x56U;
    expected[19] = 0x78U;
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_nanite_page_streaming_state_encode(0U, &state, &encoded, &encoded_size, NULL) ==
          UASSET_OK);
    if (encoded != NULL) {
        CHECK(encoded_size == 20U && memcmp(encoded, expected, 20U) == 0);
        uasset_buffer_release(encoded);
    }
    uasset_nanite_packed_hierarchy_node node;
    memset(&node, 0, sizeof(node));
    CHECK(uasset_nanite_packed_hierarchy_node_decode(0U, (const uint8_t*)expected, 20U, &node,
                                                     NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_skeletal_structs(void) {
    uasset_skeletal_morph_delta delta;
    memset(&delta, 0, sizeof(delta));
    delta.struct_size = sizeof(delta);
    delta.position_delta[0] = 1.0F;
    delta.tangent_z_delta[2] = 1.0F;
    delta.source_idx = 5U;
    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    CHECK(uasset_skeletal_morph_delta_encode(0U, &delta, &encoded, &encoded_size, NULL) ==
          UASSET_OK);
    if (encoded != NULL) {
        CHECK(encoded_size == 28U);
        uasset_skeletal_morph_delta decoded;
        memset(&decoded, 0, sizeof(decoded));
        size_t consumed = 0U;
        CHECK(uasset_skeletal_morph_delta_decode(0U, encoded, encoded_size, &decoded, &consumed,
                                                 NULL) == UASSET_OK);
        CHECK(consumed == 28U && decoded.source_idx == 5U && decoded.position_delta[0] == 1.0F);
        uasset_buffer_release(encoded);
    }
    uint8_t header_bytes[40] = {0};
    for (unsigned index = 0U; index < 10U; ++index) {
        put_le32(header_bytes + index * 4U, 0x11111100U + index);
    }
    uasset_skeletal_delta_batch_header_record record;
    memset(&record, 0, sizeof(record));
    size_t consumed = 0U;
    CHECK(uasset_skeletal_delta_batch_header_record_decode(0U, header_bytes, sizeof(header_bytes),
                                                           &record, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 40U && record.dwords[0] == 0x11111100U && record.dwords[9] == 0x11111109U);
    CHECK(uasset_skeletal_delta_batch_header_record_decode(
              0U, header_bytes, 39U, &record, &consumed, NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uint8_t* record_out = NULL;
    size_t record_out_size = 0U;
    CHECK(uasset_skeletal_delta_batch_header_record_encode(0U, &record, &record_out,
                                                           &record_out_size, NULL) == UASSET_OK);
    if (record_out != NULL) {
        CHECK(record_out_size == sizeof(header_bytes) &&
              memcmp(record_out, header_bytes, sizeof(header_bytes)) == 0);
        uasset_buffer_release(record_out);
    }
    /* Truncated morph delta fails closed. */
    CHECK(uasset_skeletal_morph_delta_decode(0U, header_bytes, 6U, &delta, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    uasset_mesh_to_mesh_vert_data cloth;
    memset(&cloth, 0, sizeof(cloth));
    cloth.struct_size = sizeof(cloth);
    cloth.position_barycoords_and_dist[0] = 1.0;
    cloth.source_mesh_vert_indices[0] = 7U;
    cloth.weight = 0.25F;
    cloth.padding = 0xABCDU;
    CHECK(uasset_mesh_to_mesh_vert_data_encode(0U, &cloth, 1U, &encoded, &encoded_size, NULL) ==
          UASSET_OK);
    if (encoded != NULL) {
        CHECK(encoded_size == 112U);
        uasset_mesh_to_mesh_vert_data decoded;
        memset(&decoded, 0, sizeof(decoded));
        CHECK(uasset_mesh_to_mesh_vert_data_decode(0U, encoded, encoded_size, 1U, &decoded, NULL) ==
              UASSET_OK);
        CHECK(decoded.source_mesh_vert_indices[0] == 7U && decoded.weight == 0.25F &&
              decoded.padding == 0xABCDU && decoded.has_weight == 1U);
        uasset_buffer_release(encoded);
    }
}

int main(void) {
    test_packed_mip_header();
    test_section_and_static_structs();
    test_nanite_and_range_key();
    test_skeletal_structs();
    if (g_failures == 0) {
        printf("[PASS] c.assets.mesh_native_conformance\n");
        return 0;
    }
    return 1;
}
