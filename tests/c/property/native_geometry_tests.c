// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/native_geometry.h>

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

enum {
    UE4_CURRENT = 522,
    UE5_PRE_LWC = 1003,
    UE5_LWC = 1004,
    UE5_CURRENT = 1018,
    MATRIX32_BYTES = 64,
    MATRIX64_BYTES = 128,
    BOX32_BYTES = 25,
    BOX64_BYTES = 49,
    BUFFER_BYTES = MATRIX64_BYTES + 3,
    SENTINEL = 0xcd,
    RAW_BOX_VALIDITY = 0xa5,
    MATRIX_LANES = 16,
    BOX_AXES = 3,
    BOX_LANES = 6
};

/** Matrix rows 1..4, 5..8, 9..12, and 13..16. Different off-diagonal values
 * catch any transposition as well as padding between rows. */
static const uint64_t GMatrix32[MATRIX_LANES] = {
    0x3f800000, 0x40000000, 0x40400000, 0x40800000, 0x40a00000, 0x40c00000, 0x40e00000, 0x41000000,
    0x41100000, 0x41200000, 0x41300000, 0x41400000, 0x41500000, 0x41600000, 0x41700000, 0x41800000};
static const uint64_t GMatrix64[MATRIX_LANES] = {
    UINT64_C(0x3ff0000000000000), UINT64_C(0x4000000000000000), UINT64_C(0x4008000000000000),
    UINT64_C(0x4010000000000000), UINT64_C(0x4014000000000000), UINT64_C(0x4018000000000000),
    UINT64_C(0x401c000000000000), UINT64_C(0x4020000000000000), UINT64_C(0x4022000000000000),
    UINT64_C(0x4024000000000000), UINT64_C(0x4026000000000000), UINT64_C(0x4028000000000000),
    UINT64_C(0x402a000000000000), UINT64_C(0x402c000000000000), UINT64_C(0x402e000000000000),
    UINT64_C(0x4030000000000000)};

/** Min=(-1.5,-2.25,-0), Max=(1.5,2.25,3), then raw validity. */
static const uint64_t GBox32[BOX_LANES] = {0xbfc00000, 0xc0100000, 0x80000000,
                                           0x3fc00000, 0x40100000, 0x40400000};
static const uint64_t GBox64[BOX_LANES] = {
    UINT64_C(0xbff8000000000000), UINT64_C(0xc002000000000000), UINT64_C(0x8000000000000000),
    UINT64_C(0x3ff8000000000000), UINT64_C(0x4002000000000000), UINT64_C(0x4008000000000000)};

/** Golden words serialized independently by shift/mask; no library encoder
 * or host floating-point conversion is involved in producing expected bytes. */
static void expected_wire(uint8_t* out, const uint64_t* bits, size_t lanes, size_t width,
                          uint32_t swapped) {
    for (size_t lane = 0; lane < lanes; ++lane)
        for (size_t i = 0; i < width; ++i) {
            const size_t shift = 8 * (swapped ? width - i - 1 : i);
            out[lane * width + i] = (uint8_t)(bits[lane] >> shift);
        }
}

/** Exact, independently specified golden matrix/box shape per case. */
static void check_layout(uasset_native_geometry_format format, size_t width, size_t length,
                         const uint64_t* bits, int is_box, uint8_t validity) {
    for (format.swapped = 0; format.swapped <= 1; ++format.swapped) {
        uint8_t wire[BUFFER_BYTES], written[BUFFER_BYTES];
        uasset_native_geometry_value decoded, input = {0};
        uasset_error error;
        size_t count = 0;
        memset(wire, SENTINEL, sizeof(wire));
        memset(written, SENTINEL, sizeof(written));
        expected_wire(wire + 1, bits, is_box ? BOX_LANES : MATRIX_LANES, width, format.swapped);
        if (is_box)
            wire[length] = validity; /* one byte at offset 24/48 in the value */

        CHECK(uasset_native_geometry_wire_size(&format, &count, &error) == UASSET_OK &&
              count == length);
        memset(&decoded, SENTINEL, sizeof(decoded));
        CHECK(uasset_native_geometry_decode(&format, wire + 1, length, &decoded, &error) ==
              UASSET_OK);
        CHECK(decoded.kind == format.kind && decoded.component_width == width &&
              error.code == UASSET_OK);
        input.kind = format.kind;
        input.component_width = (uint32_t)width;
        if (is_box) {
            CHECK(!memcmp(decoded.value.box.min_bits, bits, sizeof(decoded.value.box.min_bits)));
            CHECK(!memcmp(decoded.value.box.max_bits, bits + BOX_AXES,
                          sizeof(decoded.value.box.max_bits)));
            CHECK(decoded.value.box.is_valid_byte == validity);
            for (size_t i = 0; i < sizeof(decoded.value.box.reserved); ++i)
                CHECK(decoded.value.box.reserved[i] == 0);
            memcpy(input.value.box.min_bits, bits, sizeof(input.value.box.min_bits));
            memcpy(input.value.box.max_bits, bits + BOX_AXES, sizeof(input.value.box.max_bits));
            memset(input.value.box.reserved, SENTINEL, sizeof(input.value.box.reserved));
            input.value.box.is_valid_byte = validity;
        } else {
            CHECK(!memcmp(decoded.value.matrix_row_major, bits,
                          sizeof(decoded.value.matrix_row_major)));
            memcpy(input.value.matrix_row_major, bits, sizeof(input.value.matrix_row_major));
        }
        CHECK(uasset_native_geometry_encode(&format, &input, written + 1, length, &error) ==
              UASSET_OK);
        CHECK(!memcmp(written, wire, sizeof(wire)));

        for (size_t wrong = 0; wrong <= length + 1; ++wrong) {
            if (wrong == length)
                continue;
            uasset_native_geometry_value before;
            memcpy(&before, &decoded, sizeof(before));
            CHECK(uasset_native_geometry_decode(&format, wire + 1, wrong, &decoded, &error) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(!memcmp(&decoded, &before, sizeof(decoded)));
            CHECK(uasset_native_geometry_encode(&format, &input, written + 1, wrong, &error) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(!memcmp(written, wire, sizeof(written)));
        }
    }
}

static void golden_layouts(void) {
    uasset_native_geometry_format format = {UASSET_NATIVE_MATRIX, UE4_CURRENT, UE5_PRE_LWC, 0};
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY32, MATRIX32_BYTES, GMatrix32, 0, 0);
    format.file_version_ue5 = UE5_LWC;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY64, MATRIX64_BYTES, GMatrix64, 0, 0);
    format.kind = UASSET_NATIVE_MATRIX44F;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY32, MATRIX32_BYTES, GMatrix32, 0, 0);
    format.file_version_ue5 = UE5_PRE_LWC;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY32, MATRIX32_BYTES, GMatrix32, 0, 0);
    format.kind = UASSET_NATIVE_BOX;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY32, BOX32_BYTES, GBox32, 1, 0);
    format.file_version_ue5 = UE5_LWC;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY64, BOX64_BYTES, GBox64, 1, RAW_BOX_VALIDITY);
    format.kind = UASSET_NATIVE_BOX3F;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY32, BOX32_BYTES, GBox32, 1, RAW_BOX_VALIDITY);
    format.file_version_ue5 = UE5_PRE_LWC;
    check_layout(format, UASSET_FLOAT_STRUCT_BINARY32, BOX32_BYTES, GBox32, 1, 1);
}

/** Decode or encode nothing on a context failure, including local scalar
 * failures after staging several rows. */
static void refusal_cases(void) {
    uint8_t wire[BUFFER_BYTES] = {0};
    uasset_native_geometry_format format = {UASSET_NATIVE_MATRIX, UE4_CURRENT, UE5_CURRENT + 1, 0};
    uasset_native_geometry_value value = {0}, before;
    uasset_error error;
    size_t count = 999;
    memcpy(&before, &value, sizeof(value));
    CHECK(uasset_native_geometry_wire_size(&format, &count, &error) ==
              UASSET_ERROR_UNSUPPORTED_VERSION &&
          count == 999);
    CHECK(uasset_native_geometry_decode(&format, wire, MATRIX64_BYTES, &value, &error) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(!memcmp(&value, &before, sizeof(value)));
    CHECK(uasset_native_geometry_encode(&format, &value, wire, MATRIX64_BYTES, &error) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    format.file_version_ue5 = UE5_LWC;
    format.swapped = 2;
    CHECK(uasset_native_geometry_wire_size(&format, &count, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          count == 999);
    format.swapped = 0;
    format.kind = UINT32_MAX;
    CHECK(uasset_native_geometry_wire_size(&format, &count, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          count == 999);

    format.kind = UASSET_NATIVE_MATRIX44F;
    value.kind = UASSET_NATIVE_MATRIX44F;
    value.component_width = UASSET_FLOAT_STRUCT_BINARY64;
    CHECK(uasset_native_geometry_encode(&format, &value, wire, MATRIX32_BYTES, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    value.component_width = UASSET_FLOAT_STRUCT_BINARY32;
    value.value.matrix_row_major[MATRIX_LANES - 1] = UINT64_C(0x100000000);
    CHECK(uasset_native_geometry_encode(&format, &value, wire, MATRIX32_BYTES, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    value.value.matrix_row_major[MATRIX_LANES - 1] = 0;
    value.kind = UASSET_NATIVE_MATRIX;
    CHECK(uasset_native_geometry_encode(&format, &value, wire, MATRIX32_BYTES, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    for (size_t i = 0; i < sizeof(wire); ++i)
        CHECK(wire[i] == 0);
}

int main(void) {
    golden_layouts();
    refusal_cases();
    return GFailures ? 1 : 0;
}
