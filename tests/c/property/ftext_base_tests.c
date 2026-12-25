#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/property/ftext.h>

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

enum { HEADER = 25, TEXT_TYPE = 7, NEIGHBOR_TYPE = 8 };
static const lu_custom_version_key GFortnite = {0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};

static void word(uint8_t* wire, uint32_t n) {
    for (size_t i = 0; i < 4; ++i)
        wire[i] = (uint8_t)(n >> (8 * i));
}

static size_t ansi(uint8_t* bytes, const char* text) {
    const size_t n = strlen(text);
    word(bytes, (uint32_t)(n + 1));
    memcpy(bytes + 4, text, n + 1);
    return n + 5;
}

static size_t tag(uint8_t* bytes, uint8_t type, uint8_t flags, const uint8_t* value, size_t n) {
    memset(bytes, 0, HEADER);
    bytes[0] = 6;
    bytes[8] = type;
    word(bytes + 20, (uint32_t)n);
    bytes[24] = flags;
    if (n)
        memcpy(bytes + HEADER, value, n);
    return HEADER + n;
}

static size_t base(uint8_t* bytes, uint32_t flags, uint8_t history, int notes) {
    word(bytes, flags);
    bytes[4] = history;
    size_t n = 5;
    n += ansi(bytes + n, "Story");
    n += ansi(bytes + n, "Opening");
    n += ansi(bytes + n, "old");
    if (notes)
        n += ansi(bytes + n, "Preserve these notes");
    return n;
}

static lu_package* fixture(const uint8_t* payload, size_t size, const lu_tagged_stream_range* range,
                           int32_t version) {
    const char* names[] = {
        "None",    "/Script/CoreUObject", "Package",        "Class", "Object", "Asset",
        "Caption", "TextProperty",        "UnknownProperty"};
    lu_package* p = lu_package_create(NULL);
    CHECK(p);
    if (!p)
        return NULL;
    if (version >= 0)
        CHECK(lu_package_declare_custom_version(p, GFortnite, version, NULL) == LU_OK);
    uint32_t idx;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        CHECK(lu_package_add_name(p, names[i], &idx, NULL) == LU_OK);
    lu_import_info imp = {0};
    imp.class_package.index = 1;
    imp.class_name.index = 2;
    imp.object_name.index = 1;
    CHECK(lu_package_add_import(p, &imp, &idx, NULL) == LU_OK);
    imp.class_name.index = 3;
    imp.outer_index = -1;
    imp.object_name.index = 4;
    CHECK(lu_package_add_import(p, &imp, &idx, NULL) == LU_OK);
    lu_export_info e = {0};
    e.class_index = -2;
    e.object_name.index = 5;
    e.first_export_dependency = -1;
    e.script_serialization_start_offset = (int64_t)range->offset;
    e.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(lu_package_add_export(p, &e, payload, size, &idx, NULL) == LU_OK);
    return p;
}

static lu_package* reopen(lu_package* p) {
    uint8_t* bytes = NULL;
    size_t count = 0;
    CHECK(lu_package_write_memory(p, NULL, &bytes, &count, NULL) == LU_OK);
    lu_package* q = lu_package_open_memory(bytes, count, NULL, NULL);
    CHECK(q);
    lu_buffer_release(bytes);
    lu_package_release(p);
    return q;
}

static void same(lu_package* p, const uint8_t* expected, size_t n) {
    const uint8_t* bytes = NULL;
    size_t size = 0;
    CHECK(lu_package_get_export_payload(p, 0, &bytes, &size, NULL) == LU_OK && bytes && size == n &&
          memcmp(bytes, expected, n) == 0);
}

static void is_ansi(const lu_fstring_value* value, const char* expected) {
    lu_fstring_view view = {0};
    CHECK(lu_fstring_get_view(value, &view, NULL) == LU_OK && view.form == LU_FSTRING_ANSI &&
          view.ansi && view.units == strlen(expected) &&
          memcmp(view.ansi, expected, view.units) == 0);
}

static lu_fstring_value* source(const char* value) {
    const lu_fstring_view view = {LU_FSTRING_ANSI, strlen(value), (const uint8_t*)value, NULL};
    lu_fstring_value* out = NULL;
    CHECK(lu_fstring_create(&view, &out, NULL) == LU_OK && out);
    return out;
}

static void okay(int32_t version, int notes) {
    const uint32_t flags = 8;
    uint8_t raw[240] = {0xbc, 0x33}, value[92] = {0};
    const uint8_t opaque[] = {8, 9, 10, 11};
    const size_t field_size = base(value, flags, 0, notes);
    size_t n = 2;
    n += tag(raw + n, NEIGHBOR_TYPE, 0, opaque, sizeof(opaque));
    const size_t source_offset = n + HEADER + 5 + 10 + 12 + 4;
    n += tag(raw + n, TEXT_TYPE, 0, value, field_size);
    n += 8;
    const lu_tagged_stream_range range = {2, n - 2, 0, 0};
    raw[n++] = 0x29;
    lu_package* p = fixture(raw, n, &range, version);
    if (!p)
        return;
    p = reopen(p);
    if (!p)
        return;
    lu_ftext_base_value* initial = NULL;
    CHECK(lu_package_get_ftext_base(p, &range, 0, &initial, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          initial == NULL);
    CHECK(lu_package_get_ftext_base(p, &range, 1, &initial, NULL) == LU_OK && initial);
    lu_ftext_base_view view = {0};
    CHECK(lu_ftext_base_get_view(initial, &view, NULL) == LU_OK && view.flags == flags);
    is_ansi(view.name_space, "Story");
    is_ansi(view.key, "Opening");
    is_ansi(view.source, "old");
    CHECK((view.dev_notes != NULL) == notes);
    if (notes)
        is_ansi(view.dev_notes, "Preserve these notes");
    CHECK(lu_package_set_ftext_base_source(p, &range, 1, view.source, NULL) == LU_OK);
    lu_ftext_base_release(initial);

    lu_fstring_value* shorter = source("no");
    CHECK(lu_package_set_ftext_base_source(p, &range, 1, shorter, NULL) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    lu_fstring_release(shorter);
    same(p, raw, n);

    lu_fstring_value* replacement = source("new");
    CHECK(lu_package_set_ftext_base_source(p, &range, 1, replacement, NULL) == LU_OK);
    lu_fstring_release(replacement);
    p = reopen(p);
    if (!p)
        return;
    memcpy(raw + source_offset, "new", 3);
    same(p, raw, n);
    lu_export_info info = {0};
    CHECK(lu_package_get_export(p, 0, &info, NULL) == LU_OK && info.has_script_offsets &&
          info.script_serialization_start_offset == (int64_t)range.offset &&
          info.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    lu_ftext_base_value* loaded = NULL;
    CHECK(lu_package_get_ftext_base(p, &range, 1, &loaded, NULL) == LU_OK);
    lu_package_release(p);
    CHECK(lu_ftext_base_get_view(loaded, &view, NULL) == LU_OK && view.flags == flags);
    is_ansi(view.name_space, "Story");
    is_ansi(view.key, "Opening");
    is_ansi(view.source, "new");
    if (notes)
        is_ansi(view.dev_notes, "Preserve these notes");
    lu_ftext_base_release(loaded);
}

static void reject(int32_t version, uint32_t flags, uint8_t history, uint8_t tag_flags, int notes,
                   int malformed, lu_status want) {
    uint8_t raw[160] = {0}, body[100] = {0};
    const size_t bytes = base(body, flags, history, notes);
    if (malformed)
        body[bytes - 1] = 'x';
    const size_t n = tag(raw, TEXT_TYPE, tag_flags, body, tag_flags == 32 ? 0 : bytes) + 8;
    const lu_tagged_stream_range range = {0, n, 0, 0};
    lu_package* p = fixture(raw, n, &range, version);
    if (!p)
        return;
    lu_ftext_base_value* result = NULL;
    lu_status code = lu_package_get_ftext_base(p, &range, 0, &result, NULL);
    CHECK((want == LU_OK ? code != LU_OK : code == want) && result == NULL);
    lu_ftext_base_release(result);
    lu_fstring_value* replacement = source("new");
    code = lu_package_set_ftext_base_source(p, &range, 0, replacement, NULL);
    CHECK(want == LU_OK ? code != LU_OK : code == want);
    lu_fstring_release(replacement);
    same(p, raw, n);
    lu_package_release(p);
}

int main(void) {
    okay(-1, 0);
    okay(259, 0);
    okay(260, 1);
    reject(259, 0, 0, 0, 1, 0, LU_ERROR_MALFORMED_PROPERTY);
    reject(260, 0, 0, 0, 0, 0, LU_OK);
    reject(259, 0, 0, 0, 0, 1, LU_OK);
    reject(259, 0, 0xff, 0, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    reject(259, 0, 0x7f, 0, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    reject(259, 2, 0, 0, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    reject(259, UINT32_C(0x80000000), 0, 0, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    reject(259, 0, 0, 32, 0, 0, LU_ERROR_UNSUPPORTED_OPERATION);
    return Failures != 0;
}
