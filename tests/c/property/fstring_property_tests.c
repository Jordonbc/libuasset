// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/fstring.h>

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

static void roundtrip_wire(uint8_t swapped, const uint8_t* wire, size_t bytes, uint32_t form,
                           size_t units) {
    uasset_fstring_value* value = NULL;
    CHECK(uasset_fstring_decode(swapped, wire, bytes, &value, NULL) == UASSET_OK && value);
    if (!value)
        return;
    uasset_fstring_view view = {0};
    CHECK(uasset_fstring_get_view(value, &view, NULL) == UASSET_OK && view.form == form &&
          view.units == units);
    if (units && form == UASSET_FSTRING_ANSI)
        CHECK(view.ansi && !view.utf16 && view.ansi[0] == 0x41 && view.ansi[1] == 0xe9);
    if (units && form == UASSET_FSTRING_UTF16)
        CHECK(view.utf16 && !view.ansi && view.utf16[0] == 0xd83d && view.utf16[1] == 0xde42 &&
              view.utf16[2] == 0xffff);
    uint8_t* encoded = NULL;
    size_t n = 0;
    CHECK(uasset_fstring_encode(value, swapped, &encoded, &n, NULL) == UASSET_OK && encoded &&
          n == bytes && memcmp(encoded, wire, bytes) == 0);
    uasset_buffer_release(encoded);
    uasset_fstring_release(value);
}

static void malformed(const uint8_t* raw, size_t n) {
    uasset_fstring_value* v = NULL;
    CHECK(uasset_fstring_decode(0, raw, n, &v, NULL) != UASSET_OK && v == NULL);
    uasset_fstring_release(v);
}

static void direct(void) {
    const uint8_t empty[] = {0, 0, 0, 0};
    const uint8_t empty_ansi_le[] = {1, 0, 0, 0, 0}, empty_ansi_be[] = {0, 0, 0, 1, 0};
    const uint8_t empty_wide[] = {0xff, 0xff, 0xff, 0xff, 0, 0};
    const uint8_t ansi_le[] = {3, 0, 0, 0, 0x41, 0xe9, 0};
    const uint8_t ansi_be[] = {0, 0, 0, 3, 0x41, 0xe9, 0};
    const uint8_t utf16_le[] = {0xfc, 0xff, 0xff, 0xff, 0x3d, 0xd8, 0x42, 0xde, 0xff, 0xff, 0, 0};
    const uint8_t utf16_be[] = {0xff, 0xff, 0xff, 0xfc, 0xd8, 0x3d, 0xde, 0x42, 0xff, 0xff, 0, 0};
    for (uint8_t swapped = 0; swapped <= 1; ++swapped) {
        roundtrip_wire(swapped, empty, sizeof(empty), UASSET_FSTRING_EMPTY, 0);
        roundtrip_wire(swapped, swapped ? empty_ansi_be : empty_ansi_le, sizeof(empty_ansi_le),
                       UASSET_FSTRING_ANSI, 0);
        roundtrip_wire(swapped, empty_wide, sizeof(empty_wide), UASSET_FSTRING_UTF16, 0);
        roundtrip_wire(swapped, swapped ? ansi_be : ansi_le, sizeof(ansi_le), UASSET_FSTRING_ANSI,
                       2);
        roundtrip_wire(swapped, swapped ? utf16_be : utf16_le, sizeof(utf16_le),
                       UASSET_FSTRING_UTF16, 3);
    }
    const uint8_t bad_neg[] = {0, 0, 0, 0x80};
    const uint8_t bad_oversize[] = {2, 0, 0x10, 0};
    const uint8_t bad_ansi[] = {2, 0, 0, 0, 'X', 'Y'};
    const uint8_t bad_wide[] = {0xfe, 0xff, 0xff, 0xff, 'X', 0, 'Y', 0};
    const uint8_t trailing[] = {0, 0, 0, 0, 0};
    malformed(bad_neg, sizeof(bad_neg));
    malformed(bad_oversize, sizeof(bad_oversize));
    malformed(bad_ansi, sizeof(bad_ansi));
    malformed(bad_wide, sizeof(bad_wide));
    malformed(trailing, sizeof(trailing));
    for (size_t i = 0; i < sizeof(utf16_le); ++i)
        malformed(utf16_le, i);

    uasset_fstring_value* value = NULL;
    const uasset_fstring_view empty_input = {UASSET_FSTRING_UTF16, 0, NULL, NULL};
    CHECK(uasset_fstring_create(&empty_input, &value, NULL) == UASSET_OK && value);
    uasset_fstring_view view = {0};
    CHECK(uasset_fstring_get_view(value, &view, NULL) == UASSET_OK &&
          view.form == UASSET_FSTRING_EMPTY && view.units == 0);
    uasset_fstring_value* unchanged = value;
    const uasset_fstring_view bad_input = {UASSET_FSTRING_UTF16, 1, NULL, NULL};
    CHECK(uasset_fstring_create(&bad_input, &unchanged, NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == value);
    const uasset_fstring_view enormous = {UASSET_FSTRING_ANSI, 1048577, ansi_le, NULL};
    CHECK(uasset_fstring_create(&enormous, &unchanged, NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == value);
    CHECK(uasset_fstring_decode(2, ansi_le, sizeof(ansi_le), &unchanged, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == value);
    uint8_t* no_output = NULL;
    size_t no_size = 99;
    CHECK(uasset_fstring_encode(value, 2, &no_output, &no_size, NULL) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          !no_output && no_size == 99);
    uasset_fstring_release(value);
    uasset_fstring_release(NULL);
}

enum { HEADER_SIZE = 25, STRING_TYPE = 7, OPAQUE_TYPE = 8 };
static size_t tag(uint8_t* bytes, uint8_t type, uint8_t flags, const uint8_t* wire, size_t size) {
    memset(bytes, 0, HEADER_SIZE);
    bytes[0] = 6;
    bytes[8] = type;
    bytes[20] = (uint8_t)size;
    bytes[24] = flags;
    if (size)
        memcpy(bytes + HEADER_SIZE, wire, size);
    return HEADER_SIZE + size;
}

static uasset_package* make_asset(const uint8_t* data, size_t n,
                                  const uasset_tagged_stream_range* range) {
    const char* names[] = {
        "None",    "/Script/CoreUObject", "Package",    "Class", "Object", "Asset",
        "Caption", "StrProperty",         "UnknownType"};
    uasset_package* p = uasset_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    uint32_t i;
    for (size_t j = 0; j < sizeof(names) / sizeof(names[0]); ++j)
        CHECK(uasset_package_add_name(p, names[j], &i, NULL) == UASSET_OK);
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
    CHECK(uasset_package_add_export(p, &exp, data, n, &i, NULL) == UASSET_OK);
    return p;
}

static uasset_package* reopen(uasset_package* p) {
    uint8_t* wire = NULL;
    size_t n = 0;
    CHECK(uasset_package_write_memory(p, NULL, &wire, &n, NULL) == UASSET_OK);
    uasset_package* loaded = uasset_package_open_memory(wire, n, NULL, NULL);
    CHECK(loaded);
    uasset_buffer_release(wire);
    uasset_package_release(p);
    return loaded;
}

static void same_export(uasset_package* p, const uint8_t* expected, size_t n) {
    const uint8_t* actual = NULL;
    size_t size = 0;
    CHECK(uasset_package_get_export_payload(p, 0, &actual, &size, NULL) == UASSET_OK && actual &&
          size == n && memcmp(actual, expected, n) == 0);
}

static void package_roundtrip(void) {
    uint8_t raw[160] = {0x99, 0x88};
    const uint8_t original[] = {3, 0, 0, 0, 'A', 0xe9, 0};
    const uint8_t opaque[] = {0x10, 0x20, 0x30};
    size_t n = 2;
    n += tag(raw + n, OPAQUE_TYPE, 0, opaque, sizeof(opaque));
    const size_t caption_offset = n + HEADER_SIZE;
    n += tag(raw + n, STRING_TYPE, 0, original, sizeof(original));
    n += 8;
    const uasset_tagged_stream_range range = {2, n - 2, 0, 0};
    raw[n++] = 0x77;
    uasset_package* p = make_asset(raw, n, &range);
    if (!p)
        return;
    p = reopen(p);
    if (!p)
        return;
    uasset_fstring_value* initial = NULL;
    CHECK(uasset_package_get_fstring_property(p, &range, 1, &initial, NULL) == UASSET_OK &&
          initial);
    uasset_fstring_view view = {0};
    CHECK(uasset_fstring_get_view(initial, &view, NULL) == UASSET_OK &&
          view.form == UASSET_FSTRING_ANSI && view.units == 2 && view.ansi && view.ansi[0] == 'A' &&
          view.ansi[1] == 0xe9);
    CHECK(uasset_package_set_fstring_property(p, &range, 1, initial, NULL) == UASSET_OK);
    uasset_fstring_release(initial);
    const uint8_t next[] = {'B', 0xe8};
    const uasset_fstring_view short_source = {UASSET_FSTRING_ANSI, 1, next, NULL};
    const uasset_fstring_view same_source = {UASSET_FSTRING_ANSI, 2, next, NULL};
    uasset_fstring_value* replacement = NULL;
    CHECK(uasset_fstring_create(&short_source, &replacement, NULL) == UASSET_OK);
    CHECK(uasset_package_set_fstring_property(p, &range, 1, replacement, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_fstring_release(replacement);
    replacement = NULL;
    CHECK(uasset_fstring_create(&same_source, &replacement, NULL) == UASSET_OK);
    CHECK(uasset_package_set_fstring_property(p, &range, 0, replacement, NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    same_export(p, raw, n);
    CHECK(uasset_package_set_fstring_property(p, &range, 1, replacement, NULL) == UASSET_OK);
    uasset_fstring_release(replacement);
    p = reopen(p);
    if (!p)
        return;
    raw[caption_offset + 4] = 'B';
    raw[caption_offset + 5] = 0xe8;
    same_export(p, raw, n);
    uasset_export_info info = {0};
    CHECK(uasset_package_get_export(p, 0, &info, NULL) == UASSET_OK && info.has_script_offsets &&
          info.script_serialization_start_offset == (int64_t)range.offset &&
          info.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    uasset_fstring_value* reopened = NULL;
    CHECK(uasset_package_get_fstring_property(p, &range, 1, &reopened, NULL) == UASSET_OK);
    uasset_package_release(p);
    CHECK(uasset_fstring_get_view(reopened, &view, NULL) == UASSET_OK &&
          view.form == UASSET_FSTRING_ANSI && view.ansi && view.units == 2 &&
          memcmp(view.ansi, next, sizeof(next)) == 0);
    uasset_fstring_release(reopened);
}

static void rejects_tag(uint8_t flags, const uint8_t* value, size_t size, uasset_status wanted) {
    uint8_t raw[80] = {0};
    const size_t n = tag(raw, STRING_TYPE, flags, value, size) + 8;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = make_asset(raw, n, &range);
    if (!p)
        return;
    uasset_fstring_value* out = NULL;
    uasset_status got = uasset_package_get_fstring_property(p, &range, 0, &out, NULL);
    CHECK((wanted == UASSET_OK ? got != UASSET_OK : got == wanted) && !out);
    uasset_fstring_release(out);
    const uasset_fstring_view empty = {UASSET_FSTRING_EMPTY, 0, NULL, NULL};
    uasset_fstring_value* replacement = NULL;
    CHECK(uasset_fstring_create(&empty, &replacement, NULL) == UASSET_OK);
    got = uasset_package_set_fstring_property(p, &range, 0, replacement, NULL);
    CHECK(wanted == UASSET_OK ? got != UASSET_OK : got == wanted);
    uasset_fstring_release(replacement);
    same_export(p, raw, n);
    uasset_package_release(p);
}

int main(void) {
    direct();
    package_roundtrip();
    const uint8_t empty[] = {0, 0, 0, 0}, trailing[] = {0, 0, 0, 0, 0};
    const uint8_t bad_ansi[] = {2, 0, 0, 0, 'X', 'Y'};
    rejects_tag(8, empty, sizeof(empty), UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejects_tag(32, NULL, 0, UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejects_tag(64, empty, sizeof(empty), UASSET_ERROR_UNSUPPORTED_OPERATION);
    rejects_tag(0, trailing, sizeof(trailing), UASSET_ERROR_MALFORMED_PROPERTY);
    rejects_tag(0, bad_ansi, sizeof(bad_ansi), UASSET_OK);
    return Failures != 0;
}
