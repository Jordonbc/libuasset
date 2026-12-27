// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/validation/validation_report.h>

#include <stdio.h>

static int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum convert_name {
    N_INT = PV_FIRST,
    N_INT8,
    N_STR,
    N_UTF8,
    N_STRUCT,
    N_VEC3F,
    N_VEC,
    N_VINT,
    N_VSTR,
    N_VSTRUCT
};

static const char* const GNames[] = {
    "IntProperty", "Int8Property", "StrProperty", "Utf8StrProperty", "StructProperty", "Vector3f",
    "Vector",      "VInt",         "VStr",        "VStruct"};

static uasset_value_type_desc leaf(const char* name) {
    uasset_value_type_desc descriptor;
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

static uasset_value_type_desc
with_children(const char* name, const uasset_value_type_desc* children, uint32_t count) {
    uasset_value_type_desc descriptor = leaf(name);
    descriptor.children = children;
    descriptor.child_count = count;
    return descriptor;
}

static void check_no_diagnostic_warning(const uasset_property_value* value) {
    CHECK(uasset_property_value_diagnostic_count(value) == 0U);
    uasset_conversion_diagnostic_info info;
    memset(&info, 0x5A, sizeof(info));
    const uasset_conversion_diagnostic_info before_info = info;
    uasset_string message;
    message.data = NULL;
    message.length = 7U;
    const uasset_string before_message = message;
    CHECK(uasset_property_value_get_conversion_diagnostic(value, 0U, &info, &message, NULL) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(&info, &before_info, sizeof(info)) == 0);
    CHECK(message.data == before_message.data && message.length == before_message.length);
}

static void check_report_has_conversion_finding(const uasset_package* package,
                                                const uasset_property_value* value) {
    uasset_validation_report* report = NULL;
    uasset_error error = {0};
    CHECK(uasset_package_validate_layers_with_value(package, value, &report, &error) == UASSET_OK &&
          report != NULL);
    if (report == NULL) {
        return;
    }
    uasset_validation_layer_info semantic = {0};
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA,
                                              &semantic, NULL) == UASSET_OK);
    CHECK(semantic.outcome == (uint32_t)UASSET_VALIDATION_OUTCOME_WARNING &&
          semantic.finding_count >= 1U);
    int found = 0;
    for (uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
        uasset_validation_finding_info info;
        memset(&info, 0, sizeof(info));
        uasset_string message = {0};
        CHECK(uasset_validation_report_get(report, index, &info, &message, NULL) == UASSET_OK);
        if (info.layer == UASSET_VALIDATION_LAYER_SEMANTIC_SCHEMA &&
            info.severity == UASSET_SEVERITY_WARNING &&
            strcmp(info.category, "malformed-property") == 0 &&
            strcmp(info.section, "property-convert") == 0 && info.has_offset == 1U &&
            message.data != NULL &&
            strstr(message.data, "loses data at the destination width") != NULL) {
            ++found;
        }
        uasset_string_release(&message);
    }
    CHECK(found == 1);
    uasset_validation_report_release(report);
}

static void test_conversion_diagnostics(void) {
    uint8_t payload[1024] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    const pv_type_node str_type[] = {{N_STR, 0U}};
    const pv_type_node struct_type[] = {{N_STRUCT, 1U}, {N_VEC3F, 1U}, {PV_CORE, 0U}};

    (void)pv_word(value, 0U, 300U);
    n = pv_tag(payload, n, N_VINT, int_type, 1U, 0U, value, 4U);
    (void)pv_fstring_ansi(value, 0U, "Hi");
    n = pv_tag(payload, n, N_VSTR, str_type, 1U, 0U, value, 7U);
    size_t v = 0U;
    v = pv_float(value, v, 1.5F);
    v = pv_float(value, v, 2.5F);
    v = pv_float(value, v, 3.5F);
    n = pv_tag(payload, n, N_VSTRUCT, struct_type, 3U, 0x08U, value, v);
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

    uasset_property_value* converted = NULL;
    uasset_value_type_desc dest = leaf("Int8Property");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 0U, &dest,
                                                  &converted, NULL) == UASSET_OK &&
          converted != NULL);
    if (converted != NULL) {
        CHECK(uasset_property_value_diagnostic_count(converted) == 1U);
        uasset_conversion_diagnostic_info info;
        memset(&info, 0x5A, sizeof(info));
        uasset_string message = {0};
        uasset_error error = {0};
        CHECK(uasset_property_value_get_conversion_diagnostic(converted, 0U, &info, &message,
                                                              &error) == UASSET_OK);
        CHECK(info.struct_size == (uint32_t)sizeof(info));
        CHECK(info.severity == UASSET_SEVERITY_WARNING);
        CHECK(info.has_offset == 1U && info.offset == 0U);
        CHECK(info.no_output == 0U);
        CHECK(strcmp(info.category, "malformed-property") == 0);
        CHECK(strcmp(info.section, "property-convert") == 0);
        CHECK(info.path[0] == '\0' && info.limit[0] == '\0');
        CHECK(message.data != NULL &&
              strstr(message.data, "loses data at the destination width") != NULL);
        uasset_string old_message = {0};
        uasset_severity old_severity = UASSET_SEVERITY_INFO;
        CHECK(uasset_property_value_get_diagnostic(converted, 0U, &old_severity, &old_message,
                                                   NULL) == UASSET_OK &&
              old_severity == UASSET_SEVERITY_WARNING &&
              strcmp(old_message.data, message.data) == 0);
        uasset_string_release(&old_message);
        uasset_string_release(&message);

        uasset_conversion_diagnostic_info sentinel;
        memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_conversion_diagnostic_info before = sentinel;
        uasset_string bad_message;
        bad_message.data = NULL;
        bad_message.length = 9U;
        const uasset_string before_bad_message = bad_message;
        CHECK(uasset_property_value_get_conversion_diagnostic(
                  converted, 1U, &sentinel, &bad_message, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
        CHECK(bad_message.data == before_bad_message.data &&
              bad_message.length == before_bad_message.length);
        CHECK(uasset_property_value_get_conversion_diagnostic(
                  NULL, 0U, &sentinel, &bad_message, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_property_value_get_conversion_diagnostic(
                  converted, 0U, &sentinel, NULL, NULL) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(memcmp(&sentinel, &before, sizeof(sentinel)) == 0);

        check_report_has_conversion_finding(fixture.package, converted);
        uasset_property_value_release(converted);
    }

    dest = leaf("Utf8StrProperty");
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 1U, &dest,
                                                  &converted, NULL) == UASSET_OK &&
          converted != NULL);
    if (converted != NULL) {
        check_no_diagnostic_warning(converted);
        uasset_property_value_release(converted);
    }

    const uasset_value_type_desc dest_children[2] = {leaf("Vector"), leaf("/Script/CoreUObject")};
    dest = with_children("StructProperty", dest_children, 2U);
    CHECK(uasset_package_decode_property_value_as(fixture.package, &fixture.range, 2U, &dest,
                                                  &converted, NULL) == UASSET_OK &&
          converted != NULL);
    if (converted != NULL) {
        check_no_diagnostic_warning(converted);
        uasset_property_value_release(converted);
    }

    uasset_validation_report* report = NULL;
    uasset_error error = {0};
    CHECK(uasset_package_validate_layers_with_value(fixture.package, NULL, &report, &error) ==
              UASSET_OK &&
          report != NULL);
    if (report != NULL) {
        uasset_validation_report_release(report);
    }
    CHECK(uasset_package_validate_layers_with_value(NULL, NULL, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_layers_with_value(fixture.package, NULL, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    pv_release(&fixture);
}

int main(void) {
    test_conversion_diagnostics();
    if (GFailures == 0) {
        printf("[PASS] integration.c.conversion_diagnostics\n");
        return 0;
    }
    fprintf(stderr, "%d conversion diagnostic check(s) failed\n", GFailures);
    return 1;
}
