// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/enum_property.h>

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
    FIELD = 6,
    BYTE_TYPE = 7,
    ENUM_TYPE = 8,
    ENUM_PATH = 9,
    INT_TYPE = 10,
    FLOAT_TYPE = 11,
    ENTRY = 12,
    UNKNOWN_ENTRY = 13,
    OPAQUE = 14
};

static void word(uint8_t* b, uint32_t n) {
    for (size_t i = 0; i < 4; ++i)
        b[i] = (uint8_t)(n >> (i * 8));
}

static size_t tag(uint8_t* b, uint8_t type, uint8_t children, uint8_t path, uint8_t underlying,
                  uint8_t flags, uint8_t width, uint32_t first, uint32_t second) {
    memset(b, 0, 64);
    b[0] = FIELD;
    b[8] = type;
    b[16] = children;
    size_t n = 20;
    if (children) {
        b[n] = path;
        n += 12;
    }
    if (children > 1) {
        b[n] = underlying;
        n += 12;
    }
    b[n] = width;
    n += 4;
    b[n++] = flags;
    if (flags & 4) {
        b[n++] = 2;
        b[n++] = 0;
        b[n] = 1;
        n += 4;
    }
    if (flags & 32)
        return n;
    word(b + n, first);
    word(b + n + 4, second);
    return n + width;
}

static uasset_stored_enum_value enum_value(uint32_t kind, int32_t index, int32_t number) {
    uasset_stored_enum_value result = {0};
    result.kind = kind;
    result.entry.index = index;
    result.entry.number = number;
    return result;
}

static uasset_package* fixture(const uint8_t* payload, size_t n,
                               const uasset_tagged_stream_range* range) {
    const char* names[] = {"None",
                           "/Script/CoreUObject",
                           "Package",
                           "Class",
                           "Object",
                           "Asset",
                           "Selection",
                           "ByteProperty",
                           "EnumProperty",
                           "/Script/Test.EState",
                           "IntProperty",
                           "FloatProperty",
                           "EState::Initial",
                           "UnknownEnumerator",
                           "UnknownType"};
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    uint32_t index;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        CHECK(uasset_package_add_name(p, names[i], &index, NULL) == UASSET_OK);
    uasset_import_info imp = {0};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p, &imp, &index, NULL) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p, &imp, &index, NULL) == UASSET_OK);
    uasset_export_info e = {0};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    e.script_serialization_start_offset = (int64_t)range->offset;
    e.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(uasset_package_add_export(p, &e, payload, n, &index, NULL) == UASSET_OK);
    return p;
}

static void enum_schema_members_are_independent_of_tag_limit(void) {
    uint8_t raw[160] = {0};
    size_t n = 1U;
    n += tag(raw + n, ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 0, 8, ENTRY, 0);
    n += 8U;
    const uasset_tagged_stream_range range = {1, n - 1U, 0, 0};
    raw[n++] = 0xea;
    uasset_package* p = fixture(raw, n, &range);
    CHECK(p != NULL);
    if (p == NULL) {
        return;
    }
    uint8_t* bytes = NULL;
    size_t count = 0U;
    CHECK(uasset_package_write_memory(p, NULL, &bytes, &count, NULL) == UASSET_OK);
    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_property_tags = 1U;
    uasset_error error = {0};
    uasset_package* loaded =
        uasset_package_open_memory_with_limits(bytes, count, NULL, &limits, &error);
    CHECK(loaded != NULL);
    if (loaded != NULL) {
        static const uasset_enum_member members[] = {
            {"EState::Initial", 0},
            {"EState::Running", 5},
        };
        uasset_enum_schema schema = {0};
        schema.struct_size = sizeof(schema);
        schema.members = members;
        schema.member_count = 2U;
        uasset_stored_enum_value raw_value = {0};
        uasset_enum_resolved_value resolved = {0};
        CHECK(uasset_package_get_enum_property_resolved(loaded, &range, 0U, &schema, &raw_value,
                                                        &resolved, &error) == UASSET_OK);
        CHECK(resolved.resolution == UASSET_ENUM_RESOLUTION_MEMBER && resolved.value == 0);
        uasset_package_release(loaded);
    }
    uasset_buffer_release(bytes);
    uasset_package_release(p);
}

static uasset_package* reopen(uasset_package* p) {
    uint8_t* data = NULL;
    size_t n = 0;
    CHECK(uasset_package_write_memory(p, NULL, &data, &n, NULL) == UASSET_OK);
    uasset_package* q = uasset_package_open_memory(data, n, NULL, NULL);
    CHECK(q);
    uasset_buffer_release(data);
    uasset_package_release(p);
    return q;
}

static void same(uasset_package* p, const uint8_t* raw, size_t n) {
    const uint8_t* view = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &view, &size, NULL) == UASSET_OK && view &&
          size == n && memcmp(view, raw, n) == 0);
}

static void roundtrip(void) {
    uint8_t raw[256] = {0xda};
    size_t n = 1;
    n += tag(raw + n, OPAQUE, 0, 0, 0, 0, 2, 0x1234, 0);
    const size_t byte_offset = n + 25;
    n += tag(raw + n, BYTE_TYPE, 0, 0, 0, 0, 1, 0xff, 0);
    const size_t attached_offset = n + 37;
    n += tag(raw + n, BYTE_TYPE, 1, ENUM_PATH, 0, 0, 8, ENTRY, 0);
    const size_t strong_offset = n + 49;
    n += tag(raw + n, ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 0, 8, UNKNOWN_ENTRY, 9);
    n += 8;
    const uasset_tagged_stream_range range = {1, n - 1, 0, 0};
    raw[n++] = 0xea;

    uasset_package* p = fixture(raw, n, &range);
    if (!p)
        return;
    p = reopen(p);
    if (!p)
        return;
    const uint32_t names = uasset_package_name_count(p);
    uint8_t b = 99;
    uasset_stored_enum_value out = {0};
    CHECK(uasset_package_get_byte_property(p, &range, 1, &b, NULL) == UASSET_OK && b == 0xff);
    CHECK(uasset_package_get_enum_property(p, &range, 1, &out, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          out.kind == 0);
    CHECK(uasset_package_get_byte_property(p, &range, 2, &b, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          b == 0xff);
    CHECK(uasset_package_set_byte_property(p, &range, 2, 0x38, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_get_enum_property(p, &range, 2, &out, NULL) == UASSET_OK &&
          out.kind == UASSET_ENUM_BYTE_BACKED && out.entry.index == ENTRY &&
          out.entry.number == 0 && out.has_enum_path == 1 && out.enum_path.index == ENUM_PATH &&
          out.enum_path.number == 0 && out.has_underlying_type == 0);
    CHECK(uasset_package_get_enum_property(p, &range, 3, &out, NULL) == UASSET_OK &&
          out.kind == UASSET_ENUM_STRONG && out.entry.index == UNKNOWN_ENTRY &&
          out.entry.number == 9 && out.has_enum_path == 1 && out.enum_path.index == ENUM_PATH &&
          out.enum_path.number == 0 && out.has_underlying_type == 1 &&
          out.underlying_type.index == INT_TYPE && out.underlying_type.number == 0);
    uasset_string enum_text = {0};
    CHECK(uasset_package_resolve_name(p, out.enum_path, &enum_text, NULL) == UASSET_OK &&
          enum_text.data != NULL && strcmp(enum_text.data, "/Script/Test.EState") == 0);
    uasset_string_release(&enum_text);
    uasset_string underlying_text = {0};
    CHECK(uasset_package_resolve_name(p, out.underlying_type, &underlying_text, NULL) ==
              UASSET_OK &&
          underlying_text.data != NULL && strcmp(underlying_text.data, "IntProperty") == 0);
    uasset_string_release(&underlying_text);
    const uasset_stored_enum_value for_byte = enum_value(UASSET_ENUM_BYTE_BACKED, UNKNOWN_ENTRY, 4);
    const uasset_stored_enum_value for_strong = enum_value(UASSET_ENUM_STRONG, 0, 0);
    CHECK(uasset_package_set_enum_property(p, &range, 3, for_byte, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_enum_property(p, &range, 0, for_strong, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_enum_property(p, &range, 3, enum_value(UASSET_ENUM_STRONG, 999, 0),
                                           NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    same(p, raw, n);
    CHECK(uasset_package_set_byte_property(p, &range, 1, 0xbc, NULL) == UASSET_OK);
    CHECK(uasset_package_set_enum_property(p, &range, 2, for_byte, NULL) == UASSET_OK);
    CHECK(uasset_package_set_enum_property(p, &range, 3, for_strong, NULL) == UASSET_OK);
    p = reopen(p);
    if (!p)
        return;
    raw[byte_offset] = 0xbc;
    word(raw + attached_offset, UNKNOWN_ENTRY);
    word(raw + attached_offset + 4, 4);
    memset(raw + strong_offset, 0, 8);
    same(p, raw, n);
    CHECK(uasset_package_name_count(p) == names);
    CHECK(uasset_package_get_enum_property(p, &range, 2, &out, NULL) == UASSET_OK &&
          out.kind == UASSET_ENUM_BYTE_BACKED && out.entry.index == UNKNOWN_ENTRY &&
          out.entry.number == 4 && out.has_enum_path == 1 && out.enum_path.index == ENUM_PATH &&
          out.has_underlying_type == 0);
    CHECK(uasset_package_get_enum_property(p, &range, 3, &out, NULL) == UASSET_OK &&
          out.kind == UASSET_ENUM_STRONG && out.entry.index == 0 && out.entry.number == 0 &&
          out.has_enum_path == 1 && out.enum_path.index == ENUM_PATH &&
          out.has_underlying_type == 1 && out.underlying_type.index == INT_TYPE);
    CHECK(uasset_package_get_byte_property(p, &range, 1, &b, NULL) == UASSET_OK && b == 0xbc);
    uasset_export_info e = {0};
    CHECK(uasset_package_get_export(p, 0, &e, NULL) == UASSET_OK &&
          e.script_serialization_start_offset == (int64_t)range.offset &&
          e.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    uasset_package_release(p);
}

static void reject(uint8_t type, uint8_t children, uint8_t path, uint8_t underlying, uint8_t flags,
                   uint8_t width, int32_t index, uasset_status want, int enum_api) {
    uint8_t raw[84] = {0};
    const size_t n =
        tag(raw, type, children, path, underlying, flags, width, (uint32_t)index, 0) + 8;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(raw, n, &range);
    if (!p)
        return;
    if (enum_api) {
        uasset_stored_enum_value out = {0};
        CHECK(uasset_package_get_enum_property(p, &range, 0, &out, NULL) == want && out.kind == 0 &&
              out.entry.index == 0);
        CHECK(uasset_package_set_enum_property(p, &range, 0, enum_value(UASSET_ENUM_STRONG, 0, 0),
                                               NULL) == want);
    } else {
        uint8_t out = 99;
        CHECK(uasset_package_get_byte_property(p, &range, 0, &out, NULL) == want && out == 99);
        CHECK(uasset_package_set_byte_property(p, &range, 0, 0, NULL) == want);
    }
    same(p, raw, n);
    uasset_package_release(p);
}

int main(void) {
    roundtrip();
    enum_schema_members_are_independent_of_tag_limit();
    reject(ENUM_TYPE, 1, ENUM_PATH, 0, 0, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, FLOAT_TYPE, 0, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, 0, INT_TYPE, 0, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(INT_TYPE, 0, 0, 0, 0, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 8, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 4, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 64, 8, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 32, 0, ENTRY, UASSET_ERROR_UNSUPPORTED_OPERATION, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 0, 8, -1, UASSET_ERROR_MALFORMED_PROPERTY, 1);
    reject(ENUM_TYPE, 2, ENUM_PATH, INT_TYPE, 0, 4, ENTRY, UASSET_ERROR_MALFORMED_PROPERTY, 1);
    reject(BYTE_TYPE, 1, ENUM_PATH, 0, 0, 1, 255, UASSET_ERROR_MALFORMED_PROPERTY, 1);
    reject(BYTE_TYPE, 0, 0, 0, 0, 8, ENTRY, UASSET_ERROR_MALFORMED_PROPERTY, 0);
    return Failures != 0;
}
