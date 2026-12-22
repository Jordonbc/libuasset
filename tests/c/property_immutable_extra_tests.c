#include "support/property_value_fixture.h"

#include <libuasset/libuasset_schema.h>
#include <libuasset/libuasset_struct_decode.h>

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
    N_NEGIDX
};

static const char* const GNames[] = {
    "IntProperty", "StrProperty", "Int8Property", "BoolProperty", "StructProperty",
    "MyStruct", "MyGame", "V0", "V1", "V2", "V3", "ImmVal", "SchemaVal", "A", "B", "X",
    "Y", "FieldA", "FieldB", "Guid1", "Guid2", "NegIdx"
};

static void put_word_at(uint8_t* out, size_t* pos, uint32_t value) {
    *pos = pv_word(out, *pos, value);
}

static void put_name_at(uint8_t* out, size_t* pos, uint32_t index) {
    *pos = pv_name(out, *pos, index);
}

static void put_tag(uint8_t* out, size_t* pos, uint32_t property_name,
                    const pv_type_node* nodes, size_t node_count, uint8_t flags,
                    int32_t array_index, const uint8_t* guid, const uint8_t* value,
                    size_t value_size) {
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

static lu_value_node_info node_at(const lu_property_value* value, uint32_t index) {
    lu_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_property_value_get_node(value, index, &info, NULL) == LU_OK);
    return info;
}

static uint32_t child_at(const lu_property_value* value, lu_value_node_info parent,
                         uint32_t ordinal) {
    uint32_t child = parent.first_child;
    while (ordinal != 0U && child != LU_VALUE_NO_INDEX) {
        lu_value_node_info info = node_at(value, child);
        child = info.next_sibling;
        --ordinal;
    }
    return child;
}

static lu_value_type_desc leaf_desc(const char* name) {
    lu_value_type_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

static lu_struct_field_desc field_desc(const char* name, const lu_value_type_desc* type,
                                      uint32_t array_dim) {
    lu_struct_field_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.field_name = name;
    descriptor.type = type;
    descriptor.array_dim = array_dim;
    return descriptor;
}

static lu_struct_field_desc nested_field_desc(const char* name, const lu_value_type_desc* type,
                                              uint32_t array_dim,
                                              const lu_struct_field_desc* nested,
                                              uint32_t nested_count) {
    lu_struct_field_desc descriptor = field_desc(name, type, array_dim);
    descriptor.nested_fields = nested;
    descriptor.nested_field_count = nested_count;
    return descriptor;
}

static void test_nested_immutable_and_schema_adapter(void) {
    uint8_t payload[2048] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node struct_type[] = {{N_STRUCT, 1U}, {N_MYSTRUCT, 1U}, {N_MYGAME, 0U}};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    /* Ordinal 0: immutable nested struct value. */
    {
        size_t v = 0U;
        v = pv_word(value, v, 7U);
        value[v++] = 1U; /* B[0].X */
        value[v++] = 1U; /* B[0].Y */
        value[v++] = 2U; /* B[1].X */
        value[v++] = 0U; /* B[1].Y */
        put_tag(payload, &n, N_IMMVAL, struct_type, 3U, 0x08U, 0, NULL, value, v);
    }
    /* Ordinal 1: schema-list driven immutable struct field A=4, FieldB="Hi". */
    {
        size_t v = 0U;
        v = pv_word(value, v, 4U);
        v = pv_fstring_ansi(value, v, "Hi");
        put_tag(payload, &n, N_SCHEMAVAL, struct_type, 3U, 0x08U, 0, NULL, value, v);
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
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture = pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]), payload, n,
                                         stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }

    lu_value_type_desc int32_desc = leaf_desc("IntProperty");
    lu_value_type_desc int8_desc = leaf_desc("Int8Property");
    lu_value_type_desc bool_desc = leaf_desc("BoolProperty");
    lu_value_type_desc str_desc = leaf_desc("StrProperty");
    lu_value_type_desc struct_children[2] = {leaf_desc("MyStruct"),
                                             leaf_desc("/Script/CoreUObject")};
    lu_value_type_desc struct_desc;
    memset(&struct_desc, 0, sizeof(struct_desc));
    struct_desc.struct_size = sizeof(struct_desc);
    struct_desc.type_name = "StructProperty";
    struct_desc.children = struct_children;
    struct_desc.child_count = 2U;
    lu_struct_field_desc nested[2];
    nested[0] = field_desc("X", &int8_desc, 1U);
    nested[1] = field_desc("Y", &bool_desc, 1U);
    lu_struct_field_desc schema[2];
    schema[0] = field_desc("A", &int32_desc, 1U);
    schema[1] = nested_field_desc("B", &struct_desc, 2U, nested, 2U);

    lu_property_value* decoded = NULL;
    lu_error error_out;
    memset(&error_out, 0, sizeof(error_out));
    const lu_status status = lu_package_decode_immutable_struct_value(
        fixture.package, &fixture.range, 0U, schema, 2U, &decoded, &error_out);
    if (status != LU_OK) {
        fprintf(stderr, "nested immutable error: %s\n", error_out.message);
    }
    CHECK(status == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == LU_VALUE_STRUCT && root.child_count == 3U && root.value_size == 8U);
        lu_value_node_info field_a = node_at(decoded, child_at(decoded, root, 0U));
        CHECK(field_a.kind == LU_VALUE_INT32 && field_a.numeric.value.i32 == 7);
        lu_value_node_info b0 = node_at(decoded, child_at(decoded, root, 1U));
        CHECK(b0.kind == LU_VALUE_STRUCT && b0.has_array_index == 1U && b0.array_index == 0 &&
              b0.child_count == 2U);
        lu_value_node_info x0 = node_at(decoded, child_at(decoded, b0, 0U));
        CHECK(x0.kind == LU_VALUE_INT8 && x0.numeric.value.i8 == 1);
        lu_value_node_info y0 = node_at(decoded, child_at(decoded, b0, 1U));
        CHECK(y0.kind == LU_VALUE_BOOL && y0.boolean == 1U);
        lu_value_node_info b1 = node_at(decoded, child_at(decoded, root, 2U));
        CHECK(b1.kind == LU_VALUE_STRUCT && b1.has_array_index == 1U && b1.array_index == 1 &&
              b1.child_count == 2U);
        lu_value_node_info x1 = node_at(decoded, child_at(decoded, b1, 0U));
        CHECK(x1.kind == LU_VALUE_INT8 && x1.numeric.value.i8 == 2);
        lu_property_value_release(decoded);
        decoded = NULL;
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
    lu_schema_list* schema_list = NULL;
    size_t consumed = 0U;
    memset(&error_out, 0, sizeof(error_out));
    const lu_status schema_status = lu_package_decode_schema_list(
        fixture.package, schema_wire, sp, 1U, &schema_list, &consumed, &error_out);
    if (schema_status != LU_OK) {
        fprintf(stderr, "schema decode error: %s\n", error_out.message);
    }
    CHECK(schema_status == LU_OK && consumed == sp && schema_list != NULL);
    if (schema_list != NULL) {
        lu_property_value* schema_value = NULL;
        memset(&error_out, 0, sizeof(error_out));
        const lu_status adapter_status = lu_package_decode_immutable_struct_value_from_schema(
            fixture.package, schema_list, 0U, &fixture.range, 1U, &schema_value, &error_out);
        if (adapter_status != LU_OK) {
            fprintf(stderr, "schema adapter error: %s\n", error_out.message);
        }
        CHECK(adapter_status == LU_OK && schema_value != NULL);
        if (schema_value != NULL) {
            lu_value_node_info root = node_at(schema_value, 0U);
            CHECK(root.kind == LU_VALUE_STRUCT && root.child_count == 2U &&
                  root.value_size == 11U);
            lu_value_node_info field_a = node_at(schema_value, child_at(schema_value, root, 0U));
            CHECK(field_a.kind == LU_VALUE_INT32 && field_a.numeric.value.i32 == 4);
            const uint32_t field_b_index = child_at(schema_value, root, 1U);
            lu_value_node_info field_b = node_at(schema_value, field_b_index);
            CHECK(field_b.kind == LU_VALUE_FSTRING && field_b.value_size == 7U);
            lu_string text = {0};
            CHECK(lu_property_value_get_string(schema_value, field_b_index, &text, NULL) ==
                      LU_OK &&
                  pv_text_equals(&text, "Hi"));
            lu_property_value_release(schema_value);
        }
        lu_schema_list_release(schema_list);
    }

    /* Negative ArrayIndex is rejected by snapshot decode. */
    decoded = NULL;
    CHECK(pv_child(&fixture, 4U, &decoded) == LU_ERROR_MALFORMED_PROPERTY && decoded == NULL);

    /* Duplicate PropertyGuid warning from property-list diagnostics. */
    lu_tagged_property_list* list = NULL;
    CHECK(lu_package_read_tagged_properties(fixture.package, &fixture.range, &list, NULL) ==
              LU_OK &&
          list != NULL);
    if (list != NULL) {
        int duplicate_guid = 0;
        const uint32_t count = lu_tagged_property_list_diagnostic_count(list);
        for (uint32_t index = 0; index < count; ++index) {
            lu_severity severity = LU_SEVERITY_INFO;
            lu_string message = {0};
            if (lu_tagged_property_list_get_diagnostic(list, index, &severity, &message, NULL) ==
                LU_OK) {
                if (message.data != NULL && strstr(message.data, "Duplicate PropertyGuid") != NULL)
                    duplicate_guid = 1;
                lu_string_release(&message);
            }
        }
        CHECK(duplicate_guid == 1);
        lu_tagged_property_list_release(list);
    }
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_nested_immutable_and_schema_adapter();
    return GFailures == 0 ? 0 : 1;
}
