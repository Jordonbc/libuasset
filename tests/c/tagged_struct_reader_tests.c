#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_tagged_struct_reader.h>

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
static const uint32_t GPropertyGuid[] = {UINT32_C(0x11223344), UINT32_C(0x55667788),
                                         UINT32_C(0x99aabbcc), UINT32_C(0xddeeff00)};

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

static lu_package* package_with_names(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (!package)
        return NULL;
    for (uint32_t i = 0; i < N_COUNT; ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(lu_package_add_name(package, GNames[i], &index, NULL) == LU_OK && index == i);
    }
    return package;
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

static lu_package* reopen(const uint8_t* stream, size_t length) {
    lu_package* package = package_with_names();
    if (!package)
        return NULL;
    uint32_t index = 0;
    lu_import_info imp = {0};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(lu_package_add_import(package, &imp, &index, NULL) == LU_OK && index == 0);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(lu_package_add_import(package, &imp, &index, NULL) == LU_OK && index == 1);

    uint8_t payload[DETACHED_BYTES + 7] = {0x99, 0}; /* opaque prefix, UObject class-control */
    CHECK(length == DETACHED_BYTES);
    if (length != DETACHED_BYTES) {
        lu_package_release(package);
        return NULL;
    }
    memcpy(payload + 2, stream, length);
    payload[sizeof(payload) - 1] = 0xbb; /* after four-byte absent lazy GUID */

    lu_export_info exp = {0};
    exp.class_index = -2;
    exp.object_name.index = N_EXPORT;
    exp.first_export_dependency = -1;
    exp.script_serialization_start_offset = 1;
    exp.script_serialization_end_offset = (int64_t)(length + 2);
    CHECK(lu_package_add_export(package, &exp, payload, sizeof(payload), &index, NULL) == LU_OK &&
          index == 0);
    uint8_t* raw = NULL;
    size_t size = 0;
    lu_error error;
    if (lu_package_write_memory(package, NULL, &raw, &size, &error) != LU_OK) {
        fprintf(stderr, "Write: %s\n", error.message);
        ++GFailures;
        lu_package_release(package);
        return NULL;
    }
    lu_package_release(package);
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    package = lu_package_open_memory(raw, size, &options, &error);
    lu_buffer_release(raw);
    if (!package) {
        fprintf(stderr, "Open: %s\n", error.message);
        ++GFailures;
        return NULL;
    }
    const uint8_t* reopened = NULL;
    size_t payload_size = 0;
    CHECK(lu_package_get_export_payload(package, 0, &reopened, &payload_size, NULL) == LU_OK &&
          reopened && payload_size == sizeof(payload) &&
          memcmp(payload, reopened, sizeof(payload)) == 0);
    return package;
}

static lu_tagged_struct_snapshot_node node_at(lu_tagged_struct_snapshot* snapshot, uint32_t at) {
    lu_tagged_struct_snapshot_node node_info = {0};
    CHECK(lu_tagged_struct_snapshot_get(snapshot, at, &node_info, NULL) == LU_OK);
    return node_info;
}

static void golden_reader(void) {
    uint8_t bytes[DETACHED_BYTES];
    golden(bytes);
    lu_package* source = package_with_names();
    if (!source)
        return;
    lu_tagged_struct_snapshot* snapshot = NULL;
    CHECK(lu_package_decode_tagged_struct_value(source, bytes, sizeof(bytes), &snapshot, NULL) ==
              LU_OK &&
          snapshot && lu_tagged_struct_snapshot_count(snapshot) == 6);
    lu_tagged_struct_snapshot_node meta = node_at(snapshot, 0);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_STRUCT && meta.name.index == N_MAIN_FIELD &&
          meta.root_type.index == N_STRUCT_PROPERTY && meta.depth == 0 &&
          meta.immediate_children == 5 && meta.subtree_nodes == 6 && meta.type_node_count == 5 &&
          meta.tag_offset == 0 && meta.tag_size == RECORD_HEADER_BYTES &&
          meta.value_offset == RECORD_HEADER_BYTES && meta.value_size == CHILDREN_BYTES &&
          meta.flags == (TAG_HAS_ARRAY_INDEX | TAG_HAS_PROPERTY_GUID) && meta.array_index == 5 &&
          memcmp(meta.property_guid_words, GPropertyGuid, sizeof(GPropertyGuid)) == 0);

    lu_tagged_struct_type_node atom = {0};
    CHECK(lu_tagged_struct_snapshot_get_type_node(snapshot, 0, 0, &atom, NULL) == LU_OK &&
          atom.name.index == N_STRUCT_PROPERTY && atom.child_count == 2);
    CHECK(lu_tagged_struct_snapshot_get_type_node(snapshot, 0, 1, &atom, NULL) == LU_OK &&
          atom.name.index == N_STRUCT_TYPE && atom.child_count == 2);
    CHECK(lu_tagged_struct_snapshot_get_type_node(snapshot, 0, 3, &atom, NULL) == LU_OK &&
          atom.name.index == N_SCOPE && atom.child_count == 0);
    CHECK(lu_tagged_struct_snapshot_get_type_node(snapshot, 0, 4, &atom, NULL) == LU_OK &&
          atom.name.index == N_TYPE_GUID && atom.child_count == 0);
    CHECK(lu_tagged_struct_snapshot_get_type_node(snapshot, 0, 5, &atom, NULL) ==
              LU_ERROR_INVALID_ARGUMENT &&
          atom.name.index == N_TYPE_GUID);

    meta = node_at(snapshot, 1);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_NUMERIC && meta.depth == 1 &&
          meta.value.numeric.kind == LU_NUMERIC_INT32 && meta.value.numeric.value.i32 == -42);
    meta = node_at(snapshot, 2);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_BOOL && meta.value.boolean == 1 &&
          !meta.has_value_bytes && meta.value_offset == 0);
    meta = node_at(snapshot, 3);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_BOOL && meta.value.boolean == 0 &&
          !meta.has_value_bytes);
    meta = node_at(snapshot, 4);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_NAME && meta.value.name_value.index == N_NONE &&
          meta.value.name_value.number == 0); /* explicit None, not omission */
    meta = node_at(snapshot, 5);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_STRUCT && meta.value_size == 8 &&
          meta.subtree_nodes == 1 && meta.immediate_children == 0);
    lu_package_release(source);
    /* Snapshot remains available after the package and its NameTable close. */
    CHECK(node_at(snapshot, 1).value.numeric.value.i32 == -42);
    lu_tagged_struct_snapshot_release(snapshot);

    lu_package* reopened = reopen(bytes, sizeof(bytes));
    if (!reopened)
        return;
    lu_object_property_frame frame = {0};
    lu_tagged_property_list* properties = NULL;
    CHECK(lu_package_read_export_properties(reopened, 0, &frame, &properties, NULL) == LU_OK &&
          lu_tagged_property_list_count(properties) == 1);
    lu_tagged_property_list_release(properties);
    snapshot = NULL;
    CHECK(lu_package_read_tagged_struct_property(reopened, &frame.stream, 0, &snapshot, NULL) ==
              LU_OK &&
          snapshot && lu_tagged_struct_snapshot_count(snapshot) == 5);
    meta = node_at(snapshot, 0);
    CHECK(meta.kind == LU_TAGGED_STRUCT_NODE_NUMERIC && meta.tag_offset == 0 &&
          meta.value.numeric.value.i32 == -42);
    CHECK(lu_package_read_tagged_struct_property(reopened, &frame.stream, 1, &snapshot, NULL) ==
              LU_ERROR_INVALID_ARGUMENT &&
          lu_tagged_struct_snapshot_count(snapshot) == 5);
    lu_tagged_struct_snapshot_release(snapshot);
    const uint8_t* payload = NULL;
    size_t size = 0;
    CHECK(lu_package_get_export_payload(reopened, 0, &payload, &size, NULL) == LU_OK && payload &&
          size == sizeof(bytes) + 7 && payload[0] == 0x99 && payload[size - 1] == 0xbb &&
          memcmp(payload + 2, bytes, sizeof(bytes)) == 0);
    lu_package_release(reopened);
}

static void opaque_and_skipped(void) {
    lu_package* package = package_with_names();
    if (!package)
        return;
    uint8_t bytes[128] = {0};
    size_t at = 0;
    plain(bytes, &at, N_COUNT_FIELD, N_RAW_FIELD, 3, 0);
    bytes[at++] = 0xe3;
    bytes[at++] = 0xf4;
    bytes[at++] = 0xa5;
    plain(bytes, &at, N_DISABLED_FIELD, N_BOOL_PROPERTY, 0, 0x20 | TAG_BOOL_TRUE);
    wire_name(bytes, &at, N_EMPTY_FIELD, 0);
    node(bytes, &at, N_STRUCT_PROPERTY, 1);
    node(bytes, &at, N_EMPTY_TYPE, 1);
    node(bytes, &at, N_SCRIPT_PATH, 0);
    le32(bytes, &at, 1);
    bytes[at++] = 0x08; /* native, not a nested stream */
    bytes[at++] = 0xab;
    wire_name(bytes, &at, N_NONE, 0);
    lu_tagged_struct_snapshot* snapshot = NULL;
    CHECK(lu_package_decode_tagged_struct_value(package, bytes, at, &snapshot, NULL) == LU_OK &&
          snapshot && lu_tagged_struct_snapshot_count(snapshot) == 3);
    lu_tagged_struct_snapshot_node item = node_at(snapshot, 0);
    CHECK(item.kind == LU_TAGGED_STRUCT_NODE_OPAQUE && item.has_value_bytes &&
          item.value_offset == 25 && item.value_size == 3 &&
          memcmp(bytes + item.value_offset, "\xe3\xf4\xa5", 3) == 0);
    item = node_at(snapshot, 1);
    CHECK(item.kind == LU_TAGGED_STRUCT_NODE_SKIPPED && !item.has_value_bytes &&
          item.flags == (0x20 | TAG_BOOL_TRUE));
    item = node_at(snapshot, 2);
    CHECK(item.kind == LU_TAGGED_STRUCT_NODE_OPAQUE && item.immediate_children == 0 &&
          item.subtree_nodes == 1 && item.flags == 0x08 && item.declared_size == 1 &&
          item.value_size == 1 && bytes[item.value_offset] == 0xab);
    lu_tagged_struct_snapshot_release(snapshot);
    lu_package_release(package);
}

static void refused(void) {
    lu_package* package = package_with_names();
    if (!package)
        return;
    uint8_t bytes[DETACHED_BYTES + 1];
    golden(bytes);
    lu_tagged_struct_snapshot* snapshot = NULL;
    CHECK(lu_package_decode_tagged_struct_value(package, bytes, DETACHED_BYTES, &snapshot, NULL) ==
              LU_OK &&
          snapshot);
    lu_tagged_struct_snapshot* accepted = snapshot;
    CHECK(lu_package_decode_tagged_struct_value(package, bytes, DETACHED_BYTES - 1, &snapshot,
                                                NULL) == LU_ERROR_MALFORMED_PROPERTY &&
          snapshot == accepted);
    bytes[DETACHED_BYTES] = 0xa5;
    CHECK(lu_package_decode_tagged_struct_value(package, bytes, sizeof(bytes), &snapshot, NULL) ==
              LU_ERROR_MALFORMED_PROPERTY &&
          snapshot == accepted);

    uint8_t malformed[80] = {0};
    size_t at = 0;
    plain(malformed, &at, N_COUNT_FIELD, N_INT_PROPERTY, 3, 0);
    at += 3;
    wire_name(malformed, &at, N_NONE, 0);
    CHECK(lu_package_decode_tagged_struct_value(package, malformed, at, &snapshot, NULL) ==
              LU_ERROR_MALFORMED_PROPERTY &&
          snapshot == accepted);
    at = 0;
    plain(malformed, &at, N_ENABLED_FIELD, N_BOOL_PROPERTY, 0, TAG_BOOL_TRUE);
    plain(malformed, &at, N_ENABLED_FIELD, N_BOOL_PROPERTY, 0, 0);
    wire_name(malformed, &at, N_NONE, 0);
    CHECK(lu_package_decode_tagged_struct_value(package, malformed, at, &snapshot, NULL) ==
              LU_ERROR_MALFORMED_PROPERTY &&
          snapshot == accepted);
    at = 0;
    plain(malformed, &at, N_ENABLED_FIELD, N_BOOL_PROPERTY, 0, 0x40);
    wire_name(malformed, &at, N_NONE, 0);
    CHECK(lu_package_decode_tagged_struct_value(package, malformed, at, &snapshot, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          snapshot == accepted);
    lu_tagged_struct_snapshot_release(accepted);
    lu_package_release(package);
}

int main(void) {
    golden_reader();
    opaque_and_skipped();
    refused();
    return GFailures ? 1 : 0;
}
