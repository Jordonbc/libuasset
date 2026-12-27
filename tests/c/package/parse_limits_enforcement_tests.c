// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <libuasset/advanced/package/capabilities.h>
#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/property/ftext.h>
#include <libuasset/advanced/schema/schema.h>

#include <stddef.h>
#include <stdio.h>

enum test_name {
    N_ARRAY_PROPERTY = PV_FIRST,
    N_INT_PROPERTY,
    N_FIELD_A,
    N_FIELD_B,
    N_FIELD_C,
    N_KEY,
    N_VALUE,
    N_TEXT_PROPERTY,
    N_CAPTION,
    N_EXTRA_COUNT
};

static const char* const GExtraNames[] = {
    "ArrayProperty", "IntProperty", "FieldA",       "FieldB",  "FieldC",
    "Key",           "Value",       "TextProperty", "Caption",
};

static const size_t GTotalNames = (size_t)PV_FIRST + sizeof(GExtraNames) / sizeof(GExtraNames[0]);
static const uint64_t GDefaultValueNodes = 65536U;
static const uint64_t GDefaultValueDepth = 64U;
static const uint64_t GInt64MaxLimit = 0x7FFFFFFFFFFFFFFFULL;
static const uint32_t GHugeInnerCount = 1000000000U;

static int GFailures;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static void wire_u16(uint8_t* out, size_t* pos, uint16_t value) {
    out[(*pos)++] = (uint8_t)(value & 0xFFU);
    out[(*pos)++] = (uint8_t)((value >> 8U) & 0xFFU);
}

static void wire_fstring(uint8_t* out, size_t* pos, const char* text) {
    const size_t length = strlen(text);
    *pos = pv_word(out, *pos, (uint32_t)(length + 1U));
    memcpy(out + *pos, text, length + 1U);
    *pos += length + 1U;
}

static pv_package make_fixture(void) {
    uint8_t payload[512] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node array_type[] = {{N_ARRAY_PROPERTY, 1U}, {N_INT_PROPERTY, 0U}};
    const pv_type_node int_type[] = {{N_INT_PROPERTY, 0U}};
    const pv_type_node nested_type[] = {
        {N_ARRAY_PROPERTY, 1U}, {N_ARRAY_PROPERTY, 1U}, {N_INT_PROPERTY, 0U}};

    size_t v = 0U;
    v = pv_word(value, v, 2U);
    v = pv_word(value, v, 11U);
    v = pv_word(value, v, 22U);
    n = pv_tag(payload, n, N_FIELD_A, array_type, 2U, 0U, value, v);

    v = 0U;
    v = pv_word(value, v, 7U);
    n = pv_tag(payload, n, N_FIELD_B, int_type, 1U, 0U, value, v);

    v = 0U;
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 1U);
    v = pv_word(value, v, 5U);
    n = pv_tag(payload, n, N_FIELD_C, nested_type, 3U, 0U, value, v);

    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    return pv_make_package(GExtraNames, sizeof(GExtraNames) / sizeof(GExtraNames[0]), payload, n,
                           stream_length);
}

static uint8_t* write_package_bytes(const pv_package* fixture, size_t* out_size) {
    uasset_write_options options = {0};
    uasset_write_options_init(&options);
    uint8_t* bytes = NULL;
    size_t size = 0U;
    uasset_error error = {0};
    const uasset_status status =
        uasset_package_write_memory(fixture->package, &options, &bytes, &size, &error);
    CHECK(status == UASSET_OK);
    if (status != UASSET_OK) {
        fprintf(stderr, "write failed: %s\n", error.message);
        return NULL;
    }
    *out_size = size;
    return bytes;
}

static uasset_package* open_with_limits(const uint8_t* bytes, size_t size,
                                        const uasset_parse_limits* limits,
                                        uasset_error* out_error) {
    uasset_error error = {0};
    uasset_package* package =
        uasset_package_open_memory_with_limits(bytes, size, NULL, limits, &error);
    if (out_error != NULL) {
        *out_error = error;
    }
    return package;
}

static uasset_property_value* decode_ordinal(const uasset_package* package, size_t stream_length,
                                             uint32_t ordinal, uasset_status* out_status,
                                             uasset_error* out_error) {
    uasset_tagged_stream_range range = {0};
    range.offset = 0U;
    range.length = stream_length;
    range.export_index = 0U;
    range.class_stream = 0U;
    uasset_property_value* value = NULL;
    uasset_error error = {0};
    const uasset_status status =
        uasset_package_decode_property_value(package, &range, ordinal, &value, &error);
    if (out_status != NULL) {
        *out_status = status;
    }
    if (out_error != NULL) {
        *out_error = error;
    }
    return value;
}

static size_t make_base_text(uint8_t* out) {
    size_t pos = 0U;
    pos = pv_word(out, pos, 0U);
    out[pos++] = 0U;
    pos = pv_fstring_ansi(out, pos, "NS");
    pos = pv_fstring_ansi(out, pos, "Key");
    pos = pv_fstring_ansi(out, pos, "Source");
    return pv_word(out, pos, 0U);
}

static void test_limits_contract_and_legacy_size(void) {
    uasset_capabilities caps;
    memset(&caps, 0, sizeof(caps));
    CHECK(uasset_library_get_capabilities(&caps, NULL) == UASSET_OK);
    CHECK(caps.max_property_nodes == GDefaultValueNodes);
    CHECK(caps.max_property_depth == GDefaultValueDepth);

    uasset_parse_limits limits;
    memset(&limits, 0xA5, sizeof(limits));
    uasset_parse_limits_init(&limits);
    CHECK(limits.struct_size == sizeof(limits));
    CHECK(limits.max_value_nodes == GDefaultValueNodes);
    CHECK(limits.max_value_depth == GDefaultValueDepth);

    pv_package fixture = make_fixture();
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }
    size_t byte_count = 0U;
    uint8_t* bytes = write_package_bytes(&fixture, &byte_count);
    CHECK(bytes != NULL);
    if (bytes == NULL) {
        pv_release(&fixture);
        return;
    }

    uasset_parse_limits legacy;
    memset(&legacy, 0, sizeof(legacy));
    legacy.struct_size = (uint32_t)offsetof(uasset_parse_limits, max_value_nodes);
    legacy.max_value_nodes = 1U;
    legacy.max_value_depth = 1U;
    uasset_error error = {0};
    uasset_package* package = open_with_limits(bytes, byte_count, &legacy, &error);
    CHECK(package != NULL && error.code == UASSET_OK);
    if (package != NULL) {
        uasset_status status = UASSET_OK;
        uasset_property_value* value =
            decode_ordinal(package, fixture.range.length, 0U, &status, NULL);
        CHECK(status == UASSET_OK && value != NULL &&
              uasset_property_value_node_count(value) == 3U);
        uasset_property_value_release(value);
        uasset_package_release(package);
    }

    uasset_parse_limits malformed;
    memset(&malformed, 0, sizeof(malformed));
    malformed.struct_size = legacy.struct_size - 1U;
    CHECK(open_with_limits(bytes, byte_count, &malformed, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_parse_limits zero_garbage;
    memset(&zero_garbage, 0xA5, sizeof(zero_garbage));
    zero_garbage.struct_size = 0U;
    zero_garbage.reserved0 = 0xA5A5A5A5U;
    package = open_with_limits(bytes, byte_count, &zero_garbage, &error);
    CHECK(package != NULL && error.code == UASSET_OK);
    if (package != NULL) {
        uasset_status status = UASSET_OK;
        uasset_property_value* value =
            decode_ordinal(package, fixture.range.length, 0U, &status, NULL);
        CHECK(status == UASSET_OK && value != NULL &&
              uasset_property_value_node_count(value) == 3U);
        uasset_property_value_release(value);
        uasset_package_release(package);
    }

    uasset_parse_limits legacy_limited;
    memset(&legacy_limited, 0, sizeof(legacy_limited));
    legacy_limited.struct_size = legacy.struct_size;
    legacy_limited.max_name_characters = 1U;
    CHECK(open_with_limits(bytes, byte_count, &legacy_limited, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);

    const uint64_t huge_values[] = {UINT64_MAX, GInt64MaxLimit};
    for (size_t index = 0U; index < sizeof(huge_values) / sizeof(huge_values[0]); ++index) {
        uasset_parse_limits huge;
        uasset_parse_limits_init(&huge);
        huge.max_string_characters = huge_values[index];
        huge.max_name_characters = huge_values[index];
        huge.max_type_tree_nodes = huge_values[index];
        huge.max_nesting_depth = huge_values[index];
        huge.max_container_elements = huge_values[index];
        huge.max_property_tags = huge_values[index];
        huge.max_section_entries = huge_values[index];
        huge.max_metadata_entries = huge_values[index];
        huge.max_value_nodes = huge_values[index];
        huge.max_value_depth = huge_values[index];
        package = open_with_limits(bytes, byte_count, &huge, &error);
        CHECK(package != NULL && error.code == UASSET_OK);
        if (package != NULL) {
            uasset_status status = UASSET_OK;
            uasset_property_value* value =
                decode_ordinal(package, fixture.range.length, 0U, &status, NULL);
            CHECK(status == UASSET_OK && value != NULL &&
                  uasset_property_value_node_count(value) == 3U);
            uasset_property_value_release(value);
            uasset_package_release(package);
        }
    }

    uasset_buffer_release(bytes);
    pv_release(&fixture);
}

static size_t make_ftext_base_value(uint8_t* out) {
    size_t pos = pv_word(out, 0U, 0U);
    out[pos++] = 0U;
    pos = pv_fstring_ansi(out, pos, "Story");
    pos = pv_fstring_ansi(out, pos, "Opening");
    pos = pv_fstring_ansi(out, pos, "old");
    return pv_fstring_ansi(out, pos, "Notes");
}

static void test_ftext_specialized_string_limits(void) {
    uint8_t payload[256] = {0};
    uint8_t value[128] = {0};
    const size_t value_size = make_ftext_base_value(value);
    const pv_type_node text_type[] = {{N_TEXT_PROPERTY, 0U}};
    size_t n = pv_tag(payload, 0U, N_CAPTION, text_type, 1U, 0U, value, value_size);
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture = pv_make_package(GExtraNames, sizeof(GExtraNames) / sizeof(GExtraNames[0]),
                                         payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }
    size_t byte_count = 0U;
    uint8_t* bytes = write_package_bytes(&fixture, &byte_count);
    CHECK(bytes != NULL);
    if (bytes == NULL) {
        pv_release(&fixture);
        return;
    }
    const uasset_tagged_stream_range range = {0U, stream_length, 0U, 0U};
    uasset_package* package = open_with_limits(bytes, byte_count, NULL, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        uasset_ftext_base_value* base = NULL;
        CHECK(uasset_package_get_ftext_base(package, &range, 0U, &base, NULL) == UASSET_OK);
        CHECK(base != NULL);
        uasset_ftext_base_release(base);
        uasset_package_release(package);
    }
    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_string_characters = 3U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        uasset_ftext_base_value* base = NULL;
        uasset_error error = {0};
        CHECK(uasset_package_get_ftext_base(package, &range, 0U, &base, &error) != UASSET_OK);
        CHECK(base == NULL);
        uasset_package_release(package);
    }
    uasset_buffer_release(bytes);
    pv_release(&fixture);
}

static void test_type_tree_inner_count_structural_bounds(void) {
    uint8_t payload[128] = {0};
    uint8_t value[4] = {0, 0, 0, 0};
    const pv_type_node bad_type[] = {{N_ARRAY_PROPERTY, GHugeInnerCount}};
    size_t n = pv_tag(payload, 0U, N_FIELD_A, bad_type, 1U, 0U, value, sizeof(value));
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture = pv_make_package(GExtraNames, sizeof(GExtraNames) / sizeof(GExtraNames[0]),
                                         payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }
    size_t byte_count = 0U;
    uint8_t* bytes = write_package_bytes(&fixture, &byte_count);
    CHECK(bytes != NULL);
    if (bytes != NULL) {
        uasset_parse_limits limits;
        uasset_parse_limits_init(&limits);
        limits.max_type_tree_nodes = UINT64_MAX;
        limits.max_nesting_depth = UINT64_MAX;
        uasset_error error = {0};
        uasset_package* package = open_with_limits(bytes, byte_count, &limits, &error);
        CHECK(package != NULL && error.code == UASSET_OK);
        if (package != NULL) {
            uasset_status status = UASSET_OK;
            uasset_property_value* decoded =
                decode_ordinal(package, stream_length, 0U, &status, &error);
            CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && decoded == NULL);
            CHECK(strcmp(error.category, "malformed-property") == 0);
            uasset_package_release(package);
        }
        uasset_buffer_release(bytes);
    }
    pv_release(&fixture);
}

static void test_property_value_limits(const uint8_t* bytes, size_t byte_count,
                                       size_t stream_length) {
    uasset_package* package = open_with_limits(bytes, byte_count, NULL, NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_status status = UASSET_OK;
    uasset_property_value* value = decode_ordinal(package, stream_length, 0U, &status, NULL);
    CHECK(status == UASSET_OK && value != NULL && uasset_property_value_node_count(value) == 3U);
    uasset_property_value_release(value);
    uasset_package_release(package);

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_value_nodes = 2U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        uasset_error error = {0};
        value = decode_ordinal(package, stream_length, 0U, &status, &error);
        CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION && value == NULL);
        CHECK(strcmp(error.category, "unsupported-operation") == 0);
        uasset_package_release(package);
    }

    uasset_parse_limits_init(&limits);
    limits.max_value_depth = 1U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        value = decode_ordinal(package, stream_length, 0U, &status, NULL);
        CHECK(status == UASSET_OK && value != NULL);
        uasset_property_value_release(value);
        uasset_error error = {0};
        value = decode_ordinal(package, stream_length, 2U, &status, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && value == NULL);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }

    uasset_parse_limits_init(&limits);
    limits.max_container_elements = 1U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        uasset_error error = {0};
        value = decode_ordinal(package, stream_length, 0U, &status, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && value == NULL);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }

    uasset_parse_limits_init(&limits);
    limits.max_property_tags = 2U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        uasset_error error = {0};
        value = decode_ordinal(package, stream_length, 0U, &status, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && value == NULL);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }

    uasset_parse_limits_init(&limits);
    limits.max_name_characters = 1U;
    uasset_error error = {0};
    CHECK(open_with_limits(bytes, byte_count, &limits, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
}

static void test_ftext_limits(const uint8_t* bytes, size_t byte_count) {
    uint8_t text[128] = {0};
    const size_t text_size = make_base_text(text);
    uasset_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);

    uasset_package* package = open_with_limits(bytes, byte_count, NULL, NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_property_value* decoded = NULL;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_ftext_value(package, text, text_size, &gates, &decoded, &consumed,
                                            NULL) == UASSET_OK);
    CHECK(decoded != NULL && consumed == text_size);
    uasset_property_value_release(decoded);
    uasset_package_release(package);

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_value_nodes = 2U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        decoded = NULL;
        consumed = 0U;
        uasset_error error = {0};
        const uasset_status status = uasset_package_decode_ftext_value(
            package, text, text_size, &gates, &decoded, &consumed, &error);
        CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION && decoded == NULL);
        CHECK(strcmp(error.category, "unsupported-operation") == 0);
        uasset_package_release(package);
    }
}

static size_t build_metadata_schema(uint8_t* out) {
    size_t pos = 0U;
    pos = pv_word(out, pos, 1U);
    pos = pv_name(out, pos, N_INT_PROPERTY);
    pos = pv_name(out, pos, N_FIELD_A);
    pos = pv_word(out, pos, 0U);
    pos = pv_word(out, pos, 1U);
    pos = pv_word(out, pos, 2U);
    pos = pv_name(out, pos, N_KEY);
    wire_fstring(out, &pos, "k");
    pos = pv_name(out, pos, N_KEY);
    wire_fstring(out, &pos, "v");
    pos = pv_word(out, pos, 1U);
    pos = pv_word(out, pos, 4U);
    pos = pv_u64(out, pos, 0U);
    wire_u16(out, &pos, 0U);
    pos = pv_name(out, pos, PV_NONE);
    out[pos++] = 0U;
    return pos;
}

static size_t build_nested_schema(uint8_t* out) {
    size_t pos = 0U;
    pos = pv_word(out, pos, 1U);
    pos = pv_name(out, pos, N_ARRAY_PROPERTY);
    pos = pv_name(out, pos, N_FIELD_A);
    pos = pv_word(out, pos, 0U);
    pos = pv_word(out, pos, 0U);
    pos = pv_word(out, pos, 1U);
    pos = pv_word(out, pos, 0U);
    pos = pv_u64(out, pos, 0U);
    wire_u16(out, &pos, 0U);
    pos = pv_name(out, pos, PV_NONE);
    out[pos++] = 0U;
    pos = pv_name(out, pos, N_INT_PROPERTY);
    pos = pv_name(out, pos, N_FIELD_B);
    pos = pv_word(out, pos, 0U);
    pos = pv_word(out, pos, 0U);
    pos = pv_word(out, pos, 1U);
    pos = pv_word(out, pos, 4U);
    pos = pv_u64(out, pos, 0U);
    wire_u16(out, &pos, 0U);
    pos = pv_name(out, pos, PV_NONE);
    out[pos++] = 0U;
    return pos;
}

static void test_schema_list_limits(const uint8_t* bytes, size_t byte_count) {
    uint8_t schema[128] = {0};
    const size_t schema_size = build_metadata_schema(schema);

    uasset_package* package = open_with_limits(bytes, byte_count, NULL, NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_schema_list* list = NULL;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_schema_list(package, schema, schema_size, 1U, &list, &consumed,
                                            NULL) == UASSET_OK);
    CHECK(list != NULL && consumed == schema_size);
    uasset_schema_list_release(list);
    uasset_package_release(package);

    uint8_t large_count[4] = {0};
    const size_t large_size = pv_word(large_count, 0U, (uint32_t)(GTotalNames + 1U));

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_metadata_entries = 1U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        list = NULL;
        consumed = 0U;
        uasset_error error = {0};
        const uasset_status status = uasset_package_decode_schema_list(
            package, schema, schema_size, 1U, &list, &consumed, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && list == NULL);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }

    uasset_parse_limits_init(&limits);
    limits.max_section_entries = (uint64_t)GTotalNames;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        list = NULL;
        consumed = 0U;
        uasset_error error = {0};
        const uasset_status status = uasset_package_decode_schema_list(
            package, large_count, large_size, 1U, &list, &consumed, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && list == NULL);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }

    uint8_t nested_schema[128] = {0};
    const size_t nested_size = build_nested_schema(nested_schema);
    uasset_parse_limits_init(&limits);
    limits.max_nesting_depth = 1U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        list = NULL;
        consumed = 0U;
        uasset_error error = {0};
        const uasset_status status = uasset_package_decode_schema_list(
            package, nested_schema, nested_size, 1U, &list, &consumed, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && list == NULL);
        CHECK(strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }
    uasset_parse_limits_init(&limits);
    limits.max_nesting_depth = 2U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        list = NULL;
        consumed = 0U;
        CHECK(uasset_package_decode_schema_list(package, nested_schema, nested_size, 1U, &list,
                                                &consumed, NULL) == UASSET_OK);
        CHECK(list != NULL && consumed == nested_size);
        uasset_schema_list_release(list);
        uasset_package_release(package);
    }
}

static size_t append_ftext_base(uint8_t* out, size_t pos, const char* source) {
    pos = pv_word(out, pos, 0U);
    out[pos++] = 0U;
    pos = pv_fstring_ansi(out, pos, "");
    pos = pv_fstring_ansi(out, pos, "");
    pos = pv_fstring_ansi(out, pos, source);
    return pv_word(out, pos, 0U);
}

static void test_ftext_argument_count_limit(const uint8_t* bytes, size_t byte_count) {
    uint8_t value[512] = {0};
    size_t size = pv_word(value, 0U, 0U);
    value[size++] = 3U;
    size = append_ftext_base(value, size, "Fmt");
    size = pv_word(value, size, 2U);
    for (int argument = 0; argument < 2; ++argument) {
        size = pv_fstring_ansi(value, size, "Arg");
        size = append_ftext_base(value, size, "Val");
    }
    uasset_ftext_decode_gates gates;
    memset(&gates, 0, sizeof(gates));
    gates.struct_size = sizeof(gates);
    gates.argument_name_is_fstring = UASSET_FTEXT_GATE_PRESENT;
    gates.argument_data_has_variant_type = UASSET_FTEXT_GATE_ABSENT;

    uasset_property_value* decoded = NULL;
    size_t consumed = 0U;
    uasset_package* package = open_with_limits(bytes, byte_count, NULL, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        CHECK(uasset_package_decode_ftext_value(package, value, size, &gates, &decoded, &consumed,
                                                NULL) == UASSET_OK);
        CHECK(decoded != NULL && consumed == size);
        uasset_property_value_release(decoded);
        uasset_package_release(package);
    }

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_container_elements = 1U;
    package = open_with_limits(bytes, byte_count, &limits, NULL);
    CHECK(package != NULL);
    if (package != NULL) {
        decoded = NULL;
        consumed = 0U;
        uasset_error error = {0};
        CHECK(uasset_package_decode_ftext_value(package, value, size, &gates, &decoded, &consumed,
                                                &error) == UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(decoded == NULL && strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }
}

int main(void) {
    test_limits_contract_and_legacy_size();
    test_type_tree_inner_count_structural_bounds();
    test_ftext_specialized_string_limits();

    pv_package fixture = make_fixture();
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return 1;
    }
    size_t byte_count = 0U;
    uint8_t* bytes = write_package_bytes(&fixture, &byte_count);
    CHECK(bytes != NULL);
    if (bytes != NULL) {
        const size_t stream_length = fixture.range.length;
        test_property_value_limits(bytes, byte_count, stream_length);
        test_ftext_limits(bytes, byte_count);
        test_ftext_argument_count_limit(bytes, byte_count);
        test_schema_list_limits(bytes, byte_count);
        uasset_buffer_release(bytes);
    }
    pv_release(&fixture);
    return GFailures == 0 ? 0 : 1;
}
