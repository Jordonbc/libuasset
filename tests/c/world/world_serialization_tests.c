// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_serialization.h>

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static int GFailures;

static void append_u32(uint8_t* out, size_t* size, uint32_t value, int swapped) {
    for (uint32_t index = 0U; index < 4U; ++index) {
        const uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out[(*size)++] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static void append_i32(uint8_t* out, size_t* size, int32_t value, int swapped) {
    append_u32(out, size, (uint32_t)value, swapped);
}

static void append_f32(uint8_t* out, size_t* size, float value, int swapped) {
    uint32_t bits = 0U;
    memcpy(&bits, &value, sizeof(bits));
    append_u32(out, size, bits, swapped);
}

static void append_name(uint8_t* out, size_t* size, int32_t index, int32_t number, int swapped) {
    append_i32(out, size, index, swapped);
    append_i32(out, size, number, swapped);
}

static void check_vector(const uint8_t* encoded, size_t encoded_size, const uint8_t* expected,
                         size_t expected_size, int line) {
    CHECK(encoded != NULL && encoded_size == expected_size);
    if (encoded == NULL || encoded_size != expected_size) {
        return;
    }
    for (size_t index = 0U; index < expected_size; ++index) {
        if (encoded[index] != expected[index]) {
            fprintf(stderr, "line %d: first byte difference at %zu: encoded=%02x expected=%02x\n",
                    line, index, encoded[index], expected[index]);
            break;
        }
    }
    CHECK(memcmp(encoded, expected, expected_size) == 0);
}

static void test_composition_tiles_full_vector(void) {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const uint8_t layer_ansi[] = {'L', 'a', 'y', 'e', 'r'};
        const uint8_t parent_ansi[] = {'P', 'a', 'r', 'e', 'n', 't'};
        uasset_fstring_view view;
        memset(&view, 0, sizeof view);
        view.form = UASSET_FSTRING_ANSI;
        view.units = sizeof layer_ansi;
        view.ansi = layer_ansi;
        uasset_fstring_value* layer = NULL;
        CHECK(uasset_fstring_create(&view, &layer, NULL) == UASSET_OK);
        view.units = sizeof parent_ansi;
        view.ansi = parent_ansi;
        uasset_fstring_value* parent = NULL;
        CHECK(uasset_fstring_create(&view, &parent, NULL) == UASSET_OK);

        const uasset_world_tile_lod_info lod = {
            sizeof(uasset_world_tile_lod_info), 21, 0.25F, -1.5F, 22, 23};
        const uasset_name_ref lod_names[2] = {{4, 0}, {5, 1}};
        uasset_world_tile_info_data info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        info.position_x = 12;
        info.position_y = -5;
        info.position_z = 3;
        const float bounds[6] = {1.0F, 2.0F, 3.0F, 4.0F, 5.0F, 6.0F};
        for (unsigned index = 0U; index < 6U; ++index) {
            info.bounds[index] = bounds[index];
        }
        info.layer_reserved0 = 7;
        info.layer_reserved1_x = 8;
        info.layer_reserved1_y = 9;
        info.layer_streaming_distance = 10;
        info.z_order = 11;
        info.layer_distance_streaming_enabled = 1U;
        info.hide_in_tile_view = 1U;
        info.has_3d_position = 1U;
        info.lod_count = 1U;
        uasset_world_composition_tile_desc tile;
        memset(&tile, 0, sizeof tile);
        tile.struct_size = sizeof tile;
        tile.package_name = (uasset_name_ref){1, 0};
        tile.info = info;
        tile.layer_name = layer;
        tile.parent_name = parent;
        tile.lods = &lod;
        tile.lod_count = 1U;
        tile.lod_names = lod_names;
        tile.lod_name_count = 2U;

        uint8_t expected[256];
        size_t expected_size = 0U;
        append_name(expected, &expected_size, 1, 0, swapped);
        append_i32(expected, &expected_size, 12, swapped);
        append_i32(expected, &expected_size, -5, swapped);
        append_i32(expected, &expected_size, 3, swapped);
        for (unsigned index = 0U; index < 6U; ++index) {
            append_f32(expected, &expected_size, bounds[index], swapped);
        }
        append_i32(expected, &expected_size, 6, swapped);
        memcpy(expected + expected_size, layer_ansi, sizeof layer_ansi);
        expected_size += sizeof layer_ansi;
        expected[expected_size++] = 0U;
        append_i32(expected, &expected_size, 7, swapped);
        append_i32(expected, &expected_size, 8, swapped);
        append_i32(expected, &expected_size, 9, swapped);
        append_i32(expected, &expected_size, 10, swapped);
        append_i32(expected, &expected_size, 1, swapped);
        append_i32(expected, &expected_size, 1, swapped);
        append_i32(expected, &expected_size, 7, swapped);
        memcpy(expected + expected_size, parent_ansi, sizeof parent_ansi);
        expected_size += sizeof parent_ansi;
        expected[expected_size++] = 0U;
        append_i32(expected, &expected_size, 1, swapped);
        append_i32(expected, &expected_size, 21, swapped);

        append_f32(expected, &expected_size, 0.25F, swapped);
        append_f32(expected, &expected_size, -1.5F, swapped);
        append_i32(expected, &expected_size, 22, swapped);
        append_i32(expected, &expected_size, 23, swapped);
        append_i32(expected, &expected_size, 11, swapped);
        append_i32(expected, &expected_size, 2, swapped);
        append_name(expected, &expected_size, 4, 0, swapped);
        append_name(expected, &expected_size, 5, 1, swapped);

        uint8_t* encoded = NULL;
        size_t encoded_size = 0U;
        CHECK(uasset_world_composition_tile_encode((uint8_t)swapped, 3U, tile.package_name,
                                                   &tile.info, layer, parent, &lod, 1U, lod_names,
                                                   2U, &encoded, &encoded_size, NULL) == UASSET_OK);
        check_vector(encoded, encoded_size, expected, expected_size, __LINE__);
        uasset_buffer_release(encoded);
        uasset_fstring_release(layer);
        uasset_fstring_release(parent);
    }
}

static void test_tiles_array_full_vector(void) {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        uasset_world_tile_info_data info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        info.position_x = 7;
        info.position_y = -8;
        info.position_z = 0;
        info.z_order = 14;
        info.layer_distance_streaming_enabled = 1U;
        uasset_world_composition_tile_desc tile;
        memset(&tile, 0, sizeof tile);
        tile.struct_size = sizeof tile;
        tile.package_name = (uasset_name_ref){1, 0};
        tile.info = info;
        uint8_t* encoded = NULL;
        size_t encoded_size = 0U;
        CHECK(uasset_world_composition_tiles_encode((uint8_t)swapped, 0U, &tile, 1U, &encoded,
                                                    &encoded_size, NULL) == UASSET_OK);
        uint8_t expected[256];
        size_t expected_size = 0U;
        append_u32(expected, &expected_size, 1U, swapped);
        append_name(expected, &expected_size, 1, 0, swapped);
        append_i32(expected, &expected_size, 7, swapped);
        append_i32(expected, &expected_size, -8, swapped);
        for (unsigned index = 0U; index < 6U; ++index) {
            append_f32(expected, &expected_size, 0.0F, swapped);
        }
        append_i32(expected, &expected_size, 0, swapped);
        append_i32(expected, &expected_size, 0, swapped);
        append_i32(expected, &expected_size, 0, swapped);
        append_i32(expected, &expected_size, 0, swapped);
        append_i32(expected, &expected_size, 0, swapped);
        append_i32(expected, &expected_size, 1, swapped);
        append_i32(expected, &expected_size, 0, swapped);
        append_i32(expected, &expected_size, 14, swapped);
        append_i32(expected, &expected_size, 0, swapped);
        check_vector(encoded, encoded_size, expected, expected_size, __LINE__);
        uasset_buffer_release(encoded);
    }
}

static void test_level_and_reference_vectors(void) {
    const int32_t refs[2] = {-1, 2};
    for (int swapped = 0; swapped <= 1; ++swapped) {
        uint8_t expected_actors[12];
        size_t size = 0U;
        append_i32(expected_actors, &size, 2, swapped);
        append_i32(expected_actors, &size, -1, swapped);
        append_i32(expected_actors, &size, 2, swapped);
        uint8_t* encoded = NULL;
        size_t encoded_size = 0U;
        CHECK(uasset_level_native_actors_encode((uint8_t)swapped, refs, 2U, 0U, &encoded,
                                                &encoded_size, NULL) == UASSET_OK);
        CHECK(encoded != NULL && encoded_size == sizeof expected_actors &&
              memcmp(encoded, expected_actors, sizeof expected_actors) == 0);
        uasset_buffer_release(encoded);

        const uint32_t words[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        uint8_t expected_pair[32];
        size = 0U;
        for (unsigned index = 0U; index < 8U; ++index) {
            append_u32(expected_pair, &size, words[index], swapped);
        }
        encoded = NULL;
        encoded_size = 0U;
        CHECK(uasset_actor_instance_guid_encode((uint8_t)swapped, words, &encoded, &encoded_size,
                                                NULL) == UASSET_OK);
        CHECK(encoded != NULL && encoded_size == sizeof expected_pair &&
              memcmp(encoded, expected_pair, sizeof expected_pair) == 0);
        uasset_buffer_release(encoded);

        encoded = NULL;
        encoded_size = 0U;
        CHECK(uasset_level_instance_actor_guid_encode((uint8_t)swapped, words, &encoded,
                                                      &encoded_size, NULL) == UASSET_OK);
        CHECK(encoded != NULL && encoded_size == 16U && memcmp(encoded, expected_pair, 16U) == 0);
        uasset_buffer_release(encoded);

        const uasset_name_ref names[2] = {{3, 0}, {4, 1}};
        uint8_t expected_names[28];
        size = 0U;
        append_i32(expected_names, &size, 1, swapped);
        append_i32(expected_names, &size, 2, swapped);
        append_name(expected_names, &size, 3, 0, swapped);
        append_name(expected_names, &size, 4, 1, swapped);
        CHECK(size == 24U);
        encoded = NULL;
        encoded_size = 0U;
        CHECK(uasset_wp_data_layer_names_encode((uint8_t)swapped, 1U, names, 2U, &encoded,
                                                &encoded_size, NULL) == UASSET_OK);
        CHECK(encoded != NULL && encoded_size == size &&
              memcmp(encoded, expected_names, size) == 0);
        uasset_buffer_release(encoded);
    }
}

int main(void) {
    const uint8_t world_tile_min[76] = {0};
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        uasset_world_tile_info info;
        memset(&info, 0, sizeof info);
        info.struct_size = sizeof info;
        uint8_t* data = NULL;
        size_t size = 0;
        CHECK(uasset_package_encode_world_tile_info(package, &info, NULL, NULL, NULL, 0U, &data,
                                                    &size, NULL) == UASSET_OK);
        CHECK(data != NULL && size == sizeof world_tile_min &&
              memcmp(data, world_tile_min, sizeof world_tile_min) == 0);
        uasset_buffer_release(data);
        data = NULL;
        size = 0;

        info.struct_size = 0U;
        uint8_t* sentinel = (uint8_t*)&GFailures;
        size_t sentinel_size = 9U;
        CHECK(uasset_package_encode_world_tile_info(package, &info, NULL, NULL, NULL, 0U, &sentinel,
                                                    &sentinel_size,
                                                    NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(sentinel == (uint8_t*)&GFailures && sentinel_size == 9U);
        uasset_package_release(package);
    }
    test_composition_tiles_full_vector();
    test_tiles_array_full_vector();
    test_level_and_reference_vectors();
    return GFailures != 0;
}
