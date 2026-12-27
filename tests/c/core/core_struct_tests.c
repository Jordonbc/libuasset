// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/core_struct.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #e);                                             \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

/** All wire and scalar expectations are hand-authored synthetic values. */
struct sample {
    uasset_core_struct_value value;
    size_t width;
    size_t word_width;
    uint8_t little[16];
};

static const struct sample GSamples[] = {
    {{UASSET_CORE_GUID, {.guid_words = {0xf1234567U, 0x12345678U, 0x89abcdefU, 0x11100f0eU}}},
     16,
     4,
     {0x67, 0x45, 0x23, 0xf1, 0x78, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x89, 0x0e, 0x0f, 0x10,
      0x11}},
    {{UASSET_CORE_COLOR, {.packed_color = 0xf06312a7U}}, 4, 4, {0xa7, 0x12, 0x63, 0xf0}},
    {{UASSET_CORE_DATETIME, {.ticks = INT64_MAX}},
     8,
     8,
     {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f}},
    {{UASSET_CORE_TIMESPAN, {.ticks = INT64_MIN}}, 8, 8, {0, 0, 0, 0, 0, 0, 0, 0x80}},
    {{UASSET_CORE_FRAME_NUMBER, {.frame_number = -257}}, 4, 4, {0xff, 0xfe, 0xff, 0xff}},
    {{UASSET_CORE_INT_POINT, {.coordinates = {INT32_MIN, INT32_MAX, 0, 0}}},
     8,
     4,
     {0, 0, 0, 0x80, 0xff, 0xff, 0xff, 0x7f}},
    {{UASSET_CORE_INT_VECTOR, {.coordinates = {1, -2, 0x01234567, 0}}},
     12,
     4,
     {1, 0, 0, 0, 0xfe, 0xff, 0xff, 0xff, 0x67, 0x45, 0x23, 0x01}},
    {{UASSET_CORE_INT_VECTOR4, {.coordinates = {-1, 0, 1, -128}}},
     16,
     4,
     {0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 1, 0, 0, 0, 0x80, 0xff, 0xff, 0xff}}};

/** Check semantic fields directly, independently of the encoder. */
static int same_value(const uasset_core_struct_value* a, const uasset_core_struct_value* b) {
    if (a->kind != b->kind)
        return 0;
    switch (a->kind) {
    case UASSET_CORE_GUID:
        return !memcmp(a->value.guid_words, b->value.guid_words, sizeof(a->value.guid_words));
    case UASSET_CORE_COLOR:
        return a->value.packed_color == b->value.packed_color;
    case UASSET_CORE_DATETIME:
    case UASSET_CORE_TIMESPAN:
        return a->value.ticks == b->value.ticks;
    case UASSET_CORE_FRAME_NUMBER:
        return a->value.frame_number == b->value.frame_number;
    default:
        return !memcmp(a->value.coordinates, b->value.coordinates, sizeof(a->value.coordinates));
    }
}

/** Exercise both byte orders, including widths and untouched caller buffers. */
static void test_vector(const struct sample* s, uint8_t swapped) {
    uint8_t wire[18] = {0};
    uint8_t encoded[18];
    uasset_core_struct_value value;
    uasset_error error;
    memset(encoded, 0xba, sizeof(encoded));
    for (size_t i = 0; i < s->width; ++i) {
        const size_t word = i / s->word_width * s->word_width;
        const size_t offset = i % s->word_width;
        wire[1 + i] = s->little[swapped ? word + s->word_width - 1 - offset : i];
    }
    memset(&value, 0xba, sizeof(value));
    CHECK(uasset_core_struct_wire_size(s->value.kind) == s->width);
    CHECK(uasset_core_struct_decode(s->value.kind, swapped, wire + 1, s->width, &value, &error) ==
          UASSET_OK);
    CHECK(error.code == UASSET_OK && same_value(&value, &s->value));
    CHECK(uasset_core_struct_encode(&s->value, swapped, encoded + 1, s->width, NULL) == UASSET_OK);
    CHECK(!memcmp(encoded + 1, wire + 1, s->width));
    CHECK(encoded[0] == 0xba && encoded[1 + s->width] == 0xba);

    for (size_t size = 0; size <= s->width + 1; ++size) {
        if (size == s->width)
            continue;
        unsigned char before[sizeof(value)];
        uint8_t initial[sizeof(encoded)];
        memset(&value, 0xba, sizeof(value));
        memcpy(before, &value, sizeof(value));
        CHECK(uasset_core_struct_decode(s->value.kind, swapped, wire + 1, size, &value, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY &&
              !strcmp(error.section, "core-struct"));
        CHECK(!memcmp(before, &value, sizeof(value)));
        memcpy(initial, encoded, sizeof(encoded));
        CHECK(uasset_core_struct_encode(&s->value, swapped, encoded + 1, size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(!memcmp(initial, encoded, sizeof(encoded)));
    }
}

/** Invalid type, pointer and encoding inputs cannot accidentally select a layout by width. */
static void invalid_args(void) {
    uint8_t wire[16] = {0};
    uasset_core_struct_value value = {UASSET_CORE_DATETIME, {.ticks = -9}};
    CHECK(uasset_core_struct_wire_size(UINT32_MAX) == 0);
    CHECK(uasset_core_struct_wire_size(0) == 0);
    CHECK(uasset_core_struct_decode(UINT32_MAX, 0, wire, 8, &value, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_core_struct_decode(UASSET_CORE_TIMESPAN, 2, wire, 8, &value, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_core_struct_decode(UASSET_CORE_TIMESPAN, 0, NULL, 8, &value, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_core_struct_decode(UASSET_CORE_TIMESPAN, 0, wire, 8, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(value.kind == UASSET_CORE_DATETIME && value.value.ticks == -9);
    CHECK(uasset_core_struct_encode(&value, 2, wire, 8, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_core_struct_encode(&value, 0, NULL, 8, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_core_struct_encode(NULL, 0, wire, 8, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    value.kind = UINT32_MAX;
    CHECK(uasset_core_struct_encode(&value, 0, wire, 8, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    for (size_t i = 0; i < sizeof(wire); ++i)
        CHECK(wire[i] == 0);
}

int main(void) {
    for (size_t i = 0; i < sizeof(GSamples) / sizeof(GSamples[0]); ++i) {
        test_vector(&GSamples[i], 0);
        test_vector(&GSamples[i], 1);
    }
    invalid_args();
    return GFailures ? 1 : 0;
}
