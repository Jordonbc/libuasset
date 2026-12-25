#include <libuasset/advanced/property/array.h>

#include <stdio.h>
#include <string.h>

static unsigned Failures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (0)

static void raw_tests(void) {
    enum {
        kHeaderBytes = 4,
        kMaxElementWidth = 8,
        kMaxWireBytes = kHeaderBytes + 2 * kMaxElementWidth
    };
    const uint8_t widths[] = {1, 2, 4, 8, 2, 4, 8, 4, 8};
    /* Includes a float NaN payload, double NaN payload, and signed zero. */
    const uint8_t scalar[2][8] = {{0x45, 0x23, 0xc1, 0x7f, 0, 0, 0xf8, 0x7f},
                                  {0, 0, 0, 0x80, 0, 0, 0, 0x80}};
    for (uint32_t k = 0; k < sizeof(widths); ++k) {
        const uint32_t kind = k + LU_NUMERIC_INT8;
        const size_t width = widths[k], exact = kHeaderBytes + 2 * width;
        size_t size = 0;
        CHECK(lu_numeric_array_wire_size(kind, 2, &size, NULL) == LU_OK && size == exact);
        for (uint8_t swapped = 0; swapped <= 1; ++swapped) {
            uint8_t wire[kMaxWireBytes + 1] = {0};
            uint8_t out[kMaxWireBytes + 2], before[kMaxWireBytes + 2];
            lu_numeric_value entries[3] = {0};
            uint32_t n = 99;
            if (width > kMaxElementWidth) {
                CHECK(width <= kMaxElementWidth);
                continue;
            }
            wire[swapped ? 3 : 0] = 2;
            for (size_t j = 0; j < width; ++j) {
                const size_t offset = swapped ? width - 1 - j : j;
                wire[kHeaderBytes + j] = scalar[0][offset];
                wire[kHeaderBytes + width + j] = scalar[1][offset];
            }
            entries[0].kind = entries[2].kind = 99;
            CHECK(lu_numeric_array_decode(kind, swapped, wire, exact, NULL, 0, &n, NULL) == LU_OK &&
                  n == 2);
            n = 99;
            CHECK(lu_numeric_array_decode(kind, swapped, wire, exact, entries, 1, &n, NULL) ==
                      LU_ERROR_INVALID_ARGUMENT &&
                  n == 99 && entries[0].kind == 99);
            CHECK(lu_numeric_array_decode(kind, swapped, wire, exact, entries, 3, &n, NULL) ==
                      LU_OK &&
                  n == 2 && entries[0].kind == kind && entries[1].kind == kind &&
                  entries[2].kind == 99);
            memset(out, 0xdd, sizeof(out));
            CHECK(lu_numeric_array_encode(kind, swapped, entries, 2, out + 1, exact, NULL) ==
                      LU_OK &&
                  memcmp(out + 1, wire, exact) == 0 && out[0] == 0xdd && out[exact + 1] == 0xdd);
            memcpy(before, out, sizeof(out));
            entries[1].kind = 99;
            CHECK(lu_numeric_array_encode(kind, swapped, entries, 2, out + 1, exact, NULL) ==
                      LU_ERROR_INVALID_ARGUMENT &&
                  memcmp(out, before, sizeof(out)) == 0);
            n = entries[0].kind = 99;
            CHECK(lu_numeric_array_decode(kind, swapped, wire, exact + 1, entries, 3, &n, NULL) ==
                      LU_ERROR_MALFORMED_PROPERTY &&
                  n == 99 && entries[0].kind == 99);
            for (size_t j = 0; j < exact; ++j)
                CHECK(lu_numeric_array_decode(kind, swapped, wire, j, NULL, 0, &n, NULL) ==
                          LU_ERROR_MALFORMED_PROPERTY &&
                      n == 99);
        }
    }
    uint8_t empty[4] = {0xde, 0xad, 0xbe, 0xef};
    uint32_t count = 99;
    CHECK(lu_numeric_array_encode(LU_NUMERIC_INT32, 1, NULL, 0, empty, sizeof(empty), NULL) ==
          LU_OK);
    CHECK(empty[0] == 0 && empty[1] == 0 && empty[2] == 0 && empty[3] == 0);
    CHECK(lu_numeric_array_decode(LU_NUMERIC_INT32, 1, empty, sizeof(empty), NULL, 0, &count,
                                  NULL) == LU_OK &&
          count == 0);
    const uint8_t bad[][4] = {{255, 255, 255, 255}, {1, 0, 0, 1}, {255, 255, 255, 127}};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        count = 99;
        CHECK(lu_numeric_array_decode(LU_NUMERIC_INT32, 0, bad[i], 4, NULL, 0, &count, NULL) ==
                  LU_ERROR_MALFORMED_PROPERTY &&
              count == 99);
    }
    size_t size = 99;
    CHECK(lu_numeric_array_wire_size(LU_NUMERIC_DOUBLE, 16777216, &size, NULL) == LU_OK &&
          size == 134217732);
    CHECK(lu_numeric_array_wire_size(LU_NUMERIC_DOUBLE, 16777217, &size, NULL) ==
              LU_ERROR_INVALID_ARGUMENT &&
          size == 134217732);
    CHECK(lu_numeric_array_wire_size(UINT32_MAX, 0, &size, NULL) == LU_ERROR_INVALID_ARGUMENT &&
          size == 134217732);
}

enum { TAG = 37 };
static size_t emit(uint8_t* b, uint8_t inner, uint8_t flags, int count, int delta) {
    memset(b, 0, 64);
    b[0] = 6;
    b[8] = 7;
    b[16] = 1;
    b[20] = inner;
    b[32] = (uint8_t)(4 + 4 * count + delta);
    b[36] = flags;
    size_t size = TAG;
    if (flags & 4) {
        b[size] = 2;     /* OverridableInformation. */
        b[size + 2] = 1; /* ExperimentalOverridableLogic. */
        size += 6;
    }
    if (flags & 32) {
        b[32] = 0;
        return size;
    }
    b[size] = (uint8_t)count;
    if (count)
        b[size + 4] = 13;
    if (count > 1)
        b[size + 8] = 27;
    return size + b[32];
}

static lu_package* make_asset(const uint8_t* data, size_t n, const lu_tagged_stream_range* range) {
    const char* names[] = {
        "None",   "/Script/CoreUObject", "Package",     "Class",         "Object", "Values",
        "Points", "ArrayProperty",       "IntProperty", "ObjectProperty"};
    lu_package* p = lu_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    uint32_t i = 0;
    for (size_t j = 0; j < sizeof(names) / sizeof(names[0]); ++j)
        CHECK(lu_package_add_name(p, names[j], &i, NULL) == LU_OK && i == j);
    lu_import_info imp = {0};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(lu_package_add_import(p, &imp, &i, NULL) == LU_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(lu_package_add_import(p, &imp, &i, NULL) == LU_OK);
    lu_export_info exp = {0};
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = (int64_t)range->offset;
    exp.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(lu_package_add_export(p, &exp, data, n, &i, NULL) == LU_OK && i == 0);
    return p;
}

static lu_package* write_reopen(lu_package* input) {
    uint8_t* bytes = NULL;
    size_t len = 0;
    CHECK(lu_package_write_memory(input, NULL, &bytes, &len, NULL) == LU_OK);
    lu_package* result = lu_package_open_memory(bytes, len, NULL, NULL);
    CHECK(result);
    lu_buffer_release(bytes);
    lu_package_release(input);
    return result;
}

static void package_test(void) {
    uint8_t export_bytes[256] = {0xab};
    size_t size = 1;
    size += emit(export_bytes + size, 8, 0, 0, 0);
    const size_t value_offset = size + TAG;
    size += emit(export_bytes + size, 8, 0, 2, 0);
    size += emit(export_bytes + size, 8, 4, 1, 0);
    size += emit(export_bytes + size, 9, 0, 1, 0);
    size += 8;
    const lu_tagged_stream_range range = {1, size - 1, 0, 0};
    export_bytes[size++] = 0xcd;
    lu_package* p = make_asset(export_bytes, size, &range);
    if (!p)
        return;
    p = write_reopen(p);
    if (!p)
        return;
    uint32_t count = 99, kind = 99;
    lu_numeric_value values[2] = {0};
    CHECK(lu_package_get_numeric_array(p, &range, 0, NULL, 0, &count, &kind, NULL) == LU_OK &&
          count == 0 && kind == LU_NUMERIC_INT32);
    CHECK(lu_package_set_numeric_array(p, &range, 0, kind, NULL, 0, NULL) == LU_OK);
    CHECK(lu_package_get_numeric_array(p, &range, 1, values, 2, &count, &kind, NULL) == LU_OK &&
          count == 2 && kind == LU_NUMERIC_INT32 && values[0].value.i32 == 13 &&
          values[1].value.i32 == 27);
    CHECK(lu_package_set_numeric_array(p, &range, 1, kind, values, 1, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_set_numeric_array(p, &range, 1, LU_NUMERIC_UINT32, values, 2, NULL) ==
          LU_ERROR_INVALID_ARGUMENT);
    count = kind = 99;
    for (uint32_t i = 2; i <= 3; ++i) {
        CHECK(lu_package_get_numeric_array(p, &range, i, values, 2, &count, &kind, NULL) ==
                  LU_ERROR_UNSUPPORTED_OPERATION &&
              count == 99 && kind == 99);
        CHECK(lu_package_set_numeric_array(p, &range, i, LU_NUMERIC_INT32, values, 2, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION);
    }
    const uint8_t* bytes = NULL;
    size_t n = 0;
    CHECK(lu_package_get_export_payload(p, 0, &bytes, &n, NULL) == LU_OK && bytes && n == size &&
          !memcmp(bytes, export_bytes, size));
    values[0].value.i32 = 5;
    values[1].value.i32 = 17;
    CHECK(lu_package_set_numeric_array(p, &range, 1, LU_NUMERIC_INT32, values, 2, NULL) == LU_OK);
    p = write_reopen(p);
    if (!p)
        return;
    export_bytes[value_offset + 4] = 5;
    export_bytes[value_offset + 8] = 17;
    CHECK(lu_package_get_numeric_array(p, &range, 1, values, 2, &count, &kind, NULL) == LU_OK &&
          count == 2 && kind == LU_NUMERIC_INT32 && values[0].value.i32 == 5 &&
          values[1].value.i32 == 17);
    CHECK(lu_package_get_export_payload(p, 0, &bytes, &n, NULL) == LU_OK && bytes && n == size &&
          !memcmp(bytes, export_bytes, size));
    lu_export_info info = {0};
    CHECK(lu_package_get_export(p, 0, &info, NULL) == LU_OK && info.has_script_offsets &&
          info.script_serialization_start_offset == (int64_t)range.offset &&
          info.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    lu_package_release(p);
}

static void unsupported(uint8_t flags, int delta, lu_status expected) {
    uint8_t bytes[80] = {0};
    const size_t n = emit(bytes, 8, flags, 1, delta) + 8;
    const lu_tagged_stream_range range = {0, n, 0, 0};
    lu_package* p = make_asset(bytes, n, &range);
    if (!p)
        return;
    lu_numeric_value value = {0};
    value.kind = LU_NUMERIC_INT32;
    value.value.i32 = 99;
    uint32_t count = 99, kind = 99;
    CHECK(lu_package_get_numeric_array(p, &range, 0, &value, 1, &count, &kind, NULL) == expected &&
          value.value.i32 == 99 && count == 99 && kind == 99);
    CHECK(lu_package_set_numeric_array(p, &range, 0, LU_NUMERIC_INT32, &value, 1, NULL) ==
          expected);
    const uint8_t* after = NULL;
    size_t len = 0;
    CHECK(lu_package_get_export_payload(p, 0, &after, &len, NULL) == LU_OK && after && len == n &&
          !memcmp(after, bytes, n));
    lu_package_release(p);
}

int main(void) {
    raw_tests();
    package_test();
    unsupported(0, -1, LU_ERROR_MALFORMED_PROPERTY);
    unsupported(0, 1, LU_ERROR_MALFORMED_PROPERTY);
    unsupported(8, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    unsupported(32, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    unsupported(64, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    return Failures != 0;
}
