// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/schema.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"
#include "support/schema/schema_list_fixture.h"

/** Empty list, trailing bytes, node get/release and metadata argument errors. */
static void test_empty_schema(const uasset_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 0U);
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(uasset_schema_list_node_count(list) == 1U);
    const uasset_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.kind == UASSET_SCHEMA_ROOT && root.role == ROOT);
    CHECK(root.property_kind == UASSET_SCHEMA_PROPERTY_UNKNOWN);
    CHECK(root.parent_index == UASSET_SCHEMA_NO_INDEX);
    CHECK(root.first_child == UASSET_SCHEMA_NO_INDEX);
    CHECK(root.next_sibling == UASSET_SCHEMA_NO_INDEX);
    CHECK(root.child_count == 0U && root.property_count == 0U);
    CHECK(root.byte_offset == 0U && root.byte_size == WIRE_U32_SIZE);

    uasset_schema_node_info untouched = {0};
    untouched.array_dim = 77;
    uasset_error error = {0};
    CHECK(uasset_schema_list_get_node(list, 1U, &untouched, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched.array_dim == 77);
    CHECK(uasset_schema_list_get_node(NULL, 0U, &untouched, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_schema_list_get_node(list, 0U, NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_schema_list_get_node(list, 0U, &untouched, NULL) == UASSET_OK);

    uasset_string value = {0};
    value.data = (char*)(uintptr_t)1U;
    value.length = 123U;
    CHECK(uasset_schema_list_get_metadata_value(list, 0U, &value, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(value.data == (char*)(uintptr_t)1U && value.length == 123U);
    CHECK(uasset_schema_list_get_metadata_value(list, 1U, &value, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(value.data == (char*)(uintptr_t)1U && value.length == 123U);
    CHECK(uasset_schema_list_get_metadata_value(NULL, 0U, &value, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_schema_list_get_metadata_value(list, 0U, NULL, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_schema_list_release(list);

    wire_init(&wire);
    wire_u32(&wire, 0U);
    wire_u8(&wire, 0xAAU);
    wire_u8(&wire, 0xBBU);
    list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_schema_list(package, wire.bytes, wire.pos, 1U, &list, &consumed,
                                            NULL) == UASSET_OK);
    CHECK(list != NULL && consumed == WIRE_U32_SIZE);
    CHECK(uasset_schema_list_node_count(list) == 1U);
    uasset_schema_list_release(list);

    CHECK(uasset_schema_list_node_count(NULL) == 0U);
    uasset_schema_list_release(NULL);
}

/** IntProperty with FProperty values and duplicate ordered metadata keys. */
static void test_int_with_metadata(const uasset_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, 2U);
    wire_metadata_pair(&wire, N_KEY_ONE, "first");
    wire_metadata_pair(&wire, N_KEY_ONE, "second");
    wire_fproperty(&wire, 2, 4, 0x1122334455667788ULL, 0x1234U, N_REP_NOTIFY, 9U);
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL);
    CHECK(uasset_schema_list_node_count(list) == 4U);
    const uasset_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.child_count == 1U && root.property_count == 1U && root.first_child == 1U);
    const uasset_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.kind == UASSET_SCHEMA_FIELD && field.role == PROPERTY);
    CHECK(field.property_kind == UASSET_SCHEMA_PROPERTY_INT32);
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
    CHECK(field.next_sibling == UASSET_SCHEMA_NO_INDEX);
    CHECK(field.byte_offset == WIRE_U32_SIZE);
    CHECK(field.byte_size == wire.pos - WIRE_U32_SIZE);

    const uasset_schema_node_info meta_one = get_node_checked(list, 2U);
    CHECK(meta_one.kind == UASSET_SCHEMA_METADATA && meta_one.role == METADATA);
    CHECK(meta_one.property_kind == UASSET_SCHEMA_PROPERTY_UNKNOWN);
    CHECK(meta_one.name.index == N_KEY_ONE && meta_one.name.number == 0);
    CHECK(meta_one.parent_index == 1U && meta_one.first_child == UASSET_SCHEMA_NO_INDEX);
    CHECK(meta_one.child_count == 0U && meta_one.next_sibling == 3U);
    CHECK(meta_one.byte_offset > WIRE_U32_SIZE && meta_one.byte_size > 0U);
    const uasset_schema_node_info meta_two = get_node_checked(list, 3U);
    CHECK(meta_two.kind == UASSET_SCHEMA_METADATA && meta_two.role == METADATA);
    CHECK(meta_two.name.index == N_KEY_ONE && meta_two.parent_index == 1U);
    CHECK(meta_two.next_sibling == UASSET_SCHEMA_NO_INDEX);
    check_metadata_text(list, 2U, "first");
    check_metadata_text(list, 3U, "second");

    uasset_string untouched = {0};
    untouched.data = (char*)(uintptr_t)2U;
    untouched.length = 456U;
    uasset_error error = {0};
    CHECK(uasset_schema_list_get_metadata_value(list, 1U, &untouched, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(untouched.data == (char*)(uintptr_t)2U && untouched.length == 456U);
    CHECK(uasset_schema_list_get_metadata_value(list, 4U, &untouched, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched.data == (char*)(uintptr_t)2U && untouched.length == 456U);
    uasset_schema_list_release(list);
}

/** ANSI metadata bytes that are not UTF-8 must survive accessor delivery byte-for-byte. */
static void test_metadata_ansi_lossless(const uasset_package* package) {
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
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL);
    CHECK(uasset_schema_list_node_count(list) == 3U);
    uasset_string value = {0};
    uasset_error error = {0};
    CHECK(uasset_schema_list_get_metadata_value(list, 2U, &value, &error) == UASSET_OK);
    CHECK(value.length == sizeof(GAnsiValue));
    if (value.data != NULL && value.length == sizeof(GAnsiValue)) {
        CHECK(memcmp(value.data, GAnsiValue, sizeof(GAnsiValue)) == 0);
    }
    uasset_string_release(&value);
    uasset_schema_list_release(list);
}

/** FField dummy flags and metadata-presence state, including a present empty map. */
static void test_field_metadata_presence_and_flags(const uasset_package* package) {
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
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL);
    CHECK(uasset_schema_list_node_count(list) == 3U);
    const uasset_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.has_metadata == 0U && root.field_flags_dummy == 0U);
    const uasset_schema_node_info first = get_node_checked(list, 1U);
    CHECK(first.name.index == N_FIELD_A && first.has_metadata == 1U);
    CHECK(first.field_flags_dummy == WIRE_FIELD_FLAGS_DUMMY);
    CHECK(first.child_count == 0U && first.first_child == UASSET_SCHEMA_NO_INDEX);
    const uasset_schema_node_info second = get_node_checked(list, 2U);
    CHECK(second.name.index == N_FIELD_B && second.has_metadata == 0U);
    CHECK(second.field_flags_dummy == 0U && second.child_count == 0U);
    uasset_schema_list_release(list);
}

/** BoolProperty six-byte layout extras. */
static void test_bool_property(const uasset_package* package) {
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
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 2U);
    const uasset_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == UASSET_SCHEMA_PROPERTY_BOOL);
    CHECK(field.has_bool_layout == 1U);
    CHECK(field.bool_field_size == 1U && field.bool_byte_offset == 2U);
    CHECK(field.bool_byte_mask == 3U && field.bool_field_mask == 4U);
    CHECK(field.bool_bool_size == 1U && field.bool_native_bool == 0U);
    CHECK(field.has_object_ref == 0U && field.child_count == 0U);
    CHECK(field.byte_size == wire.pos - WIRE_U32_SIZE);
    uasset_schema_list_release(list);
}

/** StructProperty package indices on both imports and exports. */
static void test_struct_refs(const uasset_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 2U);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, (uint32_t)-1);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_B, 4);
    wire_u32(&wire, 1U);
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 3U);
    const uasset_schema_node_info root = get_node_checked(list, 0U);
    CHECK(root.property_count == 2U && root.child_count == 2U);
    const uasset_schema_node_info first = get_node_checked(list, 1U);
    CHECK(first.property_kind == UASSET_SCHEMA_PROPERTY_STRUCT);
    CHECK(first.has_object_ref == 1U && first.object_ref == -1);
    CHECK(first.next_sibling == 2U && first.parent_index == 0U);
    const uasset_schema_node_info second = get_node_checked(list, 2U);
    CHECK(second.name.index == N_FIELD_B);
    CHECK(second.has_object_ref == 1U && second.object_ref == 1);
    CHECK(second.next_sibling == UASSET_SCHEMA_NO_INDEX);
    uasset_schema_list_release(list);
}

/** ArrayProperty with a nested IntProperty and a null nested field. */
static void test_array_nested(const uasset_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ARRAY_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_minimal_field(&wire, N_INT_PROPERTY, N_INNER_FIELD, 4);
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 3U);
    const uasset_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == UASSET_SCHEMA_PROPERTY_ARRAY);
    CHECK(field.first_child == 2U && field.child_count == 1U);
    const uasset_schema_node_info inner = get_node_checked(list, 2U);
    CHECK(inner.kind == UASSET_SCHEMA_FIELD && inner.role == INNER);
    CHECK(inner.property_kind == UASSET_SCHEMA_PROPERTY_INT32);
    CHECK(inner.type_name.index == N_INT_PROPERTY && inner.name.index == N_INNER_FIELD);
    CHECK(inner.parent_index == 1U && inner.child_count == 0U);
    CHECK(inner.next_sibling == UASSET_SCHEMA_NO_INDEX);
    CHECK(inner.byte_size == WIRE_MIN_FIELD_SIZE);
    CHECK(inner.byte_offset + inner.byte_size == wire.pos);
    uasset_schema_list_release(list);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ARRAY_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_name(&wire, N_NONE, 0);
    list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 3U);
    const uasset_schema_node_info none_child = get_node_checked(list, 2U);
    CHECK(none_child.kind == UASSET_SCHEMA_FIELD && none_child.role == INNER);
    CHECK(none_child.property_kind == UASSET_SCHEMA_PROPERTY_UNKNOWN);
    CHECK(none_child.type_name.index == N_NONE && none_child.type_name.number == 0);
    CHECK(none_child.child_count == 0U && none_child.byte_size == WIRE_NAME_SIZE);
    CHECK(none_child.byte_offset + none_child.byte_size == wire.pos);
    uasset_schema_list_release(list);
}

/** MapProperty key and value nested fields. */
static void test_map_nested(const uasset_package* package) {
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
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 4U);
    const uasset_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == UASSET_SCHEMA_PROPERTY_MAP);
    CHECK(field.first_child == 2U && field.child_count == 2U);
    const uasset_schema_node_info key = get_node_checked(list, 2U);
    CHECK(key.role == KEY && key.property_kind == UASSET_SCHEMA_PROPERTY_INT32);
    CHECK(key.parent_index == 1U && key.next_sibling == 3U);
    const uasset_schema_node_info value = get_node_checked(list, 3U);
    CHECK(value.role == VALUE && value.property_kind == UASSET_SCHEMA_PROPERTY_BOOL);
    CHECK(value.has_bool_layout == 1U && value.bool_bool_size == 1U &&
          value.bool_native_bool == 1U);
    CHECK(value.next_sibling == UASSET_SCHEMA_NO_INDEX);
    CHECK(value.byte_offset + value.byte_size == wire.pos);
    uasset_schema_list_release(list);
}

/** EnumProperty null Enum ref plus nested UnderlyingProp. */
static void test_enum_underlying(const uasset_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ENUM_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, 0U);
    wire_minimal_field(&wire, N_INT_PROPERTY, N_UNDERLYING_FIELD, 4);
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 3U);
    const uasset_schema_node_info field = get_node_checked(list, 1U);
    CHECK(field.property_kind == UASSET_SCHEMA_PROPERTY_ENUM);
    CHECK(field.has_object_ref == 1U && field.object_ref == 0);
    CHECK(field.first_child == 2U && field.child_count == 1U);
    const uasset_schema_node_info underlying = get_node_checked(list, 2U);
    CHECK(underlying.role == UNDERLYING &&
          underlying.property_kind == UASSET_SCHEMA_PROPERTY_INT32);
    CHECK(underlying.parent_index == 1U && underlying.name.index == N_UNDERLYING_FIELD);
    uasset_schema_list_release(list);
}

/** FieldPathProperty FName extra and VerseClassProperty two bool32 flags. */
static void test_fieldpath_and_verse(const uasset_package* package) {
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
    uasset_schema_list* list = decode_ok(package, &wire);
    CHECK(list != NULL && uasset_schema_list_node_count(list) == 4U);
    const uasset_schema_node_info field_path = get_node_checked(list, 1U);
    CHECK(field_path.property_kind == UASSET_SCHEMA_PROPERTY_FIELDPATH);
    CHECK(field_path.has_field_path_property_class == 1U);
    CHECK(field_path.field_path_property_class.index == N_FIELD_CLASS);
    CHECK(field_path.field_path_property_class.number == 0);
    CHECK(field_path.has_object_ref == 0U && field_path.has_verse_flags == 0U);
    CHECK(field_path.has_secondary_object_ref == 0U);
    const uasset_schema_node_info verse = get_node_checked(list, 2U);
    CHECK(verse.property_kind == UASSET_SCHEMA_PROPERTY_VERSE_CLASS);
    CHECK(verse.has_object_ref == 1U && verse.object_ref == 1);
    CHECK(verse.has_secondary_object_ref == 1U && verse.secondary_object_ref == -2);
    CHECK(verse.has_verse_flags == 1U);
    CHECK(verse.verse_requires_concrete == 1U && verse.verse_requires_castable == 0U);
    CHECK(verse.has_field_path_property_class == 0U && verse.has_bool_layout == 0U);
    const uasset_schema_node_info soft_class = get_node_checked(list, 3U);
    CHECK(soft_class.property_kind == UASSET_SCHEMA_PROPERTY_SOFT_CLASS);
    CHECK(soft_class.has_object_ref == 1U && soft_class.object_ref == -1);
    CHECK(soft_class.has_secondary_object_ref == 1U && soft_class.secondary_object_ref == 1);
    CHECK(soft_class.has_verse_flags == 0U);
    uasset_schema_list_release(list);
}

/** Invalid golden inputs must fail cleanly with unchanged caller outputs. */
static void test_rejections(const uasset_package* package) {
    test_wire wire;

    wire_init(&wire);
    wire_u32(&wire, (uint32_t)-1);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1000U);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 70000U);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_ARRAY_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_name(&wire, N_INT_PROPERTY, 0);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_UNKNOWN_PROPERTY, 0);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_NONE, 0);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_name(&wire, N_FIELD_A, 0);
    wire_u32(&wire, 0U);
    wire_u32(&wire, 2U);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, 2U);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_STRUCT_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 4);
    wire_u32(&wire, (uint32_t)-(int32_t)(WIRE_IMPORT_COUNT + WIRE_CLASS_IMPORT_COUNT + 1));
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, 9999U, 0);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, (uint32_t)-1);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 1U);
    wire_u32(&wire, 100U);
    wire_pad(&wire, WIRE_PAD_BYTES);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_VERSE_CLASS_PROPERTY, 0);
    wire_minimal_body(&wire, N_FIELD_A, 8);
    wire_u32(&wire, 0U);
    wire_u32(&wire, 0U);
    wire_u32(&wire, 2U);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    wire_name(&wire, N_INT_PROPERTY, 0);
    wire_ffield(&wire, N_FIELD_A, 0U);
    wire_fproperty(&wire, 0, 4, 0U, 0U, N_NONE, 0U);
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);

    wire_init(&wire);
    wire_u32(&wire, 0U);
    expect_decode_fail(package, &wire, 0U, UASSET_ERROR_UNSUPPORTED_OPERATION);

    wire_init(&wire);
    wire_u32(&wire, 0U);
    expect_decode_fail(package, &wire, 2U, UASSET_ERROR_INVALID_ARGUMENT);

    wire_init(&wire);
    wire_u32(&wire, 1U);
    for (uint32_t depth = 0U; depth < (uint32_t)MAX_DEPTH_REJECTED; ++depth) {
        wire_name(&wire, N_ARRAY_PROPERTY, 0);
        wire_minimal_body(&wire, N_FIELD_A, 8);
    }
    expect_decode_fail(package, &wire, 1U, UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(MAX_DEPTH_ACCEPTED + 1U == (uint32_t)MAX_DEPTH_REJECTED);
}

/** Null arguments and editor metadata gating leave outputs unchanged. */
static void test_null_arguments(const uasset_package* package) {
    test_wire wire;
    wire_init(&wire);
    wire_u32(&wire, 0U);
    uasset_schema_list* sentinel = (uasset_schema_list*)(uintptr_t)1U;
    uasset_schema_list* out_list = sentinel;
    size_t out_consumed = SIZE_MAX;
    uasset_error error = {0};
    CHECK(uasset_package_decode_schema_list(NULL, wire.bytes, wire.pos, 1U, &out_list,
                                            &out_consumed,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_list == sentinel && out_consumed == SIZE_MAX);
    CHECK(uasset_package_decode_schema_list(package, NULL, wire.pos, 1U, &out_list, &out_consumed,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_list == sentinel && out_consumed == SIZE_MAX);
    CHECK(uasset_package_decode_schema_list(package, wire.bytes, wire.pos, 1U, NULL, &out_consumed,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_consumed == SIZE_MAX);
    CHECK(uasset_package_decode_schema_list(package, wire.bytes, wire.pos, 1U, &out_list, NULL,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out_list == sentinel);
    CHECK(uasset_package_decode_schema_list(package, NULL, 0U, 1U, &out_list, &out_consumed,
                                            &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(out_list == sentinel && out_consumed == SIZE_MAX);
}

int main(void) {
    uasset_package* package = make_package();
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
    uasset_package_release(package);
    return GFailures != 0 ? 1 : 0;
}
