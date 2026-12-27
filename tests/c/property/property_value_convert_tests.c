// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/value_convert.h>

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

enum convert_name {
    N_INT8 = PV_FIRST,
    N_INT64,
    N_INT,
    N_UINT32,
    N_DOUBLE,
    N_STR,
    N_UTF8,
    N_ANSI,
    N_TEXT,
    N_NAME,
    N_ARRAY,
    N_MAP,
    N_STRUCT,
    N_VEC3F,
    N_VEC,
    N_BYTE,
    N_ENUM,
    N_ESTATE,
    N_BOOL,
    N_V_INT,
    N_V_INT64,
    N_V_UINT,
    N_V_DOUBLE,
    N_V_UTF8,
    N_V_STR,
    N_V_ANSI,
    N_V_TEXT,
    N_V_NAME,
    N_V_ARRAY,
    N_V_MAP,
    N_V_STRUCT,
    N_V_STRUCT_NAN,
    N_V_BYTE,
    N_V_ENUM_FAIL,
    N_V_INVALID_DESC,
    N_NS,
    N_KEY,
    N_SOURCE,
    N_NOTES,
    N_GUIDNAME
};

static const char* const GNames[] = {"Int8Property",
                                     "Int64Property",
                                     "IntProperty",
                                     "UInt32Property",
                                     "DoubleProperty",
                                     "StrProperty",
                                     "Utf8StrProperty",
                                     "AnsiStrProperty",
                                     "TextProperty",
                                     "NameProperty",
                                     "ArrayProperty",
                                     "MapProperty",
                                     "StructProperty",
                                     "Vector3f",
                                     "Vector",
                                     "ByteProperty",
                                     "EnumProperty",
                                     "EState",
                                     "BoolProperty",
                                     "VInt",
                                     "VInt64",
                                     "VUint",
                                     "VDouble",
                                     "VUtf8",
                                     "VStr",
                                     "VAnsi",
                                     "VText",
                                     "VName",
                                     "VArray",
                                     "VMap",
                                     "VStruct",
                                     "VStructNaN",
                                     "VByte",
                                     "VEnumFail",
                                     "VInvalidDesc",
                                     "Namespace",
                                     "Key",
                                     "SourceString",
                                     "DevNotes",
                                     "TypeGuid"};

static uasset_value_type_desc leaf(const char* name) {
    uasset_value_type_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

static uasset_value_type_desc
with_children(const char* name, const uasset_value_type_desc* children, uint32_t count) {
    uasset_value_type_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    descriptor.children = children;
    descriptor.child_count = count;
    return descriptor;
}

static void node_at(const uasset_property_value* value, uint32_t index,
                    uasset_value_node_info* out) {
    memset(out, 0, sizeof(*out));
    CHECK(uasset_property_value_get_node(value, index, out, NULL) == UASSET_OK);
}

static uint32_t child_at(const uasset_property_value* value, uasset_value_node_info parent,
                         uint32_t ordinal) {
    uint32_t child = parent.first_child;
    while (ordinal != 0U && child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info;
        node_at(value, child, &info);
        child = info.next_sibling;
        --ordinal;
    }
    return child;
}

static void check_string(const uasset_property_value* value, const char* expected) {
    uasset_string text = {0};
    CHECK(uasset_property_value_get_string(value, 0U, &text, NULL) == UASSET_OK);
    CHECK(text.data != NULL && text.length == strlen(expected) &&
          memcmp(text.data, expected, text.length) == 0);
    uasset_string_release(&text);
}

static void check_warning_count(const uasset_property_value* value, uint32_t minimum) {
    CHECK(uasset_property_value_diagnostic_count(value) >= minimum);
    if (minimum == 0U)
        return;
    uasset_severity severity = UASSET_SEVERITY_INFO;
    uasset_string message = {0};
    CHECK(uasset_property_value_get_diagnostic(value, 0U, &severity, &message, NULL) == UASSET_OK);
    CHECK(severity == UASSET_SEVERITY_WARNING && message.length > 0U);
    uasset_string_release(&message);
}

static void test_numeric_and_string_conversions(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node int8_type[] = {{N_INT8, 0U}};
    const pv_type_node int64_type[] = {{N_INT64, 0U}};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    const pv_type_node uint32_type[] = {{N_UINT32, 0U}};
    const pv_type_node double_type[] = {{N_DOUBLE, 0U}};
    const pv_type_node str_type[] = {{N_STR, 0U}};
    const pv_type_node utf8_type[] = {{N_UTF8, 0U}};
    const pv_type_node ansi_type[] = {{N_ANSI, 0U}};
    const pv_type_node text_type[] = {{N_TEXT, 0U}};
    const pv_type_node array8_type[] = {{N_ARRAY, 1U}, {N_INT8, 0U}};
    const pv_type_node map_type[] = {{N_MAP, 2U}, {N_INT8, 0U}, {N_BOOL, 0U}};

    value[0] = 7U;
    n = pv_tag(payload, n, N_V_INT, int8_type, 1U, 0U, value, 1U);
    (void)pv_u64(value, 0U, 300U);
    n = pv_tag(payload, n, N_V_INT64, int64_type, 1U, 0U, value, 8U);
    (void)pv_word(value, 0U, 0xFFFFFFFEU);
    n = pv_tag(payload, n, N_V_INT, int_type, 1U, 0U, value, 4U);
    (void)pv_double(value, 0U, 3.75);
    n = pv_tag(payload, n, N_V_DOUBLE, double_type, 1U, 0U, value, 8U);
    {
        const size_t v = pv_double(value, 0U, 9.5);
        n = pv_tag(payload, n, N_V_DOUBLE, double_type, 1U, 0U, value, v);
    }
    {
        const size_t v = pv_compact(value, 0U, "Hi", 2U);
        n = pv_tag(payload, n, N_V_UTF8, utf8_type, 1U, 0U, value, v);
    }
    {
        const size_t v = pv_fstring_ansi(value, 0U, "Hi");
        n = pv_tag(payload, n, N_V_STR, str_type, 1U, 0U, value, v);
    }
    {
        const char ansi_raw[2] = {'H', (char)0xFF};
        const size_t v = pv_compact(value, 0U, ansi_raw, 2U);
        n = pv_tag(payload, n, N_V_ANSI, ansi_type, 1U, 0U, value, v);
    }
    {
        uint8_t text[64] = {0};
        size_t tv = 0U;
        tv = pv_word(text, tv, 0U);           /* Flags */
        text[tv++] = 0U;                      /* History Base */
        tv = pv_fstring_ansi(text, tv, "");   /* Namespace */
        tv = pv_fstring_ansi(text, tv, "");   /* Key */
        tv = pv_fstring_ansi(text, tv, "Hi"); /* SourceString */
        tv = pv_fstring_ansi(text, tv, "");   /* DevNotes */
        n = pv_tag(payload, n, N_V_TEXT, text_type, 1U, 0U, text, tv);
    }
    {
        size_t v = pv_word(value, 0U, 2U);
        value[4] = 1U;
        value[5] = 2U;
        n = pv_tag(payload, n, N_V_ARRAY, array8_type, 2U, 0U, value, v + 2U);
    }
    {
        size_t v = pv_word(value, 0U, 0U); /* KeysToRemove count 0 */
        v = pv_word(value, v, 1U);         /* Entries count 1 */
        v = pv_word(value, v, 5U);         /* key int8 missing? */
        /* Key is Int8: patch layout: 1 byte key after counts. */
        value[8] = 5U;
        value[9] = 1U;
        n = pv_tag(payload, n, N_V_MAP, map_type, 3U, 0U, value, 10U);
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

    uasset_value_type_desc dest = leaf("Int64Property");
    uasset_property_value* decoded = NULL;
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 0U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_INT64 && info.numeric.value.i64 == 7);
        CHECK((info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U && info.value_size == 1U);
        uasset_string type = {0};
        CHECK(uasset_property_value_get_type_name(decoded, 0U, &type, NULL) == UASSET_OK &&
              pv_text_equals(&type, "Int64Property"));
        check_warning_count(decoded, 0U);
        uasset_value_wire_view wire = {0};
        CHECK(uasset_property_value_get_wire(decoded, 0U, &wire, NULL) == UASSET_OK &&
              wire.size == 1U && wire.data != NULL && wire.data[0] == 7U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("Int8Property");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 1U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_INT8 && info.numeric.value.i8 == 44);
        check_warning_count(decoded, 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("UInt32Property");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 2U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_UINT32 && info.numeric.value.u32 == 0xFFFFFFFEU);
        check_warning_count(decoded, 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("IntProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 3U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 3);
        check_warning_count(decoded, 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("StrProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 5U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_FSTRING && info.value_size == 6U &&
              (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
        check_string(decoded, "Hi");
        uasset_fstring_value* raw = NULL;
        CHECK(uasset_property_value_get_fstring(decoded, 0U, &raw, NULL) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              raw == NULL);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("NameProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 6U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_NAME && info.has_name_ref == 0U &&
              (info.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
        uasset_string text = {0};
        CHECK(uasset_property_value_get_name_text(decoded, 0U, &text, NULL) == UASSET_OK &&
              pv_text_equals(&text, "Hi"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("AnsiStrProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 6U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_ANSI_STRING &&
              info.string_form == UASSET_VALUE_STRING_FORM_ANSI_COMPACT);
        check_string(decoded, "Hi");
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("StrProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 7U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_FSTRING &&
              info.string_form == UASSET_VALUE_STRING_FORM_ANSI);
        uasset_string text = {0};
        CHECK(uasset_property_value_get_string(decoded, 0U, &text, NULL) == UASSET_OK &&
              text.length == 2U && text.data[0] == 'H' && (unsigned char)text.data[1] == 0xFFU);
        uasset_string_release(&text);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    dest = leaf("StrProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 8U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        check_string(decoded, "Hi");
        uasset_property_value_release(decoded);
        decoded = NULL;
    }

    {
        const uasset_value_type_desc array_children[1] = {leaf("Int64Property")};
        dest = with_children("ArrayProperty", array_children, 1U);
        CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 9U, &dest,
                                                      &decoded, NULL) == UASSET_OK &&
              decoded != NULL);
        if (decoded != NULL) {
            uasset_value_node_info root;
            node_at(decoded, 0U, &root);
            CHECK(root.kind == UASSET_VALUE_ARRAY && root.child_count == 2U &&
                  (root.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
            uasset_value_node_info element;
            node_at(decoded, child_at(decoded, root, 0U), &element);
            CHECK(element.kind == UASSET_VALUE_INT64 && element.numeric.value.i64 == 1);
            node_at(decoded, child_at(decoded, root, 1U), &element);
            CHECK(element.kind == UASSET_VALUE_INT64 && element.numeric.value.i64 == 2);
            uasset_string type = {0};
            CHECK(uasset_property_value_get_type_name(decoded, 0U, &type, NULL) == UASSET_OK &&
                  pv_text_equals(&type, "ArrayProperty(Int64Property)"));
            uasset_property_value_release(decoded);
            decoded = NULL;
        }
    }

    {
        const uasset_value_type_desc map_children[2] = {leaf("Int64Property"),
                                                        leaf("BoolProperty")};
        dest = with_children("MapProperty", map_children, 2U);
        CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 10U, &dest,
                                                      &decoded, NULL) == UASSET_OK &&
              decoded != NULL);
        if (decoded != NULL) {
            uasset_value_node_info root;
            node_at(decoded, 0U, &root);
            CHECK(root.kind == UASSET_VALUE_MAP && root.child_count == 1U);
            uasset_value_node_info pair;
            node_at(decoded, child_at(decoded, root, 0U), &pair);
            uasset_value_node_info key;
            node_at(decoded, child_at(decoded, pair, 0U), &key);
            CHECK(key.kind == UASSET_VALUE_INT64 && key.numeric.value.i64 == 5);
            uasset_value_node_info map_value;
            node_at(decoded, child_at(decoded, pair, 1U), &map_value);
            CHECK(map_value.kind == UASSET_VALUE_BOOL && map_value.boolean == 1U);
            uasset_property_value_release(decoded);
            decoded = NULL;
        }
    }

    {
        const uasset_value_type_desc enum_children[2] = {leaf("EState"), leaf("ByteProperty")};
        dest = with_children("EnumProperty", enum_children, 2U);
        uasset_property_value* unchanged = NULL;
        CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 2U, &dest,
                                                      &unchanged,
                                                      NULL) == UASSET_ERROR_SCHEMA_UNRESOLVED &&
              unchanged == NULL);
    }

    {
        uasset_value_type_desc bad = leaf("IntProperty");
        bad.struct_size = 1U;
        uasset_property_value* unchanged = NULL;
        CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 0U, &bad,
                                                      &unchanged,
                                                      NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
              unchanged == NULL);
        bad = leaf(NULL);
        CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 0U, &bad,
                                                      &unchanged,
                                                      NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
              unchanged == NULL);
    }
    pv_release(&fixture);
}

static void test_struct_variant_conversion(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node struct3f_type[] = {{N_STRUCT, 1U}, {N_VEC3F, 1U}, {PV_CORE, 0U}};
    const pv_type_node struct_type[] = {{N_STRUCT, 1U}, {N_VEC, 1U}, {PV_CORE, 0U}};
    value[0] = 0U;
    size_t v = 0U;
    v = pv_float(value, v, 1.5f);
    v = pv_float(value, v, 2.5f);
    v = pv_float(value, v, 3.5f);
    n = pv_tag(payload, n, N_V_STRUCT, struct3f_type, 3U, 0x08U, value, v);
    v = pv_float(value, 0U, NAN);
    v = pv_float(value, v, 0.0f);
    v = pv_float(value, v, 0.0f);
    n = pv_tag(payload, n, N_V_STRUCT_NAN, struct3f_type, 3U, 0x08U, value, v);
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
    const uasset_value_type_desc dest_children[2] = {leaf("Vector"), leaf("/Script/CoreUObject")};
    const uasset_value_type_desc dest = with_children("StructProperty", dest_children, 2U);
    uasset_property_value* decoded = NULL;
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 0U, &dest,
                                                  &decoded, NULL) == UASSET_OK &&
          decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info root;
        node_at(decoded, 0U, &root);
        CHECK(root.kind == UASSET_VALUE_STRUCT && root.value_size == 12U &&
              (root.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
        uasset_value_node_info component;
        node_at(decoded, child_at(decoded, root, 0U), &component);
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 1.5);
        node_at(decoded, child_at(decoded, root, 1U), &component);
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 2.5);
        node_at(decoded, child_at(decoded, root, 2U), &component);
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 3.5);
        uasset_string type = {0};
        CHECK(uasset_property_value_get_type_name(decoded, 0U, &type, NULL) == UASSET_OK &&
              strstr(type.data, "StructProperty(Vector") != NULL);
        uasset_string_release(&type);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    uasset_property_value* unchanged = NULL;
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 1U, &dest,
                                                  &unchanged,
                                                  NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
          unchanged == NULL);
    const uasset_value_type_desc narrow_children[2] = {leaf("Vector3f"),
                                                       leaf("/Script/CoreUObject")};
    const uasset_value_type_desc narrow = with_children("StructProperty", narrow_children, 2U);
    uint8_t narrow_payload[256] = {0};
    memset(value, 0, sizeof(value));
    const size_t nv = 24U;
    const pv_type_node double_struct_type[] = {{N_STRUCT, 1U}, {N_VEC, 1U}, {PV_CORE, 0U}};
    size_t nn = pv_tag(narrow_payload, 0U, N_V_STRUCT, double_struct_type, 3U, 0x08U, value, nv);
    nn = pv_terminator(narrow_payload, nn);
    const size_t narrow_length = nn;
    narrow_payload[nn++] = 0xE5U;
    pv_package narrow_fixture = pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]),
                                                narrow_payload, nn, narrow_length);
    CHECK(narrow_fixture.package != NULL);
    if (narrow_fixture.package != NULL) {
        CHECK(uasset_package_decode_property_value_as(narrow_fixture.package, &narrow_fixture.range,
                                                      0U, &narrow, &unchanged,
                                                      NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION &&
              unchanged == NULL);
        pv_release(&narrow_fixture);
    }
    /* GUID-identified struct type tree still converts between precision variants. */
    {
        uint8_t guid_payload[256] = {0};
        const pv_type_node guid_struct_type[] = {
            {N_STRUCT, 2U}, {N_VEC3F, 1U}, {PV_CORE, 0U}, {N_GUIDNAME, 0U}};
        uint8_t float_bytes[12] = {0};
        size_t fv = 0U;
        fv = pv_float(float_bytes, fv, 4.0f);
        fv = pv_float(float_bytes, fv, 5.0f);
        fv = pv_float(float_bytes, fv, 6.0f);
        size_t gn =
            pv_tag(guid_payload, 0U, N_V_STRUCT, guid_struct_type, 4U, 0x08U, float_bytes, fv);
        gn = pv_terminator(guid_payload, gn);
        const size_t guid_length = gn;
        guid_payload[gn++] = 0xE5U;
        pv_package guid_fixture = pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]),
                                                  guid_payload, gn, guid_length);
        CHECK(guid_fixture.package != NULL);
        if (guid_fixture.package != NULL) {
            const uasset_value_type_desc owner_desc = leaf("/Script/CoreUObject");
            const uasset_value_type_desc vector_desc = with_children("Vector", &owner_desc, 1U);
            const uasset_value_type_desc guid_dest_children[2] = {vector_desc, leaf("TypeGuid")};
            const uasset_value_type_desc guid_dest =
                with_children("StructProperty", guid_dest_children, 2U);
            uasset_property_value* guid_value = NULL;
            CHECK(uasset_package_decode_property_value_as(guid_fixture.package, &guid_fixture.range,
                                                          0U, &guid_dest, &guid_value,
                                                          NULL) == UASSET_OK &&
                  guid_value != NULL);
            if (guid_value != NULL) {
                uasset_value_node_info root;
                node_at(guid_value, 0U, &root);
                CHECK(root.kind == UASSET_VALUE_STRUCT &&
                      (root.flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
                uasset_value_node_info component;
                node_at(guid_value, child_at(guid_value, root, 2U), &component);
                CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 6.0);
                uasset_value_struct_identity identity;
                memset(&identity, 0, sizeof(identity));
                CHECK(uasset_property_value_get_struct_identity(guid_value, 0U, &identity, NULL) ==
                          UASSET_OK &&
                      identity.has_type_tree_guid == 1U);
                uasset_property_value_release(guid_value);
            }
            pv_release(&guid_fixture);
        }
    }
    pv_release(&fixture);
}

static void test_conversion_diagnostics_and_unknown(void) {
    uint8_t payload[512] = {0};
    size_t n = 0U;
    uint8_t value[8] = {1U, 2U, 3U};
    const pv_type_node unknown_type[] = {{N_BYTE, 0U}};
    /* Unknown name index resolved from a new name appended below. */
    const pv_type_node real_unknown[] = {{N_V_INVALID_DESC, 0U}};
    n = pv_tag(payload, n, N_V_BYTE, real_unknown, 1U, 0U, value, 3U);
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
    (void)unknown_type;
    uasset_property_value* decoded = NULL;
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info;
        node_at(decoded, 0U, &info);
        CHECK(info.kind == UASSET_VALUE_UNKNOWN && info.value_size == 3U);
        check_warning_count(decoded, 1U);
        uasset_property_value_release(decoded);
    }
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_numeric_and_string_conversions();
    test_struct_variant_conversion();
    test_conversion_diagnostics_and_unknown();
    return GFailures == 0 ? 0 : 1;
}
