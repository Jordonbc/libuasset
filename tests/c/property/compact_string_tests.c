// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/compact_string.h>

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

enum { TAG_SIZE = 25, COUNT_SIZE = 4, NONE_SIZE = 8, UTF8_TAG = 7, ANSI_TAG = 8, RAW_TAG = 9 };

static void write_word(uint8_t* destination, uint32_t value) {
    for (size_t i = 0; i < sizeof(value); ++i)
        destination[i] = (uint8_t)(value >> (8 * i));
}

static size_t write_tag(uint8_t* destination, uint8_t type, uint8_t flags, const uint8_t* value,
                        size_t value_size) {
    memset(destination, 0, TAG_SIZE);
    destination[0] = 6;
    destination[8] = type;
    write_word(destination + 20, (uint32_t)value_size);
    destination[24] = flags;
    if (value_size != 0)
        memcpy(destination + TAG_SIZE, value, value_size);
    return TAG_SIZE + value_size;
}

static uasset_package* fixture(const uint8_t* payload, size_t size,
                               const uasset_tagged_stream_range* range) {
    const char* names[] = {
        "None",  "/Script/CoreUObject", "Package",         "Class",      "Object", "Asset",
        "Label", "Utf8StrProperty",     "AnsiStrProperty", "StrProperty"};
    uasset_package* pkg = uasset_package_create(NULL);
    CHECK(pkg != NULL);
    if (!pkg)
        return NULL;
    uint32_t index = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
        CHECK(uasset_package_add_name(pkg, names[i], &index, NULL) == UASSET_OK);
    uasset_import_info import = {0};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(pkg, &import, &index, NULL) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    CHECK(uasset_package_add_import(pkg, &import, &index, NULL) == UASSET_OK);
    uasset_export_info item = {0};
    item.class_index = -2;
    item.object_name.index = 5;
    item.first_export_dependency = -1;
    item.script_serialization_start_offset = (int64_t)range->offset;
    item.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(uasset_package_add_export(pkg, &item, payload, size, &index, NULL) == UASSET_OK);
    return pkg;
}

static uasset_package* roundtrip(uasset_package* pkg) {
    uint8_t* file = NULL;
    size_t size = 0;
    CHECK(uasset_package_write_memory(pkg, NULL, &file, &size, NULL) == UASSET_OK);
    uasset_package* reopened = uasset_package_open_memory(file, size, NULL, NULL);
    CHECK(reopened != NULL);
    uasset_buffer_release(file);
    uasset_package_release(pkg);
    return reopened;
}

static void verify_export(uasset_package* pkg, const uint8_t* expect, size_t size) {
    const uint8_t* bytes = NULL;
    size_t n = 0;
    CHECK(uasset_package_get_export_payload(pkg, 0, &bytes, &n, NULL) == UASSET_OK && bytes &&
          n == size && memcmp(bytes, expect, size) == 0);
}

static void expect_value(uasset_package* pkg, const uasset_tagged_stream_range* range,
                         uint32_t index, uint32_t want_encoding, const uint8_t* want,
                         size_t want_size) {
    uint32_t encoding = 0;
    uint8_t* bytes = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_compact_string_property(pkg, range, index, &encoding, &bytes, &size,
                                                     NULL) == UASSET_OK &&
          encoding == want_encoding && size == want_size &&
          (want_size == 0 ? bytes == NULL : bytes && memcmp(bytes, want, size) == 0));
    uasset_buffer_release(bytes);
}

static void verify_valid(void) {
    const uint8_t utf8[] = {0xef, 0xbb, 0xbf, 0, 0xc3, 0xa9};
    const uint8_t edited[] = {0xf0, 0x9f, 0x8c, 0x80, 'x', 'y'};
    const uint8_t ansi[] = {0xc0, 0x80, 0};
    const uint8_t bad_utf8[] = {0xed, 0xa0, 0x80, 0, 0, 0};
    const uint8_t other[] = {0x8a, 0x99};
    uint8_t stream[224] = {0x8e, 0x16};
    uint8_t value[COUNT_SIZE + sizeof(utf8)];
    size_t n = 2;
    const size_t utf8_start = n + TAG_SIZE + COUNT_SIZE;
    write_word(value, sizeof(utf8));
    memcpy(value + COUNT_SIZE, utf8, sizeof(utf8));
    n += write_tag(stream + n, UTF8_TAG, 0, value, sizeof(value));
    const size_t ansi_start = n + TAG_SIZE + COUNT_SIZE;
    write_word(value, sizeof(ansi));
    memcpy(value + COUNT_SIZE, ansi, sizeof(ansi));
    n += write_tag(stream + n, ANSI_TAG, 0, value, COUNT_SIZE + sizeof(ansi));
    write_word(value, 0);
    n += write_tag(stream + n, ANSI_TAG, 0, value, COUNT_SIZE);
    n += write_tag(stream + n, RAW_TAG, 0, other, sizeof(other));
    n += NONE_SIZE;
    const uasset_tagged_stream_range range = {2, n - 2, 0, 0};
    stream[n++] = 0xb7;

    uasset_package* pkg = fixture(stream, n, &range);
    if (!pkg || !(pkg = roundtrip(pkg)))
        return;
    expect_value(pkg, &range, 0, UASSET_COMPACT_STRING_UTF8, utf8, sizeof(utf8));
    expect_value(pkg, &range, 1, UASSET_COMPACT_STRING_ANSI, ansi, sizeof(ansi));
    expect_value(pkg, &range, 2, UASSET_COMPACT_STRING_ANSI, NULL, 0);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 0, UASSET_COMPACT_STRING_ANSI,
                                                     edited, sizeof(edited),
                                                     NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 0, UASSET_COMPACT_STRING_UTF8,
                                                     edited, 1,
                                                     NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 0, UASSET_COMPACT_STRING_UTF8,
                                                     bad_utf8, sizeof(bad_utf8),
                                                     NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 2, UASSET_COMPACT_STRING_ANSI,
                                                     NULL, 0, NULL) == UASSET_OK);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 3, UASSET_COMPACT_STRING_ANSI,
                                                     other, sizeof(other),
                                                     NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    verify_export(pkg, stream, n);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 0, UASSET_COMPACT_STRING_UTF8,
                                                     edited, sizeof(edited), NULL) == UASSET_OK);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 1, UASSET_COMPACT_STRING_ANSI,
                                                     bad_utf8, sizeof(ansi), NULL) == UASSET_OK);
    pkg = roundtrip(pkg);
    if (!pkg)
        return;
    memcpy(stream + utf8_start, edited, sizeof(edited));
    memcpy(stream + ansi_start, bad_utf8, sizeof(ansi));
    verify_export(pkg, stream, n);
    expect_value(pkg, &range, 0, UASSET_COMPACT_STRING_UTF8, edited, sizeof(edited));
    expect_value(pkg, &range, 1, UASSET_COMPACT_STRING_ANSI, bad_utf8, sizeof(ansi));
    expect_value(pkg, &range, 2, UASSET_COMPACT_STRING_ANSI, NULL, 0);
    uasset_export_info item = {0};
    CHECK(uasset_package_get_export(pkg, 0, &item, NULL) == UASSET_OK &&
          item.script_serialization_start_offset == (int64_t)range.offset &&
          item.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    uasset_package_release(pkg);
}

static void verify_rejected(uint8_t tag, uint8_t flag, uint32_t declared_count,
                            const uint8_t* bytes, size_t wire_size) {
    uint8_t value[24] = {0}, stream[64] = {0};
    write_word(value, declared_count);
    if (wire_size)
        memcpy(value + COUNT_SIZE, bytes, wire_size);
    const size_t n = write_tag(stream, tag, flag, value, COUNT_SIZE + wire_size) + NONE_SIZE;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* pkg = fixture(stream, n, &range);
    if (!pkg)
        return;
    uint32_t encoding = 9876;
    uint8_t sentinel = 0, *output = &sentinel;
    size_t size = 6543;
    CHECK(uasset_package_get_compact_string_property(pkg, &range, 0, &encoding, &output, &size,
                                                     NULL) != UASSET_OK &&
          encoding == 9876 && output == &sentinel && size == 6543);
    if (output != &sentinel)
        uasset_buffer_release(output);
    CHECK(uasset_package_set_compact_string_property(pkg, &range, 0, UASSET_COMPACT_STRING_UTF8,
                                                     bytes, wire_size, NULL) != UASSET_OK);
    verify_export(pkg, stream, n);
    uasset_package_release(pkg);
}

int main(void) {
    const uint8_t truncated[] = {0xf0, 0x9f, 0x8c};
    const uint8_t trailing_nul[] = {'a', 0};
    const uint8_t overlong[] = {0xc0, 0x80};
    const uint8_t surrogate[] = {0xed, 0xa0, 0x80};
    const uint8_t too_high[] = {0xf4, 0x90, 0x80, 0x80};
    verify_valid();
    verify_rejected(UTF8_TAG, 0, 4, truncated, sizeof(truncated));
    verify_rejected(UTF8_TAG, 0, UINT32_MAX, NULL, 0);
    verify_rejected(UTF8_TAG, 0, 1048577U, NULL, 0);
    verify_rejected(ANSI_TAG, 0, 1, trailing_nul, sizeof(trailing_nul));
    verify_rejected(UTF8_TAG, 0, 2, overlong, sizeof(overlong));
    verify_rejected(UTF8_TAG, 0, 3, surrogate, sizeof(surrogate));
    verify_rejected(UTF8_TAG, 0, 4, too_high, sizeof(too_high));
    verify_rejected(UTF8_TAG, 0, 3, truncated, sizeof(truncated));
    verify_rejected(UTF8_TAG, 0x08, 0, NULL, 0); /* Native wire is not a compact string. */
    verify_rejected(UTF8_TAG, 0x10, 0, NULL, 0); /* Invalid BoolTrue on a string tag. */
    verify_rejected(RAW_TAG, 0, 0, NULL, 0);
    return GFailures != 0;
}
