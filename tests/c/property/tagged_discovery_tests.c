// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/numeric.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>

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
    GUID_FLAG = 2,
    NATIVE_FLAG = 8,
    INLINE_TRUE_FLAG = 16,
    SKIP_FLAG = 32,
    FUTURE_FLAG = 64,
    EXTENSIONS_FLAG = 4,
    OVERRIDE_EXTENSION_BIT = 2,
    EXTERNAL_EXTENSION_BIT = 4,
    ALL_EXTENSION_BITS = 6,
    RICH_TAG_SIZE = 55,
    RICH_EXTENSION_OFFSET = 45,
    RICH_EXTENSION_SIZE = 10,
    RICH_EXTENSION_PAYLOAD_SIZE = 9,
    GUID_BYTE_COUNT = 16,
    EXTENSION_OP = 3,
    HEALTH_NAME = 6,
    NUMERIC_TYPE = 7,
    UNKNOWN_TYPE = 8,
    BOOL_TYPE = 9
};

static size_t append_tag(uint8_t* bytes, uint8_t number, uint8_t type, uint8_t size, uint8_t flags,
                         int32_t array, uint8_t value) {
    size_t len = TAG_HEADER_SIZE;
    memset(bytes, 0, TAG_HEADER_SIZE);
    bytes[0] = HEALTH_NAME;
    bytes[4] = number;
    bytes[8] = type;
    bytes[20] = size;
    bytes[24] = flags;
    if ((flags & ARRAY_FLAG) != 0) {
        memset(bytes + len, 0, 4);
        const uint32_t raw_array = (uint32_t)array;
        bytes[len] = (uint8_t)(raw_array & 0xFFU);
        bytes[len + 1U] = (uint8_t)((raw_array >> 8U) & 0xFFU);
        bytes[len + 2U] = (uint8_t)((raw_array >> 16U) & 0xFFU);
        bytes[len + 3U] = (uint8_t)((raw_array >> 24U) & 0xFFU);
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

static void put_tag_u32(uint8_t* bytes, size_t offset, uint32_t value) {
    bytes[offset] = (uint8_t)(value & 0xFFU);
    bytes[offset + 1U] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[offset + 2U] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[offset + 3U] = (uint8_t)((value >> 24U) & 0xFFU);
}

/** Builds a modern tag with optional array, GUID, extensions and value bytes. */
static size_t append_rich_tag(uint8_t* bytes, uint8_t number, uint8_t type, int32_t size,
                              uint8_t flags, int32_t array, const uint8_t* guid,
                              uint8_t extension_mask, uint8_t operation, uint32_t override_bool,
                              uint32_t external_bool, const uint8_t* value) {
    memset(bytes, 0, TAG_HEADER_SIZE);
    bytes[0] = HEALTH_NAME;
    bytes[4] = number;
    bytes[8] = type;
    bytes[20] = (uint8_t)size;
    bytes[24] = flags;
    size_t len = TAG_HEADER_SIZE;
    if ((flags & ARRAY_FLAG) != 0) {
        put_tag_u32(bytes, len, (uint32_t)array);
        len += 4U;
    }
    if ((flags & GUID_FLAG) != 0) {
        memcpy(bytes + len, guid, GUID_BYTE_COUNT);
        len += GUID_BYTE_COUNT;
    }
    if ((flags & EXTENSIONS_FLAG) != 0) {
        bytes[len++] = extension_mask;
        if ((extension_mask & OVERRIDE_EXTENSION_BIT) != 0) {
            bytes[len++] = operation;
            put_tag_u32(bytes, len, override_bool);
            len += 4U;
        }
        if ((extension_mask & EXTERNAL_EXTENSION_BIT) != 0) {
            put_tag_u32(bytes, len, external_bool);
            len += 4U;
        }
    }
    if ((flags & SKIP_FLAG) == 0 && size > 0) {
        memcpy(bytes + len, value, (size_t)size);
        len += (size_t)size;
    }
    return len;
}

static int list_has_diagnostic_containing(const uasset_tagged_property_list* list,
                                          uasset_severity wanted, const char* needle) {
    const uint32_t count = uasset_tagged_property_list_diagnostic_count(list);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message = {0};
        if (uasset_tagged_property_list_get_diagnostic(list, index, &severity, &message, NULL) ==
            UASSET_OK) {
            const int match =
                severity == wanted && message.data != NULL && strstr(message.data, needle) != NULL;
            uasset_string_release(&message);
            if (match)
                return 1;
        }
    }
    return 0;
}

static int value_has_warning_containing(const uasset_property_value* value, const char* needle) {
    const uint32_t count = uasset_property_value_diagnostic_count(value);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message = {0};
        if (uasset_property_value_get_diagnostic(value, index, &severity, &message, NULL) ==
            UASSET_OK) {
            const int match = severity == UASSET_SEVERITY_WARNING && message.data != NULL &&
                              strstr(message.data, needle) != NULL;
            uasset_string_release(&message);
            if (match)
                return 1;
        }
    }
    return 0;
}

static uasset_package* make_package(const uint8_t* bytes, size_t size) {
    const char* names[] = {
        "None",   "/Script/CoreUObject", "Package",     "Class",       "Object", "Pawn",
        "Health", "IntProperty",         "UnknownType", "BoolProperty"};
    uasset_error e;
    uasset_package* p = uasset_package_create(&e);
    uasset_import_info i = {0};
    uasset_export_info x = {0};
    uint32_t index = 0;
    CHECK(p != NULL);
    if (!p)
        return NULL;
    for (size_t n = 0; n < sizeof(names) / sizeof(names[0]); ++n)
        CHECK(uasset_package_add_name(p, names[n], &index, &e) == UASSET_OK && index == n);
    i.class_package.index = 1;
    i.class_name.index = 2;
    i.object_name.index = 1;
    CHECK(uasset_package_add_import(p, &i, &index, &e) == UASSET_OK);
    i.class_name.index = 3;
    i.outer_index = -1;
    i.object_name.index = 4;
    CHECK(uasset_package_add_import(p, &i, &index, &e) == UASSET_OK);
    x.class_index = -2;
    x.object_name.index = 5;
    x.first_export_dependency = -1;
    CHECK(uasset_package_add_export(p, &x, bytes, size, &index, &e) == UASSET_OK && index == 0);
    return p;
}

static uasset_package* reserialize(uasset_package* p) {
    uasset_error e;
    uint8_t* encoded = NULL;
    size_t size = 0;
    CHECK(uasset_package_write_memory(p, NULL, &encoded, &size, &e) == UASSET_OK);
    if (!encoded)
        return NULL;
    uasset_package* reopened = uasset_package_open_memory(encoded, size, NULL, &e);
    CHECK(reopened != NULL);
    uasset_buffer_release(encoded);
    return reopened;
}

/** Caller-side discovery deliberately does not choose a first or last match.
 * The suffix and array identity from the original tag disambiguate most
 * entries, while two exact matching tags stay ambiguous. */
static uint32_t discover(uasset_package* p, const uasset_tagged_stream_range* range,
                         int array_index, uint32_t* inout_ordinal,
                         uasset_tagged_property_info* inout_info) {
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(p, range, &list, NULL) == UASSET_OK && list);
    uint32_t count = 0, ordinal = 0;
    uasset_tagged_property_info match = {0};
    for (uint32_t i = 0; i < uasset_tagged_property_list_count(list); ++i) {
        uasset_tagged_property_info info = {0};
        uasset_string name = {0}, type = {0};
        CHECK(uasset_tagged_property_list_get(list, i, &info, NULL) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        CHECK(uasset_package_resolve_name(p, info.name, &name, NULL) == UASSET_OK);
        CHECK(uasset_package_resolve_name(p, info.root_type, &type, NULL) == UASSET_OK);
        if (name.data && type.data && name.length == 6 && memcmp(name.data, "Health", 6) == 0 &&
            strcmp(type.data, "IntProperty") == 0 && info.has_array_index &&
            info.array_index == array_index && info.has_value_bytes &&
            !info.binary_or_native_serialize && !info.has_unknown_flags) {
            ++count;
            ordinal = i;
            match = info;
        }
        uasset_string_release(&name);
        uasset_string_release(&type);
    }
    uasset_tagged_property_list_release(list);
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
    const uasset_tagged_stream_range range = {PREFIX_SIZE, n - PREFIX_SIZE, 0, 0};
    raw[n++] = 0xef;
    memcpy(expected, raw, n);
    uasset_package* p = make_package(raw, n);
    if (!p)
        return;
    uasset_package* opened = reserialize(p);
    uasset_package_release(p);
    if (!opened)
        return;

    uint32_t ordinal = UINT32_MAX;
    uasset_tagged_property_info info = {0};
    CHECK(discover(opened, &range, 1, &ordinal, &info) == 2 && ordinal == UINT32_MAX);
    CHECK(discover(opened, &range, 3, &ordinal, &info) == 0 && ordinal == UINT32_MAX);
    CHECK(discover(opened, &range, 2, &ordinal, &info) == 1);
    CHECK(ordinal == 4 && info.name.number == 0 && info.root_type.index == NUMERIC_TYPE &&
          info.modern && info.flags == ARRAY_FLAG && info.value_size == 4 &&
          info.declared_size == 4 && info.tag_size == TAG_HEADER_SIZE + 4 &&
          info.tag_offset == selected && info.value_offset == selected + info.tag_size);
    uasset_numeric_value v = {0};
    CHECK(uasset_package_get_numeric_property(opened, &range, ordinal, &v, NULL) == UASSET_OK &&
          v.kind == UASSET_NUMERIC_INT32 && v.value.i32 == 0x22);
    v.value.i32 = 0x66;
    CHECK(uasset_package_set_numeric_property(opened, &range, ordinal, &v, NULL) == UASSET_OK);
    expected[selected + TAG_HEADER_SIZE + 4] = 0x66;
    uasset_package* edited = reserialize(opened);
    uasset_package_release(opened);
    if (!edited)
        return;
    const uint8_t* after = NULL;
    size_t len = 0;
    CHECK(uasset_package_get_export_payload(edited, 0, &after, &len, NULL) == UASSET_OK && after &&
          len == n && memcmp(after, expected, n) == 0);
    ordinal = UINT32_MAX;
    CHECK(discover(edited, &range, 2, &ordinal, &info) == 1);
    CHECK(uasset_package_get_numeric_property(edited, &range, ordinal, &v, NULL) == UASSET_OK &&
          v.kind == UASSET_NUMERIC_INT32 && v.value.i32 == 0x66);

    uasset_tagged_property_list* owned = NULL;
    CHECK(uasset_package_read_tagged_properties(edited, &range, &owned, NULL) == UASSET_OK);
    uasset_package_release(edited);
    CHECK(uasset_tagged_property_list_count(owned) == 9);
    CHECK(uasset_tagged_property_list_get(owned, 0, &info, NULL) == UASSET_OK &&
          info.root_type.index == UNKNOWN_TYPE && info.value_size == 3 && !info.flags);
    CHECK(uasset_tagged_property_list_get(owned, 1, &info, NULL) == UASSET_OK &&
          info.binary_or_native_serialize && info.flags == (NATIVE_FLAG | ARRAY_FLAG));
    CHECK(uasset_tagged_property_list_get(owned, 2, &info, NULL) == UASSET_OK &&
          info.name.number == 1);
    CHECK(uasset_tagged_property_list_get(owned, 6, &info, NULL) == UASSET_OK &&
          info.has_unknown_flags && info.flags == (FUTURE_FLAG | ARRAY_FLAG));
    CHECK(uasset_tagged_property_list_get(owned, 7, &info, NULL) == UASSET_OK &&
          info.skipped_serialize && !info.has_value_bytes && !info.value_offset &&
          !info.value_size && info.declared_size == 4);
    CHECK(uasset_tagged_property_list_get(owned, 8, &info, NULL) == UASSET_OK && info.bool_true &&
          !info.has_value_bytes && !info.value_offset);
    info.name.index = 999;
    CHECK(uasset_tagged_property_list_get(owned, 9, &info, NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
          info.name.index == 999);
    CHECK(uasset_tagged_property_list_get(NULL, 0, &info, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_tagged_property_list_get(owned, 0, NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_property_list_release(owned);
    uasset_tagged_property_list_release(NULL);
    CHECK(uasset_tagged_property_list_count(NULL) == 0);
}

static void failed_range(uasset_package* p, uasset_tagged_stream_range range,
                         uasset_status expected) {
    uasset_error error;
    uasset_tagged_property_list* list = NULL;
    const uasset_status actual = uasset_package_read_tagged_properties(p, &range, &list, &error);
    CHECK((expected == UASSET_OK ? actual != UASSET_OK : actual == expected) &&
          error.code == actual && list == NULL);
    uasset_tagged_property_list_release(list);
}

static void framing(void) {
    uint8_t bytes[80] = {0};
    const size_t tag = append_tag(bytes, 0, NUMERIC_TYPE, 4, 0, 0, 0x11);
    const size_t complete = tag + NONE_SIZE;
    uasset_package* p = make_package(bytes, complete + 1);
    if (!p)
        return;
    failed_range(p, (uasset_tagged_stream_range){0, complete + 1, 0, 0},
                 UASSET_ERROR_MALFORMED_PROPERTY);
    failed_range(p, (uasset_tagged_stream_range){0, complete, 0, 2}, UASSET_ERROR_INVALID_ARGUMENT);
    failed_range(p, (uasset_tagged_stream_range){0, complete, 1, 0}, UASSET_ERROR_INVALID_ARGUMENT);
    failed_range(p, (uasset_tagged_stream_range){UINT64_MAX, 0, 0, 0},
                 UASSET_ERROR_INVALID_ARGUMENT);
    failed_range(p, (uasset_tagged_stream_range){1, UINT64_MAX, 0, 0},
                 UASSET_ERROR_INVALID_ARGUMENT);
    for (size_t n = 0; n < complete; ++n)
        failed_range(p, (uasset_tagged_stream_range){0, n, 0, 0}, UASSET_OK);
    const uasset_tagged_stream_range empty = {tag, NONE_SIZE, 0, 0};
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(p, &empty, &list, NULL) == UASSET_OK && list &&
          uasset_tagged_property_list_count(list) == 0);
    uasset_tagged_property_list* previous = list;
    CHECK(uasset_package_read_tagged_properties(p, NULL, &list, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          list == previous);
    CHECK(uasset_package_read_tagged_properties(p, &empty, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_property_list_release(list);
    uasset_package_release(p);
    const size_t unknown = append_tag(bytes, 0, NUMERIC_TYPE, 4, EXTENSIONS_FLAG, 0, 0);
    memset(bytes + unknown, 0, NONE_SIZE);
    p = make_package(bytes, unknown + NONE_SIZE);
    if (p) {
        failed_range(p, (uasset_tagged_stream_range){0, unknown + NONE_SIZE, 0, 0},
                     UASSET_ERROR_MALFORMED_PROPERTY);
        uasset_package_release(p);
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
    uasset_package* p = make_package(raw, over_len);
    if (p) {
        failed_range(p, (uasset_tagged_stream_range){0, over_len, 0, 0},
                     UASSET_ERROR_MALFORMED_PROPERTY);
        uasset_package_release(p);
    }
    memset(raw + MAX_TAGS * ENTRY, 0, NONE_SIZE);
    p = make_package(raw, max_len);
    free(raw);
    if (p) {
        const uasset_tagged_stream_range range = {0, max_len, 0, 0};
        uasset_tagged_property_list* list = NULL;
        uasset_tagged_property_info info = {0};
        CHECK(uasset_package_read_tagged_properties(p, &range, &list, NULL) == UASSET_OK);
        CHECK(uasset_tagged_property_list_count(list) == MAX_TAGS);
        CHECK(uasset_tagged_property_list_get(list, MAX_TAGS - 1, &info, NULL) == UASSET_OK &&
              info.value_offset + info.value_size + NONE_SIZE == max_len);
        uasset_tagged_property_list_release(list);
        uasset_package_release(p);
    }
}

static int list_has_diagnostic(const uasset_tagged_property_list* list, uasset_severity wanted,
                               const char* needle) {
    const uint32_t count = uasset_tagged_property_list_diagnostic_count(list);
    for (uint32_t i = 0U; i < count; ++i) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message = {0};
        if (uasset_tagged_property_list_get_diagnostic(list, i, &severity, &message, NULL) ==
            UASSET_OK) {
            const int match =
                severity == wanted && message.data != NULL && strstr(message.data, needle) != NULL;
            uasset_string_release(&message);
            if (match)
                return 1;
        }
    }
    return 0;
}

static void static_array_tags(void) {
    uint8_t raw[192] = {0};
    size_t n = 0U;
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, 0, 0, 0x21);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, 1, 0x42);
    memset(raw + n, 0, NONE_SIZE);
    n += NONE_SIZE;
    uasset_package* package = make_package(raw, n);
    if (!package)
        return;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(package, &range, &list, NULL) == UASSET_OK && list);
    if (list) {
        uasset_tagged_property_info info = {0};
        CHECK(uasset_tagged_property_list_count(list) == 2U);
        CHECK(uasset_tagged_property_list_get(list, 0U, &info, NULL) == UASSET_OK &&
              info.name.index == HEALTH_NAME && info.root_type.index == NUMERIC_TYPE &&
              !info.has_array_index && info.array_index == 0 && info.flags == 0 &&
              info.value_size == 4U);
        CHECK(uasset_tagged_property_list_get(list, 1U, &info, NULL) == UASSET_OK &&
              info.name.index == HEALTH_NAME && info.root_type.index == NUMERIC_TYPE &&
              info.has_array_index && info.array_index == 1 && info.flags == ARRAY_FLAG &&
              info.value_size == 4U);
        CHECK(uasset_tagged_property_list_diagnostic_count(list) == 0U);
        uasset_tagged_property_list_release(list);
    }
    uasset_numeric_value value = {0};
    CHECK(uasset_package_get_numeric_property(package, &range, 0U, &value, NULL) == UASSET_OK &&
          value.kind == UASSET_NUMERIC_INT32 && value.value.i32 == 0x21);
    memset(&value, 0, sizeof(value));
    CHECK(uasset_package_get_numeric_property(package, &range, 1U, &value, NULL) == UASSET_OK &&
          value.kind == UASSET_NUMERIC_INT32 && value.value.i32 == 0x42);
    uasset_package_release(package);
}

static void duplicate_static_array_index(void) {
    uint8_t raw[192] = {0};
    size_t n = 0U;
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, 1, 0x11);
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, 1, 0x22);
    memset(raw + n, 0, NONE_SIZE);
    n += NONE_SIZE;
    uasset_package* package = make_package(raw, n);
    if (!package)
        return;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(package, &range, &list, NULL) == UASSET_OK && list);
    if (list) {
        CHECK(uasset_tagged_property_list_count(list) == 2U);
        CHECK(
            list_has_diagnostic(list, UASSET_SEVERITY_WARNING, "Duplicate property tag identity"));
        uasset_tagged_property_list_release(list);
    }
    uasset_package_release(package);
}

static void negative_array_index(void) {
    uint8_t raw[96] = {0};
    size_t n = 0U;
    n += append_tag(raw + n, 0, NUMERIC_TYPE, 4, ARRAY_FLAG, -1, 0x33);
    memset(raw + n, 0, NONE_SIZE);
    n += NONE_SIZE;
    uasset_package* package = make_package(raw, n);
    if (!package)
        return;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(package, &range, &list, NULL) == UASSET_OK && list);
    if (list) {
        uasset_tagged_property_info info = {0};
        CHECK(uasset_tagged_property_list_count(list) == 1U);
        CHECK(uasset_tagged_property_list_get(list, 0U, &info, NULL) == UASSET_OK &&
              info.has_array_index && info.array_index == -1);
        CHECK(list_has_diagnostic(list, UASSET_SEVERITY_ERROR, "negative ArrayIndex"));
        uasset_tagged_property_list_release(list);
    }
    uasset_package_release(package);
}

static void metadata_and_value_spans(void) {
    static const uint8_t GGuid[GUID_BYTE_COUNT] = {0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
                                                   0x98, 0xA9, 0xBA, 0xCB, 0xDC, 0xED, 0xFE, 0x0F};
    static const uint8_t GIntValue[4] = {0x2A, 0x00, 0x00, 0x00};
    static const uint8_t GUnknownValue[2] = {0xAA, 0xBB};
    static const uint8_t GExtensionPayload[RICH_EXTENSION_PAYLOAD_SIZE] = {
        EXTENSION_OP, 1, 0, 0, 0, 1, 0, 0, 0};
    uint8_t raw[256] = {0};
    size_t n = 0U;
    n += append_rich_tag(raw + n, 0, NUMERIC_TYPE, 4,
                         (uint8_t)(ARRAY_FLAG | GUID_FLAG | EXTENSIONS_FLAG), 2, GGuid,
                         (uint8_t)ALL_EXTENSION_BITS, (uint8_t)EXTENSION_OP, 1U, 1U, GIntValue);
    n += append_rich_tag(raw + n, 1, NUMERIC_TYPE, 4, SKIP_FLAG, 0, NULL, 0U, 0U, 0U, 0U, NULL);
    n += append_rich_tag(raw + n, 2, UNKNOWN_TYPE, 2, FUTURE_FLAG, 0, NULL, 0U, 0U, 0U, 0U,
                         GUnknownValue);
    n += append_rich_tag(raw + n, 3, BOOL_TYPE, 0, INLINE_TRUE_FLAG, 0, NULL, 0U, 0U, 0U, 0U, NULL);
    n += append_rich_tag(raw + n, 4, BOOL_TYPE, 0, (uint8_t)(INLINE_TRUE_FLAG | SKIP_FLAG), 0, NULL,
                         0U, 0U, 0U, 0U, NULL);
    memset(raw + n, 0, NONE_SIZE);
    n += NONE_SIZE;
    uasset_package* package = make_package(raw, n);
    CHECK(package != NULL);
    if (!package)
        return;
    const uasset_tagged_stream_range range = {0U, n, 0U, 0U};

    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(package, &range, &list, NULL) == UASSET_OK && list);
    if (list) {
        uasset_tagged_property_info info = {0};
        CHECK(uasset_tagged_property_list_count(list) == 5U);
        CHECK(uasset_tagged_property_list_get(list, 0U, &info, NULL) == UASSET_OK);
        CHECK(info.has_array_index && info.array_index == 2 && info.has_property_guid &&
              memcmp(info.property_guid, GGuid, GUID_BYTE_COUNT) == 0 && info.has_tag_extensions &&
              info.extension_mask == ALL_EXTENSION_BITS && info.has_overridable_information &&
              info.overridden_property_operation == EXTENSION_OP &&
              info.experimental_overridable_logic && info.has_external_objects &&
              info.experimental_external_objects);
        CHECK(info.tag_offset == 0U && info.tag_size == RICH_TAG_SIZE &&
              info.value_offset == RICH_TAG_SIZE && info.value_size == 4U);
        CHECK(info.extension_offset == RICH_EXTENSION_OFFSET &&
              info.extension_size == RICH_EXTENSION_SIZE &&
              info.extension_payload_offset == RICH_EXTENSION_OFFSET + 1U &&
              info.extension_payload_size == RICH_EXTENSION_PAYLOAD_SIZE);
        const uint8_t* export_bytes = NULL;
        size_t export_size = 0U;
        CHECK(uasset_package_get_export_payload(package, 0U, &export_bytes, &export_size, NULL) ==
                  UASSET_OK &&
              export_bytes != NULL && export_size == n &&
              export_bytes[info.extension_offset] == ALL_EXTENSION_BITS &&
              memcmp(export_bytes + info.extension_payload_offset, GExtensionPayload,
                     RICH_EXTENSION_PAYLOAD_SIZE) == 0);
        CHECK(uasset_tagged_property_list_get(list, 1U, &info, NULL) == UASSET_OK &&
              info.skipped_serialize && info.declared_size == 4 && !info.has_value_bytes &&
              info.value_offset == 0U && info.value_size == 0U && info.extension_offset == 0U &&
              info.extension_size == 0U && info.extension_payload_offset == 0U &&
              info.extension_payload_size == 0U);
        CHECK(uasset_tagged_property_list_get(list, 2U, &info, NULL) == UASSET_OK &&
              info.has_unknown_flags && info.flags == FUTURE_FLAG &&
              info.value_offset == info.tag_offset + info.tag_size && info.value_size == 2U);
        CHECK(uasset_tagged_property_list_get(list, 3U, &info, NULL) == UASSET_OK &&
              info.bool_true && !info.skipped_serialize && !info.has_value_bytes);
        CHECK(uasset_tagged_property_list_get(list, 4U, &info, NULL) == UASSET_OK &&
              info.bool_true && info.skipped_serialize && !info.has_value_bytes);
        CHECK(list_has_diagnostic_containing(list, UASSET_SEVERITY_WARNING,
                                             "SkippedSerialize tag has nonzero Size"));
        CHECK(list_has_diagnostic_containing(list, UASSET_SEVERITY_WARNING, "unknown flag bits"));
        uasset_tagged_root_control_info root = {0};
        CHECK(uasset_tagged_property_list_get_root_control(list, &root, NULL) == UASSET_OK &&
              root.struct_size == sizeof(root) && !root.has_root_class_control &&
              root.control_mask == 0U && !root.has_overridden_operation &&
              root.overridden_property_operation == 0U && root.offset == 0U && root.size == 0U);
        uasset_tagged_property_list_release(list);
    }

    uasset_property_value* value = NULL;
    uasset_value_node_info node = {0};
    uasset_value_wire_view wire = {0};
    CHECK(uasset_package_decode_property_value(package, &range, 0U, &value, NULL) == UASSET_OK &&
          value);
    if (value) {
        CHECK(uasset_property_value_get_node(value, 0U, &node, NULL) == UASSET_OK);
        CHECK(node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == 42 &&
              node.has_property_guid && memcmp(node.property_guid, GGuid, GUID_BYTE_COUNT) == 0 &&
              node.has_tag_extensions && node.extension_mask == ALL_EXTENSION_BITS &&
              node.has_overridable_information &&
              node.overridden_property_operation == EXTENSION_OP &&
              node.experimental_overridable_logic && node.has_external_objects &&
              node.experimental_external_objects && node.has_array_index && node.array_index == 2);
        CHECK(uasset_property_value_get_wire(value, 0U, &wire, NULL) == UASSET_OK &&
              wire.size == 4U && memcmp(wire.data, GIntValue, sizeof(GIntValue)) == 0);
        uasset_property_value_release(value);
        value = NULL;
    }

    CHECK(uasset_package_decode_property_value(package, &range, 1U, &value, NULL) == UASSET_OK &&
          value);
    if (value) {
        CHECK(uasset_property_value_get_node(value, 0U, &node, NULL) == UASSET_OK &&
              node.kind == UASSET_VALUE_NONE && (node.flags & UASSET_VALUE_FLAG_SKIPPED) != 0U &&
              node.value_size == 0U);
        CHECK(value_has_warning_containing(value, "SkippedSerialize tag has nonzero Size"));
        uasset_property_value_release(value);
        value = NULL;
    }

    CHECK(uasset_package_decode_property_value(package, &range, 2U, &value, NULL) == UASSET_OK &&
          value);
    if (value) {
        CHECK(uasset_property_value_get_node(value, 0U, &node, NULL) == UASSET_OK &&
              node.kind == UASSET_VALUE_UNKNOWN && node.value_offset == 0U &&
              node.value_size == 2U && node.raw_tag_flags == FUTURE_FLAG && node.modern_tag == 1U);
        CHECK(uasset_property_value_get_wire(value, 0U, &wire, NULL) == UASSET_OK &&
              wire.size == 2U && memcmp(wire.data, GUnknownValue, sizeof(GUnknownValue)) == 0);
        CHECK(value_has_warning_containing(value, "unknown flag bits"));
        uasset_property_value_release(value);
        value = NULL;
    }

    CHECK(uasset_package_decode_property_value(package, &range, 4U, &value, NULL) == UASSET_OK &&
          value);
    if (value) {
        CHECK(uasset_property_value_get_node(value, 0U, &node, NULL) == UASSET_OK &&
              node.kind == UASSET_VALUE_NONE && (node.flags & UASSET_VALUE_FLAG_SKIPPED) != 0U &&
              node.raw_tag_flags == (INLINE_TRUE_FLAG | SKIP_FLAG) && node.value_size == 0U);
        uasset_property_value_release(value);
    }
    uasset_package_release(package);
}

static int expect_read_failure(const uint8_t* bytes, size_t size, uint8_t class_stream,
                               int exact_status, uasset_status expected) {
    uasset_package* package = make_package(bytes, size);
    if (package == NULL)
        return 0;
    uasset_tagged_property_list* sentinel = (uasset_tagged_property_list*)(size_t)1U;
    uasset_tagged_property_list* list = sentinel;
    uasset_error error = {0};
    const uasset_tagged_stream_range range = {0U, size, 0U, class_stream};
    const uasset_status status =
        uasset_package_read_tagged_properties(package, &range, &list, &error);
    const int match = (exact_status ? status == expected : status != UASSET_OK);
    const int unchanged = list == sentinel && error.code == status;
    uasset_package_release(package);
    return match && unchanged;
}

static void root_control_and_failures(void) {
    static const uint8_t GIntValue[4] = {0x07, 0x00, 0x00, 0x00};
    uint8_t raw[256] = {0};
    size_t n = 0U;
    raw[n++] = 0xAAU; /* leading native prefix outside the tagged stream */
    raw[n++] = 0xBBU;
    raw[n++] = 0x02U; /* root class-control mask with operation */
    raw[n++] = (uint8_t)EXTENSION_OP;
    const size_t tag_offset = n;
    n += append_rich_tag(raw + n, 0, NUMERIC_TYPE, 4, 0U, 0, NULL, 0U, 0U, 0U, 0U, GIntValue);
    memset(raw + n, 0, NONE_SIZE);
    n += NONE_SIZE;
    uasset_package* package = make_package(raw, n);
    CHECK(package != NULL);
    if (package != NULL) {
        const uasset_tagged_stream_range range = {2U, n - 2U, 0U, 1U};
        uasset_tagged_property_list* list = NULL;
        CHECK(uasset_package_read_tagged_properties(package, &range, &list, NULL) == UASSET_OK &&
              list != NULL);
        if (list != NULL) {
            uasset_tagged_root_control_info root = {0};
            CHECK(uasset_tagged_property_list_get_root_control(list, &root, NULL) == UASSET_OK &&
                  root.struct_size == sizeof(root) && root.has_root_class_control &&
                  root.control_mask == 0x02U && root.has_overridden_operation &&
                  root.overridden_property_operation == EXTENSION_OP && root.offset == 2U &&
                  root.size == 2U);
            const uint8_t* export_bytes = NULL;
            size_t export_size = 0U;
            CHECK(uasset_package_get_export_payload(package, 0U, &export_bytes, &export_size,
                                                    NULL) == UASSET_OK &&
                  export_bytes != NULL && export_size == n && export_bytes[root.offset] == 0x02U &&
                  export_bytes[root.offset + 1U] == EXTENSION_OP);
            uasset_tagged_property_info info = {0};
            CHECK(uasset_tagged_property_list_get(list, 0U, &info, NULL) == UASSET_OK &&
                  info.tag_offset == tag_offset && info.extension_offset == 0U &&
                  info.extension_size == 0U);
            uasset_tagged_root_control_info sentinel;
            memset(&sentinel, 0x5A, sizeof(sentinel));
            CHECK(uasset_tagged_property_list_get_root_control(NULL, &sentinel, NULL) ==
                      UASSET_ERROR_INVALID_ARGUMENT &&
                  sentinel.struct_size == 0x5A5A5A5AU);
            CHECK(uasset_tagged_property_list_get_root_control(list, NULL, NULL) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            uasset_tagged_property_list_release(list);
        }
    }
    uasset_package_release(package);

    /* Present zero-mask root control distinguishes absence from mask byte zero. */
    n = 0U;
    raw[n++] = 0xCCU;
    raw[n++] = 0x00U;
    n += append_rich_tag(raw + n, 0, NUMERIC_TYPE, 4, 0U, 0, NULL, 0U, 0U, 0U, 0U, GIntValue);
    memset(raw + n, 0, NONE_SIZE);
    n += NONE_SIZE;
    package = make_package(raw, n);
    CHECK(package != NULL);
    if (package != NULL) {
        const uasset_tagged_stream_range range = {1U, n - 1U, 0U, 1U};
        uasset_tagged_property_list* list = NULL;
        CHECK(uasset_package_read_tagged_properties(package, &range, &list, NULL) == UASSET_OK &&
              list != NULL);
        if (list != NULL) {
            uasset_tagged_root_control_info root = {0};
            CHECK(uasset_tagged_property_list_get_root_control(list, &root, NULL) == UASSET_OK &&
                  root.has_root_class_control && root.control_mask == 0U &&
                  !root.has_overridden_operation && root.overridden_property_operation == 0U &&
                  root.offset == 1U && root.size == 1U);
            uasset_tagged_property_list_release(list);
        }
    }
    uasset_package_release(package);

    /* Invalid or truncated extension and root-control framing fail closed. */
    uint8_t bad[128] = {0};
    size_t bad_len = append_rich_tag(bad, 0, NUMERIC_TYPE, 4, EXTENSIONS_FLAG, 0, NULL, 0x01U, 0U,
                                     0U, 0U, GIntValue);
    CHECK(expect_read_failure(bad, bad_len, 0U, 1, UASSET_ERROR_MALFORMED_PROPERTY));
    bad_len = append_rich_tag(bad, 0, NUMERIC_TYPE, 4, EXTENSIONS_FLAG, 0, NULL, 0x08U, 0U, 0U, 0U,
                              GIntValue);
    CHECK(expect_read_failure(bad, bad_len, 0U, 1, UASSET_ERROR_MALFORMED_PROPERTY));
    bad_len = append_rich_tag(bad, 0, NUMERIC_TYPE, 4, EXTENSIONS_FLAG, 0, NULL, 0x02U, 7U, 1U, 0U,
                              GIntValue);
    CHECK(expect_read_failure(bad, bad_len, 0U, 1, UASSET_ERROR_MALFORMED_PROPERTY));
    bad_len = append_rich_tag(bad, 0, NUMERIC_TYPE, 4, EXTENSIONS_FLAG, 0, NULL, 0x02U, 0U, 1U, 0U,
                              GIntValue);
    CHECK(expect_read_failure(bad, TAG_HEADER_SIZE + 1U, 0U, 0, UASSET_OK));

    const uint8_t bad_root_mask[] = {0x04U};
    const uint8_t bad_root_op[] = {0x02U, 0x07U};
    CHECK(expect_read_failure(bad_root_mask, sizeof(bad_root_mask), 1U, 1,
                              UASSET_ERROR_MALFORMED_PROPERTY));
    CHECK(expect_read_failure(bad_root_op, sizeof(bad_root_op), 1U, 1,
                              UASSET_ERROR_MALFORMED_PROPERTY));
    (void)bad_len;
}

int main(void) {
    roundtrip();
    metadata_and_value_spans();
    root_control_and_failures();
    static_array_tags();
    duplicate_static_array_index();
    negative_array_index();
    framing();
    limits();
    return Failures != 0;
}
