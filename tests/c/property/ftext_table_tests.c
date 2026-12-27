// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/ftext.h>

#include <stdio.h>
#include <string.h>

static unsigned GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum {
    TAG_SIZE = 25,
    FNAME_SIZE = 8,
    HEADER_SIZE = 5,
    TEXT_INDEX = 7,
    TABLE_INDEX = 8,
    NONE_SIZE = 8,
    TABLE_HISTORY = 11,
    TEXT_FLAGS = 8
};

/** Encode the small fixture independently from libuasset's property writer. */
static void put32(uint8_t* out, uint32_t n) {
    for (size_t i = 0; i < sizeof(n); ++i)
        out[i] = (uint8_t)(n >> (8 * i));
}

/** Synthesize a generic opaque export with a modern tag and supplied
 * TableId/Key bytes. */
static uasset_package* fixture(const uint8_t* wire, size_t size,
                               const uasset_tagged_stream_range* range) {
    const char* names[] = {
        "None",    "/Script/CoreUObject", "Package",   "Class", "Object", "Asset",
        "Caption", "TextProperty",        "StoryTable"};
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    const uasset_custom_version_key fortnite = {0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
    CHECK(uasset_package_declare_custom_version(p, fortnite, 260, NULL) == UASSET_OK);
    uint32_t idx = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
        CHECK(uasset_package_add_name(p, names[i], &idx, NULL) == UASSET_OK);
    uasset_import_info imp = {0};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(uasset_package_add_import(p, &imp, &idx, NULL) == UASSET_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(uasset_package_add_import(p, &imp, &idx, NULL) == UASSET_OK);
    uasset_export_info e = {0};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    e.script_serialization_start_offset = (int64_t)range->offset;
    e.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(uasset_package_add_export(p, &e, wire, size, &idx, NULL) == UASSET_OK);
    return p;
}

/** Fill a plain TextProperty value with its explicit table FName and ANSI key.
 */
static size_t stream(uint8_t* bytes, uint8_t history, uint32_t table, uint32_t flags,
                     const uint8_t* string, size_t string_size) {
    const size_t value_size = HEADER_SIZE + FNAME_SIZE + string_size;
    bytes[0] = 6;
    bytes[8] = TEXT_INDEX;
    put32(bytes + 20, (uint32_t)value_size);
    put32(bytes + TAG_SIZE, flags);
    bytes[TAG_SIZE + 4] = history;
    put32(bytes + TAG_SIZE + HEADER_SIZE, table);
    put32(bytes + TAG_SIZE + HEADER_SIZE + 4, UINT32_MAX - 2U); /* raw signed suffix -3 */
    memcpy(bytes + TAG_SIZE + HEADER_SIZE + FNAME_SIZE, string, string_size);
    return TAG_SIZE + value_size + NONE_SIZE;
}

/** Verify exact bytes, rather than just an equivalent parsed payload. */
static void compare(const uasset_tagged_stream_range* range, uasset_package* p, const uint8_t* wire,
                    size_t size) {
    const uint8_t* loaded = NULL;
    size_t count = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &loaded, &count, NULL) == UASSET_OK && loaded &&
          count == size && memcmp(loaded, wire, size) == 0);
    uasset_export_info e = {0};
    CHECK(uasset_package_get_export(p, 0, &e, NULL) == UASSET_OK &&
          e.script_serialization_start_offset == (int64_t)range->offset &&
          e.script_serialization_end_offset == (int64_t)(range->offset + range->length));
}

static uasset_package* reopen(uasset_package* p) {
    uint8_t* bytes = NULL;
    size_t n = 0;
    CHECK(uasset_package_write_memory(p, NULL, &bytes, &n, NULL) == UASSET_OK);
    uasset_package* loaded = uasset_package_open_memory(bytes, n, NULL, NULL);
    CHECK(loaded);
    uasset_buffer_release(bytes);
    uasset_package_release(p);
    return loaded;
}

static uasset_fstring_value* key(const char* text) {
    const uasset_fstring_view view = {UASSET_FSTRING_ANSI, strlen(text), (const uint8_t*)text,
                                      NULL};
    uasset_fstring_value* out = NULL;
    CHECK(uasset_fstring_create(&view, &out, NULL) == UASSET_OK && out);
    return out;
}

static void verify_view(const uasset_ftext_table_value* value, const char* text) {
    uasset_ftext_table_view view = {0};
    CHECK(uasset_ftext_table_get_view(value, &view, NULL) == UASSET_OK &&
          view.flags == TEXT_FLAGS && view.table_id.index == TABLE_INDEX &&
          view.table_id.number == -3);
    uasset_fstring_view string = {0};
    CHECK(uasset_fstring_get_view(view.key, &string, NULL) == UASSET_OK && string.ansi &&
          string.form == UASSET_FSTRING_ANSI && string.units == strlen(text) &&
          memcmp(string.ansi, text, string.units) == 0);
}

static void valid(void) {
    const uint8_t old[] = {4, 0, 0, 0, 'o', 'l', 'd', 0};
    uint8_t wire[200] = {0x35, 0xe0};
    const size_t n = stream(wire + 2, TABLE_HISTORY, TABLE_INDEX, TEXT_FLAGS, old, sizeof(old));
    const uasset_tagged_stream_range range = {2, n, 0, 0};
    wire[2 + n] = 0x97;
    uasset_package* p = fixture(wire, n + 3, &range);
    if (!p || !(p = reopen(p)))
        return;
    uasset_ftext_table_value* value = NULL;
    CHECK(uasset_package_get_ftext_table(p, &range, 0, &value, NULL) == UASSET_OK);
    verify_view(value, "old");
    uasset_ftext_table_view old_view = {0};
    CHECK(uasset_ftext_table_get_view(value, &old_view, NULL) == UASSET_OK);
    CHECK(uasset_package_set_ftext_table_key(p, &range, 0, old_view.key, NULL) == UASSET_OK);
    uasset_ftext_table_release(value);

    uasset_fstring_value* shorter = key("x");
    CHECK(uasset_package_set_ftext_table_key(p, &range, 0, shorter, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_fstring_release(shorter);
    compare(&range, p, wire, n + 3);
    uasset_fstring_value* changed = key("new");
    CHECK(uasset_package_set_ftext_table_key(p, &range, 0, changed, NULL) == UASSET_OK);
    uasset_fstring_release(changed);
    p = reopen(p);
    if (!p)
        return;
    memcpy(wire + 2 + TAG_SIZE + HEADER_SIZE + FNAME_SIZE + sizeof(uint32_t), "new", 3);
    compare(&range, p, wire, n + 3);
    value = NULL;
    CHECK(uasset_package_get_ftext_table(p, &range, 0, &value, NULL) == UASSET_OK);
    uasset_package_release(p);
    verify_view(value, "new");
    uasset_ftext_table_release(value);
}

static void rejected(uint8_t history, uint32_t table, uint32_t flags, const uint8_t* string,
                     size_t string_size) {
    uint8_t wire[100] = {0};
    const size_t n = stream(wire, history, table, flags, string, string_size);
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(wire, n, &range);
    if (!p)
        return;
    uasset_ftext_table_value* saved = NULL;
    CHECK(uasset_package_get_ftext_table(p, &range, 0, &saved, NULL) != UASSET_OK && saved == NULL);
    uasset_ftext_table_release(saved);
    uasset_fstring_value* changed = key("new");
    CHECK(uasset_package_set_ftext_table_key(p, &range, 0, changed, NULL) != UASSET_OK);
    uasset_fstring_release(changed);
    compare(&range, p, wire, n);
    uasset_package_release(p);
}

static void specialized_string_limit(void) {
    const uint8_t old[] = {4, 0, 0, 0, 'o', 'l', 'd', 0};
    uint8_t wire[200] = {0x35, 0xe0};
    const size_t n = stream(wire + 2, TABLE_HISTORY, TABLE_INDEX, TEXT_FLAGS, old, sizeof(old));
    const uasset_tagged_stream_range range = {2, n, 0, 0};
    wire[2 + n] = 0x97;
    uasset_package* p = fixture(wire, n + 3, &range);
    if (!p)
        return;
    uint8_t* bytes = NULL;
    size_t count = 0U;
    CHECK(uasset_package_write_memory(p, NULL, &bytes, &count, NULL) == UASSET_OK);
    uasset_package_release(p);
    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_string_characters = 2U;
    uasset_package* loaded =
        uasset_package_open_memory_with_limits(bytes, count, NULL, &limits, NULL);
    CHECK(loaded != NULL);
    if (loaded != NULL) {
        uasset_ftext_table_value* value = NULL;
        CHECK(uasset_package_get_ftext_table(loaded, &range, 0, &value, NULL) != UASSET_OK);
        CHECK(value == NULL);
        uasset_ftext_table_release(value);
        uasset_package_release(loaded);
    }
    uasset_buffer_release(bytes);
}

int main(void) {
    const uint8_t key[] = {4, 0, 0, 0, 'o', 'l', 'd', 0};
    const uint8_t unterminated[] = {4, 0, 0, 0, 'o', 'l', 'd', 'x'};
    const uint8_t surplus[] = {4, 0, 0, 0, 'o', 'l', 'd', 0, 0};
    valid();
    rejected(0, TABLE_INDEX, TEXT_FLAGS, key, sizeof(key));
    rejected(255, TABLE_INDEX, TEXT_FLAGS, key, sizeof(key));
    rejected(TABLE_HISTORY, UINT32_MAX, TEXT_FLAGS, key, sizeof(key));
    rejected(TABLE_HISTORY, TABLE_INDEX + 1, TEXT_FLAGS, key, sizeof(key));
    rejected(TABLE_HISTORY, TABLE_INDEX, 2, key, sizeof(key));
    rejected(TABLE_HISTORY, TABLE_INDEX, TEXT_FLAGS, key, sizeof(key) - 1);
    rejected(TABLE_HISTORY, TABLE_INDEX, TEXT_FLAGS, unterminated, sizeof(unterminated));
    rejected(TABLE_HISTORY, TABLE_INDEX, TEXT_FLAGS, surplus, sizeof(surplus));
    specialized_string_limit();
    return GFailures != 0;
}
