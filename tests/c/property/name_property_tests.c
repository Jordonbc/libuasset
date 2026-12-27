// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/name_property.h>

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

enum {
    FIELD_NAME = 6,
    NAME_TYPE = 7,
    BASE_OLD = 8,
    BASE_NEW = 9,
    OPAQUE_TYPE = 10,
    HEADER_BYTES = 25
};
static const char* GNames[] = {
    "None",      "/Script/CoreUObject", "Package", "Class",   "Object",         "Asset",
    "Selection", "NameProperty",        "Initial", "Changed", "UnknownProperty"};

static uasset_package* fixture(const uint8_t* bytes, size_t size,
                               const uasset_tagged_stream_range* range) {
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    uint32_t i;
    for (size_t j = 0; j < sizeof(GNames) / sizeof(GNames[0]); ++j)
        CHECK(uasset_package_add_name(p, GNames[j], &i, NULL) == UASSET_OK && i == j);
    uasset_import_info imp = {0};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p, &imp, &i, NULL) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p, &imp, &i, NULL) == UASSET_OK);
    uasset_export_info exp = {0};
    exp.class_index = -2;
    exp.object_name.index = 5;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = (int64_t)range->offset;
    exp.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(uasset_package_add_export(p, &exp, bytes, size, &i, NULL) == UASSET_OK);
    return p;
}

static uasset_package* reopen(uasset_package* p) {
    uint8_t* wire = NULL;
    size_t size = 0;
    CHECK(uasset_package_write_memory(p, NULL, &wire, &size, NULL) == UASSET_OK);
    uasset_package* reopened = uasset_package_open_memory(wire, size, NULL, NULL);
    CHECK(reopened);
    uasset_buffer_release(wire);
    uasset_package_release(p);
    return reopened;
}

static void word(uint8_t* bytes, uint32_t value) {
    for (size_t j = 0; j < 4; ++j)
        bytes[j] = (uint8_t)(value >> (j * 8));
}

static size_t tag(uint8_t* bytes, uint8_t type, uint8_t flags, uint8_t width, uint32_t value_index,
                  uint32_t value_number) {
    memset(bytes, 0, 64);
    bytes[0] = FIELD_NAME;
    bytes[8] = type;
    bytes[20] = width;
    bytes[24] = flags;
    size_t offset = HEADER_BYTES;
    if (flags & 4) {
        bytes[offset++] = 2;
        bytes[offset++] = 0;
        bytes[offset] = 1;
        offset += 4;
    }
    if (flags & 32)
        return offset;
    word(bytes + offset, value_index);
    word(bytes + offset + 4, value_number);
    return offset + width;
}

static void exact_bytes(uasset_package* p, const uint8_t* want, size_t n) {
    const uint8_t* got = NULL;
    size_t length = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &got, &length, NULL) == UASSET_OK && got &&
          length == n && memcmp(got, want, n) == 0);
}

static uint32_t selection(uasset_package* p, const uasset_tagged_stream_range* range) {
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(p, range, &list, NULL) == UASSET_OK);
    uint32_t selected = UINT32_MAX, matches = 0;
    for (uint32_t i = 0; i < uasset_tagged_property_list_count(list); ++i) {
        uasset_tagged_property_info info = {0};
        uasset_string name = {0}, type = {0};
        CHECK(uasset_tagged_property_list_get(list, i, &info, NULL) == UASSET_OK);
        CHECK(uasset_package_resolve_name(p, info.name, &name, NULL) == UASSET_OK);
        CHECK(uasset_package_resolve_name(p, info.root_type, &type, NULL) == UASSET_OK);
        if (name.data && type.data && strcmp(name.data, "Selection") == 0 &&
            strcmp(type.data, "NameProperty") == 0) {
            selected = i;
            ++matches;
        }
        uasset_string_release(&name);
        uasset_string_release(&type);
    }
    uasset_tagged_property_list_release(list);
    CHECK(matches == 1);
    return matches == 1 ? selected : UINT32_MAX;
}

static void direct(uasset_package* p) {
    uint8_t raw[12] = {0};
    uasset_name_ref value = {99, 99};
    CHECK(uasset_package_decode_name_value(p, raw, 8, &value, NULL) == UASSET_OK &&
          value.index == 0 && value.number == 0);
    word(raw, BASE_NEW);
    word(raw + 4, UINT32_C(0x80000000));
    CHECK(uasset_package_decode_name_value(p, raw, 8, &value, NULL) == UASSET_OK &&
          value.index == BASE_NEW && value.number == INT32_MIN);
    uint8_t out[10] = {0x99, 0, 0, 0, 0, 0, 0, 0, 0, 0x88};
    CHECK(uasset_package_encode_name_value(p, value, out + 1, 8, NULL) == UASSET_OK &&
          !memcmp(out + 1, raw, 8) && out[0] == 0x99 && out[9] == 0x88);
    CHECK(uasset_package_encode_name_value(p, (uasset_name_ref){-1, 4}, out + 1, 8, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          !memcmp(out + 1, raw, 8));
    CHECK(uasset_package_encode_name_value(p, (uasset_name_ref){BASE_NEW, 0}, out + 1, 7, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          !memcmp(out + 1, raw, 8));
    value.index = value.number = 99;
    for (size_t n = 0; n < sizeof(raw); ++n)
        if (n != 8)
            CHECK(uasset_package_decode_name_value(p, raw, n, &value, NULL) ==
                      UASSET_ERROR_MALFORMED_PROPERTY &&
                  value.index == 99 && value.number == 99);
    word(raw, (uint32_t)(sizeof(GNames) / sizeof(GNames[0])));
    CHECK(uasset_package_decode_name_value(p, raw, 8, &value, NULL) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          value.index == 99 && value.number == 99);
    word(raw, UINT32_MAX);
    CHECK(uasset_package_decode_name_value(p, raw, 8, &value, NULL) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          value.index == 99 && value.number == 99);
}

static void roundtrip(void) {
    uint8_t raw[200] = {0xab, 0xcd};
    size_t n = 2;
    n += tag(raw + n, OPAQUE_TYPE, 0, 5, 0xDDCCBBAA, 0xEE);
    const size_t value_offset = n + HEADER_BYTES;
    n += tag(raw + n, NAME_TYPE, 0, 8, BASE_OLD, 4);
    n += 8;
    const uasset_tagged_stream_range range = {2, n - 2, 0, 0};
    raw[n++] = 0xff;
    uasset_package* p = fixture(raw, n, &range);
    if (!p)
        return;
    p = reopen(p);
    if (!p)
        return;
    const uint32_t ordinal = selection(p, &range);
    uasset_name_ref v = {99, 99};
    CHECK(uasset_package_get_name_property(p, &range, ordinal, &v, NULL) == UASSET_OK &&
          v.index == BASE_OLD && v.number == 4);
    CHECK(uasset_package_get_name_property(p, &range, 0, &v, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          v.index == BASE_OLD && v.number == 4);
    direct(p);
    const uint32_t before_names = uasset_package_name_count(p);
    CHECK(uasset_package_set_name_property(p, &range, ordinal, (uasset_name_ref){100, 0}, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_name_property(p, &range, 0, (uasset_name_ref){BASE_NEW, 0}, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    exact_bytes(p, raw, n);
    CHECK(uasset_package_set_name_property(p, &range, ordinal, (uasset_name_ref){BASE_NEW, 19},
                                           NULL) == UASSET_OK);
    p = reopen(p);
    if (!p)
        return;
    word(raw + value_offset, BASE_NEW);
    word(raw + value_offset + 4, 19);
    exact_bytes(p, raw, n);
    CHECK(uasset_package_get_name_property(p, &range, selection(p, &range), &v, NULL) ==
              UASSET_OK &&
          v.index == BASE_NEW && v.number == 19);
    uasset_string text = {0};
    CHECK(uasset_package_resolve_name(p, v, &text, NULL) == UASSET_OK && text.data &&
          strcmp(text.data, "Changed_19") == 0);
    uasset_string_release(&text);
    CHECK(uasset_package_set_name_property(p, &range, ordinal, (uasset_name_ref){0, 0}, NULL) ==
          UASSET_OK);
    p = reopen(p);
    if (!p)
        return;
    memset(raw + value_offset, 0, 8);
    exact_bytes(p, raw, n);
    CHECK(uasset_package_name_count(p) == before_names);
    CHECK(uasset_package_get_name_property(p, &range, ordinal, &v, NULL) == UASSET_OK &&
          v.index == 0 && v.number == 0);
    CHECK(uasset_package_resolve_name(p, v, &text, NULL) == UASSET_OK && text.data &&
          strcmp(text.data, "None") == 0);
    uasset_string_release(&text);
    uasset_export_info info = {0};
    CHECK(uasset_package_get_export(p, 0, &info, NULL) == UASSET_OK && info.has_script_offsets &&
          info.script_serialization_start_offset == (int64_t)range.offset &&
          info.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    uasset_package_release(p);
}

static void reject(uint8_t flags, uint8_t width, uint32_t index, uasset_status expected) {
    uint8_t raw[80] = {0};
    const size_t n = tag(raw, NAME_TYPE, flags, width, index, 9) + 8;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(raw, n, &range);
    if (!p)
        return;
    uasset_name_ref v = {99, 99};
    CHECK(uasset_package_get_name_property(p, &range, 0, &v, NULL) == expected && v.index == 99 &&
          v.number == 99);
    CHECK(uasset_package_set_name_property(p, &range, 0, (uasset_name_ref){BASE_OLD, 0}, NULL) ==
          expected);
    exact_bytes(p, raw, n);
    uasset_package_release(p);
}

int main(void) {
    roundtrip();
    reject(0, 7, BASE_OLD, UASSET_ERROR_MALFORMED_PROPERTY);
    reject(0, 9, BASE_OLD, UASSET_ERROR_MALFORMED_PROPERTY);
    reject(0, 8, UINT32_MAX, UASSET_ERROR_MALFORMED_PROPERTY);
    reject(0, 8, 0xFF, UASSET_ERROR_MALFORMED_PROPERTY);
    reject(8, 8, BASE_OLD, UASSET_ERROR_UNSUPPORTED_OPERATION);
    reject(32, 0, BASE_OLD, UASSET_ERROR_UNSUPPORTED_OPERATION);
    reject(64, 8, BASE_OLD, UASSET_ERROR_UNSUPPORTED_OPERATION);
    reject(4, 8, BASE_OLD, UASSET_ERROR_UNSUPPORTED_OPERATION);
    return Failures != 0;
}
