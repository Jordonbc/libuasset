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

enum scalar_name {
    N_INT = PV_FIRST,
    N_BOOL,
    N_NAME,
    N_OBJECT,
    N_WEAK,
    N_ENUM,
    N_BYTE,
    N_SOFT,
    N_STR,
    N_COUNT,
    N_ENABLED,
    N_OBJ,
    N_NAMEVAL,
    N_WEAKVAL,
    N_RUNNING,
    N_ESTATE,
    N_RAWB,
    N_BACKED,
    N_SOFTVAL,
    N_PKG,
    N_ASSETNAME,
    N_SUB,
    N_STRVAL,
    N_UTF8,
    N_ANSI,
    N_UTF8VAL,
    N_ANSIVAL,
    N_INTERFACE,
    N_IFACEVAL,
    N_SOFTCLASS,
    N_SOFTCLASSVAL
};

static const char* const GNames[] = {"IntProperty",
                                     "BoolProperty",
                                     "NameProperty",
                                     "ObjectProperty",
                                     "WeakObjectProperty",
                                     "EnumProperty",
                                     "ByteProperty",
                                     "SoftObjectProperty",
                                     "StrProperty",
                                     "Count",
                                     "bEnabled",
                                     "Obj",
                                     "NameVal",
                                     "WeakVal",
                                     "Running",
                                     "EState",
                                     "RawB",
                                     "Backed",
                                     "SoftVal",
                                     "Pkg",
                                     "AssetName",
                                     "Sub",
                                     "StrVal",
                                     "Utf8StrProperty",
                                     "AnsiStrProperty",
                                     "Utf8Val",
                                     "AnsiVal",
                                     "InterfaceProperty",
                                     "IfaceVal",
                                     "SoftClassProperty",
                                     "SoftClassVal"};

static void test_scalar_and_reference_values(void) {
    uint8_t payload[512] = {0};
    size_t n = 0;
    uint8_t value[64] = {0};
    const pv_type_node int_type[] = {{N_INT, 0}};
    const pv_type_node bool_type[] = {{N_BOOL, 0}};
    const pv_type_node name_type[] = {{N_NAME, 0}};
    const pv_type_node object_type[] = {{N_OBJECT, 0}};
    const pv_type_node weak_type[] = {{N_WEAK, 0}};
    const pv_type_node enum_type[] = {{N_ENUM, 2}, {N_ESTATE, 0}, {N_BYTE, 0}};
    const pv_type_node plain_byte_type[] = {{N_BYTE, 0}};
    const pv_type_node backed_byte_type[] = {{N_BYTE, 1}, {N_ESTATE, 0}};
    const pv_type_node soft_type[] = {{N_SOFT, 0}};
    const pv_type_node str_type[] = {{N_STR, 0}};
    const pv_type_node utf8_type[] = {{N_UTF8, 0}};
    const pv_type_node ansi_type[] = {{N_ANSI, 0}};
    const pv_type_node interface_type[] = {{N_INTERFACE, 0}};
    const pv_type_node soft_class_type[] = {{N_SOFTCLASS, 0}};

    size_t v = pv_word(value, 0, 42U);
    n = pv_tag(payload, n, N_COUNT, int_type, 1, 0, value, v);

    n = pv_tag(payload, n, N_ENABLED, bool_type, 1, 0x10U, NULL, 0);

    v = pv_word(value, 0, 1U);
    n = pv_tag(payload, n, N_OBJ, object_type, 1, 0, value, v);

    v = pv_name(value, 0, PV_NONE);
    n = pv_tag(payload, n, N_NAMEVAL, name_type, 1, 0, value, v);

    v = pv_word(value, 0, 0xFFFFFFFFU);
    n = pv_tag(payload, n, N_WEAKVAL, weak_type, 1, 0, value, v);

    v = pv_name(value, 0, N_RUNNING);
    n = pv_tag(payload, n, N_RUNNING, enum_type, 3, 0, value, v);

    value[0] = 0xFFU;
    n = pv_tag(payload, n, N_RAWB, plain_byte_type, 1, 0, value, 1U);

    v = pv_name(value, 0, N_RUNNING);
    n = pv_tag(payload, n, N_BACKED, backed_byte_type, 2, 0, value, v);

    v = pv_name(value, 0, N_PKG);
    v = pv_name(value, v, N_ASSETNAME);
    v = pv_compact(value, v, "Sub", 3U);
    n = pv_tag(payload, n, N_SOFTVAL, soft_type, 1, 0, value, v);

    v = pv_fstring_ansi(value, 0, "Hi");
    n = pv_tag(payload, n, N_STRVAL, str_type, 1, 0, value, v);

    v = pv_compact(value, 0, "Hi", 2U);
    n = pv_tag(payload, n, N_UTF8VAL, utf8_type, 1, 0, value, v);

    const char ansi_bytes[2] = {(char)0xFF, '\0'};
    v = pv_compact(value, 0, ansi_bytes, 2U);
    n = pv_tag(payload, n, N_ANSIVAL, ansi_type, 1, 0, value, v);

    v = pv_word(value, 0, 0xFFFFFFFFU);
    n = pv_tag(payload, n, N_IFACEVAL, interface_type, 1, 0, value, v);

    v = pv_name(value, 0, N_PKG);
    v = pv_name(value, v, N_ASSETNAME);
    v = pv_compact(value, v, "Sub", 3U);
    n = pv_tag(payload, n, N_SOFTCLASSVAL, soft_class_type, 1, 0, value, v);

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
    CHECK(lu_property_value_node_count(decoded) == 1U);
    lu_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.struct_size == sizeof(info) && info.kind == LU_VALUE_INT32 &&
          info.numeric.kind == LU_NUMERIC_INT32 && info.numeric.value.i32 == 42);
    CHECK(info.has_property_name == 1U && info.property_name.index == (int32_t)N_COUNT &&
          info.value_offset == 0U && info.value_size == 4U);
    lu_string text = {0};
    CHECK(lu_property_value_get_property_name(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "Count"));
    CHECK(lu_property_value_get_type_name(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "IntProperty"));
    lu_value_wire_view wire = {0};
    CHECK(lu_property_value_get_wire(decoded, 0U, &wire, NULL) == LU_OK && wire.size == 4U &&
          wire.data != NULL && wire.swapped == 0U);
    lu_fstring_value* wrong = NULL;
    CHECK(lu_property_value_get_fstring(decoded, 0U, &wrong, NULL) ==
              LU_ERROR_UNSUPPORTED_OPERATION &&
          wrong == NULL);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 1U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_BOOL && info.boolean == 1U && info.value_size == 0U);
    CHECK(lu_property_value_get_wire(decoded, 0U, &wire, NULL) == LU_OK && wire.size == 0U &&
          wire.data == NULL);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 2U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_OBJECT_REF && info.has_package_index == 1U &&
          info.package_index == 1);
    CHECK(lu_property_value_get_reference_path(decoded, 0U, &text, NULL) == LU_OK &&
          text.length > 0U);
    lu_string_release(&text);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 3U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_NAME && info.has_name_ref == 1U && info.name_ref.index == 0);
    CHECK(lu_property_value_get_name_text(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "None"));
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 4U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_WEAK_OBJECT_REF && info.package_index == -1);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 5U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_ENUM && info.has_name_ref == 1U &&
          info.name_ref.index == (int32_t)N_RUNNING);
    CHECK(lu_property_value_get_name_text(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "Running"));
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 6U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_UINT8 && info.byte_value == 0xFFU);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 7U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_ENUM && info.name_ref.index == (int32_t)N_RUNNING);
    CHECK(lu_property_value_get_type_name(decoded, 0U, &text, NULL) == LU_OK && text.data != NULL &&
          strstr(text.data, "ByteProperty") != NULL);
    lu_string_release(&text);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 8U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_SOFT_OBJECT_REF && info.table_index == -1 &&
          info.has_soft_path_names == 1U && info.soft_package_name.index == (int32_t)N_PKG &&
          info.soft_asset_name.index == (int32_t)N_ASSETNAME);
    CHECK(lu_property_value_get_reference_path(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "Pkg.AssetName:Sub"));
    CHECK(lu_property_value_get_sub_path(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "Sub"));
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 9U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_FSTRING && info.string_form == LU_VALUE_STRING_FORM_ANSI &&
          info.string_units == 2U && info.payload_size == 3U && info.value_size == 7U);
    lu_fstring_value* string_value = NULL;
    CHECK(lu_property_value_get_fstring(decoded, 0U, &string_value, NULL) == LU_OK &&
          string_value != NULL);
    lu_fstring_view view = {0};
    CHECK(lu_fstring_get_view(string_value, &view, NULL) == LU_OK && view.form == LU_FSTRING_ANSI &&
          view.units == 2U && view.ansi != NULL && memcmp(view.ansi, "Hi", 2U) == 0);
    lu_fstring_release(string_value);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 10U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_UTF8_STRING && info.string_form == LU_VALUE_STRING_FORM_UTF8 &&
          info.string_units == 2U && info.payload_size == 2U && info.value_size == 6U);
    lu_value_wire_view utf8_wire = {0};
    CHECK(lu_property_value_get_wire(decoded, 0U, &utf8_wire, NULL) == LU_OK &&
          utf8_wire.size == 6U && utf8_wire.data[4] == 'H' && utf8_wire.data[5] == 'i');
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 11U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_ANSI_STRING &&
          info.string_form == LU_VALUE_STRING_FORM_ANSI_COMPACT && info.string_units == 2U &&
          info.payload_size == 2U);
    CHECK(lu_property_value_get_wire(decoded, 0U, &wire, NULL) == LU_OK && wire.size == 6U &&
          wire.data != NULL && wire.data[4] == 0xFFU && wire.data[5] == 0x00U);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 12U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_INTERFACE_REF && info.has_package_index == 1U &&
          info.package_index == -1);
    lu_property_value_release(decoded);

    CHECK(pv_child(&fixture, 13U, &decoded) == LU_OK && decoded != NULL);
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_SOFT_CLASS_REF && info.table_index == -1 &&
          info.has_soft_path_names == 1U);
    lu_property_value_release(decoded);

    lu_property_value* unchanged = NULL;
    CHECK(lu_package_decode_property_value(fixture.package, &fixture.range, 14U, &unchanged,
                                           NULL) == LU_ERROR_INVALID_ARGUMENT &&
          unchanged == NULL);
    CHECK(lu_package_decode_property_value(NULL, &fixture.range, 0U, &unchanged, NULL) ==
              LU_ERROR_INVALID_ARGUMENT &&
          unchanged == NULL);
    pv_release(&fixture);
}

static void test_export_discovery_value(void) {
    uint8_t stream[64] = {0};
    size_t n = 0;
    uint8_t value[4] = {0};
    const pv_type_node int_type[] = {{N_INT, 0}};
    const size_t size = pv_word(value, 0, 99U);
    n = pv_tag(stream, n, N_COUNT, int_type, 1, 0, value, size);
    n = pv_terminator(stream, n);
    pv_package fixture =
        pv_make_framed_package(GNames, sizeof(GNames) / sizeof(GNames[0]), stream, n);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }
    lu_property_value* decoded = NULL;
    CHECK(lu_package_decode_export_property_value(fixture.package, 0U, 0U, &decoded, NULL) ==
              LU_OK &&
          decoded != NULL);
    lu_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK);
    CHECK(info.kind == LU_VALUE_INT32 && info.numeric.value.i32 == 99 && info.modern_tag == 1U);
    lu_property_value_release(decoded);
    lu_property_value* unchanged = NULL;
    CHECK(lu_package_decode_export_property_value(fixture.package, 1U, 0U, &unchanged, NULL) !=
              LU_OK &&
          unchanged == NULL);
    pv_release(&fixture);
}

static void test_byte_enum_value_forms(void) {
    uint8_t payload[512] = {0};
    size_t n = 0U;
    uint8_t value[16] = {0};
    const pv_type_node plain_byte_type[] = {{N_BYTE, 0}};
    const pv_type_node backed_byte_type[] = {{N_BYTE, 1}, {N_ESTATE, 0}};
    const pv_type_node enum_type[] = {{N_ENUM, 2}, {N_ESTATE, 0}, {N_BYTE, 0}};

    memset(value, 0, sizeof(value));
    value[0] = 0x7FU;
    n = pv_tag(payload, n, N_RAWB, plain_byte_type, 1U, 0U, value, 1U);

    value[1] = 0U;
    n = pv_tag(payload, n, N_RAWB, plain_byte_type, 1U, 0U, value, 2U);

    size_t encoded = pv_name(value, 0U, N_RUNNING);
    n = pv_tag(payload, n, N_BACKED, backed_byte_type, 2U, 0U, value, encoded);

    memset(value, 0, sizeof(value));
    n = pv_tag(payload, n, N_BACKED, backed_byte_type, 2U, 0U, value, 7U);
    n = pv_tag(payload, n, N_BACKED, backed_byte_type, 2U, 0U, value, 9U);

    encoded = pv_name(value, 0U, N_RUNNING);
    n = pv_tag(payload, n, N_RUNNING, enum_type, 3U, 0U, value, encoded);

    memset(value, 0, sizeof(value));
    n = pv_tag(payload, n, N_RUNNING, enum_type, 3U, 0U, value, 7U);
    n = pv_tag(payload, n, N_RUNNING, enum_type, 3U, 0U, value, 9U);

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
    lu_value_node_info info;
    lu_string text = {0};
    lu_value_wire_view wire = {0};

    CHECK(pv_child(&fixture, 0U, &decoded) == LU_OK && decoded != NULL);
    memset(&info, 0, sizeof(info));
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK &&
          info.kind == LU_VALUE_UINT8 && info.byte_value == 0x7FU && info.value_size == 1U);
    CHECK(lu_property_value_get_type_name(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "ByteProperty"));
    CHECK(lu_property_value_get_wire(decoded, 0U, &wire, NULL) == LU_OK && wire.size == 1U &&
          wire.data[0] == 0x7FU);
    lu_property_value_release(decoded);

    decoded = NULL;
    CHECK(pv_child(&fixture, 1U, &decoded) == LU_ERROR_MALFORMED_PROPERTY && decoded == NULL);

    CHECK(pv_child(&fixture, 2U, &decoded) == LU_OK && decoded != NULL);
    memset(&info, 0, sizeof(info));
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK &&
          info.kind == LU_VALUE_ENUM && info.has_name_ref &&
          info.name_ref.index == (int32_t)N_RUNNING && info.value_size == 8U);
    CHECK(lu_property_value_get_type_name(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "ByteProperty(EState)"));
    CHECK(lu_property_value_get_name_text(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "Running"));
    CHECK(lu_property_value_get_wire(decoded, 0U, &wire, NULL) == LU_OK && wire.size == 8U);
    lu_property_value_release(decoded);

    decoded = NULL;
    CHECK(pv_child(&fixture, 3U, &decoded) == LU_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    decoded = NULL;
    CHECK(pv_child(&fixture, 4U, &decoded) == LU_ERROR_MALFORMED_PROPERTY && decoded == NULL);

    CHECK(pv_child(&fixture, 5U, &decoded) == LU_OK && decoded != NULL);
    memset(&info, 0, sizeof(info));
    CHECK(lu_property_value_get_node(decoded, 0U, &info, NULL) == LU_OK &&
          info.kind == LU_VALUE_ENUM && info.has_name_ref &&
          info.name_ref.index == (int32_t)N_RUNNING && info.value_size == 8U);
    CHECK(lu_property_value_get_type_name(decoded, 0U, &text, NULL) == LU_OK &&
          pv_text_equals(&text, "EnumProperty(EState,ByteProperty)"));
    lu_property_value_release(decoded);

    decoded = NULL;
    CHECK(pv_child(&fixture, 6U, &decoded) == LU_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    decoded = NULL;
    CHECK(pv_child(&fixture, 7U, &decoded) == LU_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_scalar_and_reference_values();
    test_byte_enum_value_forms();
    test_export_discovery_value();
    return GFailures == 0 ? 0 : 1;
}
