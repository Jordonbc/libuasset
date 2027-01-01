// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    GLOBAL_FLAGS = 0x0F,
    CLASS_FLAGS = 0xA5,
    UNKNOWN_STRIP_BITS = 0x08,
    SOUND_FLAGS = 0x3F,
    SOUND_KNOWN_FLAGS = 0x1F,
    SOUND_UNKNOWN_FLAGS = 0x20,
    SOUND_LEGACY_INDEX = 7,
    SOUND_LEGACY_NUMBER = 2,
    SOUND_CUE_REF = -5,
    BODY_SETUP_REF = -1,
    NAV_COLLISION_REF = -7,
    GUID_A = 0x11223344U,
    GUID_B = 0x55667788U,
    BUFFER_SIZE = 64,
    TEXTURE_PREFIX_BYTES = 6,
    STATIC_PREFIX_WITH_NAV = 30,
    SOUND_LEGACY_BYTES = 12,
    SOUND_CUE_PREFIX_BYTES = 6
};

#define GUID_C 0x99AABBCCU
#define GUID_D 0xDDEEFF00U

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void put_u32(uint8_t* out, size_t offset, uint32_t value, int swapped) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        const uint32_t byte = swapped != 0 ? 3U - i : i;
        out[offset + i] = (uint8_t)((value >> (8U * byte)) & 0xFFU);
    }
}

static void test_texture2d_prefix_flags(void) {
    int swapped = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        uint8_t bytes[TEXTURE_PREFIX_BYTES] = {0};
        uint8_t original[TEXTURE_PREFIX_BYTES] = {0};
        bytes[0] = (uint8_t)GLOBAL_FLAGS;
        bytes[1] = (uint8_t)CLASS_FLAGS;
        put_u32(bytes, 2U, 0U, swapped);
        memcpy(original, bytes, sizeof(bytes));
        uasset_texture2d_prefix_info info;
        memset(&info, 0, sizeof(info));
        size_t consumed = 0U;
        CHECK(uasset_texture2d_prefix_decode((uint8_t)swapped, bytes, sizeof(bytes), &info,
                                             &consumed, NULL) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && consumed == TEXTURE_PREFIX_BYTES);
        CHECK(info.global_strip_flags == GLOBAL_FLAGS && info.class_strip_flags == CLASS_FLAGS);
        CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 1U &&
              info.needed_for_cooking_strip_flag == 1U &&
              info.unknown_global_bits == UNKNOWN_STRIP_BITS && info.has_unknown_global_bits == 1U);
        CHECK(info.b_cooked == 0U && info.has_cooked_platform_block == 0U &&
              info.platform_block_offset == TEXTURE_PREFIX_BYTES);
        CHECK(memcmp(bytes, original, sizeof(bytes)) == 0);
    }
}

static void test_static_mesh_prefix_flags(void) {
    int swapped = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        uint8_t bytes[BUFFER_SIZE];
        memset(bytes, 0, sizeof(bytes));
        bytes[0] = (uint8_t)GLOBAL_FLAGS;
        bytes[1] = (uint8_t)CLASS_FLAGS;
        put_u32(bytes, 2U, 0U, swapped);
        put_u32(bytes, 6U, (uint32_t)BODY_SETUP_REF, swapped);
        put_u32(bytes, 10U, (uint32_t)NAV_COLLISION_REF, swapped);
        put_u32(bytes, 14U, GUID_A, swapped);
        put_u32(bytes, 18U, GUID_B, swapped);
        put_u32(bytes, 22U, GUID_C, swapped);
        put_u32(bytes, 26U, GUID_D, swapped);
        uint8_t original[STATIC_PREFIX_WITH_NAV];
        memcpy(original, bytes, sizeof(original));
        uasset_static_mesh_prefix_info info;
        memset(&info, 0, sizeof(info));
        size_t consumed = 0U;
        CHECK(uasset_static_mesh_prefix_decode((uint8_t)swapped, bytes, STATIC_PREFIX_WITH_NAV, 1U,
                                               &info, &consumed, NULL) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && consumed == STATIC_PREFIX_WITH_NAV);
        CHECK(info.global_strip_flags == GLOBAL_FLAGS && info.class_strip_flags == CLASS_FLAGS);
        CHECK(info.editor_only_strip_flag == 1U && info.audio_visual_strip_flag == 1U &&
              info.needed_for_cooking_strip_flag == 1U &&
              info.unknown_global_bits == UNKNOWN_STRIP_BITS && info.has_unknown_global_bits == 1U);
        CHECK(info.b_cooked == 0U && info.has_nav_collision_ref == 1U &&
              info.body_setup_ref == BODY_SETUP_REF && info.nav_collision_ref == NAV_COLLISION_REF);
        CHECK(info.lighting_guid_words[0] == GUID_A && info.lighting_guid_words[1] == GUID_B &&
              info.lighting_guid_words[2] == GUID_C && info.lighting_guid_words[3] == GUID_D);
        CHECK(info.opaque_tail_offset == STATIC_PREFIX_WITH_NAV);
        CHECK(memcmp(bytes, original, sizeof(original)) == 0);
    }
}

static void test_sound_wave_flags(void) {
    int swapped = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        uint8_t bytes[SOUND_LEGACY_BYTES] = {0};
        put_u32(bytes, 0U, (uint32_t)SOUND_FLAGS, swapped);
        put_u32(bytes, 4U, (uint32_t)SOUND_LEGACY_INDEX, swapped);
        put_u32(bytes, 8U, (uint32_t)SOUND_LEGACY_NUMBER, swapped);
        uasset_sound_wave_prefix_info info;
        memset(&info, 0, sizeof(info));
        size_t consumed = 0U;
        CHECK(uasset_sound_wave_prefix_decode((uint8_t)swapped, bytes, sizeof(bytes), 1U, &info,
                                              &consumed, NULL) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && consumed == SOUND_LEGACY_BYTES);
        CHECK(info.flags == SOUND_FLAGS && info.unknown_flags == SOUND_UNKNOWN_FLAGS &&
              info.has_unknown_flags == 1U);
        CHECK(info.is_cooked == 1U && info.has_owner_loading_behavior == 1U &&
              info.loading_behavior == 7U);
        CHECK(info.has_legacy_compression_name == 1U &&
              info.legacy_compression_index == SOUND_LEGACY_INDEX &&
              info.legacy_compression_number == SOUND_LEGACY_NUMBER);
        CHECK(info.opaque_tail_offset == SOUND_LEGACY_BYTES);

        uint8_t known[4] = {0};
        put_u32(known, 0U, (uint32_t)SOUND_KNOWN_FLAGS, swapped);
        memset(&info, 0, sizeof(info));
        CHECK(uasset_sound_wave_prefix_decode((uint8_t)swapped, known, sizeof(known), 0U, &info,
                                              &consumed, NULL) == UASSET_OK);
        CHECK(info.unknown_flags == 0U && info.has_unknown_flags == 0U && consumed == 4U);
    }
}

static void test_sound_cue_flags(void) {
    uint8_t bytes[TEXTURE_PREFIX_BYTES] = {0};
    uasset_sound_cue_prefix_info info;
    memset(&info, 0, sizeof(info));
    size_t consumed = 99U;
    CHECK(uasset_sound_cue_prefix_decode(0U, bytes, sizeof(bytes), 0U, &info, &consumed, NULL) ==
          UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && consumed == 0U && info.has_strip_and_graph == 0U &&
          info.unknown_global_bits == 0U && info.has_unknown_global_bits == 0U);

    int swapped = 0;
    for (swapped = 0; swapped <= 1; ++swapped) {
        bytes[0] = (uint8_t)(GLOBAL_FLAGS & ~0x01U);
        bytes[1] = (uint8_t)CLASS_FLAGS;
        put_u32(bytes, 2U, (uint32_t)SOUND_CUE_REF, swapped);
        uint8_t original[SOUND_CUE_PREFIX_BYTES];
        memcpy(original, bytes, sizeof(original));
        memset(&info, 0, sizeof(info));
        consumed = 0U;
        CHECK(uasset_sound_cue_prefix_decode((uint8_t)swapped, bytes, SOUND_CUE_PREFIX_BYTES, 1U,
                                             &info, &consumed, NULL) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && consumed == SOUND_CUE_PREFIX_BYTES);
        CHECK(info.global_strip_flags == (uint8_t)(GLOBAL_FLAGS & ~0x01U) &&
              info.class_strip_flags == CLASS_FLAGS);
        CHECK(info.editor_only_strip_flag == 0U && info.audio_visual_strip_flag == 1U &&
              info.needed_for_cooking_strip_flag == 1U &&
              info.unknown_global_bits == UNKNOWN_STRIP_BITS && info.has_unknown_global_bits == 1U);
        CHECK(info.has_strip_and_graph == 1U && info.sound_cue_graph_ref == SOUND_CUE_REF);
        CHECK(info.opaque_tail_offset == SOUND_CUE_PREFIX_BYTES);
        CHECK(memcmp(bytes, original, sizeof(original)) == 0);

        bytes[0] = (uint8_t)GLOBAL_FLAGS;
        memset(&info, 0, sizeof(info));
        consumed = 0U;
        CHECK(uasset_sound_cue_prefix_decode((uint8_t)swapped, bytes, SOUND_CUE_PREFIX_BYTES, 1U,
                                             &info, &consumed, NULL) == UASSET_OK);
        CHECK(consumed == 2U && info.global_strip_flags == GLOBAL_FLAGS &&
              info.editor_only_strip_flag == 1U && info.has_strip_and_graph == 0U &&
              info.sound_cue_graph_ref == 0 && info.opaque_tail_offset == 2U);
    }
}

int main(void) {
    test_texture2d_prefix_flags();
    test_static_mesh_prefix_flags();
    test_sound_wave_flags();
    test_sound_cue_flags();
    return GFailures == 0 ? 0 : 1;
}
