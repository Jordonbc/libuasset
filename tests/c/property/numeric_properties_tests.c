// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/numeric.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

/** Independently specified little-endian wire vectors, not obtained from the writer. */
struct sample {
    uint32_t kind;
    const char* type;
    size_t width;
    uint8_t le[8];
};
static const struct sample GSamples[] = {
    {UASSET_NUMERIC_INT8, "Int8Property", 1, {0x80}},
    {UASSET_NUMERIC_INT16, "Int16Property", 2, {0x34, 0x80}},
    {UASSET_NUMERIC_INT32, "IntProperty", 4, {0xfe, 0xff, 0xff, 0xff}},
    {UASSET_NUMERIC_INT64, "Int64Property", 8, {0, 0, 0, 0, 0, 0, 0, 0x80}},
    {UASSET_NUMERIC_UINT16, "UInt16Property", 2, {0xcd, 0xab}},
    {UASSET_NUMERIC_UINT32, "UInt32Property", 4, {0x78, 0x56, 0x34, 0xf2}},
    {UASSET_NUMERIC_UINT64, "UInt64Property", 8, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0xf8}},
    {UASSET_NUMERIC_FLOAT, "FloatProperty", 4, {0x45, 0x23, 0xc1, 0x7f}},
    {UASSET_NUMERIC_DOUBLE, "DoubleProperty", 8, {0, 0, 0, 0, 0, 0, 0, 0x80}}};
enum { SAMPLE_COUNT = sizeof(GSamples) / sizeof(GSamples[0]), MAX_PAYLOAD = 512 };

static void check_value(const uasset_numeric_value* v) {
    uint32_t fbits;
    uint64_t dbits;
    switch (v->kind) {
    case UASSET_NUMERIC_INT8:
        CHECK(v->value.i8 == INT8_MIN);
        break;
    case UASSET_NUMERIC_INT16:
        CHECK(v->value.i16 == -32716);
        break;
    case UASSET_NUMERIC_INT32:
        CHECK(v->value.i32 == -2);
        break;
    case UASSET_NUMERIC_INT64:
        CHECK(v->value.i64 == INT64_MIN);
        break;
    case UASSET_NUMERIC_UINT16:
        CHECK(v->value.u16 == 0xabcdU);
        break;
    case UASSET_NUMERIC_UINT32:
        CHECK(v->value.u32 == UINT32_C(0xf2345678));
        break;
    case UASSET_NUMERIC_UINT64:
        CHECK(v->value.u64 == UINT64_C(0xf877665544332211));
        break;
    case UASSET_NUMERIC_FLOAT:
        memcpy(&fbits, &v->value.f32, sizeof(fbits));
        CHECK(fbits == UINT32_C(0x7fc12345));
        break;
    case UASSET_NUMERIC_DOUBLE:
        memcpy(&dbits, &v->value.f64, sizeof(dbits));
        CHECK(dbits == UINT64_C(0x8000000000000000));
        break;
    default:
        CHECK(0);
    }
}

static void direct_codec(void) {
    for (size_t i = 0; i < SAMPLE_COUNT; ++i) {
        const struct sample* s = &GSamples[i];
        for (uint8_t swapped = 0; swapped <= 1; ++swapped) {
            uint8_t wire[8] = {0}, written[10], before[10];
            uasset_numeric_value value = {0}, sentinel = {0};
            for (size_t j = 0; j < s->width; ++j)
                wire[j] = s->le[swapped ? s->width - 1 - j : j];
            CHECK(uasset_numeric_decode(s->kind, swapped, wire, s->width, &value, NULL) ==
                  UASSET_OK);
            CHECK(value.kind == s->kind);
            check_value(&value);
            memset(written, 0xa5, sizeof(written));
            CHECK(uasset_numeric_encode(&value, swapped, written + 1, s->width, NULL) == UASSET_OK);
            CHECK(!memcmp(written + 1, wire, s->width) && written[0] == 0xa5 &&
                  written[s->width + 1] == 0xa5);
            sentinel.kind = UINT32_MAX;
            CHECK(uasset_numeric_decode(s->kind, swapped, wire, s->width - 1, &sentinel, NULL) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(uasset_numeric_decode(s->kind, swapped, wire, s->width + 1, &sentinel, NULL) ==
                      UASSET_ERROR_MALFORMED_PROPERTY &&
                  sentinel.kind == UINT32_MAX);
            memcpy(before, written, sizeof(written));
            CHECK(uasset_numeric_encode(&value, swapped, written, s->width - 1, NULL) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(!memcmp(before, written, sizeof(written)));
        }
    }
    {
        uint8_t wire[] = {0, 0, 0x80, 0x7f};
        uasset_numeric_value v = {0};
        uasset_error e;
        CHECK(uasset_numeric_decode(UASSET_NUMERIC_FLOAT, 0, wire, sizeof(wire), &v, &e) ==
              UASSET_OK);
        CHECK(uasset_numeric_encode(&v, 1, wire, sizeof(wire), &e) == UASSET_OK);
        CHECK(wire[0] == 0x7f && wire[1] == 0x80 && wire[2] == 0 && wire[3] == 0);
        CHECK(uasset_numeric_decode(UINT32_MAX, 0, wire, sizeof(wire), &v, &e) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_numeric_decode(UASSET_NUMERIC_FLOAT, 2, wire, sizeof(wire), &v, &e) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_numeric_encode(NULL, 0, wire, sizeof(wire), &e) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

/** Construct one little-endian modern property tag independently. All indices
 * fit in one byte for this corpus; remaining FName/size bytes are zero. */
static size_t append_tag(uint8_t* data, uint8_t typename_index, const uint8_t* wire, size_t width) {
    enum { HEADER_BYTES = 25, NAME_INDEX = 6 };
    memset(data, 0, HEADER_BYTES);
    data[0] = NAME_INDEX;
    data[8] = typename_index;
    data[20] = (uint8_t)width;
    memcpy(data + HEADER_BYTES, wire, width);
    return HEADER_BYTES + width;
}

static void package_roundtrip(void) {
    const char* names[] = {"None",   "/Script/CoreUObject", "Package", "Class",
                           "Object", "NumericAsset",        "Value",   "OpaqueProperty"};
    uint8_t payload[MAX_PAYLOAD] = {0}, expected[MAX_PAYLOAD], opaque[] = {0xbe, 0xad, 0x7f};
    size_t at = 0, index_offsets[SAMPLE_COUNT];
    uint32_t idx;
    uasset_error e;
    uasset_package* package = uasset_package_create(&e);
    uasset_import_info imp = {0};
    uasset_export_info exp = {0};
    uasset_tagged_stream_range range = {0};
    uasset_numeric_value v = {0};
    uint8_t* saved = NULL;
    size_t saved_size = 0;
    CHECK(package != NULL);
    if (!package)
        return;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        CHECK(uasset_package_add_name(package, names[i], &idx, &e) == UASSET_OK && idx == i);
    }
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(package, &imp, &idx, &e) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(package, &imp, &idx, &e) == UASSET_OK);
    payload[at++] = 0xdd;
    range.offset = at;
    payload[at++] = 0;
    range.class_stream = 1;
    at += append_tag(payload + at, 7, opaque, sizeof(opaque));
    for (size_t i = 0; i < SAMPLE_COUNT; ++i) {
        const struct sample* s = &GSamples[i];
        CHECK(uasset_package_add_name(package, s->type, &idx, &e) == UASSET_OK);
        at += append_tag(payload + at, (uint8_t)idx, s->le, s->width);
        index_offsets[i] = at - s->width;
    }
    at += 8; /* None (i32 zero index, i32 zero number). */
    range.length = at - range.offset;
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = (int64_t)range.offset;
    exp.script_serialization_end_offset = (int64_t)at;
    payload[at++] = 0xee;
    memcpy(expected, payload, at);
    CHECK(uasset_package_add_export(package, &exp, payload, at, &idx, &e) == UASSET_OK && idx == 0);
    CHECK(uasset_package_write_memory(package, NULL, &saved, &saved_size, &e) == UASSET_OK);
    uasset_package_release(package);
    package = uasset_package_open_memory(saved, saved_size, NULL, &e);
    uasset_buffer_release(saved);
    saved = NULL;
    CHECK(package != NULL);
    if (!package)
        return;
    CHECK(uasset_package_get_numeric_property(package, &range, 0, &v, &e) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_numeric_property(package, &range, 0, &v, &e) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_get_numeric_property(package, &range, SAMPLE_COUNT + 1, &v, &e) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    ++range.length;
    CHECK(uasset_package_get_numeric_property(package, &range, 1, &v, &e) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    --range.length;
    for (size_t i = 0; i < SAMPLE_COUNT; ++i) {
        const struct sample* s = &GSamples[i];
        uint8_t changed[8] = {0};
        CHECK(uasset_package_get_numeric_property(package, &range, (uint32_t)i + 1, &v, &e) ==
              UASSET_OK);
        CHECK(v.kind == s->kind);
        check_value(&v);
        v.kind = UINT32_MAX;
        CHECK(uasset_package_set_numeric_property(package, &range, (uint32_t)i + 1, &v, &e) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        memcpy(changed, s->le, s->width);
        changed[0] ^= 0x01U;
        CHECK(uasset_numeric_decode(s->kind, 0, changed, s->width, &v, &e) == UASSET_OK);
        CHECK(uasset_package_set_numeric_property(package, &range, (uint32_t)i + 1, &v, &e) ==
              UASSET_OK);
        expected[index_offsets[i]] ^= 0x01U;
    }
    CHECK(uasset_package_write_memory(package, NULL, &saved, &saved_size, &e) == UASSET_OK);
    uasset_package_release(package);
    package = uasset_package_open_memory(saved, saved_size, NULL, &e);
    uasset_buffer_release(saved);
    CHECK(package != NULL);
    if (!package)
        return;
    {
        const uint8_t* read = NULL;
        size_t length = 0;
        CHECK(uasset_package_get_export_payload(package, 0, &read, &length, &e) == UASSET_OK &&
              read && length == at);
        if (read && length == at)
            CHECK(!memcmp(read, expected, at));
        CHECK(uasset_package_get_export(package, 0, &exp, &e) == UASSET_OK);
        CHECK(exp.script_serialization_start_offset == (int64_t)range.offset &&
              exp.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    }
    uasset_package_release(package);
}

int main(void) {
    direct_codec();
    package_roundtrip();
    return GFailures ? 1 : 0;
}
