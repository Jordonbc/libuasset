// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/delegates.h>
#include <libuasset/advanced/property/field_path.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/property/reference_values.h>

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
    N_TEXT = PV_FIRST,
    N_STR,
    N_DELEGATE,
    N_MULTICAST,
    N_FIELDPATH,
    N_OBJECT,
    N_INTERFACE,
    N_CLASS,
    N_CAPTION,
    N_CURRENCY,
    N_DELEGATEVAL,
    N_MULTIVAL,
    N_FIELDVAL,
    N_OBJECTVAL,
    N_INTERFACEVAL,
    N_CLASSVAL,
    N_FUNC,
    N_SEGMENT,
    N_ARG,
    N_EMPTY,
    N_REST_1,
    N_REST_2,
    N_COUNT
};

static const char* const GNames[] = {
    "TextProperty",      "StrProperty",     "DelegateProperty",  "MulticastInlineDelegateProperty",
    "FieldPathProperty", "ObjectProperty",  "InterfaceProperty", "ClassProperty",
    "Caption",           "CurrencyCaption", "DelegateVal",       "MulticastVal",
    "FieldVal",          "ObjectVal",       "InterfaceVal",      "ClassVal",
    "FunctionName",      "Segment",         "ArgName",           "Unused",
    "Unused2",           "Unused3"};

static size_t fstring(uint8_t* out, size_t pos, const char* text) {
    return pv_fstring_ansi(out, pos, text);
}

static void test_text_currency_and_date(void) {
    uint8_t payload[512] = {0};
    size_t n = 0;
    uint8_t value[256] = {0};
    const pv_type_node text_type[] = {{N_TEXT, 0}};

    size_t v = 0;
    v = pv_word(value, v, 0U);
    value[v++] = 6U; /* AsCurrency */
    v = fstring(value, v, "USD");
    value[v++] = 0U; /* FFormatArgumentValue::Int */
    v = pv_u64(value, v, 42U);
    v = pv_word(value, v, 0U); /* bHasFormatOptions */
    v = fstring(value, v, "en-US");
    uint8_t currency_value[256] = {0};
    memcpy(currency_value, value, v);
    const size_t currency_size = v;
    n = pv_tag(payload, n, N_CAPTION, text_type, 1, 0, value, v);

    /* Invalid DateStyle 6 must be rejected as malformed. */
    v = 0;
    v = pv_word(value, v, 0U);
    value[v++] = 7U; /* AsDate */
    v = pv_u64(value, v, 1000U);
    value[v++] = 6U; /* outside 0..5 */
    v = fstring(value, v, "UTC");
    v = fstring(value, v, "en-US");
    n = pv_tag(payload, n, N_CURRENCY, text_type, 1, 0, value, v);
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture = pv_make_package(GNames, N_COUNT - PV_FIRST, payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        return;
    }

    /* Property decode has no currency gate and preserves the opaque value. */
    uasset_property_value* decoded = NULL;
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
    CHECK(info.kind == UASSET_VALUE_UNKNOWN &&
          uasset_property_value_diagnostic_count(decoded) > 0U);
    uasset_property_value_release(decoded);

    /* Explicit gate decodes the stored CurrencyCode layout. */
    uasset_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    gates.currency_code_present = UASSET_FTEXT_GATE_PRESENT;
    size_t consumed = 0;
    decoded = NULL;
    CHECK(uasset_package_decode_ftext_value(fixture.package, currency_value, currency_size, &gates,
                                            &decoded, &consumed, NULL) == UASSET_OK &&
          decoded != NULL && consumed == currency_size);
    if (decoded != NULL) {
        CHECK(uasset_property_value_get_node(decoded, 0U, &info, NULL) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_TEXT && info.text_history == 6);
        CHECK(uasset_property_value_get_node(decoded, 1U, &info, NULL) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_FSTRING);
        uasset_string label = {0};
        CHECK(uasset_property_value_get_property_name(decoded, 1U, &label, NULL) == UASSET_OK &&
              pv_text_equals(&label, "CurrencyCode"));
        CHECK(uasset_property_value_get_node(decoded, 2U, &info, NULL) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 2U);
        CHECK(uasset_property_value_get_node(decoded, 3U, &info, NULL) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_INT8 && info.numeric.value.i8 == 0);
        CHECK(uasset_property_value_get_node(decoded, 4U, &info, NULL) == UASSET_OK);
        CHECK(info.kind == UASSET_VALUE_INT64 && info.numeric.value.i64 == 42);
        uasset_property_value_release(decoded);
    }

    decoded = NULL;
    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
    pv_release(&fixture);
}

static void test_number_formatting_and_lazy_annotation(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint32_t masked = 0U;
    CHECK(uasset_ftext_mask_save_only_flags(0x1fU, &masked, NULL) == UASSET_OK && masked == 0x0bU);
    CHECK(uasset_ftext_mask_save_only_flags(0x20U, &masked, NULL) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          masked == 0x0bU);
    /* Little-endian: AlwaysSign=1, UseGrouping=1, Rounding=6, four int32. */
    const uint8_t options[] = {1, 0, 0, 0, 1, 0, 0, 0, 6, 1, 0, 0, 0,
                               2, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0};
    uasset_number_formatting_options decoded;
    memset(&decoded, 0x5a, sizeof(decoded));
    size_t consumed = 0;
    CHECK(uasset_ftext_decode_number_formatting_options(package, options, sizeof(options), 1,
                                                        &decoded, &consumed, NULL) == UASSET_OK);
    CHECK(consumed == sizeof(options) && decoded.always_sign == 1 && decoded.use_grouping == 1 &&
          decoded.rounding_mode == 6 && decoded.minimum_integral_digits == 1 &&
          decoded.maximum_integral_digits == 2 && decoded.minimum_fractional_digits == 3 &&
          decoded.maximum_fractional_digits == 4);
    const uint8_t bad_rounding[] = {0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(uasset_ftext_decode_number_formatting_options(package, bad_rounding, sizeof(bad_rounding),
                                                        0, &decoded, &consumed,
                                                        NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    const uint8_t bad_bool[] = {2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(uasset_ftext_decode_number_formatting_options(package, bad_bool, sizeof(bad_bool), 0,
                                                        &decoded, &consumed,
                                                        NULL) == UASSET_ERROR_MALFORMED_PROPERTY);

    const uint8_t absent[] = {0, 0, 0, 0};
    uasset_lazy_guid_annotation annotation;
    memset(&annotation, 0x33, sizeof(annotation));
    CHECK(uasset_package_decode_lazy_guid_annotation(package, absent, sizeof(absent), &annotation,
                                                     NULL) == UASSET_OK);
    CHECK(annotation.has_guid == 0 && annotation.consumed == 4);
    const uint8_t present[] = {1,    0,    0,    0,    0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66,
                               0x55, 0xcc, 0xbb, 0xaa, 0x99, 0x00, 0xff, 0xee, 0xdd, 0x7f};
    CHECK(uasset_package_decode_lazy_guid_annotation(package, present, sizeof(present), &annotation,
                                                     NULL) == UASSET_OK);
    CHECK(annotation.has_guid == 1 && annotation.consumed == 20 &&
          annotation.guid_words[0] == 0x11223344U && annotation.guid_words[1] == 0x55667788U &&
          annotation.guid_words[2] == 0x99aabbccU && annotation.guid_words[3] == 0xddeeff00U);
    const uint8_t bad_marker[] = {2, 0, 0, 0};
    uasset_lazy_guid_annotation unavailable;
    memset(&unavailable, 0x44, sizeof(unavailable));
    CHECK(uasset_package_decode_lazy_guid_annotation(package, bad_marker, sizeof(bad_marker),
                                                     &unavailable,
                                                     NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    uint8_t zero_guid[20] = {1, 0, 0, 0};
    CHECK(uasset_package_decode_lazy_guid_annotation(package, zero_guid, sizeof(zero_guid),
                                                     &unavailable,
                                                     NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unavailable.has_guid == 0x44);
    uasset_package_release(package);
}

static void test_reference_delegate_fieldpath_properties(void) {
    uint8_t payload[1024] = {0};
    uint8_t value[256] = {0};
    size_t n = 0;
    size_t v = 0;

    const pv_type_node delegate_type[] = {{N_DELEGATE, 0}};
    v = pv_word(value, v, 0U); /* unbound object */
    v = pv_name(value, v, 0U); /* None function */
    n = pv_tag(payload, n, N_DELEGATEVAL, delegate_type, 1, 0, value, v);

    const pv_type_node multicast_type[] = {{N_MULTICAST, 0}};
    v = 0;
    v = pv_word(value, v, 2U);
    v = pv_word(value, v, 1U);
    v = pv_name(value, v, N_FUNC);
    v = pv_word(value, v, 0U);
    v = pv_name(value, v, 0U);
    n = pv_tag(payload, n, N_MULTIVAL, multicast_type, 1, 0, value, v);

    const pv_type_node field_path_type[] = {{N_FIELDPATH, 0}};
    v = 0;
    v = pv_word(value, v, 1U);
    v = pv_name(value, v, N_SEGMENT);
    v = pv_word(value, v, 1U); /* owner export index 0 -> +1 */
    n = pv_tag(payload, n, N_FIELDVAL, field_path_type, 1, 0, value, v);

    const pv_type_node object_type[] = {{N_OBJECT, 0}};
    v = 0;
    v = pv_word(value, v, 0xfffffffeU); /* import index 1 */
    n = pv_tag(payload, n, N_OBJECTVAL, object_type, 1, 0, value, v);

    const pv_type_node interface_type[] = {{N_INTERFACE, 0}};
    v = 0;
    v = pv_word(value, v, 0U); /* null */
    n = pv_tag(payload, n, N_INTERFACEVAL, interface_type, 1, 0, value, v);

    const pv_type_node class_type[] = {{N_CLASS, 0}};
    v = 0;
    v = pv_word(value, v, 1U); /* export index 0 */
    n = pv_tag(payload, n, N_CLASSVAL, class_type, 1, 0, value, v);

    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture = pv_make_package(GNames, N_COUNT - PV_FIRST, payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        return;
    }

    uasset_script_delegate_value delegate;
    memset(&delegate, 0, sizeof(delegate));
    CHECK(uasset_package_get_delegate_property(fixture.package, &fixture.range, 0, NULL, &delegate,
                                               NULL) == UASSET_OK);
    CHECK(delegate.package_index == 0 && delegate.is_unbound == 1 &&
          delegate.function_name.index == 0);
    uasset_script_delegate_value_release(&delegate);
    const uint8_t payload_marker[] = {0, 0, 0, 0, 1, 0, 0, 0};
    size_t consumed = 0;
    CHECK(uasset_package_decode_script_delegate(fixture.package, payload_marker,
                                                sizeof(payload_marker), NULL, &delegate, &consumed,
                                                NULL) != UASSET_OK);

    uasset_delegate_list_value* list = NULL;
    CHECK(uasset_package_get_multicast_delegate_property(fixture.package, &fixture.range, 1, NULL,
                                                         &list, NULL) == UASSET_OK &&
          list != NULL);
    CHECK(uasset_delegate_list_count(list) == 1U);
    const uasset_script_delegate_value* entry = NULL;
    CHECK(uasset_delegate_list_get(list, 0, &entry, NULL) == UASSET_OK && entry != NULL &&
          entry->package_index == 1 && entry->function_name.index == (int32_t)N_FUNC &&
          entry->is_unbound == 0);
    CHECK(uasset_delegate_list_get(list, 1, &entry, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_delegate_list_get(list, 2, &entry, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_delegate_list_release(list);
    list = NULL;
    const uint8_t negative_count[] = {0xff, 0xff, 0xff, 0xff};
    CHECK(uasset_package_decode_multicast_delegate(fixture.package, negative_count,
                                                   sizeof(negative_count), NULL, &list,
                                                   NULL) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(list == NULL);

    uasset_field_path_value* path = NULL;
    CHECK(uasset_package_get_field_path_property(fixture.package, &fixture.range, 2, &path, NULL) ==
              UASSET_OK &&
          path != NULL);
    uasset_field_path_view path_view;
    memset(&path_view, 0, sizeof(path_view));
    CHECK(uasset_field_path_get_view(path, &path_view, NULL) == UASSET_OK);
    CHECK(path_view.segment_count == 1U &&
          (path_view.flags & UASSET_FIELD_PATH_FLAG_OWNER_SERIALIZED) != 0U &&
          path_view.owner_package_index == 1 &&
          path_view.owner_reference_kind == UASSET_REFERENCE_EXPORT &&
          path_view.owner_table_index == 0 && path_view.segments != NULL &&
          path_view.segments->index == (int32_t)N_SEGMENT && path_view.path_length > 0U);
    uasset_field_path_release(path);

    uasset_reference_property_value reference;
    memset(&reference, 0, sizeof(reference));
    CHECK(uasset_package_get_reference_property_value(fixture.package, &fixture.range, 3,
                                                      &reference, NULL) == UASSET_OK);
    CHECK(reference.property_kind == UASSET_REFERENCE_PROPERTY_OBJECT &&
          reference.package_index == -2 && reference.reference_kind == UASSET_REFERENCE_IMPORT &&
          reference.table_index == 1);
    CHECK(uasset_package_get_reference_property_value(fixture.package, &fixture.range, 4,
                                                      &reference, NULL) == UASSET_OK);
    CHECK(reference.property_kind == UASSET_REFERENCE_PROPERTY_INTERFACE &&
          reference.package_index == 0 && reference.reference_kind == UASSET_REFERENCE_NULL &&
          reference.table_index == -1);
    CHECK(uasset_package_get_reference_property_value(fixture.package, &fixture.range, 5,
                                                      &reference, NULL) == UASSET_OK);
    CHECK(reference.property_kind == UASSET_REFERENCE_PROPERTY_CLASS &&
          reference.package_index == 1 && reference.reference_kind == UASSET_REFERENCE_EXPORT &&
          reference.table_index == 0);
    pv_release(&fixture);
}

int main(void) {
    test_text_currency_and_date();
    test_number_formatting_and_lazy_annotation();
    test_reference_delegate_fieldpath_properties();
    return GFailures == 0 ? 0 : 1;
}
