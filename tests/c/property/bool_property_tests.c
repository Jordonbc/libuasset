#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/numeric.h>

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
    FLAG_OFFSET = 24,
    ARRAY_INDEX = 1,
    GUID = 2,
    EXTENSION = 4,
    NATIVE = 8,
    TRUE_BIT = 16,
    SKIP = 32,
    UNKNOWN = 64,
    BOOL_NAME = 6,
    BOOL_TYPE = 7,
    INT_TYPE = 8
};

static void direct(void) {
    uint8_t out = 89, wire[4] = {0};
    CHECK(lu_bool_value_decode(wire, 1, &out, NULL) == LU_OK && out == 0);
    wire[0] = 1;
    CHECK(lu_bool_value_decode(wire, 1, &out, NULL) == LU_OK && out == 1);
    out = 89;
    CHECK(lu_bool_value_decode(wire, 4, &out, NULL) == LU_ERROR_MALFORMED_PROPERTY && out == 89);
    CHECK(lu_bool_value_decode(wire, 0, &out, NULL) == LU_ERROR_MALFORMED_PROPERTY && out == 89);
    wire[0] = 2;
    CHECK(lu_bool_value_decode(wire, 1, &out, NULL) == LU_ERROR_MALFORMED_PROPERTY && out == 89);
    CHECK(lu_bool_value_decode(NULL, 1, &out, NULL) == LU_ERROR_INVALID_ARGUMENT && out == 89);
    CHECK(lu_bool_value_decode(wire, 1, NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_bool_value_encode(2, &out, 1, NULL) == LU_ERROR_INVALID_ARGUMENT && out == 89);
    CHECK(lu_bool_value_encode(0, &out, 0, NULL) == LU_ERROR_INVALID_ARGUMENT && out == 89);
    CHECK(lu_bool_value_encode(1, &out, 1, NULL) == LU_OK && out == 1);
    CHECK(lu_bool_value_encode(0, &out, 1, NULL) == LU_OK && out == 0);
}

static size_t tag(uint8_t* data, uint8_t type, uint8_t flags, uint8_t array_index, uint8_t size,
                  uint8_t experimental) {
    memset(data, 0, 64);
    data[0] = BOOL_NAME;
    data[8] = type;
    data[20] = size;
    data[24] = flags;
    size_t at = 25;
    if (flags & ARRAY_INDEX) {
        data[at] = array_index;
        at += 4;
    }
    if (flags & GUID) {
        for (size_t i = 0; i < 16; ++i)
            data[at + i] = (uint8_t)(0x60 + i);
        at += 16;
    }
    if (flags & EXTENSION) {
        data[at++] = 2;          /* OverridableInformation. */
        data[at++] = 0;          /* OverriddenPropertyOperation. */
        data[at] = experimental; /* Four-byte archive bool; not a BoolProperty value. */
        at += 4;
    }
    if (type == INT_TYPE) {
        data[at] = 42;
        at += 4;
    }
    return at;
}

static lu_package* fixture(const uint8_t* bytes, size_t size, const lu_tagged_stream_range* range) {
    const char* names[] = {"None",       "/Script/CoreUObject", "Package",  "Class",
                           "Object",     "TestAsset",           "bEnabled", "BoolProperty",
                           "IntProperty"};
    lu_package* p = lu_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    uint32_t i;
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
    CHECK(lu_package_add_export(p, &exp, bytes, size, &i, NULL) == LU_OK && i == 0);
    return p;
}

static lu_package* reopen(lu_package* p) {
    uint8_t* buf = NULL;
    size_t bytes = 0;
    CHECK(lu_package_write_memory(p, NULL, &buf, &bytes, NULL) == LU_OK);
    lu_package* result = lu_package_open_memory(buf, bytes, NULL, NULL);
    CHECK(result);
    lu_buffer_release(buf);
    lu_package_release(p);
    return result;
}

/* Select a unique name/type/index from the public list. The other BoolProperty
 * shares exactly the same name, so selecting by the name alone is ambiguous. */
static uint32_t discover(lu_package* p, const lu_tagged_stream_range* range) {
    lu_tagged_property_list* list = NULL;
    CHECK(lu_package_read_tagged_properties(p, range, &list, NULL) == LU_OK);
    uint32_t match = UINT32_MAX, count = 0;
    for (uint32_t i = 0; i < lu_tagged_property_list_count(list); ++i) {
        lu_tagged_property_info t = {0};
        lu_string name = {0};
        CHECK(lu_tagged_property_list_get(list, i, &t, NULL) == LU_OK);
        CHECK(lu_package_resolve_name(p, t.name, &name, NULL) == LU_OK);
        if (name.data && strcmp(name.data, "bEnabled") == 0 && t.root_type.index == BOOL_TYPE &&
            t.has_array_index && t.array_index == 0) {
            match = i;
            ++count;
        }
        lu_string_release(&name);
    }
    lu_tagged_property_list_release(list);
    CHECK(count == 1);
    return count == 1 ? match : UINT32_MAX;
}

static void same_bytes(lu_package* p, const uint8_t* expected, size_t size) {
    const uint8_t* actual = NULL;
    size_t actual_size = 0;
    CHECK(lu_package_get_export_payload(p, 0, &actual, &actual_size, NULL) == LU_OK && actual &&
          actual_size == size && memcmp(actual, expected, size) == 0);
}

static void roundtrip(void) {
    uint8_t bytes[256] = {0x99};
    size_t n = 2; /* Opaque prefix, then a zero root control byte. */
    n += tag(bytes + n, INT_TYPE, TRUE_BIT, 0, 4, 0);
    n += tag(bytes + n, BOOL_TYPE, ARRAY_INDEX, 1, 0, 0);
    const size_t bool_offset = n + FLAG_OFFSET;
    n += tag(bytes + n, BOOL_TYPE, ARRAY_INDEX | GUID | EXTENSION | TRUE_BIT, 0, 0, 0);
    n += 8;
    const lu_tagged_stream_range range = {1, n - 1, 0, 1};
    bytes[n++] = 0xee;
    lu_package* p = fixture(bytes, n, &range);
    if (!p)
        return;
    p = reopen(p);
    if (!p)
        return;
    uint32_t ordinal = discover(p, &range);
    uint8_t value = 89;
    lu_numeric_value v = {0};
    CHECK(lu_package_get_numeric_property(p, &range, 0, &v, NULL) == LU_OK &&
          v.kind == LU_NUMERIC_INT32 && v.value.i32 == 42);
    CHECK(lu_package_get_bool_property(p, &range, 1, &value, NULL) == LU_OK && value == 0);
    CHECK(lu_package_get_bool_property(p, &range, ordinal, &value, NULL) == LU_OK && value == 1);
    CHECK(lu_package_get_bool_property(p, &range, 0, &value, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          value == 1);
    CHECK(lu_package_set_bool_property(p, &range, ordinal, 2, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_set_bool_property(p, &range, 0, 1, NULL) == LU_ERROR_UNSUPPORTED_OPERATION);
    const lu_tagged_stream_range truncated = {range.offset, range.length - 1, 0, 1};
    CHECK(lu_package_get_bool_property(p, &truncated, ordinal, &value, NULL) != LU_OK &&
          value == 1);
    CHECK(lu_package_set_bool_property(p, &truncated, ordinal, 0, NULL) != LU_OK);
    CHECK(lu_package_set_bool_property(p, &range, ordinal, 1, NULL) == LU_OK);
    same_bytes(p, bytes, n);
    CHECK(lu_package_set_bool_property(p, &range, ordinal, 0, NULL) == LU_OK);
    bytes[bool_offset] &= (uint8_t)~TRUE_BIT;
    p = reopen(p);
    if (!p)
        return;
    same_bytes(p, bytes, n);
    CHECK(lu_package_get_bool_property(p, &range, discover(p, &range), &value, NULL) == LU_OK &&
          value == 0);
    CHECK(lu_package_get_numeric_property(p, &range, 0, &v, NULL) == LU_OK && v.value.i32 == 42);
    lu_export_info info = {0};
    CHECK(lu_package_get_export(p, 0, &info, NULL) == LU_OK &&
          info.script_serialization_start_offset == (int64_t)range.offset &&
          info.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    CHECK(lu_package_set_bool_property(p, &range, ordinal, 1, NULL) == LU_OK);
    bytes[bool_offset] |= TRUE_BIT;
    p = reopen(p);
    if (p) {
        same_bytes(p, bytes, n);
        CHECK(lu_package_get_bool_property(p, &range, ordinal, &value, NULL) == LU_OK &&
              value == 1);
        lu_package_release(p);
    }
}

static void bad_tag(uint8_t flags, uint8_t size, uint8_t experimental, lu_status expected) {
    uint8_t bytes[80] = {0};
    const size_t n = tag(bytes, BOOL_TYPE, flags, 0, size, experimental) + 8;
    const lu_tagged_stream_range range = {0, n, 0, 0};
    lu_package* p = fixture(bytes, n, &range);
    if (!p)
        return;
    uint8_t v = 89;
    CHECK(lu_package_get_bool_property(p, &range, 0, &v, NULL) == expected && v == 89);
    CHECK(lu_package_set_bool_property(p, &range, 0, 1, NULL) == expected);
    const lu_tagged_stream_range truncated = {0, n - 1, 0, 0};
    CHECK(lu_package_get_bool_property(p, &truncated, 0, &v, NULL) != LU_OK && v == 89);
    same_bytes(p, bytes, n);
    lu_package_release(p);
}

int main(void) {
    direct();
    roundtrip();
    bad_tag(SKIP | TRUE_BIT, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    bad_tag(NATIVE, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    bad_tag(UNKNOWN, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    bad_tag(EXTENSION, 0, 1, LU_ERROR_UNSUPPORTED_OPERATION);
    bad_tag(TRUE_BIT, 1, 0, LU_ERROR_MALFORMED_PROPERTY);
    bad_tag(SKIP, 1, 0, LU_ERROR_MALFORMED_PROPERTY);
    return Failures != 0;
}
