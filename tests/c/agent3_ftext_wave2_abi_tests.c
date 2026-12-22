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

    /* FFormatArgumentData auto: name FString, variant type absent => Text value. */
    uint8_t data[256] = {0};
    size_t ds = pv_fstring_ansi(data, 0, "Arg");
    ds = base_text(data, ds, "", "", "Body");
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

int main(void) {
    test_public_ftext_abi();
    return GFailures == 0 ? 0 : 1;
}
