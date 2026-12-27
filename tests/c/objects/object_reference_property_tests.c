// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/object_reference_property.h>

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
    ROOT_PACKAGE = 1,
    PACKAGE_CLASS,
    CLASS,
    OBJECT,
    HOLDER,
    TARGET,
    SLOT,
    HARD,
    WEAK,
    LAZY,
    SOFT,
    CLASS_ALIAS,
    INTERFACE
};
enum { TAG_SIZE = 25, NONE_WIDTH = 8, INDEX_WIDTH = 4, TARGET_SCRIPT = 9 };
static const uint8_t GTarget[] = {0,    0,    0,    0,    0,    0,    0,    0,    0,    1,
                                  0,    0,    0,    0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66,
                                  0x55, 0xcc, 0xbb, 0xaa, 0x99, 0x00, 0xff, 0xee, 0xdd};

/** Independent wire words, regardless of any libuasset property writer. */
static void word(uint8_t* destination, uint32_t u) {
    for (size_t i = 0; i < sizeof(u); ++i)
        destination[i] = (uint8_t)(u >> (8 * i));
}

static size_t tag(uint8_t* out, uint32_t type, uint32_t value, uint32_t size, uint8_t flags) {
    word(out, SLOT);
    word(out + 8, type);
    word(out + 20, size);
    out[24] = flags;
    word(out + TAG_SIZE, value);
    return TAG_SIZE + size;
}

static uasset_package* fixture(const uint8_t* out, size_t size,
                               const uasset_tagged_stream_range* range) {
    const char* names[] = {"None",
                           "/Script/CoreUObject",
                           "Package",
                           "Class",
                           "Object",
                           "Holder",
                           "Target",
                           "Link",
                           "ObjectProperty",
                           "WeakObjectProperty",
                           "LazyObjectProperty",
                           "SoftObjectProperty",
                           "ClassProperty",
                           "InterfaceProperty"};
    uasset_package* pkg = uasset_package_create(NULL);
    CHECK(pkg != NULL);
    if (!pkg)
        return NULL;
    uint32_t index = 0;
    for (size_t i = 0; i < sizeof(names) / sizeof(*names); ++i)
        CHECK(uasset_package_add_name(pkg, names[i], &index, NULL) == UASSET_OK && index == i);
    uasset_import_info imp = {0};
    imp.class_package.index = ROOT_PACKAGE;
    imp.class_name.index = PACKAGE_CLASS;
    imp.object_name.index = ROOT_PACKAGE;
    CHECK(uasset_package_add_import(pkg, &imp, &index, NULL) == UASSET_OK);
    imp.class_name.index = CLASS;
    imp.object_name.index = OBJECT;
    imp.outer_index = -1;
    CHECK(uasset_package_add_import(pkg, &imp, &index, NULL) == UASSET_OK);
    uasset_export_info e = {0};
    e.class_index = -2;
    e.object_name.index = HOLDER;
    e.first_export_dependency = -1;
    e.script_serialization_start_offset = (int64_t)range->offset;
    e.script_serialization_end_offset = (int64_t)(range->offset + range->length);
    CHECK(uasset_package_add_export(pkg, &e, out, size, &index, NULL) == UASSET_OK && index == 0);
    e.object_name.index = TARGET;
    e.script_serialization_start_offset = 0;
    e.script_serialization_end_offset = TARGET_SCRIPT;
    CHECK(uasset_package_add_export(pkg, &e, GTarget, sizeof(GTarget), &index, NULL) == UASSET_OK &&
          index == 1);
    return pkg;
}

static uasset_package* reopened(uasset_package* pkg) {
    uint8_t* file = NULL;
    size_t size = 0;
    uasset_error error = {0};
    const uasset_status status = uasset_package_write_memory(pkg, NULL, &file, &size, &error);
    CHECK(status == UASSET_OK);
    if (status != UASSET_OK) {
        fprintf(stderr, "Object reference write: %s\n", error.message);
        uasset_package_release(pkg);
        uasset_buffer_release(file);
        return NULL;
    }
    uasset_open_options options = {0};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    uasset_package* next = uasset_package_open_memory(file, size, &options, &error);
    CHECK(next != NULL);
    if (!next)
        fprintf(stderr, "Object reference reopen: %s\n", error.message);
    uasset_buffer_release(file);
    uasset_package_release(pkg);
    return next;
}

static void exact(uasset_package* pkg, uint32_t index, const uint8_t* want, size_t size) {
    const uint8_t* got = NULL;
    size_t n = 0;
    CHECK(uasset_package_get_export_payload(pkg, index, &got, &n, NULL) == UASSET_OK && got &&
          n == size && memcmp(got, want, size) == 0);
}

static void inspect_target_guid(uasset_package* pkg) {
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* tags = NULL;
    CHECK(uasset_package_read_export_properties(pkg, 1, &frame, &tags, NULL) == UASSET_OK && tags &&
          uasset_tagged_property_list_count(tags) == 0 && frame.has_lazy_guid_marker &&
          frame.has_lazy_guid && frame.lazy_guid_words[0] == 0x11223344 &&
          frame.lazy_guid_words[3] == 0xddeeff00);
    uasset_tagged_property_list_release(tags);
    exact(pkg, 1, GTarget, sizeof(GTarget));
}

static void check_ref(uasset_package* p, const uasset_tagged_stream_range* range, uint32_t ordinal,
                      uint32_t kind, int32_t index, uasset_reference_kind target,
                      int32_t table_index) {
    uasset_object_ref_property_value value = {0};
    CHECK(uasset_package_get_object_ref_property(p, range, ordinal, &value, NULL) == UASSET_OK &&
          value.property_kind == kind && value.package_index == index &&
          value.reference_kind == target && value.table_index == table_index);
}

static void roundtrip(void) {
    uint8_t wire[144] = {0xda, 0xb2};
    size_t n = 2;
    const size_t hard_slot = n + TAG_SIZE;
    n += tag(wire + n, HARD, 0, INDEX_WIDTH, 0);
    const size_t weak_slot = n + TAG_SIZE;
    n += tag(wire + n, WEAK, UINT32_MAX - 1, INDEX_WIDTH, 0);
    const size_t lazy_slot = n + TAG_SIZE;
    n += tag(wire + n, LAZY, 2, INDEX_WIDTH, 0);
    n += tag(wire + n, SOFT, 0x8f7f3f60U, INDEX_WIDTH, 0); /* Opaque sibling. */
    n += NONE_WIDTH;
    const uasset_tagged_stream_range range = {2, n - 2, 0, 0};
    wire[n++] = 0xad;

    uasset_package* p = fixture(wire, n, &range);
    if (!p || !(p = reopened(p)))
        return;
    inspect_target_guid(p);
    check_ref(p, &range, 0, UASSET_OBJECT_REF_PROPERTY_HARD, 0, UASSET_REFERENCE_NULL, -1);
    check_ref(p, &range, 1, UASSET_OBJECT_REF_PROPERTY_WEAK, -2, UASSET_REFERENCE_IMPORT, 1);
    check_ref(p, &range, 2, UASSET_OBJECT_REF_PROPERTY_LAZY, 2, UASSET_REFERENCE_EXPORT, 1);
    CHECK(uasset_package_set_object_ref_property(p, &range, 0, UASSET_OBJECT_REF_PROPERTY_HARD,
                                                 INT32_MIN, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_object_ref_property(p, &range, 0, UASSET_OBJECT_REF_PROPERTY_HARD, 3,
                                                 NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_object_ref_property(p, &range, 1, UASSET_OBJECT_REF_PROPERTY_HARD, 2,
                                                 NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_object_ref_property(p, &range, 2, UASSET_OBJECT_REF_PROPERTY_LAZY, -2,
                                                 NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_set_object_ref_property(p, &range, 2, UASSET_OBJECT_REF_PROPERTY_LAZY, 2,
                                                 NULL) ==
          UASSET_OK); /* exact no-op, not a retarget */
    CHECK(uasset_package_set_object_ref_property(p, &range, 3, UASSET_OBJECT_REF_PROPERTY_HARD, 0,
                                                 NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    exact(p, 0, wire, n);

    CHECK(uasset_package_set_object_ref_property(p, &range, 0, UASSET_OBJECT_REF_PROPERTY_HARD, -2,
                                                 NULL) == UASSET_OK);
    CHECK(uasset_package_set_object_ref_property(p, &range, 1, UASSET_OBJECT_REF_PROPERTY_WEAK, 2,
                                                 NULL) == UASSET_OK);
    CHECK(uasset_package_set_object_ref_property(p, &range, 2, UASSET_OBJECT_REF_PROPERTY_LAZY, 0,
                                                 NULL) == UASSET_OK);
    CHECK(uasset_package_set_object_ref_property(p, &range, 2, UASSET_OBJECT_REF_PROPERTY_LAZY, 2,
                                                 NULL) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION); /* even an existing annotated target */
    word(wire + hard_slot, UINT32_MAX - 1);
    word(wire + weak_slot, 2);
    word(wire + lazy_slot, 0);

    p = reopened(p);
    if (!p)
        return;
    check_ref(p, &range, 0, UASSET_OBJECT_REF_PROPERTY_HARD, -2, UASSET_REFERENCE_IMPORT, 1);
    check_ref(p, &range, 1, UASSET_OBJECT_REF_PROPERTY_WEAK, 2, UASSET_REFERENCE_EXPORT, 1);
    check_ref(p, &range, 2, UASSET_OBJECT_REF_PROPERTY_LAZY, 0, UASSET_REFERENCE_NULL, -1);
    uasset_export_info e = {0};
    CHECK(uasset_package_get_export(p, 0, &e, NULL) == UASSET_OK &&
          e.script_serialization_start_offset == (int64_t)range.offset &&
          e.script_serialization_end_offset == (int64_t)(range.offset + range.length));
    exact(p, 0, wire, n);
    inspect_target_guid(p);
    uasset_package_release(p);
}

static void rejected(uint32_t type, uint32_t size, uint32_t raw, uint8_t flags, uint32_t suffix) {
    uint8_t wire[104] = {0};
    const size_t n = tag(wire, type, raw, size, flags) + NONE_WIDTH;
    if (size < INDEX_WIDTH)
        wire[TAG_SIZE + size] = 0; /* Keep the independent trailing None well formed. */
    word(wire + 12, suffix);
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(wire, n, &range);
    if (!p)
        return;
    uasset_object_ref_property_value sentinel = {91, -91, UASSET_REFERENCE_INVALID, -92};
    CHECK(uasset_package_get_object_ref_property(p, &range, 0, &sentinel, NULL) != UASSET_OK &&
          sentinel.property_kind == 91 && sentinel.package_index == -91 &&
          sentinel.reference_kind == UASSET_REFERENCE_INVALID && sentinel.table_index == -92);
    CHECK(uasset_package_set_object_ref_property(p, &range, 0, UASSET_OBJECT_REF_PROPERTY_HARD, 0,
                                                 NULL) != UASSET_OK);
    exact(p, 0, wire, n);
    inspect_target_guid(p);
    uasset_package_release(p);
}

/** Reject guessed locations in a stream containing unknown neighbor framing. */
static void unknown_neighbor(void) {
    uint8_t wire[96] = {0};
    size_t n = tag(wire, SOFT, 0x047ca664u, INDEX_WIDTH, 0x40);
    n += tag(wire + n, HARD, 0, INDEX_WIDTH, 0);
    n += NONE_WIDTH;
    const uasset_tagged_stream_range range = {0, n, 0, 0};
    uasset_package* p = fixture(wire, n, &range);
    if (!p)
        return;
    uasset_object_ref_property_value sentinel = {91, -91, UASSET_REFERENCE_INVALID, -92};
    CHECK(uasset_package_get_object_ref_property(p, &range, 1, &sentinel, NULL) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          sentinel.property_kind == 91 && sentinel.package_index == -91);
    CHECK(uasset_package_set_object_ref_property(p, &range, 1, UASSET_OBJECT_REF_PROPERTY_HARD, 2,
                                                 NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    exact(p, 0, wire, n);
    uasset_package_release(p);
}

int main(void) {
    unknown_neighbor();
    roundtrip();
    rejected(HARD, 3, 2, 0, 0);
    rejected(HARD, 5, 2, 0, 0);
    rejected(HARD, INDEX_WIDTH, 99, 0, 0);
    rejected(HARD, INDEX_WIDTH, 0x80000000U, 0, 0);
    rejected(HARD, INDEX_WIDTH, 0, 8, 0);  /* Native/binary tag. */
    rejected(HARD, INDEX_WIDTH, 0, 16, 0); /* BoolTrue is not reference data. */
    rejected(HARD, INDEX_WIDTH, 0, 0, 1);  /* Numbered type is not the known tag. */
    rejected(SOFT, INDEX_WIDTH, 0, 0, 0);
    rejected(CLASS_ALIAS, INDEX_WIDTH, 0, 0, 0);
    rejected(INTERFACE, INDEX_WIDTH, 0, 0, 0);
    return GFailures != 0;
}
