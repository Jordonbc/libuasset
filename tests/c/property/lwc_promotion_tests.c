// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/lwc.h>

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
    MATRIX_LANES = 16,
    BOX_LANES = 3,
    RAW_VALIDITY = 0xa5
};

/** Independent IEEE-754 golden words. Include both ends of the binary32
 * subnormal range, normal extrema, both infinities, signed zero and an
 * ordinary value with an actual rounding-bit distinction. */
static const uint64_t GSource[] = {UINT64_C(0),          UINT64_C(0x80000000), UINT64_C(1),
                                   UINT64_C(0x007fffff), UINT64_C(0x00800000), UINT64_C(0x7f7fffff),
                                   UINT64_C(0x7f800000), UINT64_C(0xff800000), UINT64_C(0xc0100000),
                                   UINT64_C(0x3f800001)};
static const uint64_t GTarget[] = {UINT64_C(0),
                                   UINT64_C(0x8000000000000000),
                                   UINT64_C(0x36a0000000000000),
                                   UINT64_C(0x380fffffc0000000),
                                   UINT64_C(0x3810000000000000),
                                   UINT64_C(0x47efffffe0000000),
                                   UINT64_C(0x7ff0000000000000),
                                   UINT64_C(0xfff0000000000000),
                                   UINT64_C(0xc002000000000000),
                                   UINT64_C(0x3ff0000020000000)};
enum { GOLDEN_COUNT = sizeof(GSource) / sizeof(GSource[0]) };

static void float_shapes(void) {
    static const struct shape {
        uint32_t kind;
        size_t active;
    } GShapes[] = {{UASSET_FLOAT_STRUCT_VECTOR2D, 2},
                   {UASSET_FLOAT_STRUCT_VECTOR, 3},
                   {UASSET_FLOAT_STRUCT_VECTOR4, 4},
                   {UASSET_FLOAT_STRUCT_ROTATOR, 3},
                   {UASSET_FLOAT_STRUCT_QUAT, 4}};
    for (size_t s = 0; s < sizeof(GShapes) / sizeof(GShapes[0]); ++s) {
        const struct shape shape = GShapes[s];
        uasset_float_struct_format f = {shape.kind, UE4_CURRENT, UE5_PRE_LWC, 0};
        uasset_float_struct_value in = {shape.kind, UASSET_FLOAT_STRUCT_BINARY32, {0, 0, 0, 0}},
                                  out;
        for (size_t start = 0; start < GOLDEN_COUNT; ++start) {
            for (size_t i = 0; i < sizeof(in.component_bits) / sizeof(in.component_bits[0]); ++i)
                in.component_bits[i] =
                    i < shape.active ? GSource[(start + i) % GOLDEN_COUNT] : UINT64_MAX;
            memset(&out, 0xff, sizeof(out));
            CHECK(uasset_lwc_promote_float_struct(&f, &in, &out, NULL) == UASSET_OK);
            CHECK(out.kind == shape.kind && out.component_width == UASSET_FLOAT_STRUCT_BINARY64);
            for (size_t i = 0; i < sizeof(out.component_bits) / sizeof(out.component_bits[0]); ++i)
                CHECK(out.component_bits[i] ==
                      (i < shape.active ? GTarget[(start + i) % GOLDEN_COUNT] : 0));
        }
    }
}

/** Demonstrate the complete legacy decode -> opt-in promotion -> current
 * encode workflow without ever modifying the original wire buffer. */
static void codec_interop(void) {
    const uint8_t legacy_bytes[] = {0, 0, 0, 0x80, 1, 0, 0, 0, 0, 0, 0x10, 0xc0};
    const uint8_t current_expected[] = {0, 0, 0,    0,    0, 0, 0, 0x80, 0, 0, 0,    0,
                                        0, 0, 0xa0, 0x36, 0, 0, 0, 0,    0, 0, 0x02, 0xc0};
    uint8_t written[sizeof(current_expected)] = {0};
    uasset_float_struct_format old = {UASSET_FLOAT_STRUCT_VECTOR, UE4_CURRENT, UE5_PRE_LWC, 0};
    uasset_float_struct_format current = {UASSET_FLOAT_STRUCT_VECTOR, UE4_CURRENT, UE5_LWC, 0};
    uasset_float_struct_value in = {0}, out = {0};

    CHECK(uasset_float_struct_decode(&old, legacy_bytes, sizeof(legacy_bytes), &in, NULL) ==
          UASSET_OK);
    CHECK(uasset_lwc_promote_float_struct(&old, &in, &out, NULL) == UASSET_OK);
    CHECK(uasset_float_struct_encode(&current, &out, written, sizeof(written), NULL) == UASSET_OK);
    CHECK(!memcmp(written, current_expected, sizeof(written)));
    CHECK(uasset_float_struct_encode(&old, &out, written, sizeof(legacy_bytes), NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(!memcmp(written, current_expected, sizeof(written)));
}

/** Verify all matrix positions and distinct box corners widen without
 * transposition, padding, or modification of the raw validity byte. */
static void wide_shapes(void) {
    uasset_native_geometry_format f = {UASSET_NATIVE_MATRIX, UE4_CURRENT, UE5_PRE_LWC, 1};
    uasset_native_geometry_value in = {0}, out = {0};
    in.kind = UASSET_NATIVE_MATRIX;
    in.component_width = UASSET_FLOAT_STRUCT_BINARY32;
    for (size_t i = 0; i < MATRIX_LANES; ++i)
        in.value.matrix_row_major[i] = GSource[i % GOLDEN_COUNT];
    CHECK(uasset_lwc_promote_native_geometry(&f, &in, &out, NULL) == UASSET_OK);
    CHECK(out.kind == UASSET_NATIVE_MATRIX && out.component_width == UASSET_FLOAT_STRUCT_BINARY64);
    for (size_t i = 0; i < MATRIX_LANES; ++i)
        CHECK(out.value.matrix_row_major[i] == GTarget[i % GOLDEN_COUNT]);

    f.kind = UASSET_NATIVE_BOX;
    in.kind = UASSET_NATIVE_BOX;
    in.value.box = (uasset_native_box_bits){0};
    in.value.box.is_valid_byte = RAW_VALIDITY;
    for (size_t i = 0; i < BOX_LANES; ++i) {
        in.value.box.min_bits[i] = GSource[i];
        in.value.box.max_bits[i] = GSource[i + BOX_LANES];
    }
    CHECK(uasset_lwc_promote_native_geometry(&f, &in, &out, NULL) == UASSET_OK);
    CHECK(out.kind == UASSET_NATIVE_BOX && out.component_width == UASSET_FLOAT_STRUCT_BINARY64 &&
          out.value.box.is_valid_byte == RAW_VALIDITY);
    for (size_t i = 0; i < BOX_LANES; ++i) {
        CHECK(out.value.box.min_bits[i] == GTarget[i]);
        CHECK(out.value.box.max_bits[i] == GTarget[i + BOX_LANES]);
    }
}

static void refused_cases(void) {
    uasset_float_struct_format f = {UASSET_FLOAT_STRUCT_QUAT, UE4_CURRENT, UE5_PRE_LWC, 0};
    uasset_float_struct_value in = {UASSET_FLOAT_STRUCT_QUAT,
                                    UASSET_FLOAT_STRUCT_BINARY32,
                                    {0, 1, 2, 0}},
                              out;
    unsigned char before[sizeof(out)];
    memset(&out, 0xa5, sizeof(out));
    memcpy(before, &out, sizeof(out));

    const uint64_t nan_cases[] = {UINT64_C(0x7fc00123), UINT64_C(0xff800001)};
    for (size_t i = 0; i < sizeof(nan_cases) / sizeof(nan_cases[0]); ++i) {
        in.component_bits[3] = nan_cases[i];
        CHECK(uasset_lwc_promote_float_struct(&f, &in, &out, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(!memcmp(before, &out, sizeof(out)) && in.component_bits[3] == nan_cases[i]);
    }
    in.component_bits[3] = UINT64_C(0x100000000);
    CHECK(uasset_lwc_promote_float_struct(&f, &in, &out, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(!memcmp(before, &out, sizeof(out)));
    in.component_bits[3] = 0;
    f.file_version_ue5 = UE5_LWC;
    CHECK(uasset_lwc_promote_float_struct(&f, &in, &out, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(!memcmp(before, &out, sizeof(out)));
    f.file_version_ue5 = UE5_CURRENT + 1;
    CHECK(uasset_lwc_promote_float_struct(&f, &in, &out, NULL) == UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(!memcmp(before, &out, sizeof(out)));
    f.file_version_ue5 = UE5_PRE_LWC;
    f.kind = UASSET_FLOAT_STRUCT_QUAT4F;
    in.kind = UASSET_FLOAT_STRUCT_QUAT4F;
    CHECK(uasset_lwc_promote_float_struct(&f, &in, &out, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(!memcmp(before, &out, sizeof(out)));

    uasset_native_geometry_format g = {UASSET_NATIVE_MATRIX44F, UE4_CURRENT, UE5_PRE_LWC, 0};
    uasset_native_geometry_value geom = {0}, geom_out;
    unsigned char geom_before[sizeof(geom_out)];
    geom.kind = UASSET_NATIVE_MATRIX44F;
    geom.component_width = UASSET_FLOAT_STRUCT_BINARY32;
    memset(&geom_out, 0xa5, sizeof(geom_out));
    memcpy(geom_before, &geom_out, sizeof(geom_out));
    CHECK(uasset_lwc_promote_native_geometry(&g, &geom, &geom_out, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    g.kind = UASSET_NATIVE_MATRIX;
    geom.kind = UASSET_NATIVE_MATRIX;
    geom.value.matrix_row_major[MATRIX_LANES - 1] = nan_cases[0];
    CHECK(uasset_lwc_promote_native_geometry(&g, &geom, &geom_out, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(!memcmp(geom_before, &geom_out, sizeof(geom_out)));
}

int main(void) {
    float_shapes();
    codec_interop();
    wide_shapes();
    refused_cases();
    return GFailures ? 1 : 0;
}
