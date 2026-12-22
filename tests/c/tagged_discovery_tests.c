#include <libuasset/libuasset_numeric.h>
#include <libuasset/libuasset_tagged.h>

#include <stdio.h>
#include <stdlib.h>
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
    TAG_HEADER_SIZE = 25,
    NONE_SIZE = 8,
    PREFIX_SIZE = 2,
    ARRAY_FLAG = 1,
    NATIVE_FLAG = 8,
    INLINE_TRUE_FLAG = 16,
    SKIP_FLAG = 32,
    FUTURE_FLAG = 64,
    EXTENSIONS_FLAG = 4,
    HEALTH_NAME = 6,
    NUMERIC_TYPE = 7,
    UNKNOWN_TYPE = 8,
    BOOL_TYPE = 9
};

static size_t append_tag(uint8_t* bytes, uint8_t number, uint8_t type, uint8_t size, uint8_t flags,
                         uint8_t array, uint8_t value) {
    size_t len = TAG_HEADER_SIZE;
    memset(bytes, 0, TAG_HEADER_SIZE);
    bytes[0] = HEALTH_NAME;
    bytes[4] = number;
    bytes[8] = type;
    bytes[20] = size;
    bytes[24] = flags;
    if ((flags & ARRAY_FLAG) != 0) {
        memset(bytes + len, 0, 4);
        bytes[len] = array;
        len += 4;
    }
    if ((flags & EXTENSIONS_FLAG) != 0)
        bytes[len++] = 1; /* Reserved extension bit; framing is indeterminate. */
    if ((flags & SKIP_FLAG) == 0 && size) {
        memset(bytes + len, 0, size);
        bytes[len] = value;
        len += size;
    }
    return len;
}

static lu_package* make_package(const uint8_t* bytes, size_t size) {
    const char* names[] = {
        "None",   "/Script/CoreUObject", "Package",     "Class",       "Object", "Pawn",
        "Health", "IntProperty",         "UnknownType", "BoolProperty"};
    lu_error e;
    lu_package* p = lu_package_create(&e);
    lu_import_info i = {0};
    lu_export_info x = {0};
    uint32_t index = 0;
    CHECK(p != NULL);
    if (!p)
        return NULL;
    for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); ++n)
        CHECK(lu_package_add_name(p, names[n], &index, &e) == LU_OK && index == n);
    i.class_package.index = 1;
    i.class_name.index = 2;
    i.object_name.index = 1;
    CHECK(lu_package_add_import(p, &i, &index, &e) == LU_OK);
    i.class_name.index = 3;
    i.outer_index = -1;
    i.object_name.index = 4;
    CHECK(lu_package_add_import(p, &i, &index, &e) == LU_OK);
    x.class_index = -2;
    x.object_name.index = 5;
    x.first_export_dependency = -1;
    CHECK(lu_package_add_export(p, &x, bytes, size, &index, &e) == LU_OK && index == 0);
    return p;
}

static lu_package* reserialize(lu_package* p) {
    lu_error e;
    uint8_t* encoded = NULL;
    size_t size = 0;
    CHECK(lu_package_write_memory(p, NULL, &encoded, &size, &e) == LU_OK);
    if (!encoded)
        return NULL;
    lu_package* reopened = lu_package_open_memory(encoded, size, NULL, &e);
    CHECK(reopened != NULL);
    lu_buffer_release(encoded);
    return reopened;
}

/** Caller-side discovery deliberately does not choose a first or last match.
 * The suffix and array identity from the original tag disambiguate most
 * entries, while two exact matching tags stay ambiguous. */
static uint32_t discover(lu_package* p, const lu_tagged_stream_range* range, int array_index,
                         uint32_t* inout_ordinal, lu_tagged_property_info* inout_info) {
    lu_tagged_property_list* list = NULL;
    CHECK(lu_package_read_tagged_properties(p, range, &list, NULL) == LU_OK && list);
    uint32_t count = 0, ordinal = 0;
    lu_tagged_property_info match = {0};
    for (uint32_t i = 0; i < lu_tagged_property_list_count(list); ++i) {
        lu_tagged_property_info info = {0};
        lu_string name = {0}, type = {0};
        CHECK(lu_tagged_property_list_get(list, i, &info, NULL) == LU_OK);
        CHECK(info.struct_size == sizeof(info));
        CHECK(lu_package_resolve_name(p, info.name, &name, NULL) == LU_OK);
        CHECK(lu_package_resolve_name(p, info.root_type, &type, NULL) == LU_OK);
        if (name.data && type.data && name.length == 6 && memcmp(name.data, "Health", 6) == 0 &&
            strcmp(type.data, "IntProperty") == 0 && info.has_array_index &&
            info.array_index == array_index && info.has_value_bytes &&
            !info.binary_or_native_serialize && !info.has_unknown_flags) {
            ++count;
            ordinal = i;
            match = info;
        }
        lu_string_release(&name);
        lu_string_release(&type);
    }
    lu_tagged_property_list_release(list);
    if (count == 1) {
        *inout_ordinal = ordinal;
        *inout_info = match;
    }
    return count;
}

static void roundtrip(void) {
    uint8_t raw[384] = {0xab, 0xcd}, expected[384] = {0};
    size_t n = PREFIX_SIZE;
    n += append_tag(raw + n, 0, UNKNOWN_TYPE, 3, 0, 0, 0x78);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG | NATIVE_FLAG, 2, 0x88);
    n += append_tag(raw + n, 1, NUMERIC_TYPE, 4, ARRAY_FLAG, 2, 0x99);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, 1, 0x11);
    const size_t selected = n;
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, 2, 0x22);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, 1, 0x33);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG | FUTURE_FLAG, 2, 0x44);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, SKIP_FLAG, 0, 0);
    n += append_tag(raw + n, 0, BOOL_TYPE, 0, INLINE_TRUE_FLAG, 0, 0);
    n += NONE_SIZE;
    const lu_tagged_stream_range range = {PREFIX_SIZE, n - PREFIX_SIZE, 0, 0};
    raw[n++] = 0xef;
    memcpy(expected, raw, n);
    lu_package* p = make_package(raw, n);
    if (!p)
        return;
    lu_package* opened = reserialize(p);
    lu_package_release(p);
    if (!opened)
        return;

    uint32_t ordinal = UINT32_MAX;
    lu_tagged_property_info info = {0};
    CHECK(discover(opened, &range, 1, &ordinal, &info) == 2 && ordinal == UINT32_MAX);
    CHECK(discover(opened, &range, 3, &ordinal, &info) == 0 && ordinal == UINT32_MAX);
    CHECK(discover(opened, &range, 2, &ordinal, &info) == 1);
    CHECK(ordinal == 4 && info.name.number == 0 && info.root_type.index == NUMERIC_TYPE &&
          info.modern && info.flags == ARRAY_FLAG && info.value_size == 4 &&
          info.declared_size == 4 && info.tag_size == TAG_HEADER_SIZE + 4 &&
          info.tag_offset == selected && info.value_offset == selected + info.tag_size);
    lu_numeric_value v = {0};
    CHECK(lu_package_get_numeric_property(opened, &range, ordinal, &v, NULL) == LU_OK &&
          v.kind == LU_NUMERIC_INT32 && v.value.i32 == 0x22);
    v.value.i32 = 0x66;
    CHECK(lu_package_set_numeric_property(opened, &range, ordinal, &v, NULL) == LU_OK);
    expected[selected + TAG_HEADER_SIZE + 4] = 0x66;
    lu_package* edited = reserialize(opened);
    lu_package_release(opened);
    if (!edited)
        return;
    const uint8_t* after = NULL;
    size_t len = 0;
    CHECK(lu_package_get_export_payload(edited, 0, &after, &len, NULL) == LU_OK && after &&
          len == n && memcmp(after, expected, n) == 0);
    ordinal = UINT32_MAX;
    CHECK(discover(edited, &range, 2, &ordinal, &info) == 1);
    CHECK(lu_package_get_numeric_property(edited, &range, ordinal, &v, NULL) == LU_OK &&
          v.kind == LU_NUMERIC_INT32 && v.value.i32 == 0x66);

    lu_tagged_property_list* owned = NULL;
    CHECK(lu_package_read_tagged_properties(edited, &range, &owned, NULL) == LU_OK);
    lu_package_release(edited);
    CHECK(lu_tagged_property_list_count(owned) == 9);
    CHECK(lu_tagged_property_list_get(owned, 0, &info, NULL) == LU_OK &&
          info.root_type.index == UNKNOWN_TYPE && info.value_size == 3 && !info.flags);
    CHECK(lu_tagged_property_list_get(owned, 1, &info, NULL) == LU_OK &&
          info.binary_or_native_serialize && info.flags == (NATIVE_FLAG | ARRAY_FLAG));
    CHECK(lu_tagged_property_list_get(owned, 2, &info, NULL) == LU_OK && info.name.number == 1);
    CHECK(lu_tagged_property_list_get(owned, 6, &info, NULL) == LU_OK && info.has_unknown_flags &&
          info.flags == (FUTURE_FLAG | ARRAY_FLAG));
    CHECK(lu_tagged_property_list_get(owned, 7, &info, NULL) == LU_OK && info.skipped_serialize &&
          !info.has_value_bytes && !info.value_offset && !info.value_size &&
          info.declared_size == 4);
    CHECK(lu_tagged_property_list_get(owned, 8, &info, NULL) == LU_OK && info.bool_true &&
          !info.has_value_bytes && !info.value_offset);
    info.name.index = 999;
    CHECK(lu_tagged_property_list_get(owned, 9, &info, NULL) == LU_ERROR_INVALID_ARGUMENT &&
          info.name.index == 999);
    CHECK(lu_tagged_property_list_get(NULL, 0, &info, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_tagged_property_list_get(owned, 0, NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
    lu_tagged_property_list_release(owned);
    lu_tagged_property_list_release(NULL);
    CHECK(lu_tagged_property_list_count(NULL) == 0);
}

static void failed_range(lu_package* p, lu_tagged_stream_range range, lu_status expected) {
    lu_error error;
    lu_tagged_property_list* list = NULL;
    const lu_status actual = lu_package_read_tagged_properties(p, &range, &list, &error);
    CHECK((expected == LU_OK ? actual != LU_OK : actual == expected) && error.code == actual &&
          list == NULL);
    lu_tagged_property_list_release(list);
}

static void framing(void) {
    uint8_t bytes[80] = {0};
    const size_t tag = append_tag(bytes, 0, NUMERIC_TYPE, 4, 0, 0, 0x11);
    const size_t complete = tag + NONE_SIZE;
    lu_package* p = make_package(bytes, complete + 1);
    if (!p)
        return;
    failed_range(p, (lu_tagged_stream_range){0, complete + 1, 0, 0}, LU_ERROR_MALFORMED_PROPERTY);
    failed_range(p, (lu_tagged_stream_range){0, complete, 0, 2}, LU_ERROR_INVALID_ARGUMENT);
    failed_range(p, (lu_tagged_stream_range){0, complete, 1, 0}, LU_ERROR_INVALID_ARGUMENT);
    failed_range(p, (lu_tagged_stream_range){UINT64_MAX, 0, 0, 0}, LU_ERROR_INVALID_ARGUMENT);
    failed_range(p, (lu_tagged_stream_range){1, UINT64_MAX, 0, 0}, LU_ERROR_INVALID_ARGUMENT);
    for (size_t n = 0; n < complete; ++n)
        failed_range(p, (lu_tagged_stream_range){0, n, 0, 0}, LU_OK);
    const lu_tagged_stream_range empty = {tag, NONE_SIZE, 0, 0};
    lu_tagged_property_list* list = NULL;
    CHECK(lu_package_read_tagged_properties(p, &empty, &list, NULL) == LU_OK && list &&
          lu_tagged_property_list_count(list) == 0);
    lu_tagged_property_list* previous = list;
    CHECK(lu_package_read_tagged_properties(p, NULL, &list, NULL) == LU_ERROR_INVALID_ARGUMENT &&
          list == previous);
    CHECK(lu_package_read_tagged_properties(p, &empty, NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
    lu_tagged_property_list_release(list);
    lu_package_release(p);
    const size_t unknown = append_tag(bytes, 0, NUMERIC_TYPE, 4, EXTENSIONS_FLAG, 0, 0);
    memset(bytes + unknown, 0, NONE_SIZE);
    p = make_package(bytes, unknown + NONE_SIZE);
    if (p) {
        failed_range(p, (lu_tagged_stream_range){0, unknown + NONE_SIZE, 0, 0},
                     LU_ERROR_MALFORMED_PROPERTY);
        lu_package_release(p);
    }
}

static void limits(void) {
    enum { MAX_TAGS = 65536, ENTRY = TAG_HEADER_SIZE + 4 };
    const size_t max_len = (size_t)MAX_TAGS * ENTRY + NONE_SIZE;
    const size_t over_len = max_len + ENTRY;
    uint8_t* raw = calloc(over_len, 1);
    CHECK(raw != NULL);
    if (!raw)
        return;
    for (size_t i = 0; i <= MAX_TAGS; ++i)
        CHECK(append_tag(raw + i * ENTRY, 0, NUMERIC_TYPE, 4, 0, 0, 0) == ENTRY);
    lu_package* p = make_package(raw, over_len);
    if (p) {
        failed_range(p, (lu_tagged_stream_range){0, over_len, 0, 0}, LU_ERROR_MALFORMED_PROPERTY);
        lu_package_release(p);
    }
    memset(raw + MAX_TAGS * ENTRY, 0, NONE_SIZE);
    p = make_package(raw, max_len);
    free(raw);
    if (p) {
        const lu_tagged_stream_range range = {0, max_len, 0, 0};
        lu_tagged_property_list* list = NULL;
        lu_tagged_property_info info = {0};
        CHECK(lu_package_read_tagged_properties(p, &range, &list, NULL) == LU_OK);
        CHECK(lu_tagged_property_list_count(list) == MAX_TAGS);
        CHECK(lu_tagged_property_list_get(list, MAX_TAGS - 1, &info, NULL) == LU_OK &&
              info.value_offset + info.value_size + NONE_SIZE == max_len);
        lu_tagged_property_list_release(list);
        lu_package_release(p);
    }
}

int main(void) {
    roundtrip();
    framing();
    limits();
    return Failures != 0;
}
