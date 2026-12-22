#include <libuasset/libuasset_float_struct.h>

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
    UE4_OLDEST = 214,
    UE4_ONLY = 0,
    UE5_FIRST = 1000,
    UE5_PRE_LWC = 1003,
    UE5_LWC = 1004,
    UE5_CURRENT = 1018,
    QUAT_LANES = 4,
    VECTOR_LANES = 3,
    BUFFER_SIZE = 34,
    SENTINEL = 0xa9
};

/** Independent type layouts: (-0.0, 1.5, -2.25, 0.125), packed by component. */
static const uint8_t GLittle32[] = {0, 0, 0,    0x80, 0, 0, 0xc0, 0x3f,
                                    0, 0, 0x10, 0xc0, 0, 0, 0,    0x3e};
static const uint8_t GLittle64[] = {0, 0, 0, 0, 0, 0, 0,    0x80, 0, 0, 0, 0, 0, 0, 0xf8, 0x3f,
                                    0, 0, 0, 0, 0, 0, 0x02, 0xc0, 0, 0, 0, 0, 0, 0, 0xc0, 0x3f};
static const uint64_t GWords32[] = {UINT64_C(0x80000000), UINT64_C(0x3fc00000),
                                    UINT64_C(0xc0100000), UINT64_C(0x3e000000)};
static const uint64_t GWords64[] = {UINT64_C(0x8000000000000000), UINT64_C(0x3ff8000000000000),
                                    UINT64_C(0xc002000000000000), UINT64_C(0x3fc0000000000000)};

/** Signaling NaN payload, infinity, least subnormal and largest finite values. */
static const uint8_t GSpecialBytes32[] = {0x21, 0x43, 0x81, 0x7f, 0,    0,    0x80, 0xff,
                                          1,    0,    0,    0,    0xff, 0xff, 0x7f, 0x7f};
static const uint8_t GSpecialBytes64[] = {
    0x21, 0x43, 0x65, 0x87, 0, 0, 0xf0, 0x7f, 0,    0,    0,    0,    0,    0,    0xf0, 0xff,
    1,    0,    0,    0,    0, 0, 0,    0,    0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xef, 0x7f};
static const uint64_t GSpecialWords32[] = {UINT64_C(0x7f814321), UINT64_C(0xff800000), UINT64_C(1),
                                           UINT64_C(0x7f7fffff)};
static const uint64_t GSpecialWords64[] = {UINT64_C(0x7ff0000087654321),
                                           UINT64_C(0xfff0000000000000), UINT64_C(1),
                                           UINT64_C(0x7fefffffffffffff)};

/** Check the independently defined layout in both wire byte orders. */
static void check_layout(lu_float_struct_format f, uint32_t width, size_t lanes,
                         const uint8_t* little, const uint64_t* expected) {
    const size_t size = width * lanes;
    for (f.swapped = 0; f.swapped <= 1; ++f.swapped) {
        uint8_t data[BUFFER_SIZE] = {0}, written[BUFFER_SIZE];
        lu_float_struct_value v = {0};
        lu_error error;
        size_t reported = 0;
        for (size_t lane = 0; lane < lanes; ++lane)
            for (size_t i = 0; i < width; ++i)
                data[1 + lane * width + i] = little[lane * width + (f.swapped ? width - 1 - i : i)];

        CHECK(lu_float_struct_wire_size(&f, &reported, &error) == LU_OK && reported == size &&
              error.code == LU_OK);
        CHECK(lu_float_struct_decode(&f, data + 1, size, &v, &error) == LU_OK &&
              v.component_width == width && v.kind == f.kind);
        for (size_t i = 0; i < QUAT_LANES; ++i)
            CHECK(v.component_bits[i] == (i < lanes ? expected[i] : 0));

        v.kind = f.kind;
        v.component_width = width;
        for (size_t i = 0; i < QUAT_LANES; ++i)
            v.component_bits[i] = i < lanes ? expected[i] : UINT64_MAX;
        memset(written, SENTINEL, sizeof(written));
        CHECK(lu_float_struct_encode(&f, &v, written + 1, size, NULL) == LU_OK);
        CHECK(!memcmp(data + 1, written + 1, size));
        CHECK(written[0] == SENTINEL && written[size + 1] == SENTINEL);

        for (size_t n = 0; n <= size + 1; ++n) {
            if (n == size)
                continue;
            lu_float_struct_value before;
            uint8_t untouched[BUFFER_SIZE];
            memcpy(&before, &v, sizeof(v));
            memcpy(untouched, written, sizeof(written));
            CHECK(lu_float_struct_decode(&f, data + 1, n, &v, &error) ==
                  LU_ERROR_MALFORMED_PROPERTY);
            CHECK(error.code == LU_ERROR_MALFORMED_PROPERTY &&
                  !strcmp(error.section, "float-struct"));
            CHECK(!memcmp(&before, &v, sizeof(v)));
            CHECK(lu_float_struct_encode(&f, &v, written + 1, n, NULL) ==
                  LU_ERROR_INVALID_ARGUMENT);
            CHECK(!memcmp(untouched, written, sizeof(written)));
        }
    }
}

/** Independently specify the expected width; don't derive it from UE5 in the test. */
static void version_cases(void) {
    lu_float_struct_format f = {LU_FLOAT_STRUCT_VECTOR, UE4_CURRENT, UE4_ONLY, 0};
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, VECTOR_LANES, GLittle32, GWords32);
    f.file_version_ue5 = UE5_FIRST;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, VECTOR_LANES, GLittle32, GWords32);
    f.file_version_ue5 = UE5_PRE_LWC;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, VECTOR_LANES, GLittle32, GWords32);
    f.file_version_ue5 = UE5_LWC;
    check_layout(f, LU_FLOAT_STRUCT_BINARY64, VECTOR_LANES, GLittle64, GWords64);
    f.kind = LU_FLOAT_STRUCT_VECTOR3F;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, VECTOR_LANES, GLittle32, GWords32);
    f.file_version_ue5 = UE5_PRE_LWC;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, VECTOR_LANES, GLittle32, GWords32);
    f.kind = LU_FLOAT_STRUCT_QUAT;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, QUAT_LANES, GLittle32, GWords32);
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, QUAT_LANES, GSpecialBytes32, GSpecialWords32);
    f.file_version_ue5 = UE5_LWC;
    check_layout(f, LU_FLOAT_STRUCT_BINARY64, QUAT_LANES, GLittle64, GWords64);
    check_layout(f, LU_FLOAT_STRUCT_BINARY64, QUAT_LANES, GSpecialBytes64, GSpecialWords64);
    f.kind = LU_FLOAT_STRUCT_QUAT4F;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, QUAT_LANES, GLittle32, GWords32);
    f.file_version_ue5 = UE5_CURRENT;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, QUAT_LANES, GSpecialBytes32, GSpecialWords32);
    f.kind = LU_FLOAT_STRUCT_QUAT;
    check_layout(f, LU_FLOAT_STRUCT_BINARY64, QUAT_LANES, GSpecialBytes64, GSpecialWords64);
    f.file_version_ue4 = UE4_OLDEST;
    f.file_version_ue5 = UE4_ONLY;
    f.kind = LU_FLOAT_STRUCT_VECTOR;
    check_layout(f, LU_FLOAT_STRUCT_BINARY32, VECTOR_LANES, GLittle32, GWords32);
}

/** A failure must never change a caller's value, length or wire bytes. */
static void rejects(const lu_float_struct_format* f, lu_status expected) {
    lu_float_struct_value value = {LU_FLOAT_STRUCT_VECTOR, LU_FLOAT_STRUCT_BINARY32, {1, 2, 3, 4}};
    lu_float_struct_value before;
    uint8_t wire[BUFFER_SIZE] = {0}, sentinel[BUFFER_SIZE];
    size_t size = BUFFER_SIZE;
    memcpy(&before, &value, sizeof(value));
    memcpy(sentinel, wire, sizeof(sentinel));
    CHECK(lu_float_struct_wire_size(f, &size, NULL) == expected && size == BUFFER_SIZE);
    CHECK(lu_float_struct_decode(f, wire, sizeof(wire), &value, NULL) == expected);
    CHECK(!memcmp(&value, &before, sizeof(value)));
    CHECK(lu_float_struct_encode(f, &value, wire, sizeof(wire), NULL) == expected);
    CHECK(!memcmp(wire, sentinel, sizeof(wire)));
}

static void invalid_args(void) {
    lu_float_struct_format f = {LU_FLOAT_STRUCT_VECTOR, UE4_CURRENT, UE5_LWC, 0};
    const int32_t invalid_ue4[] = {-1, 0, UE4_OLDEST - 1, UE4_CURRENT + 1};
    const int32_t invalid_ue5[] = {-1, 1, UE5_FIRST - 1, UE5_CURRENT + 1};
    for (size_t i = 0; i < sizeof(invalid_ue4) / sizeof(invalid_ue4[0]); ++i) {
        f.file_version_ue4 = invalid_ue4[i];
        rejects(&f, LU_ERROR_UNSUPPORTED_VERSION);
    }
    f.file_version_ue4 = UE4_CURRENT;
    for (size_t i = 0; i < sizeof(invalid_ue5) / sizeof(invalid_ue5[0]); ++i) {
        f.file_version_ue5 = invalid_ue5[i];
        rejects(&f, LU_ERROR_UNSUPPORTED_VERSION);
    }
    f.file_version_ue5 = UE5_LWC;
    f.swapped = 2;
    rejects(&f, LU_ERROR_INVALID_ARGUMENT);
    f.swapped = 0;
    f.kind = UINT32_MAX;
    rejects(&f, LU_ERROR_INVALID_ARGUMENT);
    rejects(NULL, LU_ERROR_INVALID_ARGUMENT);
}

/** Reject all lossy/coercing writes, including ones with the right buffer size. */
static void rejects_conversions(void) {
    lu_float_struct_format f = {LU_FLOAT_STRUCT_VECTOR, UE4_CURRENT, UE5_PRE_LWC, 0};
    lu_float_struct_value v = {
        LU_FLOAT_STRUCT_VECTOR, LU_FLOAT_STRUCT_BINARY64, {UINT64_C(0x3ff0000000000001)}};
    uint8_t wire[BUFFER_SIZE] = {0};
    const size_t size = VECTOR_LANES * LU_FLOAT_STRUCT_BINARY32;
    CHECK(lu_float_struct_encode(&f, &v, wire, size, NULL) == LU_ERROR_INVALID_ARGUMENT);
    v.component_width = LU_FLOAT_STRUCT_BINARY32;
    v.component_bits[0] = UINT64_C(0x3f800000);
    v.component_bits[2] = UINT64_C(0x100000000);
    CHECK(lu_float_struct_encode(&f, &v, wire, size, NULL) == LU_ERROR_INVALID_ARGUMENT);
    v.component_bits[2] = 0;
    v.kind = LU_FLOAT_STRUCT_VECTOR3F;
    CHECK(lu_float_struct_encode(&f, &v, wire, size, NULL) == LU_ERROR_INVALID_ARGUMENT);
    v.kind = LU_FLOAT_STRUCT_VECTOR;
    f.file_version_ue5 = UE5_LWC;
    CHECK(lu_float_struct_encode(&f, &v, wire, VECTOR_LANES * LU_FLOAT_STRUCT_BINARY64, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    for (size_t i = 0; i < sizeof(wire); ++i)
        CHECK(wire[i] == 0);
}

int main(void) {
    version_cases();
    invalid_args();
    rejects_conversions();
    return GFailures ? 1 : 0;
}
