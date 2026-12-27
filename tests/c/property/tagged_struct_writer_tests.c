// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/bool.h>
#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #e);                                             \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_EXPORT,
    N_STRUCT_PROPERTY,
    N_INT_PROPERTY,
    N_DOUBLE_PROPERTY,
    N_BOOL_PROPERTY,
    N_NAME_PROPERTY,
    N_MAIN_FIELD,
    N_COUNT_FIELD,
    N_ENABLED_FIELD,
    N_DISABLED_FIELD,
    N_ID_FIELD,
    N_EMPTY_FIELD,
    N_RAW_FIELD,
    N_STRUCT_TYPE,
    N_EMPTY_TYPE,
    N_SCRIPT_PATH,
    N_SCOPE,
    N_TYPE_GUID,
    N_BAD_GUID,
    N_COUNT
};
static const char* const GNames[N_COUNT] = {"None",
                                            "/Script/CoreUObject",
                                            "Package",
                                            "Class",
                                            "Object",
                                            "TaggedWriterFixture",
                                            "StructProperty",
                                            "IntProperty",
                                            "DoubleProperty",
                                            "BoolProperty",
                                            "NameProperty",
                                            "Data",
                                            "Count",
                                            "Enabled",
                                            "Disabled",
                                            "Identity",
                                            "EmptyChild",
                                            "Raw",
                                            "Record",
                                            "EmptyRecord",
                                            "/Game/Synthetic",
                                            "Scope",
                                            "1234567890ABCDEF1234567890ABCDEF",
                                            "not-a-guid"};
static const uasset_name_ref GNone = {N_NONE, 0};
static const uint32_t GPropertyGuid[] = {UINT32_C(0x11223344), UINT32_C(0x55667788),
                                         UINT32_C(0x99aabbcc), UINT32_C(0xddeeff00)};
static const uasset_name_ref GTypeGuid = {N_TYPE_GUID, 0};
static const uasset_name_ref GOuters[] = {{N_SCRIPT_PATH, 0}, {N_SCOPE, 0}};
static const uasset_name_ref GEmptyOuter[] = {{N_SCRIPT_PATH, 0}};

enum {
    TAG_HAS_ARRAY_INDEX = 1,
    TAG_HAS_PROPERTY_GUID = 2,
    TAG_BOOL_TRUE = 0x10,
    CHILD_INT_BYTES = 29,
    CHILD_BOOL_BYTES = 25,
    CHILD_NAME_BYTES = 33,
    CHILD_EMPTY_BYTES = 57,
    CHILDREN_BYTES = CHILD_INT_BYTES + 2 * CHILD_BOOL_BYTES + CHILD_NAME_BYTES + CHILD_EMPTY_BYTES +
        8,
    ROOT_TYPE_BYTES = 5 * 12,
    RECORD_HEADER_BYTES = 8 + ROOT_TYPE_BYTES + 4 + 1 + 4 + 16,
    DETACHED_BYTES = RECORD_HEADER_BYTES + CHILDREN_BYTES + 8
};

static uasset_name_ref name_ref(int32_t index, int32_t number) {
    const uasset_name_ref name = {index, number};
    return name;
}

static uasset_package* package_with_names(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (!package)
        return NULL;
    for (uint32_t i = 0; i < N_COUNT; ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(package, GNames[i], &index, NULL) == UASSET_OK && index == i);
    }
    return package;
}

static uasset_tagged_struct_field scalar(int32_t name, int32_t type, uint32_t kind) {
    uasset_tagged_struct_field f = {0};
    f.name = name_ref(name, 0);
    f.type_name = name_ref(type, 0);
    f.kind = kind;
    return f;
}

static uasset_tagged_struct_field structure(int32_t name, int32_t type,
                                            const uasset_name_ref* outers, size_t outer_count,
                                            const uasset_tagged_struct_field* children,
                                            size_t count) {
    uasset_tagged_struct_field f =
        scalar(name, N_STRUCT_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_STRUCT);
    f.value.children.struct_name = name_ref(type, 0);
    f.value.children.outers = outers;
    f.value.children.outer_count = outer_count;
    f.value.children.fields = children;
    f.value.children.field_count = count;
    return f;
}

static void le32(uint8_t* p, size_t* at, uint32_t n) {
    for (unsigned i = 0; i < 4; ++i)
        p[(*at)++] = (uint8_t)(n >> (i * 8U));
}
static void wire_name(uint8_t* p, size_t* at, uint32_t index, uint32_t number) {
    le32(p, at, index);
    le32(p, at, number);
}
static void node(uint8_t* p, size_t* at, uint32_t index, uint32_t arity) {
    wire_name(p, at, index, 0);
    le32(p, at, arity);
}
static void plain(uint8_t* p, size_t* at, uint32_t index, uint32_t type, uint32_t size,
                  uint8_t flags) {
    wire_name(p, at, index, 0);
    node(p, at, type, 0);
    le32(p, at, size);
    p[(*at)++] = flags;
}

/** Independently wrote the exact typed name tree, widths, flags, byte counts
 * and both nested terminators without calling a library serializer. */
static void golden(uint8_t out[DETACHED_BYTES]) {
    size_t at = 0;
    wire_name(out, &at, N_MAIN_FIELD, 0);
    node(out, &at, N_STRUCT_PROPERTY, 2);
    node(out, &at, N_STRUCT_TYPE, 2);
    node(out, &at, N_SCRIPT_PATH, 0);
    node(out, &at, N_SCOPE, 0);
    node(out, &at, N_TYPE_GUID, 0);
    le32(out, &at, CHILDREN_BYTES);
    out[at++] = TAG_HAS_ARRAY_INDEX | TAG_HAS_PROPERTY_GUID;
    le32(out, &at, 5);
    for (size_t i = 0; i < 4; ++i)
        le32(out, &at, GPropertyGuid[i]);
    CHECK(at == RECORD_HEADER_BYTES);
    plain(out, &at, N_COUNT_FIELD, N_INT_PROPERTY, 4, 0);
    le32(out, &at, UINT32_C(0xffffffd6));
    plain(out, &at, N_ENABLED_FIELD, N_BOOL_PROPERTY, 0, TAG_BOOL_TRUE);
    plain(out, &at, N_DISABLED_FIELD, N_BOOL_PROPERTY, 0, 0);
    plain(out, &at, N_ID_FIELD, N_NAME_PROPERTY, 8, 0);
    wire_name(out, &at, N_NONE, 0);
    wire_name(out, &at, N_EMPTY_FIELD, 0);
    node(out, &at, N_STRUCT_PROPERTY, 1);
    node(out, &at, N_EMPTY_TYPE, 1);
    node(out, &at, N_SCRIPT_PATH, 0);
    le32(out, &at, 8);
    out[at++] = 0;
    wire_name(out, &at, N_NONE, 0); /* empty child's terminator */
    wire_name(out, &at, N_NONE, 0); /* non-empty child's terminator */
    wire_name(out, &at, N_NONE, 0); /* detached root terminator */
    CHECK(at == DETACHED_BYTES);
}

static uasset_package* reopen(const uint8_t* stream, size_t length) {
    uasset_package* package = package_with_names();
    if (!package)
        return NULL;
    uint32_t index = 0;
    uasset_import_info imp = {0};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(package, &imp, &index, NULL) == UASSET_OK && index == 0);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(package, &imp, &index, NULL) == UASSET_OK && index == 1);

    uint8_t payload[DETACHED_BYTES + 7] = {0x99, 0}; /* opaque prefix, UObject class-control */
    CHECK(length == DETACHED_BYTES);
    if (length != DETACHED_BYTES) {
        uasset_package_release(package);
        return NULL;
    }
    memcpy(payload + 2, stream, length);
    payload[sizeof(payload) - 1] = 0xbb; /* after four-byte absent lazy GUID */

    uasset_export_info exp = {0};
    exp.class_index = -2;
    exp.object_name.index = N_EXPORT;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = 1;
    exp.script_serialization_end_offset = (int64_t)(length + 2);
    CHECK(uasset_package_add_export(package, &exp, payload, sizeof(payload), &index, NULL) ==
              UASSET_OK &&
          index == 0);
    uint8_t* raw = NULL;
    size_t size = 0;
    uasset_error error;
    if (uasset_package_write_memory(package, NULL, &raw, &size, &error) != UASSET_OK) {
        fprintf(stderr, "Write: %s\n", error.message);
        ++GFailures;
        uasset_package_release(package);
        return NULL;
    }
    uasset_package_release(package);
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    package = uasset_package_open_memory(raw, size, &options, &error);
    uasset_buffer_release(raw);
    if (!package) {
        fprintf(stderr, "Open: %s\n", error.message);
        ++GFailures;
        return NULL;
    }
    const uint8_t* reopened = NULL;
    size_t payload_size = 0;
    CHECK(uasset_package_get_export_payload(package, 0, &reopened, &payload_size, NULL) ==
              UASSET_OK &&
          reopened && payload_size == sizeof(payload) &&
          memcmp(payload, reopened, sizeof(payload)) == 0);
    return package;
}

static void roundtrip(void) {
    uasset_package* package = package_with_names();
    if (!package)
        return;
    uasset_tagged_struct_field fields[5] = {0};
    fields[0] = scalar(N_COUNT_FIELD, N_INT_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_NUMERIC);
    fields[0].value.numeric.kind = UASSET_NUMERIC_INT32;
    fields[0].value.numeric.value.i32 = -42;
    fields[1] = scalar(N_ENABLED_FIELD, N_BOOL_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_BOOL);
    fields[1].value.boolean = 1;
    fields[2] = scalar(N_DISABLED_FIELD, N_BOOL_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_BOOL);
    fields[3] = scalar(N_ID_FIELD, N_NAME_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_NAME);
    fields[3].value.name_value = GNone;
    fields[4] = structure(N_EMPTY_FIELD, N_EMPTY_TYPE, GEmptyOuter, 1, NULL, 0);
    uasset_tagged_struct_field value =
        structure(N_MAIN_FIELD, N_STRUCT_TYPE, GOuters, 2, fields, 5);
    value.array_index = 5;
    value.property_guid_words = GPropertyGuid;
    value.value.children.type_guid = &GTypeGuid;
    uint8_t* wire = NULL;
    size_t length = 0;
    uint8_t expected[DETACHED_BYTES];
    golden(expected);
    uasset_error error;
    if (uasset_package_encode_tagged_struct_value(package, GNone, &value, 1, &wire, &length,
                                                  &error) != UASSET_OK) {
        fprintf(stderr, "Encode: %s\n", error.message);
        ++GFailures;
        uasset_package_release(package);
        return;
    }
    CHECK(wire && length == sizeof(expected) && memcmp(wire, expected, sizeof(expected)) == 0);
    CHECK(uasset_package_name_count(package) == N_COUNT &&
          uasset_package_export_count(package) == 0);
    uasset_package_release(package);

    package = reopen(wire, length);
    uasset_buffer_release(wire);
    if (!package)
        return;
    uasset_object_property_frame frame = {0};
    uasset_tagged_property_list* root = NULL;
    CHECK(uasset_package_read_export_properties(package, 0, &frame, &root, NULL) == UASSET_OK &&
          root && uasset_tagged_property_list_count(root) == 1);
    uasset_tagged_property_info record = {0};
    CHECK(uasset_tagged_property_list_get(root, 0, &record, NULL) == UASSET_OK &&
          record.root_type.index == N_STRUCT_PROPERTY && record.modern &&
          record.declared_size == CHILDREN_BYTES && record.value_size == CHILDREN_BYTES &&
          record.flags == (TAG_HAS_ARRAY_INDEX | TAG_HAS_PROPERTY_GUID) && record.array_index == 5);
    uasset_tagged_property_list_release(root);

    const uasset_tagged_stream_range nested_range = {record.value_offset, record.value_size, 0, 0};
    uasset_tagged_property_list* nested = NULL;
    CHECK(uasset_package_read_tagged_properties(package, &nested_range, &nested, NULL) ==
              UASSET_OK &&
          nested && uasset_tagged_property_list_count(nested) == 5);
    uasset_numeric_value signed_value = {0};
    CHECK(uasset_package_get_numeric_property(package, &nested_range, 0, &signed_value, NULL) ==
              UASSET_OK &&
          signed_value.kind == UASSET_NUMERIC_INT32 && signed_value.value.i32 == -42);
    uint8_t value_bool = 2;
    CHECK(uasset_package_get_bool_property(package, &nested_range, 1, &value_bool, NULL) ==
              UASSET_OK &&
          value_bool == 1);
    CHECK(uasset_package_get_bool_property(package, &nested_range, 2, &value_bool, NULL) ==
              UASSET_OK &&
          value_bool == 0);
    uasset_name_ref value_name = {-1, -1};
    CHECK(uasset_package_get_name_property(package, &nested_range, 3, &value_name, NULL) ==
              UASSET_OK &&
          value_name.index == N_NONE && value_name.number == 0);
    uasset_tagged_property_info empty = {0};
    CHECK(uasset_tagged_property_list_get(nested, 4, &empty, NULL) == UASSET_OK &&
          empty.value_size == 8);
    uasset_tagged_property_list_release(nested);
    const uasset_tagged_stream_range empty_range = {empty.value_offset, empty.value_size, 0, 0};
    nested = NULL;
    CHECK(uasset_package_read_tagged_properties(package, &empty_range, &nested, NULL) ==
              UASSET_OK &&
          nested && uasset_tagged_property_list_count(nested) == 0);
    uasset_tagged_property_list_release(nested);
    uasset_package_release(package);
}

static void expect_error(const uasset_package* p, uasset_name_ref none,
                         const uasset_tagged_struct_field* fields, size_t count,
                         uasset_status expected) {
    uint8_t sentinel = 0x5f;
    uint8_t* out = &sentinel;
    size_t size = 0x1234;
    CHECK(uasset_package_encode_tagged_struct_value(p, none, fields, count, &out, &size, NULL) ==
          expected);
    CHECK(out == &sentinel && size == 0x1234 && sentinel == 0x5f);
    if (out != &sentinel)
        uasset_buffer_release(out);
}

static void refused(void) {
    uasset_package* package = package_with_names();
    if (!package)
        return;
    uasset_tagged_struct_field int_field =
        scalar(N_COUNT_FIELD, N_INT_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_NUMERIC);
    int_field.value.numeric.kind = UASSET_NUMERIC_INT32;
    uasset_tagged_struct_field duplicates[] = {int_field, int_field};
    expect_error(package, GNone, duplicates, 2, UASSET_ERROR_INVALID_ARGUMENT);
    expect_error(package, GNone, &int_field, 65537, UASSET_ERROR_INVALID_ARGUMENT);
    expect_error(package, GNone, NULL, 1, UASSET_ERROR_INVALID_ARGUMENT);
    expect_error(package, name_ref(N_COUNT_FIELD, 0), &int_field, 1, UASSET_ERROR_INVALID_ARGUMENT);
    expect_error(package, name_ref(N_NONE, 2), &int_field, 1, UASSET_ERROR_INVALID_ARGUMENT);
    int_field.type_name = name_ref(N_DOUBLE_PROPERTY, 0);
    expect_error(package, GNone, &int_field, 1, UASSET_ERROR_INVALID_ARGUMENT);
    int_field.type_name = name_ref(N_INT_PROPERTY, 0);
    int_field.array_index = -1;
    expect_error(package, GNone, &int_field, 1, UASSET_ERROR_INVALID_ARGUMENT);
    int_field.array_index = 0;
    const uint32_t zero_guid[4] = {0};
    int_field.property_guid_words = zero_guid;
    expect_error(package, GNone, &int_field, 1, UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_struct_field invalid_bool =
        scalar(N_ENABLED_FIELD, N_BOOL_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_BOOL);
    invalid_bool.value.boolean = 2;
    expect_error(package, GNone, &invalid_bool, 1, UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_struct_field invalid_name =
        scalar(N_ID_FIELD, N_NAME_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_NAME);
    invalid_name.value.name_value = name_ref(N_COUNT, 0);
    expect_error(package, GNone, &invalid_name, 1, UASSET_ERROR_INVALID_ARGUMENT);

    const uasset_name_ref invalid_guid = {N_BAD_GUID, 0};
    uasset_tagged_struct_field nested = structure(N_MAIN_FIELD, N_STRUCT_TYPE, GOuters, 2, NULL, 0);
    nested.value.children.type_guid = &invalid_guid;
    expect_error(package, GNone, &nested, 1, UASSET_ERROR_INVALID_ARGUMENT);
    nested.value.children.type_guid = NULL;
    nested.value.children.outers = NULL;
    expect_error(package, GNone, &nested, 1, UASSET_ERROR_INVALID_ARGUMENT);
    nested.value.children.outers = GOuters;
    nested.value.children.fields = &nested;
    nested.value.children.field_count = 1;
    expect_error(package, GNone, &nested, 1, UASSET_ERROR_INVALID_ARGUMENT);
    uasset_tagged_struct_field deep[65];
    for (size_t i = 0; i < 65; ++i) {
        const int has_next = i < 64;
        deep[i] = structure(N_MAIN_FIELD, N_STRUCT_TYPE, GOuters, 2, has_next ? &deep[i + 1] : NULL,
                            has_next ? 1U : 0U);
    }
    expect_error(package, GNone, deep, 1, UASSET_ERROR_INVALID_ARGUMENT);
    const uasset_tagged_struct_field unknown = scalar(N_RAW_FIELD, N_STRUCT_PROPERTY, UINT32_MAX);
    expect_error(package, GNone, &unknown, 1, UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_package_name_count(package) == N_COUNT &&
          uasset_package_export_count(package) == 0);
    uasset_package_release(package);
}

int main(void) {
    roundtrip();
    refused();
    return GFailures ? 1 : 0;
}
