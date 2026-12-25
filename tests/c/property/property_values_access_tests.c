#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/struct_decode.h>

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum property_value_access_name {
    N_STR = PV_FIRST,
    N_UTF8,
    N_ANSI,
    N_TEXT,
    N_STRUCT,
    N_VECTOR,
    N_FTEXT,
    N_UNKNOWN_TYPE,
    N_V_FSTRING,
    N_V_UTF8,
    N_V_ANSI,
    N_V_UNKNOWN,
    N_V_STRUCT_GUID,
    N_V_FTEXT_STRUCT,
    N_GUIDNAME,
    N_SOURCE,
    N_NAMESPACE,
    N_KEY,
    N_DEVNOTES,
    N_STRUCT_VALUE,
    N_STRUCT_BAD,
    N_STRUCT_UNKNOWN,
    N_STRUCT_EMPTY,
    N_IMMV,
    N_IMMBAD,
    N_IMMUNK,
    N_IMMEMPTY,
    N_INT8T,
    N_DOUBLET,
    N_BOOLT,
    N_INT16T,
    N_MYSTERYT,
    N_FA,
    N_FB,
    N_FC,
    N_FD
};

static const char* const GNames[] = {"StrProperty",
                                     "Utf8StrProperty",
                                     "AnsiStrProperty",
                                     "TextProperty",
                                     "StructProperty",
                                     "Vector",
                                     "Text",
                                     "MysteryProperty",
                                     "VString",
                                     "VUtf8",
                                     "VAnsi",
                                     "VUnknown",
                                     "VStructGuid",
                                     "VFTextStruct",
                                     "TypeGuid",
                                     "SourceString",
                                     "Namespace",
                                     "Key",
                                     "DevNotes",
                                     "StructVal",
                                     "StructBad",
                                     "StructUnknown",
                                     "StructEmpty",
                                     "Immutable",
                                     "ImmutableBad",
                                     "ImmutableUnknown",
                                     "ImmutableEmpty",
                                     "Int8Property",
                                     "DoubleProperty",
                                     "BoolProperty",
                                     "Int16Property",
                                     "MysteryType",
                                     "A",
                                     "B",
                                     "C",
                                     "D"};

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

static uint32_t find_child(const lu_property_value* value, lu_value_node_info parent,
                           const char* field_name) {
    uint32_t child = parent.first_child;
    while (child != LU_VALUE_NO_INDEX) {
        lu_value_node_info info = node_at(value, child);
        lu_string text = {0};
        if (lu_property_value_get_property_name(value, child, &text, NULL) == LU_OK &&
            text.data != NULL && strcmp(text.data, field_name) == 0) {
            lu_string_release(&text);
            return child;
        }
        lu_string_release(&text);
        child = info.next_sibling;
    }
    return LU_VALUE_NO_INDEX;
}

static void test_string_access_and_diagnostics(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node str_type[] = {{N_STR, 0U}};
    const pv_type_node utf8_type[] = {{N_UTF8, 0U}};
    const pv_type_node ansi_type[] = {{N_ANSI, 0U}};
    const pv_type_node unknown_type[] = {{N_UNKNOWN_TYPE, 0U}};

    size_t v = pv_fstring_ansi(value, 0U, "Hi");
    n = pv_tag(payload, n, N_V_FSTRING, str_type, 1U, 0U, value, v);
    {
        uint8_t utf8_text[2] = {0xC3U, 0xA9U};
        v = pv_compact(value, 0U, (const char*)utf8_text, 2U);
        n = pv_tag(payload, n, N_V_UTF8, utf8_type, 1U, 0U, value, v);
    }
    {
        const char raw[2] = {'O', (char)0xFF};
        v = pv_compact(value, 0U, raw, 2U);
        n = pv_tag(payload, n, N_V_ANSI, ansi_type, 1U, 0U, value, v);
    }
    value[0] = 0xAAU;
    value[1] = 0xBBU;
    n = pv_tag(payload, n, N_V_UNKNOWN, unknown_type, 1U, 0U, value, 2U);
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
    lu_property_value* decoded = NULL;
    CHECK(pv_child(&fixture, 0U, &decoded) == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_string text = {0};
        CHECK(lu_property_value_get_string(decoded, 0U, &text, NULL) == LU_OK &&
              text.length == 2U && memcmp(text.data, "Hi", 2U) == 0);
        lu_string_release(&text);
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 1U, &decoded) == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_string text = {0};
        CHECK(lu_property_value_get_string(decoded, 0U, &text, NULL) == LU_OK &&
              text.length == 2U && (unsigned char)text.data[0] == 0xC3U &&
              (unsigned char)text.data[1] == 0xA9U);
        lu_string_release(&text);
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 2U, &decoded) == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_string text = {0};
        CHECK(lu_property_value_get_string(decoded, 0U, &text, NULL) == LU_OK &&
              text.length == 2U && text.data[0] == 'O' && (unsigned char)text.data[1] == 0xFFU);
        lu_string_release(&text);
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 3U, &decoded) == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == LU_VALUE_UNKNOWN && info.value_size == 2U);
        CHECK(lu_property_value_diagnostic_count(decoded) == 1U);
        lu_severity severity = LU_SEVERITY_INFO;
        lu_string message = {0};
        CHECK(lu_property_value_get_diagnostic(decoded, 0U, &severity, &message, NULL) == LU_OK &&
              severity == LU_SEVERITY_WARNING && message.length > 0U);
        lu_string_release(&message);
        lu_string text = {0};
        CHECK(lu_property_value_get_string(decoded, 0U, &text, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION);
        lu_property_value_release(decoded);
    }
    pv_release(&fixture);
}

static void test_struct_identity_and_ftext_struct(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node vector_guid_type[] = {
        {N_STRUCT, 2U}, {N_VECTOR, 1U}, {PV_CORE, 0U}, {N_GUIDNAME, 0U}};
    size_t v = 0U;
    v = pv_double(value, v, 1.0);
    v = pv_double(value, v, 2.0);
    v = pv_double(value, v, 3.0);
    n = pv_tag(payload, n, N_V_STRUCT_GUID, vector_guid_type, 4U, 0x08U, value, v);
    const pv_type_node ftext_struct_type[] = {{N_STRUCT, 1U}, {N_FTEXT, 1U}, {PV_CORE, 0U}};
    uint8_t text[64] = {0};
    size_t tv = 0U;
    tv = pv_word(text, tv, 0U);
    text[tv++] = 0U;
    tv = pv_fstring_ansi(text, tv, "Ns");
    tv = pv_fstring_ansi(text, tv, "K");
    tv = pv_fstring_ansi(text, tv, "Hi");
    tv = pv_fstring_ansi(text, tv, "");
    n = pv_tag(payload, n, N_V_FTEXT_STRUCT, ftext_struct_type, 3U, 0x08U, text, tv);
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
    lu_property_value* decoded = NULL;
    CHECK(pv_child(&fixture, 0U, &decoded) == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == LU_VALUE_STRUCT && info.child_count == 3U);
        lu_value_struct_identity identity;
        memset(&identity, 0, sizeof(identity));
        CHECK(lu_property_value_get_struct_identity(decoded, 0U, &identity, NULL) == LU_OK);
        CHECK(identity.struct_size == sizeof(identity) && identity.has_type_tree_guid == 1U &&
              identity.has_legacy_struct_guid == 0U);
        lu_string guid_name = {0};
        CHECK(lu_property_value_get_struct_type_guid_name(decoded, 0U, &guid_name, NULL) == LU_OK);
        CHECK(pv_text_equals(&guid_name, GNames[N_GUIDNAME - PV_FIRST]));
        lu_string name = {0};
        CHECK(lu_property_value_get_name_text(decoded, 0U, &name, NULL) == LU_OK &&
              pv_text_equals(&name, "Vector"));
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 1U, &decoded) == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == LU_VALUE_TEXT && (info.flags & LU_VALUE_FLAG_BINARY_OR_NATIVE) != 0U);
        lu_value_node_info root = info;
        const uint32_t source = find_child(decoded, root, "SourceString");
        CHECK(source != LU_VALUE_NO_INDEX);
        if (source != LU_VALUE_NO_INDEX) {
            lu_string text_value = {0};
            CHECK(lu_property_value_get_string(decoded, source, &text_value, NULL) == LU_OK &&
                  pv_text_equals(&text_value, "Hi"));
        }
        lu_value_struct_identity identity;
        memset(&identity, 0, sizeof(identity));
        CHECK(lu_property_value_get_struct_identity(decoded, 0U, &identity, NULL) == LU_OK);
        CHECK(identity.has_type_tree_guid == 0U);
        lu_string no_guid_name = {0};
        CHECK(lu_property_value_get_struct_type_guid_name(decoded, 0U, &no_guid_name, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION);
        CHECK(no_guid_name.data == NULL && no_guid_name.length == 0U);
        lu_property_value_release(decoded);
    }
    pv_release(&fixture);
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

static void test_immutable_struct_schema_decode(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node struct_type[] = {{N_STRUCT, 1U}, {N_FTEXT, 1U}, {PV_CORE, 0U}};
    size_t v = 0U;
    value[v++] = 5U;
    v = pv_double(value, v, 2.5);
    value[v++] = 1U;
    value[v++] = 7U;
    value[v++] = 0U;
    value[v++] = 8U;
    value[v++] = 0U;
    n = pv_tag(payload, n, N_IMMV, struct_type, 3U, 0x08U, value, v);
    uint8_t bad_value[80] = {0};
    memcpy(bad_value, value, v);
    bad_value[v] = 0x99U;
    n = pv_tag(payload, n, N_IMMBAD, struct_type, 3U, 0x08U, bad_value, v + 1U);
    n = pv_tag(payload, n, N_IMMUNK, struct_type, 3U, 0x08U, value, 1U);
    n = pv_tag(payload, n, N_IMMEMPTY, struct_type, 3U, 0x08U, NULL, 0U);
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
    lu_value_type_desc types[5];
    types[0] = leaf_desc("Int8Property");
    types[1] = leaf_desc("DoubleProperty");
    types[2] = leaf_desc("BoolProperty");
    types[3] = leaf_desc("Int16Property");
    types[4] = leaf_desc("MysteryType");
    lu_struct_field_desc schema[4];
    schema[0] = field_desc("A", &types[0], 1U);
    schema[1] = field_desc("B", &types[1], 1U);
    schema[2] = field_desc("C", &types[2], 1U);
    schema[3] = field_desc("D", &types[3], 2U);
    lu_property_value* decoded = NULL;
    lu_error error_out;
    memset(&error_out, 0, sizeof(error_out));
    const lu_status status = lu_package_decode_immutable_struct_value(
        fixture.package, &fixture.range, 0U, schema, 4U, &decoded, &error_out);
    if (status != LU_OK) {
        fprintf(stderr, "immutable decode error: %s\n", error_out.message);
    }
    CHECK(status == LU_OK && decoded != NULL);
    if (decoded != NULL) {
        lu_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == LU_VALUE_STRUCT && root.child_count == 5U && root.value_size == 14U &&
              (root.flags & LU_VALUE_FLAG_BINARY_OR_NATIVE) != 0U);
        lu_value_node_info field = node_at(decoded, child_at(decoded, root, 0U));
        CHECK(field.kind == LU_VALUE_INT8 && field.numeric.value.i8 == 5);
        field = node_at(decoded, child_at(decoded, root, 1U));
        CHECK(field.kind == LU_VALUE_DOUBLE && field.numeric.value.f64 == 2.5);
        field = node_at(decoded, child_at(decoded, root, 2U));
        CHECK(field.kind == LU_VALUE_BOOL && field.boolean == 1U);
        field = node_at(decoded, child_at(decoded, root, 3U));
        CHECK(field.kind == LU_VALUE_INT16 && field.numeric.value.i16 == 7 &&
              field.has_array_index == 1U && field.array_index == 0);
        field = node_at(decoded, child_at(decoded, root, 4U));
        CHECK(field.kind == LU_VALUE_INT16 && field.numeric.value.i16 == 8 &&
              field.has_array_index == 1U && field.array_index == 1);
        lu_string name = {0};
        CHECK(lu_property_value_get_property_name(decoded, child_at(decoded, root, 4U), &name,
                                                  NULL) == LU_OK &&
              pv_text_equals(&name, "D"));
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    lu_property_value* unchanged = NULL;
    CHECK(lu_package_decode_immutable_struct_value(fixture.package, &fixture.range, 1U, schema, 4U,
                                                   &unchanged,
                                                   NULL) == LU_ERROR_MALFORMED_PROPERTY &&
          unchanged == NULL);
    lu_struct_field_desc unknown_schema = field_desc("A", &types[4], 1U);
    CHECK(lu_package_decode_immutable_struct_value(fixture.package, &fixture.range, 2U,
                                                   &unknown_schema, 1U, &unchanged,
                                                   NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          unchanged == NULL);
    CHECK(lu_package_decode_immutable_struct_value(fixture.package, &fixture.range, 3U, NULL, 0U,
                                                   &decoded, NULL) == LU_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        lu_value_node_info root = node_at(decoded, 0U);
        CHECK(root.kind == LU_VALUE_STRUCT && root.child_count == 0U && root.value_size == 0U);
        lu_property_value_release(decoded);
    }
    lu_struct_field_desc invalid = field_desc("A", &types[0], 0U);
    CHECK(lu_package_decode_immutable_struct_value(fixture.package, &fixture.range, 0U, &invalid,
                                                   1U, &unchanged,
                                                   NULL) == LU_ERROR_INVALID_ARGUMENT &&
          unchanged == NULL);
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_string_access_and_diagnostics();
    test_struct_identity_and_ftext_struct();
    test_immutable_struct_schema_decode();
    return GFailures == 0 ? 0 : 1;
}
