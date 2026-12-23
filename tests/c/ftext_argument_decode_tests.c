#include "support/property_value_fixture.h"

#include <libuasset/libuasset_ftext.h>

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

static size_t base_text(uint8_t* out, size_t pos, const char* ns, const char* key,
                        const char* source) {
    pos = pv_word(out, pos, 0U);
    out[pos++] = 0U;
    pos = pv_fstring_ansi(out, pos, ns);
    pos = pv_fstring_ansi(out, pos, key);
    return pv_fstring_ansi(out, pos, source);
}

static void test_public_ftext_abi(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;

    uint8_t value[256] = {0};
    size_t size = base_text(value, 0, "NS", "Key", "Hello");
    lu_property_value* decoded = NULL;
    size_t consumed = 0;
    lu_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    CHECK(lu_package_decode_ftext_value(package, value, size, &gates, &decoded, &consumed,
                                        NULL) == LU_OK && decoded != NULL && consumed == size);
    lu_property_value_release(decoded);
    decoded = NULL;

    gates.legacy_namespace_key = 3U; /* invalid gate */
    CHECK(lu_package_decode_ftext_value(package, value, size, &gates, &decoded, &consumed,
                                        NULL) == LU_ERROR_INVALID_ARGUMENT && decoded == NULL);
    gates.legacy_namespace_key = LU_FTEXT_GATE_AUTO;

    /* FFormatArgumentValue Gender type. */
    uint8_t argument_value[16] = {0};
    size_t av = 0;
    argument_value[av++] = 5U;
    av = pv_u64(argument_value, av, 9U);
    CHECK(lu_package_decode_ftext_argument_value(package, argument_value, av, &gates, &decoded,
                                                 &consumed, NULL) == LU_OK && decoded != NULL);
    lu_property_value_release(decoded);
    decoded = NULL;

    /* FFormatArgumentData auto gates fail closed; explicit gates select layout. */
    uint8_t data[256] = {0};
    size_t ds = pv_fstring_ansi(data, 0, "Arg");
    ds = base_text(data, ds, "", "", "Body");
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == NULL);
    gates.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == NULL);
    gates.argument_data_has_variant_type = LU_FTEXT_GATE_ABSENT;
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_OK && decoded != NULL &&
          consumed == ds);
    lu_property_value_release(decoded);
    decoded = NULL;

    /* Explicit variant type + 64-bit Int. */
    lu_ftext_decode_gates explicit_gates = gates;
    explicit_gates.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_has_variant_type = LU_FTEXT_GATE_PRESENT;
    explicit_gates.argument_data_int64_support = LU_FTEXT_GATE_PRESENT;
    uint8_t integer_data[128] = {0};
    size_t is = pv_fstring_ansi(integer_data, 0, "Arg");
    integer_data[is++] = 0U;
    is = pv_u64(integer_data, is, 42U);
    CHECK(lu_package_decode_ftext_argument_data(package, integer_data, is, &explicit_gates,
                                                &decoded, &consumed, NULL) == LU_OK &&
          decoded != NULL);
    lu_property_value_release(decoded);
    decoded = NULL;
    lu_package_release(package);
}

static void test_argument_value_and_data_semantics(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    lu_property_value* decoded = NULL;
    size_t consumed = 0;
    lu_value_node_info info;
    memset(&info, 0, sizeof(info));

    /* FFormatArgumentValue Float, Double, Text and Gender wire widths. */
    uint8_t value[128] = {0};
    size_t size = 0;
    value[size++] = 2U; /* Float */
    size = pv_float(value, size, 1.5f);
    CHECK(lu_package_decode_ftext_argument_value(package, value, size, NULL, &decoded, &consumed,
                                                 NULL) == LU_OK &&
          decoded != NULL && consumed == size);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 2U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_FLOAT && info.numeric.value.f32 == 1.5f);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    size = 0;
    value[size++] = 3U; /* Double */
    size = pv_double(value, size, 2.5);
    CHECK(lu_package_decode_ftext_argument_value(package, value, size, NULL, &decoded, &consumed,
                                                 NULL) == LU_OK &&
          decoded != NULL && consumed == size);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 2U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_DOUBLE && info.numeric.value.f64 == 2.5);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    size = 0;
    value[size++] = 4U; /* Text */
    size = base_text(value, size, "NS", "K", "Body");
    CHECK(lu_package_decode_ftext_argument_value(package, value, size, NULL, &decoded, &consumed,
                                                 NULL) == LU_OK &&
          decoded != NULL && consumed == size);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 2U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_TEXT && info.text_history == 0);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    size = 0;
    value[size++] = 5U; /* Gender */
    size = pv_u64(value, size, 9U);
    CHECK(lu_package_decode_ftext_argument_value(package, value, size, NULL, &decoded, &consumed,
                                                 NULL) == LU_OK &&
          decoded != NULL && consumed == size);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 2U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_UINT64 && info.numeric.value.u64 == 9U);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    /* FFormatArgumentData variant values: Float, Double, Text and Gender. */
    lu_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    gates.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    gates.argument_data_has_variant_type = LU_FTEXT_GATE_PRESENT;

    uint8_t data[256] = {0};
    size_t ds = pv_fstring_ansi(data, 0, "Arg");
    data[ds++] = 2U; /* Float */
    ds = pv_float(data, ds, 1.5f);
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_OK &&
          decoded != NULL && consumed == ds);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 3U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_FLOAT && info.numeric.value.f32 == 1.5f);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    ds = pv_fstring_ansi(data, 0, "Arg");
    data[ds++] = 3U; /* Double */
    ds = pv_double(data, ds, 2.5);
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_OK &&
          decoded != NULL && consumed == ds);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 3U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_DOUBLE && info.numeric.value.f64 == 2.5);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    ds = pv_fstring_ansi(data, 0, "Arg");
    data[ds++] = 4U; /* Text */
    ds = base_text(data, ds, "", "", "Value");
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_OK &&
          decoded != NULL && consumed == ds);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 3U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_TEXT);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    ds = pv_fstring_ansi(data, 0, "Arg");
    data[ds++] = 5U; /* Gender */
    data[ds++] = 1U; /* uint8 */
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_OK &&
          decoded != NULL && consumed == ds);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 3U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_UINT8 && info.byte_value == 1U);
        lu_property_value_release(decoded);
        decoded = NULL;
    }

    /* Before VER_UE4_K2NODE_VAR_REFERENCEGUIDS the argument name is FText. */
    lu_ftext_decode_gates text_name = gates;
    text_name.argument_name_is_fstring = LU_FTEXT_GATE_ABSENT;
    ds = base_text(data, 0, "NS", "Name", "ArgName");
    data[ds++] = 4U; /* Text value */
    ds = base_text(data, ds, "", "", "Value");
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &text_name, &decoded,
                                                &consumed, NULL) == LU_OK &&
          decoded != NULL && consumed == ds);
    if (decoded != NULL) {
        CHECK(lu_property_value_get_node(decoded, 1U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_TEXT && info.text_history == 0);
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    lu_package_release(package);
}

static void test_argument_provenance_gates(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    lu_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    gates.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    gates.argument_data_has_variant_type = LU_FTEXT_GATE_PRESENT;

    lu_property_value* decoded = NULL;
    size_t consumed = 0;
    uint8_t data[128] = {0};
    /* Int width cannot be derived without the unenumerated release-stream GUID. */
    size_t ds = pv_fstring_ansi(data, 0, "Arg");
    data[ds++] = 0U; /* Int */
    ds = pv_u64(data, ds, 1U);
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == NULL);

    /* UInt width is absent from specification 12.3 section 1.5 and has no
     * documented default; auto mode must not establish one. */
    ds = pv_fstring_ansi(data, 0, "Arg");
    data[ds++] = 1U; /* UInt */
    ds = pv_u64(data, ds, 1U);
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &gates, &decoded, &consumed,
                                                NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == NULL);

    /* A stored nonzero FEditorObjectVersion leaves the variant ordinal unresolved. */
    const lu_custom_version_key editor = {0xe4b068edU, 0xf49442e9U, 0xa231da0bU, 0x2e46bb41U};
    CHECK(lu_package_declare_custom_version(package, editor, 64, NULL) == LU_OK);
    lu_ftext_decode_gates auto_variant;
    memset(&auto_variant, 0, sizeof(auto_variant));
    auto_variant.struct_size = sizeof(auto_variant);
    auto_variant.argument_name_is_fstring = LU_FTEXT_GATE_PRESENT;
    ds = pv_fstring_ansi(data, 0, "Arg");
    ds = base_text(data, ds, "", "", "Value");
    CHECK(lu_package_decode_ftext_argument_data(package, data, ds, &auto_variant, &decoded,
                                                &consumed, NULL) == LU_ERROR_SCHEMA_UNRESOLVED &&
          decoded == NULL);
    lu_package_release(package);
}

static void test_currency_and_options_gates(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL)
        return;
    lu_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    lu_property_value* decoded = NULL;
    size_t consumed = 0;
    uint8_t currency[128] = {0};
    size_t cs = pv_word(currency, 0, 0U);
    currency[cs++] = 6U; /* AsCurrency */
    cs = pv_fstring_ansi(currency, cs, "USD");
    currency[cs++] = 0U; /* FFormatArgumentValue::Int */
    cs = pv_u64(currency, cs, 42U);
    cs = pv_word(currency, cs, 0U); /* bHasFormatOptions */
    cs = pv_fstring_ansi(currency, cs, "en-US");
    CHECK(lu_package_decode_ftext_value(package, currency, cs, &gates, &decoded, &consumed,
                                        NULL) == LU_ERROR_SCHEMA_UNRESOLVED && decoded == NULL);
    gates.currency_code_present = LU_FTEXT_GATE_PRESENT;
    CHECK(lu_package_decode_ftext_value(package, currency, cs, &gates, &decoded, &consumed,
                                        NULL) == LU_OK && decoded != NULL && consumed == cs);
    if (decoded != NULL) {
        lu_value_node_info info;
        memset(&info, 0, sizeof(info));
        CHECK(lu_property_value_get_node(decoded, 1U, &info, NULL) == LU_OK &&
              info.kind == LU_VALUE_FSTRING);
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    uint8_t no_currency[128] = {0};
    size_t ns = pv_word(no_currency, 0, 0U);
    no_currency[ns++] = 6U;
    no_currency[ns++] = 0U;
    ns = pv_u64(no_currency, ns, 42U);
    ns = pv_word(no_currency, ns, 0U);
    ns = pv_fstring_ansi(no_currency, ns, "en-US");
    gates.currency_code_present = LU_FTEXT_GATE_ABSENT;
    CHECK(lu_package_decode_ftext_value(package, no_currency, ns, &gates, &decoded, &consumed,
                                        NULL) == LU_OK && decoded != NULL && consumed == ns);
    if (decoded != NULL) {
        lu_string label = {0};
        CHECK(lu_property_value_get_property_name(decoded, 1U, &label, NULL) == LU_OK &&
              pv_text_equals(&label, "SourceValue"));
        lu_property_value_release(decoded);
        decoded = NULL;
    }
    uint8_t options[128] = {0};
    size_t os = pv_word(options, 0, 0U);
    options[os++] = 4U; /* AsNumber */
    options[os++] = 0U; /* FFormatArgumentValue::Int */
    os = pv_u64(options, os, 5U);
    os = pv_word(options, os, 1U); /* bHasFormatOptions */
    os = pv_word(options, os, 1U); /* UseGrouping, without AlwaysSign */
    options[os++] = 3U; /* RoundingMode */
    os = pv_word(options, os, 1U);
    os = pv_word(options, os, 2U);
    os = pv_word(options, os, 3U);
    os = pv_word(options, os, 4U);
    os = pv_fstring_ansi(options, os, "en");
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    CHECK(lu_package_decode_ftext_value(package, options, os, &gates, &decoded, &consumed,
                                        NULL) == LU_ERROR_SCHEMA_UNRESOLVED && decoded == NULL);
    gates.options_always_sign = LU_FTEXT_GATE_ABSENT;
    CHECK(lu_package_decode_ftext_value(package, options, os, &gates, &decoded, &consumed,
                                        NULL) == LU_OK && decoded != NULL && consumed == os);
    lu_property_value_release(decoded);
    lu_package_release(package);
}

int main(void) {
    test_public_ftext_abi();
    test_argument_value_and_data_semantics();
    test_argument_provenance_gates();
    test_currency_and_options_gates();
    return GFailures == 0 ? 0 : 1;
}
