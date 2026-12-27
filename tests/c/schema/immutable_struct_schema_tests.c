// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/schema/schema.h>

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum immutable_name {
    N_INT = PV_FIRST,
    N_STR,
    N_INT8,
    N_BOOL,
    N_STRUCT,
    N_MYSTRUCT,
    N_MYGAME,
    N_V0,
    N_V1,
    N_V2,
    N_V3,
    N_IMMVAL,
    N_SCHEMAVAL,
    N_A,
    N_B,
    N_X,
    N_Y,
    N_FA,
    N_FB,
    N_GUID1,
    N_GUID2,
    N_NEGIDX,
    N_TAGGEDVAL,
    N_NEGSTRUCT
};

static const char* const GNames[] = {"IntProperty",
                                     "StrProperty",
                                     "Int8Property",
                                     "BoolProperty",
                                     "StructProperty",
                                     "MyStruct",
                                     "MyGame",
                                     "V0",
                                     "V1",
                                     "V2",
                                     "V3",
                                     "ImmVal",
                                     "SchemaVal",
                                     "A",
                                     "B",
                                     "X",
                                     "Y",
                                     "FieldA",
                                     "FieldB",
                                     "Guid1",
                                     "Guid2",
                                     "NegIdx",
                                     "TaggedVal",
                                     "NegStruct"};

static void put_word_at(uint8_t* out, size_t* pos, uint32_t value) {
    *pos = pv_word(out, *pos, value);
}

static void put_name_at(uint8_t* out, size_t* pos, uint32_t index) {
    *pos = pv_name(out, *pos, index);
}

static void put_tag(uint8_t* out, size_t* pos, uint32_t property_name, const pv_type_node* nodes,
                    size_t node_count, uint8_t flags, int32_t array_index, const uint8_t* guid,
                    const uint8_t* value, size_t value_size) {
    put_name_at(out, pos, property_name);
    for (size_t index = 0; index < node_count; ++index) {
        put_name_at(out, pos, nodes[index].name);
        put_word_at(out, pos, nodes[index].children);
    }
    put_word_at(out, pos, (uint32_t)value_size);
    out[(*pos)++] = flags;
    if ((flags & 0x01U) != 0U) {
        put_word_at(out, pos, (uint32_t)array_index);
    }
    if ((flags & 0x02U) != 0U) {
        memcpy(out + *pos, guid, 16U);
        *pos += 16U;
    }
    if (value_size != 0U) {
        memcpy(out + *pos, value, value_size);
        *pos += value_size;
    }
}

static uasset_value_node_info node_at(const uasset_property_value* value, uint32_t index) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_property_value_get_node(value, index, &info, NULL) == UASSET_OK);
    return info;
}

static uint32_t child_at(const uasset_property_value* value, uasset_value_node_info parent,
                         uint32_t ordinal) {
    uint32_t child = parent.first_child;
    while (ordinal != 0U && child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info = node_at(value, child);
        child = info.next_sibling;
        --ordinal;
    }
    return child;
}

static uasset_value_type_desc leaf_desc(const char* name) {
    uasset_value_type_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

static uasset_struct_field_desc field_desc(const char* name, const uasset_value_type_desc* type,
                                           uint32_t array_dim) {
    uasset_struct_field_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.field_name = name;
    descriptor.type = type;
    descriptor.array_dim = array_dim;
    return descriptor;
}

static uasset_struct_field_desc
nested_field_desc(const char* name, const uasset_value_type_desc* type, uint32_t array_dim,
                  const uasset_struct_field_desc* nested, uint32_t nested_count) {
    uasset_struct_field_desc descriptor = field_desc(name, type, array_dim);
    descriptor.nested_fields = nested;
    descriptor.nested_field_count = nested_count;
    return descriptor;
}

static void test_nested_immutable_and_schema_adapter(void) {
    uint8_t payload[2048] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node struct_type[] = {
        {N_STRUCT, 2U}, {N_MYSTRUCT, 1U}, {N_MYGAME, 0U}, {N_GUID1, 0U}};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    /* Ordinal 0: immutable nested struct value. */
    {
        size_t v = 0U;
        v = pv_word(value, v, 7U);
        value[v++] = 1U; /* B[0].X */
        value[v++] = 1U; /* B[0].Y */
        value[v++] = 2U; /* B[1].X */
        value[v++] = 0U; /* B[1].Y */
        put_tag(payload, &n, N_IMMVAL, struct_type, 4U, 0x08U, 0, NULL, value, v);
    }
    /* Ordinal 1: schema-list driven immutable struct field A=4, FieldB="Hi". */
    {
        size_t v = 0U;
        v = pv_word(value, v, 4U);
        v = pv_fstring_ansi(value, v, "Hi");
        put_tag(payload, &n, N_SCHEMAVAL, struct_type, 4U, 0x08U, 0, NULL, value, v);
    }
    /* Ordinals 2 and 3: duplicate PropertyGuid. */
    {
        uint8_t guid[16] = {0};
        memcpy(guid, "\x44\x33\x22\x11\x88\x77\x66\x55\xCC\xBB\xAA\x99\x00\xFF\xEE\xDD", 16U);
        uint8_t word[4] = {1U, 0U, 0U, 0U};
        put_tag(payload, &n, N_GUID1, int_type, 1U, 0x02U, 0, guid, word, 4U);
        word[0] = 2U;
        put_tag(payload, &n, N_GUID2, int_type, 1U, 0x02U, 0, guid, word, 4U);
    }
    /* Ordinal 4: negative static ArrayIndex. */
    {
        uint8_t word[4] = {3U, 0U, 0U, 0U};
        put_tag(payload, &n, N_NEGIDX, int_type, 1U, 0x01U, -1, NULL, word, 4U);
    }
    /* Ordinal 5: modern tagged StructProperty must not use immutable decode. */
    {
        uint8_t word[4] = {5U, 0U, 0U, 0U};
        put_tag(payload, &n, N_TAGGEDVAL, struct_type, 4U, 0U, 0, NULL, word, 4U);
    }
    /* Ordinal 6: immutable StructProperty with negative ArrayIndex. */
    {
        uint8_t word[11] = {4U, 0U, 0U, 0U, 0x03U, 0U, 0U, 0U, 'H', 'i', 0U};
        put_tag(payload, &n, N_NEGSTRUCT, struct_type, 4U, 0x09U, -1, NULL, word, 11U);
    }
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture =
        pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]), payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }

    uasset_value_type_desc int32_desc = leaf_desc("IntProperty");
    uasset_value_type_desc int8_desc = leaf_desc("Int8Property");
    uasset_value_type_desc bool_desc = leaf_desc("BoolProperty");
    uasset_value_type_desc str_desc = leaf_desc("StrProperty");
    uasset_value_type_desc struct_children[2] = {leaf_desc("MyStruct"),
                                                 leaf_desc("/Script/CoreUObject")};
    uasset_value_type_desc struct_desc;
    memset(&struct_desc, 0, sizeof(struct_desc));
    struct_desc.struct_size = sizeof(struct_desc);
    struct_desc.type_name = "StructProperty";
    struct_desc.children = struct_children;
    struct_desc.child_count = 2U;
    uasset_struct_field_desc nested[2];
    nested[0] = field_desc("X", &int8_desc, 1U);
    nested[1] = field_desc("Y", &bool_desc, 1U);
    uasset_struct_field_desc schema[2];
    schema[0] = field_desc("A", &int32_desc, 1U);
    schema[1] = nested_field_desc("B", &struct_desc, 2U, nested, 2U);

    uasset_property_value* decoded = NULL;
    uasset_error error_out;
    memset(&error_out, 0, sizeof(error_out));
    const uasset_status status = uasset_package_decode_immutable_struct_value(
        fixture.package, &fixture.range, 0U, schema, 2U, &decoded, &error_out);
    if (status != UASSET_OK) {
        fprintf(stderr, "nested immutable error: %s\n", error_out.message);
    }
    CHECK(status == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U && root.value_size == 8U);
        uasset_value_node_info field_a = node_at(decoded, child_at(decoded, root, 0U));
        CHECK(field_a.kind == UASSET_VALUE_INT32 && field_a.numeric.value.i32 == 7);
        uasset_value_node_info b0 = node_at(decoded, child_at(decoded, root, 1U));
        CHECK(b0.kind == UASSET_VALUE_STRUCT && b0.has_array_index == 1U && b0.array_index == 0 &&
              b0.child_count == 2U);
        uasset_value_node_info x0 = node_at(decoded, child_at(decoded, b0, 0U));
        CHECK(x0.kind == UASSET_VALUE_INT8 && x0.numeric.value.i8 == 1);
        uasset_value_node_info y0 = node_at(decoded, child_at(decoded, b0, 1U));
        CHECK(y0.kind == UASSET_VALUE_BOOL && y0.boolean == 1U);
        uasset_value_node_info b1 = node_at(decoded, child_at(decoded, root, 2U));
        CHECK(b1.kind == UASSET_VALUE_STRUCT && b1.has_array_index == 1U && b1.array_index == 1 &&
              b1.child_count == 2U);
        uasset_value_node_info x1 = node_at(decoded, child_at(decoded, b1, 0U));
        CHECK(x1.kind == UASSET_VALUE_INT8 && x1.numeric.value.i8 == 2);
        uasset_value_struct_identity identity;
        memset(&identity, 0, sizeof(identity));
        CHECK(uasset_property_value_get_struct_identity(decoded, 0U, &identity, NULL) == UASSET_OK);
        CHECK(identity.has_type_tree_guid == 1U && identity.has_legacy_struct_guid == 0U);
        uasset_string guid_name = {0};
        CHECK(uasset_property_value_get_struct_type_guid_name(decoded, 0U, &guid_name, NULL) ==
                  UASSET_OK &&
              pv_text_equals(&guid_name, "Guid1"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    /* Modern tagged StructProperty tags are not immutable binary values. */
    decoded = NULL;
    memset(&error_out, 0, sizeof(error_out));
    CHECK(uasset_package_decode_immutable_struct_value(fixture.package, &fixture.range, 5U, schema,
                                                       2U, &decoded, &error_out) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          decoded == NULL);

    /* Negative ArrayIndex is rejected in the schema-driven immutable path. */
    {
        uasset_property_value* unchanged = (uasset_property_value*)(uintptr_t)1U;
        memset(&error_out, 0, sizeof(error_out));
        CHECK(uasset_package_decode_immutable_struct_value(fixture.package, &fixture.range, 6U,
                                                           schema, 2U, &unchanged, &error_out) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              unchanged == (uasset_property_value*)(uintptr_t)1U);
    }

    /* Schema list with two scalar fields: FieldA IntProperty, FieldB StrProperty. */
    uint8_t schema_wire[256] = {0};
    size_t sp = 0U;
    put_word_at(schema_wire, &sp, 2U);
    struct FieldInput {
        uint32_t type_index;
        uint32_t name_index;
    };
    const struct FieldInput inputs[2] = {{N_INT, N_FA}, {N_STR, N_FB}};
    for (size_t index = 0; index < 2U; ++index) {
        put_name_at(schema_wire, &sp, inputs[index].type_index);
        put_name_at(schema_wire, &sp, inputs[index].name_index);
        put_word_at(schema_wire, &sp, 0U);
        put_word_at(schema_wire, &sp, 0U);
        put_word_at(schema_wire, &sp, 1U); /* ArrayDim */
        put_word_at(schema_wire, &sp, 4U); /* ElementSize */
        put_word_at(schema_wire, &sp, 0U);
        put_word_at(schema_wire, &sp, 0U); /* PropertyFlags */
        schema_wire[sp++] = 0U;            /* DefaultRepIndex low */
        schema_wire[sp++] = 0U;            /* DefaultRepIndex high */
        put_name_at(schema_wire, &sp, 0U); /* RepNotifyFunc */
        schema_wire[sp++] = 0U;            /* BlueprintReplicationCondition */
    }
    uasset_schema_list* schema_list = NULL;
    size_t consumed = 0U;
    memset(&error_out, 0, sizeof(error_out));
    const uasset_status schema_status = uasset_package_decode_schema_list(
        fixture.package, schema_wire, sp, 1U, &schema_list, &consumed, &error_out);
    if (schema_status != UASSET_OK) {
        fprintf(stderr, "schema decode error: %s\n", error_out.message);
    }
    CHECK(schema_status == UASSET_OK && consumed == sp && schema_list != NULL);
    if (schema_list != NULL) {
        uasset_property_value* schema_value = NULL;
        memset(&error_out, 0, sizeof(error_out));
        const uasset_status adapter_status =
            uasset_package_decode_immutable_struct_value_from_schema(
                fixture.package, schema_list, 0U, &fixture.range, 1U, &schema_value, &error_out);
        if (adapter_status != UASSET_OK) {
            fprintf(stderr, "schema adapter error: %s\n", error_out.message);
        }
        CHECK(adapter_status == UASSET_OK && schema_value != NULL);
        if (schema_value != NULL) {
            uasset_value_node_info root = node_at(schema_value, 0U);
            CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 2U &&
                  root.value_size == 11U);
            uasset_value_node_info field_a =
                node_at(schema_value, child_at(schema_value, root, 0U));
            CHECK(field_a.kind == UASSET_VALUE_INT32 && field_a.numeric.value.i32 == 4);
            const uint32_t field_b_index = child_at(schema_value, root, 1U);
            uasset_value_node_info field_b = node_at(schema_value, field_b_index);
            CHECK(field_b.kind == UASSET_VALUE_FSTRING && field_b.value_size == 7U);
            uasset_value_struct_identity schema_identity;
            memset(&schema_identity, 0, sizeof(schema_identity));
            CHECK(uasset_property_value_get_struct_identity(schema_value, 0U, &schema_identity,
                                                            NULL) == UASSET_OK);
            CHECK(schema_identity.has_type_tree_guid == 1U);
            uasset_string schema_guid_name = {0};
            CHECK(uasset_property_value_get_struct_type_guid_name(
                      schema_value, 0U, &schema_guid_name, NULL) == UASSET_OK &&
                  pv_text_equals(&schema_guid_name, "Guid1"));
            uasset_string text = {0};
            CHECK(uasset_property_value_get_string(schema_value, field_b_index, &text, NULL) ==
                      UASSET_OK &&
                  pv_text_equals(&text, "Hi"));
            uasset_property_value_release(schema_value);
        }
        uasset_schema_list_release(schema_list);
    }

    /* Native UScriptStruct schema snapshot drives the same immutable decoder. */
    {
        static const char* const fixed_names[] = {
            "None", "/Script/CoreUObject", "Package", "Class", "Object", "Asset"};
        uasset_package* schema_package = uasset_package_create(NULL);
        CHECK(schema_package != NULL);
        if (schema_package != NULL) {
            uint32_t ni[32];
            uint32_t idx = 0U;
            size_t i = 0U;
            uasset_error local_error;
            memset(&local_error, 0, sizeof(local_error));
            for (i = 0U; i < 6U; ++i) {
                CHECK(uasset_package_add_name(schema_package, fixed_names[i], &ni[i],
                                              &local_error) == UASSET_OK &&
                      ni[i] == i);
            }
            for (i = 0U; i < sizeof(GNames) / sizeof(GNames[0]); ++i) {
                CHECK(uasset_package_add_name(schema_package, GNames[i], &ni[6U + i],
                                              &local_error) == UASSET_OK &&
                      ni[6U + i] == 6U + i);
            }
            CHECK(uasset_package_add_name(schema_package, "ScriptStruct", &ni[6U + i],
                                          &local_error) == UASSET_OK &&
                  ni[6U + i] == 6U + i);
            const uint32_t script_struct_index = ni[6U + i];
            uasset_import_info imp;
            memset(&imp, 0, sizeof(imp));
            imp.class_package.index = 1;
            imp.class_name.index = 2;
            imp.object_name.index = 1;
            CHECK(uasset_package_add_import(schema_package, &imp, &idx, &local_error) ==
                      UASSET_OK &&
                  idx == 0U);
            imp.class_name.index = 3;
            imp.object_name.index = (int32_t)script_struct_index;
            imp.outer_index = -1;
            CHECK(uasset_package_add_import(schema_package, &imp, &idx, &local_error) ==
                      UASSET_OK &&
                  idx == 1U);
            uint8_t native_payload[1024] = {0};
            size_t np = 0U;
            native_payload[np++] = 0U;
            np = pv_name(native_payload, np, 0U);
            const int64_t native_script_end = (int64_t)np;
            np = pv_word(native_payload, np, 0U); /* lazy marker */
            np = pv_word(native_payload, np, 0U); /* SuperStruct */
            np = pv_word(native_payload, np, 0U); /* Children count */
            memcpy(native_payload + np, schema_wire, sp);
            np += sp;
            np = pv_word(native_payload, np, 0U); /* ScriptBytecodeSize */
            np = pv_word(native_payload, np, 0U); /* SerializedScriptSize */
            np = pv_word(native_payload, np, 0U); /* StructFlags */
            uasset_export_info native_entry;
            memset(&native_entry, 0, sizeof(native_entry));
            native_entry.class_index = -2;
            native_entry.object_name.index = 5;
            native_entry.first_export_dependency = -1;
            native_entry.script_serialization_start_offset = 0;
            native_entry.script_serialization_end_offset = native_script_end;
            CHECK(uasset_package_add_export(schema_package, &native_entry, native_payload, np, &idx,
                                            &local_error) == UASSET_OK &&
                  idx == 0U);
            uasset_native_object* native_schema = NULL;
            CHECK(uasset_package_decode_native_object(schema_package, 0U, &native_schema,
                                                      &local_error) == UASSET_OK &&
                  native_schema != NULL);
            if (native_schema != NULL) {
                uasset_property_value* native_value = NULL;
                memset(&local_error, 0, sizeof(local_error));
                const uasset_status native_status =
                    uasset_package_decode_immutable_struct_value_from_native_schema(
                        fixture.package, native_schema, &fixture.range, 1U, &native_value,
                        &local_error);
                if (native_status != UASSET_OK) {
                    fprintf(stderr, "native schema adapter error: %s\n", local_error.message);
                }
                CHECK(native_status == UASSET_OK && native_value != NULL);
                if (native_value != NULL) {
                    uasset_value_node_info root = node_at(native_value, 0U);
                    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 2U &&
                          root.value_size == 11U);
                    uasset_value_node_info field_a =
                        node_at(native_value, child_at(native_value, root, 0U));
                    CHECK(field_a.kind == UASSET_VALUE_INT32 && field_a.numeric.value.i32 == 4);
                    uasset_value_node_info field_b =
                        node_at(native_value, child_at(native_value, root, 1U));
                    CHECK(field_b.kind == UASSET_VALUE_FSTRING && field_b.value_size == 7U);
                    uasset_property_value_release(native_value);
                }
                uasset_native_object_release(native_schema);
            }
            uasset_package_release(schema_package);
        }
    }

    /* Negative ArrayIndex is rejected by snapshot decode. */
    decoded = NULL;
    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);

    /* Duplicate PropertyGuid warning from property-list diagnostics. */
    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(fixture.package, &fixture.range, &list, NULL) ==
              UASSET_OK &&
          list != NULL);
    if (list != NULL) {
        int duplicate_guid = 0;
        const uint32_t count = uasset_tagged_property_list_diagnostic_count(list);
        for (uint32_t index = 0; index < count; ++index) {
            uasset_severity severity = UASSET_SEVERITY_INFO;
            uasset_string message = {0};
            if (uasset_tagged_property_list_get_diagnostic(list, index, &severity, &message,
                                                           NULL) == UASSET_OK) {
                if (message.data != NULL && strstr(message.data, "Duplicate PropertyGuid") != NULL)
                    duplicate_guid = 1;
                uasset_string_release(&message);
            }
        }
        CHECK(duplicate_guid == 1);
        uasset_tagged_property_list_release(list);
    }
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_nested_immutable_and_schema_adapter();
    return GFailures == 0 ? 0 : 1;
}
