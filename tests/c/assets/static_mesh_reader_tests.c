// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/static_mesh_reader.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    GLOBAL_STRIP = 0x04,
    CLASS_STRIP = 0x08,
    BODY_SETUP_REF = -1,
    NAV_COLLISION_REF = -7,
    GUID_A = 0x11223344U,
    GUID_B = 0x55667788U,
    FIXTURE_SIZE = 64
};

#define GUID_C 0x99AABBCCU
#define GUID_D 0xDDEEFF00U

static unsigned GFailures = 0U;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_u32(uint8_t* bytes, uint32_t value, int swapped) {
    unsigned i = 0U;
    for (i = 0U; i < 4U; ++i) {
        const unsigned shift = (swapped != 0 ? (3U - i) : i) * 8U;
        bytes[i] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static size_t build_fixture(uint8_t* bytes, size_t capacity, int swapped, int has_nav, int cooked) {
    size_t pos = 0U;
    memset(bytes, 0xA5, capacity);
    bytes[pos++] = (uint8_t)GLOBAL_STRIP;
    bytes[pos++] = (uint8_t)CLASS_STRIP;
    put_u32(bytes + pos, cooked != 0 ? 1U : 0U, swapped);
    pos += 4U;
    put_u32(bytes + pos, (uint32_t)BODY_SETUP_REF, swapped);
    pos += 4U;
    if (has_nav != 0) {
        put_u32(bytes + pos, (uint32_t)NAV_COLLISION_REF, swapped);
        pos += 4U;
    }
    put_u32(bytes + pos, GUID_A, swapped);
    pos += 4U;
    put_u32(bytes + pos, GUID_B, swapped);
    pos += 4U;
    put_u32(bytes + pos, GUID_C, swapped);
    pos += 4U;
    put_u32(bytes + pos, GUID_D, swapped);
    pos += 4U;
    return pos;
}

static void check_decoded(const uasset_static_mesh_native_info* info, size_t prefix_size,
                          int has_nav, int cooked) {
    CHECK(info->struct_size == sizeof(*info));
    CHECK(info->global_strip_flags == (uint8_t)GLOBAL_STRIP);
    CHECK(info->class_strip_flags == (uint8_t)CLASS_STRIP);
    CHECK(info->editor_only_strip_flag == 0U);
    CHECK(info->audio_visual_strip_flag == 0U);
    CHECK(info->needed_for_cooking_strip_flag == 1U);
    CHECK(info->unknown_global_bits == 0U && info->has_unknown_global_bits == 0U);
    CHECK(info->b_cooked == (uint8_t)(cooked != 0 ? 1U : 0U));
    CHECK(info->has_nav_collision_ref == (uint8_t)(has_nav != 0 ? 1U : 0U));
    CHECK(info->body_setup_ref == BODY_SETUP_REF);
    CHECK(info->nav_collision_ref == (has_nav != 0 ? NAV_COLLISION_REF : 0));
    CHECK(info->lighting_guid_words[0] == GUID_A);
    CHECK(info->lighting_guid_words[1] == GUID_B);
    CHECK(info->lighting_guid_words[2] == GUID_C);
    CHECK(info->lighting_guid_words[3] == GUID_D);
    CHECK(info->prefix_size == prefix_size);
    CHECK(info->opaque_tail_offset == prefix_size);
}

static void test_endian_and_gate_variants(void) {
    int swapped = 0;
    int has_nav = 0;
    int cooked = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        for (has_nav = 0; has_nav <= 1; ++has_nav) {
            for (cooked = 0; cooked <= 1; ++cooked) {
                uint8_t bytes[FIXTURE_SIZE];
                uint8_t original[FIXTURE_SIZE];
                const size_t prefix_size =
                    build_fixture(bytes, sizeof(bytes), swapped, has_nav, cooked);
                memcpy(original, bytes, sizeof(bytes));
                uasset_static_mesh_native_info info;
                memset(&info, 0, sizeof(info));
                CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, bytes, sizeof(bytes),
                                                       (uint8_t)has_nav, &info, NULL) == UASSET_OK);
                check_decoded(&info, prefix_size, has_nav, cooked);
                CHECK(info.has_opaque_tail == 1U);
                CHECK(info.opaque_tail_size == FIXTURE_SIZE - prefix_size);
                CHECK(memcmp(bytes, original, sizeof(bytes)) == 0);
                if (cooked != 0) {
                    CHECK(uasset_static_mesh_native_validate_uncooked(&info, NULL) ==
                          UASSET_ERROR_UNSUPPORTED_COOKED);
                } else {
                    CHECK(uasset_static_mesh_native_validate_uncooked(&info, NULL) == UASSET_OK);
                }

                memset(&info, 0, sizeof(info));
                CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, bytes, prefix_size,
                                                       (uint8_t)has_nav, &info, NULL) == UASSET_OK);
                check_decoded(&info, prefix_size, has_nav, cooked);
                CHECK(info.has_opaque_tail == 0U);
                CHECK(info.opaque_tail_offset == prefix_size);
                CHECK(info.opaque_tail_size == 0U);
                CHECK(uasset_static_mesh_native_validate_uncooked(&info, NULL) ==
                      (cooked != 0 ? UASSET_ERROR_UNSUPPORTED_COOKED : UASSET_OK));
            }
        }
    }
}

static void test_strip_flag_classification_endian(void) {
    const uint8_t global_flags = 0x0FU;
    const uint8_t expected_unknown = 0x08U;
    const uint8_t class_flags = 0xA5U;
    int swapped = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        uint8_t bytes[FIXTURE_SIZE];
        uint8_t original[FIXTURE_SIZE];
        memset(bytes, 0x5A, sizeof(bytes));
        const size_t prefix_size = build_fixture(bytes, sizeof(bytes), swapped, 1, 0);
        bytes[0] = global_flags;
        bytes[1] = class_flags;
        memcpy(original, bytes, sizeof(bytes));
        uasset_static_mesh_native_info info;
        memset(&info, 0, sizeof(info));
        CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, bytes, sizeof(bytes), 1U, &info,
                                               NULL) == UASSET_OK);
        CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 1U &&
              info.needed_for_cooking_strip_flag == 1U &&
              info.unknown_global_bits == expected_unknown && info.has_unknown_global_bits == 1U &&
              info.prefix_size == prefix_size);
        CHECK(memcmp(bytes, original, sizeof(bytes)) == 0);
    }
}

static void test_errors_and_output_invariants(void) {
    uint8_t bytes[FIXTURE_SIZE];
    int swapped = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        const size_t prefix_size = build_fixture(bytes, sizeof(bytes), swapped, 1, 0);
        uasset_static_mesh_native_info sentinel;
        uasset_static_mesh_native_info info;
        memset(&sentinel, 0x5C, sizeof(sentinel));
        info = sentinel;
        CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, bytes, prefix_size - 1U, 1U, &info,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(memcmp(&info, &sentinel, sizeof(info)) == 0);

        info = sentinel;
        CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, bytes, sizeof(bytes), 1U, NULL,
                                               NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, NULL, sizeof(bytes), 1U, &info,
                                               NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(memcmp(&info, &sentinel, sizeof(info)) == 0);

        bytes[2U + (swapped != 0 ? 3U : 0U)] = 2U; /* Invalid generic bool32 value. */
        info = sentinel;
        CHECK(uasset_static_mesh_native_decode((uint8_t)swapped, bytes, sizeof(bytes), 1U, &info,
                                               NULL) == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(memcmp(&info, &sentinel, sizeof(info)) == 0);
    }

    CHECK(uasset_static_mesh_native_validate_uncooked(NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_static_mesh_native_info info;
    memset(&info, 0, sizeof(info));
    info.prefix_size = 30U;
    info.opaque_tail_offset = 30U;
    info.has_opaque_tail = 1U;
    CHECK(uasset_static_mesh_native_validate_uncooked(&info, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    info.has_opaque_tail = 0U;
    info.opaque_tail_size = 0U;
    CHECK(uasset_static_mesh_native_validate_uncooked(&info, NULL) == UASSET_OK);
    info.opaque_tail_offset = 31U;
    CHECK(uasset_static_mesh_native_validate_uncooked(&info, NULL) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
}

int main(void) {
    test_endian_and_gate_variants();
    test_strip_flag_classification_endian();
    test_errors_and_output_invariants();
    return GFailures == 0U ? 0 : 1;
}
