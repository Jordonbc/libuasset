// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum validation_name {
    N_INT = PV_FIRST,
    N_MAP,
    N_SET,
    N_ARRAY,
    N_STRUCT,
    N_BYTE,
    N_ENUM,
    N_ESTATE,
    N_VEC,
    N_MYSTRUCT,
    N_MYGAME,
    N_FIELD,
    N_VAL0,
    N_VAL1,
    N_VAL2,
    N_VAL3,
    N_VAL4,
    N_VAL5,
    N_VAL6,
    N_VAL7,
    N_VAL8,
    N_DUPTAG,
    N_UNKNOWNFLAG,
    N_DUPTAG2,
    N_UNKNOWNFLAG2,
    N_BOOLTYPE
};

static const char* const GNames[] = {"IntProperty",
                                     "MapProperty",
                                     "SetProperty",
                                     "ArrayProperty",
                                     "StructProperty",
                                     "ByteProperty",
                                     "EnumProperty",
                                     "EState",
                                     "Vector",
                                     "MyStruct",
                                     "MyGame",
                                     "Field",
                                     "V0",
                                     "V1",
                                     "V2",
                                     "V3",
                                     "V4",
                                     "V5",
                                     "V6",
                                     "V7",
                                     "V8",
                                     "DupTag",
                                     "UnknownFlag",
                                     "DupTag2",
                                     "UnknownFlag2",
                                     "BoolProperty"};

static uasset_value_node_info node_at(const uasset_property_value* value, uint32_t index) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_property_value_get_node(value, index, &info, NULL) == UASSET_OK);
    return info;
}

static int has_warning_containing(const uasset_property_value* value, const char* needle) {
    const uint32_t count = uasset_property_value_diagnostic_count(value);
    for (uint32_t index = 0; index < count; ++index) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message = {0};
        if (uasset_property_value_get_diagnostic(value, index, &severity, &message, NULL) ==
            UASSET_OK) {
            const int match = severity == UASSET_SEVERITY_WARNING && message.data != NULL &&
                              strstr(message.data, needle) != NULL;
            uasset_string_release(&message);
            if (match)
                return 1;
        }
    }
    return 0;
}

static int list_has_warning_containing(const uasset_tagged_property_list* list,
                                       const char* needle) {
    const uint32_t count = uasset_tagged_property_list_diagnostic_count(list);
    for (uint32_t index = 0; index < count; ++index) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message = {0};
        if (uasset_tagged_property_list_get_diagnostic(list, index, &severity, &message, NULL) ==
            UASSET_OK) {
            const int match = severity == UASSET_SEVERITY_WARNING && message.data != NULL &&
                              strstr(message.data, needle) != NULL;
            uasset_string_release(&message);
            if (match)
                return 1;
        }
    }
    return 0;
}

static int list_has_diagnostic_containing(const uasset_tagged_property_list* list,
                                          uasset_severity wanted, const char* needle) {
    const uint32_t count = uasset_tagged_property_list_diagnostic_count(list);
    for (uint32_t index = 0; index < count; ++index) {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        uasset_string message = {0};
        if (uasset_tagged_property_list_get_diagnostic(list, index, &severity, &message, NULL) ==
            UASSET_OK) {
            const int match =
                severity == wanted && message.data != NULL && strstr(message.data, needle) != NULL;
            uasset_string_release(&message);
            if (match)
                return 1;
        }
    }
    return 0;
}

static void test_duplicate_and_malformed_values(void) {
    uint8_t payload[4096] = {0};
    size_t n = 0U;
    uint8_t value[128] = {0};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    const pv_type_node map_type[] = {{N_MAP, 2U}, {N_INT, 0U}, {N_INT, 0U}};
    const pv_type_node set_type[] = {{N_SET, 1U}, {N_INT, 0U}};
    const pv_type_node array_type[] = {{N_ARRAY, 1U}, {N_INT, 0U}};
    const pv_type_node struct_type[] = {{N_STRUCT, 1U}, {N_MYSTRUCT, 1U}, {N_MYGAME, 0U}};
    const pv_type_node bad_byte_type[] = {{N_BYTE, 2U}, {N_ESTATE, 0U}, {N_BYTE, 0U}};
    const pv_type_node bad_enum_type[] = {{N_ENUM, 1U}, {N_ESTATE, 0U}};
    const pv_type_node bad_array_type[] = {{N_ARRAY, 2U}, {N_INT, 0U}, {N_INT, 0U}};
    const pv_type_node bad_struct_type[] = {{N_STRUCT, 3U}, {N_VEC, 0U}, {N_VEC, 0U}, {N_VEC, 0U}};
    const pv_type_node bool_array_type[] = {{N_ARRAY, 1U}, {N_BOOLTYPE, 0U}};

    /* 0: map with duplicate key 1. */
    {
        uint8_t bytes[] = {0, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 3, 0, 0, 0};
        n = pv_tag(payload, n, N_VAL0, map_type, 3U, 0U, bytes, sizeof(bytes));
    }
    /* 1: set with duplicate element 5. */
    {
        uint8_t bytes[] = {0, 0, 0, 0, 2, 0, 0, 0, 5, 0, 0, 0, 5, 0, 0, 0};
        n = pv_tag(payload, n, N_VAL1, set_type, 2U, 0U, bytes, sizeof(bytes));
    }
    /* 2: array with duplicate elements (allowed). */
    {
        uint8_t bytes[] = {2, 0, 0, 0, 5, 0, 0, 0, 5, 0, 0, 0};
        n = pv_tag(payload, n, N_VAL2, array_type, 2U, 0U, bytes, sizeof(bytes));
    }
    /* 3: tagged struct with duplicate field name Field. */
    {
        uint8_t stream[128] = {0};
        size_t sn = 0U;
        uint8_t number[4] = {5, 0, 0, 0};
        sn = pv_tag(stream, sn, N_FIELD, int_type, 1U, 0U, number, 4U);
        number[0] = 6U;
        sn = pv_tag(stream, sn, N_FIELD, int_type, 1U, 0U, number, 4U);
        sn = pv_terminator(stream, sn);
        n = pv_tag(payload, n, N_VAL3, struct_type, 3U, 0U, stream, sn);
    }
    memset(value, 0, sizeof(value));
    n = pv_tag(payload, n, N_VAL4, bad_byte_type, 3U, 0U, value, 1U);
    n = pv_tag(payload, n, N_VAL5, bad_enum_type, 2U, 0U, value, 8U);
    n = pv_tag(payload, n, N_VAL6, bad_array_type, 3U, 0U, value, 4U);
    n = pv_tag(payload, n, N_VAL7, bad_struct_type, 4U, 0U, value, 0U);
    /* 8: array of bool with invalid direct bool byte 2. */
    {
        uint8_t bytes[] = {1, 0, 0, 0, 2};
        n = pv_tag(payload, n, N_VAL8, bool_array_type, 2U, 0U, bytes, sizeof(bytes));
    }
    /* 9/10: duplicate top-level property tag identity. */
    value[0] = 9U;
    n = pv_tag(payload, n, N_DUPTAG, int_type, 1U, 0U, value, 4U);
    value[0] = 10U;
    n = pv_tag(payload, n, N_DUPTAG, int_type, 1U, 0U, value, 4U);
    n = pv_tag(payload, n, N_UNKNOWNFLAG, int_type, 1U, 0x40U, value, 4U);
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
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        CHECK(has_warning_containing(decoded, "Duplicate map key"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        CHECK(has_warning_containing(decoded, "Duplicate set element"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 2U);
        CHECK(uasset_property_value_diagnostic_count(decoded) == 0U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 3U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 2U);
        CHECK(has_warning_containing(decoded, "Duplicate struct field"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    CHECK(pv_child(&fixture, 5U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    CHECK(pv_child(&fixture, 6U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    CHECK(pv_child(&fixture, 7U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    CHECK(pv_child(&fixture, 8U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);

    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(fixture.package, &fixture.range, &list, NULL) ==
              UASSET_OK &&
          list != NULL);
    if (list != NULL) {
        CHECK(uasset_tagged_property_list_count(list) == 12U);
        CHECK(list_has_warning_containing(list, "Duplicate property tag identity"));
        CHECK(list_has_warning_containing(list, "unknown flag bits"));
        uasset_tagged_property_list_release(list);
    }
    pv_release(&fixture);
}

static void test_skipped_and_bool_type_validation(void) {
    uint8_t payload[512] = {0};
    size_t n = 0U;
    /* Property 0: SkippedSerialize tag with nonzero Size and no value bytes. */
    n = pv_name(payload, n, N_VAL0);
    n = pv_name(payload, n, N_INT);
    n = pv_word(payload, n, 0U);
    n = pv_word(payload, n, 4U);
    payload[n++] = 0x20U;
    /* Property 1: BoolProperty carrying a type-tree child. */
    n = pv_name(payload, n, N_VAL1);
    n = pv_name(payload, n, N_BOOLTYPE);
    n = pv_word(payload, n, 1U);
    n = pv_name(payload, n, N_INT);
    n = pv_word(payload, n, 0U);
    n = pv_word(payload, n, 0U);
    payload[n++] = 0x10U;
    /* Property 2: IntProperty with an unknown modern tag flag bit. */
    n = pv_name(payload, n, N_VAL2);
    n = pv_name(payload, n, N_INT);
    n = pv_word(payload, n, 0U);
    n = pv_word(payload, n, 4U);
    payload[n++] = 0x40U;
    n = pv_word(payload, n, 7U);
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
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        const uasset_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == UASSET_VALUE_NONE && (root.flags & UASSET_VALUE_FLAG_SKIPPED) != 0U);
        CHECK(has_warning_containing(decoded, "SkippedSerialize tag has nonzero Size"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        CHECK(has_warning_containing(decoded, "unknown flag bits"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    uasset_tagged_property_list* list = NULL;
    CHECK(uasset_package_read_tagged_properties(fixture.package, &fixture.range, &list, NULL) ==
              UASSET_OK &&
          list != NULL);
    if (list != NULL) {
        CHECK(uasset_tagged_property_list_count(list) == 3U);
        CHECK(list_has_diagnostic_containing(list, UASSET_SEVERITY_WARNING,
                                             "SkippedSerialize tag has nonzero Size"));
        CHECK(list_has_diagnostic_containing(list, UASSET_SEVERITY_ERROR,
                                             "BoolProperty type tree has unexpected child types"));
        CHECK(list_has_warning_containing(list, "unknown flag bits"));
        uasset_tagged_property_list_release(list);
    }
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_duplicate_and_malformed_values();
    test_skipped_and_bool_type_validation();
    return GFailures == 0 ? 0 : 1;
}
