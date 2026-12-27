// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/strip_data_flags.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void test_decode_and_preserve(void) {
    const uint8_t bytes[] = {0xFFU, 0x81U, 0xAAU, 0xBBU};
    uasset_strip_data_flags out;
    memset(&out, 0x5A, sizeof(out));
    size_t consumed = 99U;
    CHECK(uasset_strip_data_flags_decode(bytes, sizeof(bytes), &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 2U && out.struct_size == (uint32_t)sizeof out);
    CHECK(out.global_strip_flags == 0xFFU && out.class_strip_flags == 0x81U);
    CHECK(out.editor_only_strip_flag == 1U && out.audio_visual_strip_flag == 1U &&
          out.needed_for_cooking_strip_flag == 1U);
    CHECK(out.unknown_global_bits == 0xF8U && out.has_unknown_global_bits == 1U);
    CHECK((out.global_strip_flags & UASSET_STRIP_GLOBAL_FLAG_EDITOR_ONLY) != 0U);
    CHECK((out.global_strip_flags & UASSET_STRIP_GLOBAL_FLAG_AUDIO_VISUAL) != 0U);
    CHECK((out.global_strip_flags & UASSET_STRIP_GLOBAL_FLAG_NEEDED_FOR_COOKING) != 0U);
    CHECK(out.reserved == 0U);

    const uint8_t partial[2] = {0x05U, 0x81U};
    out = (uasset_strip_data_flags){0};
    consumed = 0U;
    CHECK(uasset_strip_data_flags_decode(partial, sizeof(partial), &out, &consumed, NULL) ==
          UASSET_OK);
    CHECK(consumed == 2U && out.editor_only_strip_flag == 1U && out.audio_visual_strip_flag == 0U &&
          out.needed_for_cooking_strip_flag == 1U && out.unknown_global_bits == 0U &&
          out.has_unknown_global_bits == 0U);
    CHECK(out.class_strip_flags == 0x81U);

    const uint8_t zero[2] = {0U, 0U};
    out = (uasset_strip_data_flags){0};
    consumed = 0U;
    CHECK(uasset_strip_data_flags_decode(zero, sizeof(zero), &out, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == 2U && out.global_strip_flags == 0U && out.class_strip_flags == 0U);
    CHECK(out.editor_only_strip_flag == 0U && out.audio_visual_strip_flag == 0U &&
          out.needed_for_cooking_strip_flag == 0U && out.unknown_global_bits == 0U &&
          out.has_unknown_global_bits == 0U);
    CHECK(uasset_strip_data_flags_decode(zero, sizeof(zero), &out, NULL, NULL) == UASSET_OK);
}

static void test_rejections(void) {
    const uint8_t one[1] = {0U};
    uasset_strip_data_flags out;
    memset(&out, 0x33, sizeof(out));
    const uasset_strip_data_flags sentinel = out;
    size_t consumed = 77U;
    CHECK(uasset_strip_data_flags_decode(one, sizeof(one), &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
    CHECK(uasset_strip_data_flags_decode(NULL, 2U, &out, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_strip_data_flags_decode(one, 0U, &out, &consumed, NULL) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(uasset_strip_data_flags_decode(one, 2U, NULL, &consumed, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_decode_and_preserve();
    test_rejections();
    return GFailures == 0 ? 0 : 1;
}
