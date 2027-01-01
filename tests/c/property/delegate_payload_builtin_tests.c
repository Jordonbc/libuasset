// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/values.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int GFailures;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                        \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_FUNC,
    N_SUFFIX,
    N_VALUE,
    N_FIELD,
    N_OTHER,
    N_INT_FIELD,
    N_STR_FIELD,
    N_INT_TYPE,
    N_STR_TYPE,
    N_ARRAY_TYPE
};

static const char* const GNames[] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "Func",
                                     "Func[bHasPayload]",
                                     "Value",
                                     "Field",
                                     "Other",
                                     "IntField",
                                     "StrField",
                                     "IntProperty",
                                     "StrProperty",
                                     "ArrayProperty"};

static void word(uint8_t* out, size_t* at, uint32_t value) {
    for (unsigned int i = 0; i < 4U; ++i)
        out[(*at)++] = (uint8_t)(value >> (8U * i));
}
static void append_name(uint8_t* out, size_t* at, uint32_t index) {
    word(out, at, index);
    word(out, at, 0U);
}
static void fstring(uint8_t* out, size_t* at, const char* text) {
    const size_t length = strlen(text);
    word(out, at, (uint32_t)(length + 1U));
    memcpy(out + *at, text, length + 1U);
    *at += length + 1U;
}

static uasset_package* make_package(int32_t fortnite) {
    uasset_package* package = uasset_package_create(NULL);
    if (package == NULL)
        return NULL;
    const uasset_custom_version_key key = {0x601d1886U, 0xac644f84U, 0xaa16d3deU, 0x0deac7d6U};
    CHECK(uasset_package_declare_custom_version(package, key, fortnite, NULL) == UASSET_OK);
    uint32_t index = 0;
    for (size_t i = 0; i < sizeof(GNames) / sizeof(GNames[0]); ++i)
        CHECK(uasset_package_add_name(package, GNames[i], &index, NULL) == UASSET_OK);
    uasset_import_info imp;
    memset(&imp, 0, sizeof(imp));
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(package, &imp, &index, NULL) == UASSET_OK);
    return package;
}

static void build_int_str_payload(uint8_t* out, size_t* at,
                                  const uasset_delegate_payload_field_desc* desc) {
    word(out, at, 2U);
    append_name(out, at, desc[0].field_name.index);
    append_name(out, at, desc[0].property_type_name.index);
    append_name(out, at, desc[0].extended_type_name.index);
    word(out, at, 0U);
    append_name(out, at, desc[1].field_name.index);
    append_name(out, at, desc[1].property_type_name.index);
    append_name(out, at, desc[1].extended_type_name.index);
    word(out, at, 0U);
    word(out, at, 42U);
    fstring(out, at, "Hi");
}

static void test_payload_public_apis(void) {
    uasset_package* package = make_package(263);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    uasset_delegate_payload_field_desc fields[2];
    memset(fields, 0, sizeof(fields));
    for (size_t i = 0; i < 2U; ++i) {
        fields[i].struct_size = sizeof(fields[i]);
        fields[i].extended_type_name.index = N_NONE;
    }
    fields[0].field_name.index = N_INT_FIELD;
    fields[0].property_type_name.index = N_INT_TYPE;
    fields[1].field_name.index = N_STR_FIELD;
    fields[1].property_type_name.index = N_STR_TYPE;

    uint8_t int_wire[4] = {42U, 0U, 0U, 0U};
    uint8_t str_wire[7];
    size_t str_at = 0U;
    fstring(str_wire, &str_at, "Hi");
    const uint8_t* value_wires[2] = {int_wire, str_wire};
    const size_t value_sizes[2] = {sizeof(int_wire), str_at};
    uasset_delegate_payload_encode_desc spec;
    memset(&spec, 0, sizeof(spec));
    spec.struct_size = sizeof(spec);
    spec.fields = fields;
    spec.field_count = 2U;
    spec.value_wires = value_wires;
    spec.value_sizes = value_sizes;

    uint8_t* encoded = NULL;
    size_t encoded_size = 0U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uasset_status encoded_status =
        uasset_package_encode_delegate_payload(package, &spec, &encoded, &encoded_size, &error);
    if (encoded_status != UASSET_OK)
        fprintf(stderr, "encode payload: %s\n", error.message);
    CHECK(encoded_status == UASSET_OK && encoded != NULL);
    uint8_t expected[128];
    memset(expected, 0, sizeof(expected));
    size_t expected_size = 0U;
    build_int_str_payload(expected, &expected_size, fields);
    CHECK(encoded_size == expected_size && memcmp(encoded, expected, expected_size) == 0);

    uasset_property_value* tree = NULL;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_delegate_payload(package, encoded, encoded_size, &tree, &consumed,
                                                 &error) == UASSET_OK &&
          tree != NULL && consumed == encoded_size);
    if (tree != NULL) {
        uint32_t int_node = UASSET_VALUE_NO_INDEX;
        uint32_t str_node = UASSET_VALUE_NO_INDEX;
        for (uint32_t i = 0; i < uasset_property_value_node_count(tree); ++i) {
            uasset_string name = {0};
            if (uasset_property_value_get_property_name(tree, i, &name, NULL) != UASSET_OK)
                continue;
            if (name.length == 8U && memcmp(name.data, "IntField", 8U) == 0)
                int_node = i;
            if (name.length == 8U && memcmp(name.data, "StrField", 8U) == 0)
                str_node = i;
            uasset_string_release(&name);
        }
        uasset_value_node_info info;
        memset(&info, 0, sizeof(info));
        CHECK(int_node != UASSET_VALUE_NO_INDEX &&
              uasset_property_value_get_node(tree, int_node, &info, NULL) == UASSET_OK &&
              info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == 42);
        CHECK(str_node != UASSET_VALUE_NO_INDEX);
        uasset_string text = {0};
        CHECK(str_node != UASSET_VALUE_NO_INDEX &&
              uasset_property_value_get_string(tree, str_node, &text, NULL) == UASSET_OK &&
              text.length == 2U && memcmp(text.data, "Hi", 2U) == 0);
        uasset_string_release(&text);
        uasset_property_value_release(tree);
    }

    /* Use the encoded payload in a v263 delegate record with hook-free decode. */
    uasset_script_delegate_spec delegate;
    memset(&delegate, 0, sizeof(delegate));
    delegate.struct_size = sizeof(delegate);
    delegate.package_index = -1;
    delegate.function_name.index = N_SUFFIX;
    delegate.function_name.number = 0U;
    delegate.has_function_name = 1U;
    delegate.payload_present = 1U;
    delegate.payload = encoded;
    delegate.payload_size = encoded_size;
    uint8_t* record = NULL;
    size_t record_size = 0U;
    CHECK(uasset_package_encode_script_delegate(package, &delegate, &record, &record_size,
                                                &error) == UASSET_OK &&
          record != NULL);
    uasset_script_delegate_value value;
    memset(&value, 0, sizeof(value));
    size_t used = 0U;
    CHECK(uasset_package_decode_script_delegate(package, record, record_size, NULL, &value, &used,
                                                &error) == UASSET_OK &&
          used == record_size && value.has_payload == 1U && value.compact_payload_suffix == 1U &&
          value.payload_size == encoded_size);
    uasset_script_delegate_value_release(&value);

    /* Malformed payload fails without silent skip and leaves output unchanged. */
    uint8_t bad[4] = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
    uasset_property_value* sentinel = (uasset_property_value*)(uintptr_t)1U;
    CHECK(uasset_package_decode_delegate_payload(package, bad, sizeof(bad), &sentinel, &consumed,
                                                 &error) != UASSET_OK &&
          sentinel == (uasset_property_value*)(uintptr_t)1U);

    uasset_buffer_release(record);
    uasset_buffer_release(encoded);
    uasset_package_release(package);
}

static void test_named_format_hook_free_c(void) {
    uasset_package* package = make_package(263);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    uint8_t wire[256];
    memset(wire, 0, sizeof(wire));
    size_t at = 0U;
    word(wire, &at, 0U);
    wire[at++] = 1U; /* NamedFormat */
    word(wire, &at, 0U);
    wire[at++] = 0U; /* Base */
    fstring(wire, &at, "");
    fstring(wire, &at, "");
    fstring(wire, &at, "Fmt");
    fstring(wire, &at, ""); /* Base DevNotes (Fortnite >= 260) */
    word(wire, &at, 2U);
    fstring(wire, &at, "b");
    wire[at++] = 0U;
    word(wire, &at, 2U);
    word(wire, &at, 0U);
    fstring(wire, &at, "A");
    wire[at++] = 0U;
    word(wire, &at, 1U);
    word(wire, &at, 0U);
    uasset_property_value* decoded = NULL;
    size_t consumed = 0U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    const uasset_status status =
        uasset_package_decode_ftext_value(package, wire, at, NULL, &decoded, &consumed, &error);
    if (status != UASSET_OK)
        fprintf(stderr, "named format C decode: %s\n", error.message);
    CHECK(status == UASSET_OK && decoded != NULL && consumed == at);
    if (decoded != NULL)
        uasset_property_value_release(decoded);
    uasset_package_release(package);
}

int main(void) {
    test_payload_public_apis();
    test_named_format_hook_free_c();
    return GFailures == 0 ? 0 : 1;
}
