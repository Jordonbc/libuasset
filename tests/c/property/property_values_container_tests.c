// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <math.h>
#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum container_name {
    N_INT = PV_FIRST,
    N_OPTIONAL,
    N_ARRAY,
    N_MAP,
    N_SET,
    N_STRUCT,
    N_VECTOR,
    N_MYSTRUCT,
    N_MYGAME,
    N_FIELD,
    N_UNKNOWN,
    N_ARRAYVAL,
    N_MAPVAL,
    N_SETVAL,
    N_STRUCTVAL,
    N_ARRAYSTRUCTVAL,
    N_UNKNOWNVAL,
    N_SKIPPEDVAL,
    N_BADVAL,
    N_BOOLTYPE,
    N_BOOLARRAY,
    N_VECFIELD
};

static const char* const GNames[] = {
    "IntProperty",     "OptionalProperty", "ArrayProperty", "MapProperty", "SetProperty",
    "StructProperty",  "Vector",           "MyStruct",      "MyGame",      "Field",
    "UnknownProperty", "ArrayVal",         "MapVal",        "SetVal",      "StructVal",
    "ArrayStructVal",  "UnknownVal",       "SkippedVal",    "BadVal",      "BoolProperty",
    "BoolArray",       "VecField"};

static void test_containers(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0;
    uint8_t value[128] = {0};
    const pv_type_node int_type[] = {{N_INT, 0}};
    const pv_type_node nested_type[] = {{N_ARRAY, 1}, {N_OPTIONAL, 1}, {N_ARRAY, 1}, {N_INT, 0}};
    const pv_type_node map_type[] = {{N_MAP, 2}, {N_INT, 0}, {N_OPTIONAL, 1}, {N_INT, 0}};
    const pv_type_node set_type[] = {{N_SET, 1}, {N_INT, 0}};

    size_t v = 0;
    v = pv_word(value, v, 2U);
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 2U);
    v = pv_word(value, v, 7U);
    v = pv_word(value, v, 8U);
    v = pv_word(value, v, 0U);
    n = pv_tag(payload, n, N_ARRAYVAL, nested_type, 4, 0, value, v);

    v = pv_word(value, 0, 0xFFFFFFFFU);
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 5U);
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 9U);
    n = pv_tag(payload, n, N_MAPVAL, map_type, 4, 0, value, v);

    v = pv_word(value, 0, 0U);
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 7U);
    n = pv_tag(payload, n, N_SETVAL, set_type, 2, 0, value, v);

    const pv_type_node native_type[] = {{N_STRUCT, 1}, {N_VECTOR, 1}, {PV_CORE, 0}};
    v = pv_double(value, 0, 1.0);
    v = pv_double(value, v, 2.0);
    v = pv_double(value, v, 3.0);
    n = pv_tag(payload, n, N_STRUCTVAL, native_type, 3, 0x08U, value, v);

    const pv_type_node tagged_type[] = {{N_STRUCT, 1}, {N_MYSTRUCT, 1}, {N_MYGAME, 0}};
    uint8_t nested[256] = {0};
    size_t nv = 0;
    uint8_t field_value[4] = {0};
    const size_t field_size = pv_word(field_value, 0, 5U);
    nv = pv_tag(nested, nv, N_FIELD, int_type, 1, 0, field_value, field_size);
    const pv_type_node nested_vector_type[] = {{N_STRUCT, 1}, {N_VECTOR, 1}, {PV_CORE, 0}};
    uint8_t vector_value[24] = {0};
    size_t vector_size = 0;
    vector_size = pv_double(vector_value, vector_size, 7.0);
    vector_size = pv_double(vector_value, vector_size, 8.0);
    vector_size = pv_double(vector_value, vector_size, 9.0);
    nv = pv_tag(nested, nv, N_VECFIELD, nested_vector_type, 3, 0x08U, vector_value, vector_size);
    nv = pv_terminator(nested, nv);
    n = pv_tag(payload, n, N_STRUCTVAL, tagged_type, 3, 0, nested, nv);

    const pv_type_node array_struct_type[] = {
        {N_ARRAY, 1}, {N_STRUCT, 1}, {N_VECTOR, 1}, {PV_CORE, 0}};
    v = pv_word(value, 0, 1U);
    v = pv_double(value, v, 4.0);
    v = pv_double(value, v, 5.0);
    v = pv_double(value, v, 6.0);
    n = pv_tag(payload, n, N_ARRAYSTRUCTVAL, array_struct_type, 4, 0, value, v);

    const pv_type_node bool_array_type[] = {{N_ARRAY, 1}, {N_BOOLTYPE, 0}};
    v = pv_word(value, 0, 2U);
    value[4] = 1U;
    value[5] = 0U;
    n = pv_tag(payload, n, N_BOOLARRAY, bool_array_type, 2, 0, value, 6U);

    const pv_type_node unknown_type[] = {{N_UNKNOWN, 0}};
    value[0] = 0xAAU;
    value[1] = 0xBBU;
    value[2] = 0xCCU;
    n = pv_tag(payload, n, N_UNKNOWNVAL, unknown_type, 1, 0, value, 3U);

    n = pv_tag(payload, n, N_SKIPPEDVAL, int_type, 1, 0x20U, NULL, 0U);

    value[0] = 1U;
    value[1] = 2U;
    n = pv_tag(payload, n, N_BADVAL, int_type, 1, 0, value, 2U);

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

    uasset_property_value* decoded = NULL;
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 6U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 2U && info.child_count == 2U &&
          info.first_child == 1U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL && info.flags == UASSET_VALUE_FLAG_OPTIONAL_PRESENT &&
          info.child_count == 1U && info.first_child == 2U && info.next_sibling == 5U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 2U && info.child_count == 2U &&
          info.first_child == 3U);
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 7 &&
          info.next_sibling == 4U);
    CHECK(uasset_property_value_get_node(decoded, 4U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 8);
    CHECK(uasset_property_value_get_node(decoded, 5U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL && info.flags == 0U && info.child_count == 0U);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_MAP && info.flags == UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS &&
          info.element_count == 1U && info.child_count == 1U && info.first_child == 1U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_MAP_PAIR && info.role == UASSET_VALUE_ROLE_MAP_ENTRY &&
          info.child_count == 2U && info.first_child == 2U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.role == UASSET_VALUE_ROLE_MAP_KEY &&
          info.numeric.value.i32 == 5 && info.next_sibling == 3U);
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_OPTIONAL && info.role == UASSET_VALUE_ROLE_MAP_VALUE &&
          info.flags == UASSET_VALUE_FLAG_OPTIONAL_PRESENT && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(decoded, 4U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 9);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_SET && info.element_count == 1U && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.role == UASSET_VALUE_ROLE_SET_ELEMENT &&
          info.numeric.value.i32 == 7);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 3U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_STRUCT && info.flags == UASSET_VALUE_FLAG_BINARY_OR_NATIVE &&
          info.child_count == 3U);
    uasset_string text = {0};
    CHECK(uasset_property_value_get_type_name(decoded, 0U, &text, NULL) == UASSET_OK &&
          strstr(text.data, "Vector") != NULL);
    uasset_string_release(&text);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.role == UASSET_VALUE_ROLE_FIELD &&
          info.numeric.value.f64 == 1.0);
    CHECK(uasset_property_value_get_property_name(decoded, 1U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "X"));
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.value.f64 == 2.0);
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.value.f64 == 3.0);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 6U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 2U);
    CHECK(uasset_property_value_get_type_name(decoded, 0U, &text, NULL) == UASSET_OK &&
          strstr(text.data, "MyStruct(MyGame)") != NULL);
    uasset_string_release(&text);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 5 &&
          info.role == UASSET_VALUE_ROLE_FIELD && info.next_sibling == 2U);
    CHECK(uasset_property_value_get_property_name(decoded, 1U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "Field"));
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_STRUCT && info.role == UASSET_VALUE_ROLE_FIELD &&
          info.child_count == 3U);
    CHECK(uasset_property_value_get_property_name(decoded, 2U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "VecField"));
    CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.value.f64 == 7.0);
    CHECK(uasset_property_value_get_node(decoded, 4U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.value.f64 == 8.0);
    CHECK(uasset_property_value_get_node(decoded, 5U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.value.f64 == 9.0);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 5U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 1U && info.child_count == 1U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_STRUCT && info.role == UASSET_VALUE_ROLE_ELEMENT &&
          info.child_count == 3U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.value.f64 == 4.0);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 6U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_node_count(decoded) == 3U);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 2U && info.child_count == 2U);
    CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_BOOL && info.role == UASSET_VALUE_ROLE_ELEMENT &&
          info.boolean == 1U);
    CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_BOOL && info.boolean == 0U);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 7U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UNKNOWN && info.value_size == 3U &&
          info.has_property_name == 1U && info.property_name.index == (int32_t)N_UNKNOWNVAL);
    uasset_value_wire_view wire = {0};
    CHECK(uasset_property_value_get_wire(decoded, 0U, &wire, NULL) == UASSET_OK &&
          wire.size == 3U && wire.data != NULL && wire.data[0] == 0xAAU && wire.data[2] == 0xCCU);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 8U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_NONE && (info.flags & UASSET_VALUE_FLAG_SKIPPED) != 0U &&
          info.value_size == 0U);
    uasset_property_value_release(decoded);

    uasset_property_value* bad = NULL;
    CHECK(pv_child(&fixture, 9U, &bad) == UASSET_ERROR_MALFORMED_PROPERTY && bad == NULL);
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_containers();
    return GFailures == 0 ? 0 : 1;
}
