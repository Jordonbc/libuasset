#include <libuasset/libuasset_schema.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/class_import_fixture.h"

enum test_name {
    N_NONE = 0,
    N_INT_PROPERTY,
    N_BOOL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_MAP_PROPERTY,
    N_ENUM_PROPERTY,
    N_FIELDPATH_PROPERTY,
    N_VERSE_CLASS_PROPERTY,
    N_SOFT_CLASS_PROPERTY,
    N_UNKNOWN_PROPERTY,
    N_FIELD_A,
    N_FIELD_B,
    N_KEY_ONE,
    N_KEY_TWO,
    N_REP_NOTIFY,
    N_FIELD_CLASS,
    N_INNER_FIELD,
    N_MAP_KEY_FIELD,
    N_MAP_VALUE_FIELD,
    N_UNDERLYING_FIELD,
    N_NAME_COUNT
};

static const char* const GNames[N_NAME_COUNT] = {
    [N_NONE] = "None",
    [N_INT_PROPERTY] = "IntProperty",
    [N_BOOL_PROPERTY] = "BoolProperty",
    [N_STRUCT_PROPERTY] = "StructProperty",
    [N_ARRAY_PROPERTY] = "ArrayProperty",
    [N_MAP_PROPERTY] = "MapProperty",
    [N_ENUM_PROPERTY] = "EnumProperty",
    [N_FIELDPATH_PROPERTY] = "FieldPathProperty",
    [N_VERSE_CLASS_PROPERTY] = "VerseClassProperty",
    [N_SOFT_CLASS_PROPERTY] = "SoftClassProperty",
    [N_UNKNOWN_PROPERTY] = "UnknownProperty",
    [N_FIELD_A] = "FieldA",
    [N_FIELD_B] = "FieldB",
    [N_KEY_ONE] = "KeyOne",
    [N_KEY_TWO] = "KeyTwo",
    [N_REP_NOTIFY] = "RepNotify",
    [N_FIELD_CLASS] = "FieldClass",
    [N_INNER_FIELD] = "InnerField",
    [N_MAP_KEY_FIELD] = "MapKeyField",
    [N_MAP_VALUE_FIELD] = "MapValueField",
    [N_UNDERLYING_FIELD] = "UnderlyingField",
};

enum wire_size {
    WIRE_BYTES = 8192,
    WIRE_U16_SIZE = 2,
    WIRE_U32_SIZE = 4,
    WIRE_U64_SIZE = 8,
    WIRE_NAME_SIZE = 8,
    WIRE_FIELD_PREFIX_SIZE = 16,
    WIRE_FPROPERTY_SIZE = 27,
    WIRE_MIN_FIELD_SIZE = 51,
    WIRE_BOOL_LAYOUT_SIZE = 6,
    WIRE_FIELD_FLAGS_DUMMY = 0x01020304U,
    WIRE_IMPORT_COUNT = 2,
    WIRE_CLASS_IMPORT_COUNT = 2,
    WIRE_EXPORT_COUNT = 1,
    WIRE_PAD_BYTES = 64,
    MAX_DEPTH_ACCEPTED = 64,
    MAX_DEPTH_REJECTED = 65
};

typedef struct test_wire {
    uint8_t bytes[WIRE_BYTES];
    size_t pos;
    int overflow;
} test_wire;

static int GFailures;

#define CHECK(value)                                                                               \
    do {                                                                                           \
        if (!(value)) {                                                                            \
            fprintf(stderr, "schema list line %d: %s\n", __LINE__, #value);                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

/** Initializes one caller-owned hand-authored wire buffer. */
static void wire_init(test_wire* wire) {
    memset(wire, 0, sizeof(*wire));
}

/** Appends raw bytes, recording overflow instead of writing out of bounds. */
static void wire_bytes(test_wire* wire, const void* data, size_t size) {
    if (wire->overflow != 0 || size > sizeof(wire->bytes) - wire->pos) {
        wire->overflow = 1;
        return;
    }
    if (size != 0U) {
        memcpy(wire->bytes + wire->pos, data, size);
        wire->pos += size;
    }
}

/** Appends one byte. */
static void wire_u8(test_wire* wire, uint8_t value) {
    wire_bytes(wire, &value, 1U);
}

/** Appends zero padding so a negative test reaches the intended validation. */
static void wire_pad(test_wire* wire, size_t count) {
    for (size_t i = 0U; i < count; ++i) {
        wire_u8(wire, 0U);
    }
}

/** Appends one little-endian uint16 word. */
static void wire_u16(test_wire* wire, uint16_t value) {
    const uint8_t bytes[WIRE_U16_SIZE] = {(uint8_t)(value & 0xFFU),
                                          (uint8_t)((value >> 8U) & 0xFFU)};
    wire_bytes(wire, bytes, sizeof(bytes));
}

/** Appends one little-endian uint32 word. */
static void wire_u32(test_wire* wire, uint32_t value) {
    const uint8_t bytes[WIRE_U32_SIZE] = {
        (uint8_t)(value & 0xFFU), (uint8_t)((value >> 8U) & 0xFFU),
        (uint8_t)((value >> 16U) & 0xFFU), (uint8_t)((value >> 24U) & 0xFFU)};
    wire_bytes(wire, bytes, sizeof(bytes));
}

/** Appends one little-endian uint64 word. */
static void wire_u64(test_wire* wire, uint64_t value) {
    wire_u32(wire, (uint32_t)(value & 0xFFFFFFFFULL));
    wire_u32(wire, (uint32_t)(value >> 32U));
}

/** Appends one FName reference (index, number). */
static void wire_name(test_wire* wire, uint32_t index, int32_t number) {
    wire_u32(wire, index);
    wire_u32(wire, (uint32_t)number);
}

/** Appends a nonempty ANSI FString with its NUL terminator. */
static void wire_fstring_raw(test_wire* wire, const uint8_t* data, size_t length) {
    wire_u32(wire, (uint32_t)(length + 1U));
    wire_bytes(wire, data, length);
    wire_u8(wire, 0U);
}

/** Appends a NUL-terminated ASCII FString. */
static void wire_fstring(test_wire* wire, const char* text) {
    wire_fstring_raw(wire, (const uint8_t*)text, strlen(text));
}

/** Appends the FField base fields used by the synthetic fixtures. */
static void wire_ffield(test_wire* wire, uint32_t name, uint32_t metadata_present) {
    wire_name(wire, name, 0);
    wire_u32(wire, 0U);
    wire_u32(wire, metadata_present);
}

/** Appends the 27-byte FProperty base fields. */
static void wire_fproperty(test_wire* wire, int32_t array_dim, int32_t element_size,
                           uint64_t property_flags, uint16_t default_rep_index, uint32_t rep_notify,
                           uint8_t replication_condition) {
    wire_u32(wire, (uint32_t)array_dim);
    wire_u32(wire, (uint32_t)element_size);
    wire_u64(wire, property_flags);
    wire_u16(wire, default_rep_index);
    wire_name(wire, rep_notify, 0);
    wire_u8(wire, replication_condition);
}

/** Appends a minimal field body with no metadata and standard defaults. */
static void wire_minimal_body(test_wire* wire, uint32_t name, int32_t element_size) {
    wire_ffield(wire, name, 0U);
    wire_fproperty(wire, 1, element_size, 0U, 0U, N_NONE, 0U);
}

/** Appends one full minimal field entry (type FName plus body). */
static void wire_minimal_field(test_wire* wire, uint32_t type_name, uint32_t field_name,
                               int32_t element_size) {
    wire_name(wire, type_name, 0);
    wire_minimal_body(wire, field_name, element_size);
}

/** Appends a metadata map pair (FName key plus FString value). */
static void wire_metadata_pair(test_wire* wire, uint32_t key, const char* value) {
    wire_name(wire, key, 0);
    wire_fstring(wire, value);
}

/** Creates the synthetic package with names, imports and one export. */
static lu_package* make_package(void) {
    lu_error error = {0};
    lu_package* package = lu_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return NULL;
    }
    uint32_t index = 0U;
    for (uint32_t i = (uint32_t)N_INT_PROPERTY; i < (uint32_t)N_NAME_COUNT; ++i) {
        CHECK(lu_package_add_name(package, GNames[i], &index, NULL) == LU_OK);
        CHECK(index == i);
    }
    for (uint32_t i = 0U; i < (uint32_t)WIRE_IMPORT_COUNT; ++i) {
        lu_import_info import = {0};
        import.class_package.index = N_FIELD_A;
        import.class_name.index = N_FIELD_A;
        import.object_name.index = N_FIELD_A;
        import.outer_index = 0;
        CHECK(lu_package_add_import(package, &import, &index, NULL) == LU_OK);
        CHECK(index == i);
    }
    int32_t class_index = 0;
    CHECK(lu_test_add_object_class_import(package, &class_index, NULL) == LU_OK);
    lu_export_info info = {0};
    info.class_index = class_index;
    info.object_name.index = N_FIELD_A;
    info.first_export_dependency = -1;
    CHECK(lu_package_add_export(package, &info, NULL, 0U, &index, NULL) == LU_OK);
    CHECK(index == 0U);
    return package;
}

/** Decodes a golden wire buffer and checks success plus exact consumption. */
static lu_schema_list* decode_ok(const lu_package* package, const test_wire* wire) {
    lu_schema_list* list = NULL;
    size_t consumed = 0U;
    lu_error error = {0};
    CHECK(wire->overflow == 0);
    CHECK(lu_package_decode_schema_list(package, wire->bytes, wire->pos, 1U, &list, &consumed,
                                        &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(consumed == wire->pos);
    CHECK(list != NULL);
    return list;
}

/** Verifies a decode failure leaves both caller outputs untouched. */
static void expect_decode_fail(const lu_package* package, const test_wire* wire,
                               uint8_t editor_metadata, lu_status expected) {
    lu_schema_list* sentinel = (lu_schema_list*)(uintptr_t)1U;
    lu_schema_list* out_list = sentinel;
    size_t out_consumed = SIZE_MAX;
    lu_error error = {0};
    CHECK(wire->overflow == 0);
    const lu_status status = lu_package_decode_schema_list(
        package, wire->bytes, wire->pos, editor_metadata, &out_list, &out_consumed, &error);
    CHECK(status == expected);
    CHECK(error.code == expected);
    CHECK(out_list == sentinel);
    CHECK(out_consumed == SIZE_MAX);
}

/** Fetches one node and checks its struct size and error state. */
static lu_schema_node_info get_node_checked(const lu_schema_list* list, uint32_t index) {
    lu_schema_node_info info = {0};
    lu_error error = {0};
    CHECK(lu_schema_list_get_node(list, index, &info, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(info.struct_size == sizeof(lu_schema_node_info));
    return info;
}

/** Checks a metadata node's owned string value and releases it. */
static void check_metadata_text(const lu_schema_list* list, uint32_t index, const char* expected) {
    lu_string value = {0};
    lu_error error = {0};
    CHECK(lu_schema_list_get_metadata_value(list, index, &value, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(value.data != NULL);
    CHECK(value.length == strlen(expected));
    if (value.data != NULL && value.length == strlen(expected)) {
        CHECK(memcmp(value.data, expected, value.length) == 0);
    }
    lu_string_release(&value);
}

/** Empty list, trailing bytes, node get/release and metadata argument errors. */
static void test_empty_schema(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 0U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(lu_schema_list_node_count(list) == 1U);
    const lu_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.kind == LU_SCHEMA_ROOT && root.role == ROOT);
    CHECK(root.property_kind == LU_SCHEMA_PROPERTY_UNKNOWN);
    CHECK(root.parent_index == LU_SCHEMA_NO_INDEX);
    CHECK(root.first_child == LU_SCHEMA_NO_INDEX);
    CHECK(root.next_sibling == LU_SCHEMA_NO_INDEX);
    CHECK(root.child_count == 0U && root.property_count == 0U);
    CHECK(root.byte_offset == 0U && root.byte_size == WIRE_U32_SIZE);

    lu_schema_node_info untouched = {0};
    untouched.array_dim = 77;
    lu_error error = {0};
    CHECK(lu_schema_list_get_node(list, 1U, &untouched, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(untouched.array_dim == 77);
    CHECK(lu_schema_list_get_node(NULL, 0U, &untouched, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_schema_list_get_node(list, 0U, NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_schema_list_get_node(list, 0U, &untouched, NULL) == LU_OK);

    lu_string value = {0};
    value.data = (char*)(uintptr_t)1U;
    value.length = 123U;
    CHECK(lu_schema_list_get_metadata_value(list, 0U, &value, &error) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(value.data == (char*)(uintptr_t)1U && value.length == 123U);
    CHECK(lu_schema_list_get_metadata_value(list, 1U, &value, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(value.data == (char*)(uintptr_t)1U && value.length == 123U);
    CHECK(lu_schema_list_get_metadata_value(NULL, 0U, &value, NULL) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_schema_list_get_metadata_value(list, 0U, NULL, NULL) == LU_ERROR_INVALID_ARGUMENT);
    lu_schema_list_release(list);

    wire_init(&wire);
    wire_u32(&wire, 0U);
    wire_u8(&wire, 0xAAU);
    wire_u8(&wire, 0xBBU);
    list = NULL;
    size_t consumed = 0U;
    CHECK(lu_package_decode_schema_list(package, wire.bytes, wire.pos, 1U, &list, &consumed,
                                        NULL) == LU_OK);
    CHECK(list != NULL && consumed == WIRE_U32_SIZE);
    CHECK(lu_schema_list_node_count(list) == 1U);
    lu_schema_list_release(list);

    CHECK(lu_schema_list_node_count(NULL) == 0U);
    lu_schema_list_release(NULL);
}

/** IntProperty with FProperty values and duplicate ordered metadata keys. */
static void test_int_with_metadata(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, 2U);
    wire_metadata_pair(&wire, N_KEY_ONE, "first");
    wire_metadata_pair(&wire, N_KEY_ONE, "second");
    wire_fproperty(&wire, 2, 4, 0x1122334455667788ULL, 0x1234U, N_REP_NOTIFY, 9U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL);
    CHECK(lu_schema_list_node_count(list) == 4U);
    const lu_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.child_count == 1U && root.property_count == 1U && root.first_child == 1U);
    const lu_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.kind == LU_SCHEMA_FIELD && field.role == PROPERTY);
    CHECK(field.property_kind == LU_SCHEMA_PROPERTY_INT32);
    CHECK(field.type_name.index == N_INT_PROPERTY && field.type_name.number == 0);
    CHECK(field.name.index == N_FIELD_A && field.name.number == 0);
    CHECK(field.rep_notify_func.index == N_REP_NOTIFY);
    CHECK(field.array_dim == 2 && field.element_size == 4);
    CHECK(field.property_flags == 0x1122334455667788ULL);
    CHECK(field.default_rep_index == 0x1234U);
    CHECK(field.blueprint_replication_condition == 9U);
    CHECK(field.has_object_ref == 0U && field.has_bool_layout == 0U);
    CHECK(field.has_field_path_property_class == 0U && field.has_verse_flags == 0U);
    CHECK(field.parent_index == 0U && field.first_child == 2U && field.child_count == 2U);
    CHECK(field.next_sibling == LU_SCHEMA_NO_INDEX);
    CHECK(field.byte_offset == WIRE_U32_SIZE);
    CHECK(field.byte_size == wire.pos - WIRE_U32_SIZE);

    const lu_schema_node_info meta_one = get_node_checked(list, 2U);
    CHECK(meta_one.kind == LU_SCHEMA_METADATA && meta_one.role == METADATA);
    CHECK(meta_one.property_kind == LU_SCHEMA_PROPERTY_UNKNOWN);
    CHECK(meta_one.name.index == N_KEY_ONE && meta_one.name.number == 0);
    CHECK(meta_one.parent_index == 1U && meta_one.first_child == LU_SCHEMA_NO_INDEX);
    CHECK(meta_one.child_count == 0U && meta_one.next_sibling == 3U);
    CHECK(meta_one.byte_offset > WIRE_U32_SIZE && meta_one.byte_size > 0U);
    const lu_schema_node_info meta_two = get_node_checked(list, 3U);
    CHECK(meta_two.kind == LU_SCHEMA_METADATA && meta_two.role == METADATA);
    CHECK(meta_two.name.index == N_KEY_ONE && meta_two.parent_index == 1U);
    CHECK(meta_two.next_sibling == LU_SCHEMA_NO_INDEX);
    check_metadata_text(list, 2U, "first");
    check_metadata_text(list, 3U, "second");

    lu_string untouched = {0};
    untouched.data = (char*)(uintptr_t)2U;
    untouched.length = 456U;
    lu_error error = {0};
    CHECK(lu_schema_list_get_metadata_value(list, 1U, &untouched, &error) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(untouched.data == (char*)(uintptr_t)2U && untouched.length == 456U);
    CHECK(lu_schema_list_get_metadata_value(list, 4U, &untouched, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(untouched.data == (char*)(uintptr_t)2U && untouched.length == 456U);
    lu_schema_list_release(list);
}

/** ANSI metadata bytes that are not UTF-8 must survive accessor delivery byte-for-byte. */
static void test_metadata_ansi_lossless(const lu_package* package) {
    static const uint8_t GAnsiValue[] = {'A', 0xE9U};
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_KEY_TWO, 0);
    wire_fstring_raw(&wire, GAnsiValue, sizeof(GAnsiValue));
    wire_fproperty(&wire, 1, 4, 0U, 0U, N_NONE, 0U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL);
    CHECK(lu_schema_list_node_count(list) == 3U);
    lu_string value = {0};
    lu_error error = {0};
    CHECK(lu_schema_list_get_metadata_value(list, 2U, &value, &error) == LU_OK);
    CHECK(value.length == sizeof(GAnsiValue));
    if (value.data != NULL && value.length == sizeof(GAnsiValue)) {
        CHECK(memcmp(value.data, GAnsiValue, sizeof(GAnsiValue)) == 0);
    }
    lu_string_release(&value);
    lu_schema_list_release(list);
}

/** FField dummy flags and metadata-presence state, including a present empty map. */
static void test_field_metadata_presence_and_flags(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 2U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_name(&wire, N_FIELD_A, 0);
    wire_u32(&wire, WIRE_FIELD_FLAGS_DUMMY);
    wire_u32(&wire, 1U);
    wire_u32(&wire, 0U); /* empty metadata map */
    wire_fproperty(&wire, 1, 4, 0U, 0U, N_REP_NOTIFY, 0U);
    wire_minimal_field(&wire, N_INT_PROPERTY, N_FIELD_B, 4);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL);
    CHECK(lu_schema_list_node_count(list) == 3U);
    const lu_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.has_metadata == 0U && root.field_flags_dummy == 0U);
    const lu_schema_node_info first = get_node_checked(list, 1U);
    CHECK(first.name.index == N_FIELD_A && first.has_metadata == 1U);
    CHECK(first.field_flags_dummy == WIRE_FIELD_FLAGS_DUMMY);
    CHECK(first.child_count == 0U && first.first_child == LU_SCHEMA_NO_INDEX);
    const lu_schema_node_info second = get_node_checked(list, 2U);
    CHECK(second.name.index == N_FIELD_B && second.has_metadata == 0U);
    CHECK(second.field_flags_dummy == 0U && second.child_count == 0U);
    lu_schema_list_release(list);
}

/** BoolProperty six-byte layout extras. */
static void test_bool_property(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_BOOL_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_B, 0U);
    wire_fproperty(&wire, 1, 1, 0U, 0U, N_NONE, 0U);
    wire_u8(&wire, 1U);
    wire_u8(&wire, 2U);
    wire_u8(&wire, 3U);
    wire_u8(&wire, 4U);
    wire_u8(&wire, 1U);
    wire_u8(&wire, 0U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 2U);
    const lu_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == LU_SCHEMA_PROPERTY_BOOL);
    CHECK(field.has_bool_layout == 1U);
    CHECK(field.bool_field_size == 1U && field.bool_byte_offset == 2U);
    CHECK(field.bool_byte_mask == 3U && field.bool_field_mask == 4U);
    CHECK(field.bool_bool_size == 1U && field.bool_native_bool == 0U);
    CHECK(field.has_object_ref == 0U && field.child_count == 0U);
    CHECK(field.byte_size == wire.pos - WIRE_U32_SIZE);
    lu_schema_list_release(list);
}

/** StructProperty package indices on both imports and exports. */
static void test_struct_refs(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 2U);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, (uint32_t)-1);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_B, 4);
    wire_u32(&wire, 1U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 3U);
    const lu_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.property_count == 2U && root.child_count == 2U);
    const lu_schema_node_info first = get_node_checked(list, 1U);
    CHECK(first.property_kind == LU_SCHEMA_PROPERTY_STRUCT);
    CHECK(first.has_object_ref == 1U && first.object_ref == -1);
    CHECK(first.next_sibling == 2U && first.parent_index == 0U);
    const lu_schema_node_info second = get_node_checked(list, 2U);
    CHECK(second.name.index == N_FIELD_B);
    CHECK(second.has_object_ref == 1U && second.object_ref == 1);
    CHECK(second.next_sibling == LU_SCHEMA_NO_INDEX);
    lu_schema_list_release(list);
}

/** ArrayProperty with a nested IntProperty and a null nested field. */
static void test_array_nested(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ARRAY_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_minimal_field(&wire, N_INT_PROPERTY, N_INNER_FIELD, 4);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 3U);
    const lu_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == LU_SCHEMA_PROPERTY_ARRAY);
    CHECK(field.first_child == 2U && field.child_count == 1U);
    const lu_schema_node_info inner = get_node_checked(list, 2U);
    CHECK(inner.kind == LU_SCHEMA_FIELD && inner.role == INNER);
    CHECK(inner.property_kind == LU_SCHEMA_PROPERTY_INT32);
    CHECK(inner.type_name.index == N_INT_PROPERTY && inner.name.index == N_INNER_FIELD);
    CHECK(inner.parent_index == 1U && inner.child_count == 0U);
    CHECK(inner.next_sibling == LU_SCHEMA_NO_INDEX);
    CHECK(inner.byte_size == WIRE_MIN_FIELD_SIZE);
    CHECK(inner.byte_offset + inner.byte_size == wire.pos);
    lu_schema_list_release(list);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ARRAY_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_name(&wire, N_NONE, 0);
    list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 3U);
    const lu_schema_node_info none_child = get_node_checked(list, 2U);
    CHECK(none_child.kind == LU_SCHEMA_FIELD && none_child.role == INNER);
    CHECK(none_child.property_kind == LU_SCHEMA_PROPERTY_UNKNOWN);
    CHECK(none_child.type_name.index == N_NONE && none_child.type_name.number == 0);
    CHECK(none_child.child_count == 0U && none_child.byte_size == WIRE_NAME_SIZE);
    CHECK(none_child.byte_offset + none_child.byte_size == wire.pos);
    lu_schema_list_release(list);
}

/** MapProperty key and value nested fields. */
static void test_map_nested(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_MAP_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_minimal_field(&wire, N_INT_PROPERTY, N_MAP_KEY_FIELD, 4);
    wire_name(&wire, N_BOOL_PROPERTY, 0);
    wire_minimal_body(&wire, N_MAP_VALUE_FIELD, 1);
    wire_u8(&wire, 0U);
    wire_u8(&wire, 0U);
    wire_u8(&wire, 0U);
    wire_u8(&wire, 0U);
    wire_u8(&wire, 1U);
    wire_u8(&wire, 1U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 4U);
    const lu_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == LU_SCHEMA_PROPERTY_MAP);
    CHECK(field.first_child == 2U && field.child_count == 2U);
    const lu_schema_node_info key = get_node_checked(list, 2U);
    CHECK(key.role == KEY && key.property_kind == LU_SCHEMA_PROPERTY_INT32);
    CHECK(key.parent_index == 1U && key.next_sibling == 3U);
    const lu_schema_node_info value = get_node_checked(list, 3U);
    CHECK(value.role == VALUE && value.property_kind == LU_SCHEMA_PROPERTY_BOOL);
    CHECK(value.has_bool_layout == 1U && value.bool_bool_size == 1U &&
          value.bool_native_bool == 1U);
    CHECK(value.next_sibling == LU_SCHEMA_NO_INDEX);
    CHECK(value.byte_offset + value.byte_size == wire.pos);
    lu_schema_list_release(list);
}

/** EnumProperty null Enum ref plus nested UnderlyingProp. */
static void test_enum_underlying(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ENUM_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, 0U);
    wire_minimal_field(&wire, N_INT_PROPERTY, N_UNDERLYING_FIELD, 4);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 3U);
    const lu_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == LU_SCHEMA_PROPERTY_ENUM);
    CHECK(field.has_object_ref == 1U && field.object_ref == 0);
    CHECK(field.first_child == 2U && field.child_count == 1U);
    const lu_schema_node_info underlying = get_node_checked(list, 2U);
    CHECK(underlying.role == UNDERLYING && underlying.property_kind == LU_SCHEMA_PROPERTY_INT32);
    CHECK(underlying.parent_index == 1U && underlying.name.index == N_UNDERLYING_FIELD);
    lu_schema_list_release(list);
}

/** FieldPathProperty FName extra and VerseClassProperty two bool32 flags. */
static void test_fieldpath_and_verse(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 3U);
    wire_name(&wire, N_FIELDPATH_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_name(&wire, N_FIELD_CLASS, 0);
    wire_name(&wire, N_VERSE_CLASS_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_B, 8);
    wire_u32(&wire, 1U);
    wire_u32(&wire, (uint32_t)-2);
    wire_u32(&wire, 1U);
    wire_u32(&wire, 0U);
    wire_name(&wire, N_SOFT_CLASS_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_u32(&wire, (uint32_t)-1);
    wire_u32(&wire, 1U);
    lu_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && lu_schema_list_node_count(list) == 4U);
    const lu_schema_node_info field_path = get_node_checked(list, 1U);
    CHECK(field_path.property_kind == LU_SCHEMA_PROPERTY_FIELDPATH);
    CHECK(field_path.has_field_path_property_class == 1U);
    CHECK(field_path.field_path_property_class.index == N_FIELD_CLASS);
    CHECK(field_path.field_path_property_class.number == 0);
    CHECK(field_path.has_object_ref == 0U && field_path.has_verse_flags == 0U);
    CHECK(field_path.has_secondary_object_ref == 0U);
    const lu_schema_node_info verse = get_node_checked(list, 2U);
    CHECK(verse.property_kind == LU_SCHEMA_PROPERTY_VERSE_CLASS);
    CHECK(verse.has_object_ref == 1U && verse.object_ref == 1);
    CHECK(verse.has_secondary_object_ref == 1U && verse.secondary_object_ref == -2);
    CHECK(verse.has_verse_flags == 1U);
    CHECK(verse.verse_requires_concrete == 1U && verse.verse_requires_castable == 0U);
    CHECK(verse.has_field_path_property_class == 0U && verse.has_bool_layout == 0U);
    const lu_schema_node_info soft_class = get_node_checked(list, 3U);
    CHECK(soft_class.property_kind == LU_SCHEMA_PROPERTY_SOFT_CLASS);
    CHECK(soft_class.has_object_ref == 1U && soft_class.object_ref == -1);
    CHECK(soft_class.has_secondary_object_ref == 1U && soft_class.secondary_object_ref == 1);
    CHECK(soft_class.has_verse_flags == 0U);
    lu_schema_list_release(list);
}

/** Invalid golden inputs must fail cleanly with unchanged caller outputs. */
static void test_rejections(const lu_package* package) {
    test_wire wire;

    wire_init(&wire);
    wire_u32(&wire, (uint32_t)-1);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1000U);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 70000U);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ARRAY_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_name(&wire, N_INT_PROPERTY, 0);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_UNKNOWN_PROPERTY, 0);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_NONE, 0);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_name(&wire, N_FIELD_A, 0);
    wire_u32(&wire, 0U);
    wire_u32(&wire, 2U);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, 2U);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire,
             (uint32_t)-(int32_t)(WIRE_IMPORT_COUNT + WIRE_CLASS_IMPORT_COUNT + 1));
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, 9999U, 0);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, (uint32_t)-1);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, 100U);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_VERSE_CLASS_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_u32(&wire, 0U);
    wire_u32(&wire, 0U);
    wire_u32(&wire, 2U);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 0U);
    wire_fproperty(&wire, 0, 4, 0U, 0U, N_NONE, 0U);
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 0U);
    expect_decode_fail(package, &wire, 0U, LU_ERROR_UNSUPPORTED_OPERATION);

    wire_init(&wire);
    wire_u32(&wire, 0U);
    expect_decode_fail(package, &wire, 2U, LU_ERROR_INVALID_ARGUMENT);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    for (uint32_t depth = 0U; depth < (uint32_t)MAX_DEPTH_REJECTED; ++depth) {
        wire_name(&wire, N_ARRAY_PROPERTY, 0);
        wire_minimal_body(&wire, N_FIELD_A, 8);
    }
    expect_decode_fail(package, &wire, 1U, LU_ERROR_MALFORMED_PROPERTY);
    CHECK(MAX_DEPTH_ACCEPTED + 1U == (uint32_t)MAX_DEPTH_REJECTED);
}

/** Null arguments and editor metadata gating leave outputs unchanged. */
static void test_null_arguments(const lu_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 0U);
    lu_schema_list* sentinel = (lu_schema_list*)(uintptr_t)1U;
    lu_schema_list* out_list = sentinel;
    size_t out_consumed = SIZE_MAX;
    lu_error error = {0};
    CHECK(lu_package_decode_schema_list(NULL, wire.bytes, wire.pos, 1U, &out_list, &out_consumed,
                                        &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(out_list == sentinel && out_consumed == SIZE_MAX);
    CHECK(lu_package_decode_schema_list(package, NULL, wire.pos, 1U, &out_list, &out_consumed,
                                        &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(out_list == sentinel && out_consumed == SIZE_MAX);
    CHECK(lu_package_decode_schema_list(package, wire.bytes, wire.pos, 1U, NULL, &out_consumed,
                                        &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(out_consumed == SIZE_MAX);
    CHECK(lu_package_decode_schema_list(package, wire.bytes, wire.pos, 1U, &out_list, NULL,
                                        &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(out_list == sentinel);
    CHECK(lu_package_decode_schema_list(package, NULL, 0U, 1U, &out_list, &out_consumed, &error) ==
          LU_ERROR_MALFORMED_PROPERTY);
    CHECK(out_list == sentinel && out_consumed == SIZE_MAX);
}

int main(void) {
    lu_package* package = make_package();
    if (package == NULL) {
        return 1;
    }
    test_empty_schema(package);
    test_int_with_metadata(package);
    test_metadata_ansi_lossless(package);
    test_field_metadata_presence_and_flags(package);
    test_bool_property(package);
    test_struct_refs(package);
    test_array_nested(package);
    test_map_nested(package);
    test_enum_underlying(package);
    test_fieldpath_and_verse(package);
    test_rejections(package);
    test_null_arguments(package);
    lu_package_release(package);
    return GFailures != 0 ? 1 : 0;
}
