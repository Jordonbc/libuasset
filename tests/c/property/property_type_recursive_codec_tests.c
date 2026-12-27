// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum recursive_name {
    N_ARRAY = PV_FIRST,
    N_MAP,
    N_OPTIONAL,
    N_BYTE,
    N_ENUM,
    N_INT,
    N_UINT64,
    N_FLOAT,
    N_ESTATE,
    N_RUNNING,
    N_STOPPED,
    N_ARR_BYTE_ENUM_PROP,
    N_ARR_PLAIN_BYTE_PROP,
    N_ARR_ENUM_PROP,
    N_MAP_ENUM_PROP,
    N_OPT_ENUM_PROP,
    N_OPT_UNSET_PROP,
    N_BAD_ARR_BYTE_NONE_PROP,
    N_BAD_ARR_ENUM_NONE_PROP,
    N_BAD_MAP_ENUM_FLOAT_PROP,
    N_BAD_OPT_BYTE_NONE_PROP,
    N_EMPTY_ENUM_ARR_PROP,
    N_MYGAME
};

static const char* const GNames[] = {"ArrayProperty",  "MapProperty",     "OptionalProperty",
                                     "ByteProperty",   "EnumProperty",    "IntProperty",
                                     "UInt64Property", "FloatProperty",   "EState",
                                     "Running",        "Stopped",         "ArrByteEnum",
                                     "ArrPlainByte",   "ArrEnum",         "MapEnum",
                                     "OptEnum",        "OptUnset",        "BadArrByteNone",
                                     "BadArrEnumNone", "BadMapEnumFloat", "BadOptByteNone",
                                     "EmptyEnumArr",   "MyGame"};

static uint32_t node_info_kind(const uasset_property_value* value, uint32_t index,
                               uasset_value_node_info* out) {
    memset(out, 0, sizeof(*out));
    if (uasset_property_value_get_node(value, index, out, NULL) != UASSET_OK) {
        return UINT32_MAX;
    }
    return out->kind;
}

static int type_name_equals(const uasset_property_value* value, uint32_t index,
                            const char* expected) {
    uasset_string text = {0};
    const int equal = uasset_property_value_get_type_name(value, index, &text, NULL) == UASSET_OK &&
                      pv_text_equals(&text, expected);
    uasset_string_release(&text);
    return equal;
}

static void test_nested_enum_and_byte_values(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[128] = {0};
    size_t v = 0U;

    /* ArrayProperty(ByteProperty(EState(MyGame))) */
    const pv_type_node byte_enum_owner_type[] = {
        {N_ARRAY, 1}, {N_BYTE, 1}, {N_ESTATE, 1}, {N_MYGAME, 0}};
    v = pv_word(value, 0U, 2U);
    v = pv_name(value, v, N_RUNNING);
    v = pv_name(value, v, N_STOPPED);
    n = pv_tag(payload, n, N_ARR_BYTE_ENUM_PROP, byte_enum_owner_type, 4U, 0U, value, v);

    /* ArrayProperty(ByteProperty) */
    const pv_type_node plain_byte_array_type[] = {{N_ARRAY, 1}, {N_BYTE, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 2U);
    value[4] = 0x7FU;
    value[5] = 0x80U;
    n = pv_tag(payload, n, N_ARR_PLAIN_BYTE_PROP, plain_byte_array_type, 2U, 0U, value, 6U);

    /* ArrayProperty(EnumProperty(EState(MyGame), ByteProperty)) */
    const pv_type_node enum_array_type[] = {
        {N_ARRAY, 1}, {N_ENUM, 2}, {N_ESTATE, 1}, {N_MYGAME, 0}, {N_BYTE, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 1U);
    v = pv_name(value, v, N_RUNNING);
    n = pv_tag(payload, n, N_ARR_ENUM_PROP, enum_array_type, 5U, 0U, value, v);

    /* MapProperty(ByteProperty(EState), EnumProperty(EState, IntProperty)) */
    const pv_type_node enum_map_type[] = {{N_MAP, 2},  {N_BYTE, 1},   {N_ESTATE, 0},
                                          {N_ENUM, 2}, {N_ESTATE, 0}, {N_INT, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 0U);
    v = pv_word(value, v, 1U);
    v = pv_name(value, v, N_RUNNING);
    v = pv_name(value, v, N_STOPPED);
    n = pv_tag(payload, n, N_MAP_ENUM_PROP, enum_map_type, 6U, 0U, value, v);

    /* OptionalProperty(ByteProperty(EState)) = Running */
    const pv_type_node optional_byte_enum_type[] = {{N_OPTIONAL, 1}, {N_BYTE, 1}, {N_ESTATE, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 1U);
    v = pv_name(value, v, N_RUNNING);
    n = pv_tag(payload, n, N_OPT_ENUM_PROP, optional_byte_enum_type, 3U, 0U, value, v);

    /* OptionalProperty(EnumProperty(EState, ByteProperty)) unset */
    const pv_type_node optional_enum_unset_type[] = {
        {N_OPTIONAL, 1}, {N_ENUM, 2}, {N_ESTATE, 0}, {N_BYTE, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 0U);
    n = pv_tag(payload, n, N_OPT_UNSET_PROP, optional_enum_unset_type, 4U, 0U, value, v);

    /* Empty ArrayProperty(EnumProperty(EState, UInt64Property)) */
    const pv_type_node empty_enum_array_type[] = {
        {N_ARRAY, 1}, {N_ENUM, 2}, {N_ESTATE, 0}, {N_UINT64, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 0U);
    n = pv_tag(payload, n, N_EMPTY_ENUM_ARR_PROP, empty_enum_array_type, 4U, 0U, value, v);

    /* Malformed nested enum/byte type trees with empty or unset values. */
    const pv_type_node bad_byte_none_array_type[] = {{N_ARRAY, 1}, {N_BYTE, 1}, {PV_NONE, 0}};
    const pv_type_node bad_enum_none_array_type[] = {
        {N_ARRAY, 1}, {N_ENUM, 2}, {PV_NONE, 0}, {N_BYTE, 0}};
    const pv_type_node bad_enum_underlying_map_type[] = {
        {N_MAP, 2}, {N_INT, 0}, {N_ENUM, 2}, {N_ESTATE, 0}, {N_FLOAT, 0}};
    const pv_type_node bad_byte_none_optional_type[] = {{N_OPTIONAL, 1}, {N_BYTE, 1}, {PV_NONE, 0}};
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 0U);
    n = pv_tag(payload, n, N_BAD_ARR_BYTE_NONE_PROP, bad_byte_none_array_type, 3U, 0U, value, v);
    n = pv_tag(payload, n, N_BAD_ARR_ENUM_NONE_PROP, bad_enum_none_array_type, 4U, 0U, value, v);
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 0U);
    v = pv_word(value, v, 0U);
    n = pv_tag(payload, n, N_BAD_MAP_ENUM_FLOAT_PROP, bad_enum_underlying_map_type, 5U, 0U, value,
               v);
    memset(value, 0, sizeof(value));
    v = pv_word(value, 0U, 0U);
    n = pv_tag(payload, n, N_BAD_OPT_BYTE_NONE_PROP, bad_byte_none_optional_type, 3U, 0U, value, v);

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
    uasset_string text = {0};

    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_ARRAY && info.element_count == 2U &&
          info.child_count == 2U);
    CHECK(node_info_kind(decoded, 1U, &info) == UASSET_VALUE_ENUM &&
          info.role == UASSET_VALUE_ROLE_ELEMENT && info.has_name_ref &&
          info.name_ref.index == (int32_t)N_RUNNING && info.value_size == 8U);
    CHECK(type_name_equals(decoded, 1U, "ByteProperty(EState(MyGame))"));
    CHECK(uasset_property_value_get_name_text(decoded, 1U, &text, NULL) == UASSET_OK &&
          pv_text_equals(&text, "Running"));
    uasset_string_release(&text);
    CHECK(node_info_kind(decoded, 2U, &info) == UASSET_VALUE_ENUM &&
          info.name_ref.index == (int32_t)N_STOPPED);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_ARRAY && info.element_count == 2U &&
          info.child_count == 2U);
    CHECK(node_info_kind(decoded, 1U, &info) == UASSET_VALUE_UINT8 && info.byte_value == 0x7FU &&
          info.role == UASSET_VALUE_ROLE_ELEMENT);
    CHECK(node_info_kind(decoded, 2U, &info) == UASSET_VALUE_UINT8 && info.byte_value == 0x80U);
    CHECK(type_name_equals(decoded, 1U, "ByteProperty"));
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_ARRAY && info.element_count == 1U &&
          info.child_count == 1U);
    CHECK(node_info_kind(decoded, 1U, &info) == UASSET_VALUE_ENUM && info.has_name_ref &&
          info.name_ref.index == (int32_t)N_RUNNING);
    CHECK(type_name_equals(decoded, 1U, "EnumProperty(EState(MyGame),ByteProperty)"));
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 3U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_MAP && info.element_count == 1U &&
          info.child_count == 1U);
    CHECK(node_info_kind(decoded, 1U, &info) == UASSET_VALUE_MAP_PAIR &&
          info.role == UASSET_VALUE_ROLE_MAP_ENTRY && info.child_count == 2U);
    CHECK(node_info_kind(decoded, 2U, &info) == UASSET_VALUE_ENUM &&
          info.role == UASSET_VALUE_ROLE_MAP_KEY && info.name_ref.index == (int32_t)N_RUNNING);
    CHECK(node_info_kind(decoded, 3U, &info) == UASSET_VALUE_ENUM &&
          info.role == UASSET_VALUE_ROLE_MAP_VALUE && info.name_ref.index == (int32_t)N_STOPPED);
    CHECK(type_name_equals(decoded, 2U, "ByteProperty(EState)"));
    CHECK(type_name_equals(decoded, 3U, "EnumProperty(EState,IntProperty)"));
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_OPTIONAL &&
          (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && info.child_count == 1U);
    CHECK(node_info_kind(decoded, 1U, &info) == UASSET_VALUE_ENUM &&
          info.role == UASSET_VALUE_ROLE_OPTIONAL_VALUE &&
          info.name_ref.index == (int32_t)N_RUNNING);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 5U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_OPTIONAL && info.flags == 0U &&
          info.child_count == 0U && info.value_size == 4U);
    uasset_property_value_release(decoded);

    CHECK(pv_child(&fixture, 6U, &decoded) == UASSET_OK && decoded != NULL);
    CHECK(node_info_kind(decoded, 0U, &info) == UASSET_VALUE_ARRAY && info.element_count == 0U &&
          info.child_count == 0U && info.value_size == 4U);
    CHECK(type_name_equals(decoded, 0U, "ArrayProperty(EnumProperty(EState,UInt64Property))"));
    uasset_property_value_release(decoded);

    for (uint32_t ordinal = 7U; ordinal < 11U; ++ordinal) {
        decoded = NULL;
        CHECK(pv_child(&fixture, ordinal, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY &&
              decoded == NULL);
    }
    pv_release(&fixture);
}

int main(void) {
    test_nested_enum_and_byte_values();
    return GFailures == 0 ? 0 : 1;
}
