// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/offset_table.h>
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

enum { TAG_SIZE = 25, HEADER_SIZE = 5, TEXT_INDEX = 7, NONE_SIZE = 8, GHistoryNone = 255 };
static const uasset_custom_version_key GEditor = {0xe4b068edU, 0xf49442e9U, 0xa231da0bU,
                                                  0x2e46bb41U};

/** Encode the small fixture independently from libuasset's property writer. */
static void put32(uint8_t* out, uint32_t n) {
    for (size_t i = 0; i < sizeof(n); ++i)
        out[i] = (uint8_t)(n >> (8 * i));
}

/** Synthesize a generic opaque export with a modern tag and supplied
 * TableId/Key bytes. */
static uasset_package* fixture(const uint8_t* wire, size_t size,
                               const uasset_tagged_stream_range* range, int32_t editor_version) {
    const char* names[] = {
        "None",    "/Script/CoreUObject", "Package",   "Class", "Object", "Asset",
        "Caption", "TextProperty",        "StoryTable"};
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    if (editor_version >= 0) {
        CHECK(uasset_package_declare_custom_version(p, GEditor, editor_version, NULL) == UASSET_OK);
    }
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

/** Encode a modern TextProperty with explicit flags, history and optional marker/bytes. */
static size_t stream(uint8_t* bytes, uint8_t history, uint32_t flags, int marker_exists,
                     uint32_t marker, const uint8_t* string, size_t string_size) {
    const size_t value_size = HEADER_SIZE + (marker_exists ? sizeof(uint32_t) : 0) + string_size;
    bytes[0] = 6;
    bytes[8] = TEXT_INDEX;
    put32(bytes + 20, (uint32_t)value_size);
    put32(bytes + TAG_SIZE, flags);
    bytes[TAG_SIZE + 4] = history;
    if (marker_exists)
        put32(bytes + TAG_SIZE + HEADER_SIZE, marker);
    if (string_size != 0)
        memcpy(bytes + TAG_SIZE + value_size - string_size, string, string_size);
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
    uasset_error error = {0};
    const uasset_status saved = uasset_package_write_memory(p, NULL, &bytes, &n, &error);
    CHECK(saved == UASSET_OK);
    if (saved != UASSET_OK) {
        fprintf(stderr, "FText package write: %s\n", error.message);
        uasset_buffer_release(bytes);
        uasset_package_release(p);
        return NULL;
    }
    uasset_open_options options = {0};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    uasset_package* loaded = uasset_package_open_memory(bytes, n, &options, &error);
    CHECK(loaded);
    if (!loaded)
        fprintf(stderr, "FText package reopen: %s\n", error.message);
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

/** Check both layout-level and semantic absence without treating an empty FString as absent. */
static void verify_view(const uasset_ftext_none_value* value, int marker_serialized,
                        const char* text, uint32_t flags) {
    uasset_ftext_none_view view = {0};
    CHECK(uasset_ftext_none_get_view(value, &view, NULL) == UASSET_OK && view.flags == flags &&
          view.marker_serialized == (uint8_t)marker_serialized &&
          (view.invariant_string != NULL) == (text != NULL));
    if (!text)
        return;
    uasset_fstring_view bytes = {0};
    CHECK(uasset_fstring_get_view(view.invariant_string, &bytes, NULL) == UASSET_OK);
    if (text[0] == '\0')
        CHECK(bytes.form == UASSET_FSTRING_EMPTY && bytes.units == 0);
    else
        CHECK(bytes.form == UASSET_FSTRING_ANSI && bytes.ansi && bytes.units == strlen(text) &&
              memcmp(bytes.ansi, text, bytes.units) == 0);
}

/** The package writer must preserve the bytes outside the selected FString. */
static void qualified(int32_t custom, int marker_serialized, int present, int primary_spot) {
    const uint8_t original[] = {4, 0, 0, 0, 'o', 'l', 'd', 0};
    const uint32_t flags = present ? 2U : 0U;
    uint8_t wire[160] = {0x33, 0x56};
    const size_t n = stream(wire + 2, GHistoryNone, flags, marker_serialized, (uint32_t)present,
                            original, present ? sizeof(original) : 0);
    const uasset_tagged_stream_range range = {2, n, 0, 0};
    wire[2 + n] = 0xe8;
    uasset_package* p = fixture(wire, n + 3, &range, custom);
    if (!p)
        return;
    if (primary_spot)
        CHECK(uasset_package_set_primary_offset_table(p, 1, NULL) == UASSET_OK);
    p = reopen(p);
    if (!p)
        return;
    /* The ordinary writer remains default-off; the opt-in case keeps exact rows. */
    uasset_offset_table_row_info before[16] = {0};
    const uint32_t rows = uasset_package_offset_table_row_count(p);
    const size_t capacity = sizeof(before) / sizeof(*before);
    CHECK((rows != 0) == (primary_spot != 0) && rows <= capacity);
    for (uint32_t i = 0; i < rows && i < capacity; ++i)
        CHECK(uasset_package_get_offset_table_row(p, i, &before[i], NULL) == UASSET_OK);
    uasset_ftext_none_value* first = NULL;
    CHECK(uasset_package_get_ftext_none(p, &range, 0, &first, NULL) == UASSET_OK && first);
    verify_view(first, marker_serialized, present ? "old" : NULL, flags);
    uasset_ftext_none_view view = {0};
    CHECK(uasset_ftext_none_get_view(first, &view, NULL) == UASSET_OK);
    if (present)
        CHECK(uasset_package_set_ftext_none_string(p, &range, 0, view.invariant_string, NULL) ==
              UASSET_OK);
    uasset_ftext_none_release(first);

    uasset_fstring_value* wrong_width = key("no");
    CHECK(uasset_package_set_ftext_none_string(p, &range, 0, wrong_width, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_fstring_release(wrong_width);
    compare(&range, p, wire, n + 3);
    uasset_fstring_value* replacement = key("NEW");
    CHECK(uasset_package_set_ftext_none_string(p, &range, 0, replacement, NULL) ==
          (present ? UASSET_OK : UASSET_ERROR_UNSUPPORTED_OPERATION));
    uasset_fstring_release(replacement);
    p = reopen(p);
    if (!p)
        return;
    if (present)
        memcpy(wire + 2 + TAG_SIZE + HEADER_SIZE + 2 * sizeof(uint32_t), "NEW", 3);
    compare(&range, p, wire, n + 3);
    CHECK(uasset_package_offset_table_row_count(p) == rows);
    for (uint32_t i = 0; i < rows && i < capacity; ++i) {
        uasset_offset_table_row_info after = {0};
        CHECK(uasset_package_get_offset_table_row(p, i, &after, NULL) == UASSET_OK &&
              memcmp(after.fourcc, before[i].fourcc, sizeof(after.fourcc)) == 0 &&
              after.reserved_field == before[i].reserved_field &&
              after.reserved_padding == before[i].reserved_padding &&
              after.offset == before[i].offset && after.size == before[i].size);
    }
    uasset_ftext_none_value* reloaded = NULL;
    CHECK(uasset_package_get_ftext_none(p, &range, 0, &reloaded, NULL) == UASSET_OK && reloaded);
    uasset_package_release(p);
    verify_view(reloaded, marker_serialized, present ? "NEW" : NULL, flags);
    uasset_ftext_none_release(reloaded);
}

/** A true marker followed by canonical empty FString preserves stored presence. */
static void stored_empty(void) {
    const uint8_t empty[] = {0, 0, 0, 0};
    uint8_t wire[100] = {0};
    const size_t n = stream(wire, GHistoryNone, 2, 1, 1, empty, sizeof(empty));
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(wire, n, &range, 32);
    if (!p)
        return;
    uasset_ftext_none_value* seen = NULL;
    CHECK(uasset_package_get_ftext_none(p, &range, 0, &seen, NULL) == UASSET_OK);
    verify_view(seen, 1, "", 2);
    uasset_ftext_none_release(seen);
    uasset_package_release(p);
}

/** Out-of-scope, malformed and truncated values must not mutate any bytes. */
static void reject(int32_t version, uint8_t history, uint32_t flags, int marker_exists,
                   uint32_t marker, const uint8_t* data, size_t size) {
    uint8_t wire[100] = {0};
    const size_t n = stream(wire, history, flags, marker_exists, marker, data, size);
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(wire, n, &range, version);
    if (!p)
        return;
    uasset_ftext_none_value* seen = NULL;
    CHECK(uasset_package_get_ftext_none(p, &range, 0, &seen, NULL) != UASSET_OK && seen == NULL);
    uasset_ftext_none_release(seen);
    uasset_fstring_value* changed = key("new");
    CHECK(uasset_package_set_ftext_none_string(p, &range, 0, changed, NULL) != UASSET_OK);
    uasset_fstring_release(changed);
    compare(&range, p, wire, n);
    uasset_package_release(p);
}

static void specialized_string_limit(void) {
    const uint8_t original[] = {4, 0, 0, 0, 'o', 'l', 'd', 0};
    uint8_t wire[160] = {0x33, 0x56};
    const size_t n = stream(wire + 2, GHistoryNone, 0, 1, 1, original, sizeof(original));
    const uasset_tagged_stream_range range = {2, n, 0, 0};
    wire[2 + n] = 0xe8;
    uasset_package* p = fixture(wire, n + 3, &range, 32);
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
        uasset_ftext_none_value* value = NULL;
        CHECK(uasset_package_get_ftext_none(loaded, &range, 0, &value, NULL) != UASSET_OK);
        CHECK(value == NULL);
        uasset_ftext_none_release(value);
        uasset_package_release(loaded);
    }
    uasset_buffer_release(bytes);
}

int main(void) {
    const uint8_t valid[] = {4, 0, 0, 0, 'o', 'l', 'd', 0};
    const uint8_t no_nul[] = {4, 0, 0, 0, 'o', 'l', 'd', 'x'};
    qualified(-1, 0, 0, 0); /* Absent custom version is older, never a fallback. */
    qualified(31, 0, 0, 0);
    qualified(32, 1, 0, 0);
    qualified(32, 1, 1, 0);
    qualified(33, 1, 1, 0);
    qualified(32, 1, 1, 1); /* Explicit primary SPOT; preserve on reopened edit. */
    stored_empty();
    reject(-1, GHistoryNone, 0, 1, 0, NULL, 0);
    reject(31, GHistoryNone, 0, 1, 0, NULL, 0);
    reject(32, GHistoryNone, 0, 0, 0, NULL, 0);
    reject(32, GHistoryNone, 0, 1, 2, NULL, 0);
    reject(32, GHistoryNone, 0, 1, UINT32_MAX, NULL, 0);
    reject(32, GHistoryNone, 0, 1, 0, valid, sizeof(valid));
    reject(32, GHistoryNone, 0, 1, 1, NULL, 0);
    reject(32, GHistoryNone, 0, 1, 1, valid, sizeof(valid) - 1);
    reject(32, GHistoryNone, 0, 1, 1, no_nul, sizeof(no_nul));
    reject(32, 254, 0, 1, 0, NULL, 0);
    reject(32, 0, 0, 1, 0, NULL, 0);
    reject(32, GHistoryNone, 0x20, 1, 0, NULL, 0);
    specialized_string_limit();
    return GFailures != 0;
}
