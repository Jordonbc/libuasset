// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/container_write.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ARRAY UASSET_FIXED_CONTAINER_ARRAY
#define OPTIONAL UASSET_FIXED_CONTAINER_OPTIONAL
#define NUMERIC UASSET_FIXED_CONTAINER_NUMERIC
#define BOOLEAN UASSET_FIXED_CONTAINER_BOOL
#define NAME UASSET_FIXED_CONTAINER_NAME
#define STRING UASSET_STRING_CONTAINER_FSTRING
#define LENGTH(array) (sizeof(array) / sizeof(array)[0])
#define REQUIRE(condition)                                                                         \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            return 0;                                                                              \
        }                                                                                          \
    } while (0)

static int expect_value(const uasset_container_write_schema_step* schema, size_t schema_count,
                        const uasset_container_write_node* nodes, size_t node_count,
                        uint8_t swapped, const uasset_package* package, const uint8_t* expected,
                        size_t expected_size) {
    uint8_t* encoded = NULL;
    size_t size = 0U;
    uasset_error error = {0};
    const uasset_status status = uasset_encode_container_value(
        schema, schema_count, nodes, node_count, swapped, package, &encoded, &size, &error);
    if (status != UASSET_OK)
        fprintf(stderr, "encode: %s\n", error.message);
    REQUIRE(status == UASSET_OK && error.code == UASSET_OK);
    const int same =
        encoded != NULL && size == expected_size && memcmp(encoded, expected, size) == 0;
    uasset_buffer_release(encoded);
    REQUIRE(same);
    return 1;
}

static int expect_failure(const uasset_container_write_schema_step* schema, size_t schema_count,
                          const uasset_container_write_node* nodes, size_t node_count,
                          uint8_t swapped, const uasset_package* package, uasset_status expected) {
    uint8_t sentinel = 0xA9U;
    uint8_t* encoded = &sentinel;
    size_t size = 89U;
    uasset_error error = {0};
    const uasset_status status = uasset_encode_container_value(
        schema, schema_count, nodes, node_count, swapped, package, &encoded, &size, &error);
    REQUIRE(status == expected && error.code == expected);
    REQUIRE(encoded == &sentinel && size == 89U && sentinel == 0xA9U);
    return 1;
}

/* Independently authored golden bytes discern 4-byte optional presence from
 * the one-byte Bool, and leave a NaN payload untouched by numeric encoding. */
static int fixed_vectors(void) {
    const uasset_container_write_schema_step bool_schema[] = {
        {ARRAY, 0}, {OPTIONAL, 0}, {BOOLEAN, 0}};
    uasset_container_write_node bool_nodes[] = {
        {.kind = ARRAY, .child_count = 3U},    {.kind = OPTIONAL},
        {.kind = OPTIONAL, .child_count = 1U}, {.kind = BOOLEAN, .value.boolean = 0U},
        {.kind = OPTIONAL, .child_count = 1U}, {.kind = BOOLEAN, .value.boolean = 1U}};
    const uint8_t le_bool[] = {3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1};
    const uint8_t be_bool[] = {0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1};
    REQUIRE(expect_value(bool_schema, LENGTH(bool_schema), bool_nodes, LENGTH(bool_nodes), 0U, NULL,
                         le_bool, sizeof le_bool));
    REQUIRE(expect_value(bool_schema, LENGTH(bool_schema), bool_nodes, LENGTH(bool_nodes), 1U, NULL,
                         be_bool, sizeof be_bool));
    const uasset_container_write_node empty_array[] = {{.kind = ARRAY}};
    const uint8_t le_empty[] = {0, 0, 0, 0};
    REQUIRE(expect_value(bool_schema, LENGTH(bool_schema), empty_array, LENGTH(empty_array), 0U,
                         NULL, le_empty, sizeof le_empty));

    const uasset_container_write_schema_step float_schema[] = {
        {OPTIONAL, 0}, {ARRAY, 0}, {NUMERIC, UASSET_NUMERIC_FLOAT}};
    uasset_container_write_node float_nodes[] = {
        {.kind = OPTIONAL, .child_count = 1U},
        {.kind = ARRAY, .child_count = 1U},
        {.kind = NUMERIC, .value.numeric.kind = UASSET_NUMERIC_FLOAT}};
    const uint32_t pattern = UINT32_C(0x7FC12345);
    memcpy(&float_nodes[2].value.numeric.value.f32, &pattern, sizeof pattern);
    const uint8_t le_float[] = {1, 0, 0, 0, 1, 0, 0, 0, 0x45, 0x23, 0xC1, 0x7F};
    const uint8_t be_float[] = {0, 0, 0, 1, 0, 0, 0, 1, 0x7F, 0xC1, 0x23, 0x45};
    REQUIRE(expect_value(float_schema, LENGTH(float_schema), float_nodes, LENGTH(float_nodes), 0U,
                         NULL, le_float, sizeof le_float));
    REQUIRE(expect_value(float_schema, LENGTH(float_schema), float_nodes, LENGTH(float_nodes), 1U,
                         NULL, be_float, sizeof be_float));
    float_nodes[2].value.numeric.kind = UASSET_NUMERIC_UINT32;
    REQUIRE(expect_failure(float_schema, LENGTH(float_schema), float_nodes, LENGTH(float_nodes), 0U,
                           NULL, UASSET_ERROR_INVALID_ARGUMENT));

    const uasset_container_write_schema_step name_schema[] = {{OPTIONAL, 0}, {NAME, 0}};
    uasset_container_write_node name_nodes[] = {{.kind = OPTIONAL, .child_count = 1U},
                                                {.kind = NAME, .value.name = {1, -101}}};
    const uint8_t le_name[] = {1, 0, 0, 0, 1, 0, 0, 0, 0x9B, 0xFF, 0xFF, 0xFF};
    uasset_package* package = uasset_package_create(NULL);
    REQUIRE(package != NULL);
    uint32_t index = 0U;
    REQUIRE(uasset_package_add_name(package, "ExistingName", &index, NULL) == UASSET_OK &&
            index == 1U);
    REQUIRE(expect_value(name_schema, LENGTH(name_schema), name_nodes, LENGTH(name_nodes), 0U,
                         package, le_name, sizeof le_name));
    REQUIRE(expect_failure(name_schema, LENGTH(name_schema), name_nodes, LENGTH(name_nodes), 1U,
                           package, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(expect_failure(name_schema, LENGTH(name_schema), name_nodes, LENGTH(name_nodes), 0U,
                           NULL, UASSET_ERROR_INVALID_ARGUMENT));
    const uasset_container_write_node unset[] = {{.kind = OPTIONAL}};
    REQUIRE(expect_failure(name_schema, LENGTH(name_schema), unset, LENGTH(unset), 0U, NULL,
                           UASSET_ERROR_INVALID_ARGUMENT));
    name_nodes[1].value.name.index = 2;
    REQUIRE(expect_failure(name_schema, LENGTH(name_schema), name_nodes, LENGTH(name_nodes), 0U,
                           package, UASSET_ERROR_INVALID_ARGUMENT));
    name_nodes[1].value.name.index = -1;
    REQUIRE(expect_failure(name_schema, LENGTH(name_schema), name_nodes, LENGTH(name_nodes), 0U,
                           package, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(uasset_package_name_count(package) == 2U);
    uasset_package_release(package);

    bool_nodes[5].value.boolean = 2U;
    REQUIRE(expect_failure(bool_schema, LENGTH(bool_schema), bool_nodes, LENGTH(bool_nodes), 0U,
                           NULL, UASSET_ERROR_INVALID_ARGUMENT));
    bool_nodes[5].value.boolean = 1U;
    bool_nodes[4].child_count = 2U;
    REQUIRE(expect_failure(bool_schema, LENGTH(bool_schema), bool_nodes, LENGTH(bool_nodes), 0U,
                           NULL, UASSET_ERROR_INVALID_ARGUMENT));
    return 1;
}

/* Verify the public payload is accepted under a matching independently
 * framed UE5 modern tag, after a real package write and reopen. */
static size_t put_word(uint8_t* data, size_t position, uint32_t word) {
    for (unsigned i = 0U; i < 4U; ++i)
        data[position++] = (uint8_t)(word >> (8U * i));
    return position;
}

static size_t put_fname(uint8_t* data, size_t position, uint32_t index) {
    return put_word(data, put_word(data, position, index), 0U);
}

static int replay_opened_package(const uasset_container_write_schema_step* schema,
                                 size_t schema_count, const uint8_t* value, size_t size) {
    enum {
        NONE,
        CORE,
        PACKAGE,
        CLASS,
        OBJECT,
        ASSET,
        FIELD,
        ARRAY_TYPE,
        OPTIONAL_TYPE,
        STRING_TYPE
    };
    static const char* const name_text[] = {
        "None",  "/Script/CoreUObject", "Package",          "Class",      "Object", "Asset",
        "Field", "ArrayProperty",       "OptionalProperty", "StrProperty"};
    uint8_t payload[128];
    REQUIRE(size <= sizeof payload - 73U);
    payload[0] = 0x95U;
    payload[1] = 0x28U;
    size_t pos = put_fname(payload, 2U, FIELD);
    pos = put_word(payload, put_fname(payload, pos, ARRAY_TYPE), 1U);
    pos = put_word(payload, put_fname(payload, pos, OPTIONAL_TYPE), 1U);
    pos = put_word(payload, put_fname(payload, pos, ARRAY_TYPE), 1U);
    pos = put_word(payload, put_fname(payload, pos, STRING_TYPE), 0U);
    pos = put_word(payload, pos, (uint32_t)size);
    payload[pos++] = 0U;
    memcpy(payload + pos, value, size);
    pos = put_fname(payload, pos + size, NONE);
    const uasset_tagged_stream_range range = {.export_index = 0U, .offset = 2U, .length = pos - 2U};
    payload[pos++] = 0x7FU;

    uasset_package* package = uasset_package_create(NULL);
    REQUIRE(package != NULL);
    uint32_t index = 0U;
    for (unsigned i = CORE; i < LENGTH(name_text); ++i) {
        REQUIRE(uasset_package_add_name(package, name_text[i], &index, NULL) == UASSET_OK &&
                index == i);
    }
    uasset_import_info import = {0};
    import.class_package.index = CORE;
    import.class_name.index = PACKAGE;
    import.object_name.index = CORE;
    REQUIRE(uasset_package_add_import(package, &import, &index, NULL) == UASSET_OK);
    import.class_name.index = CLASS;
    import.outer_index = -1;
    import.object_name.index = OBJECT;
    REQUIRE(uasset_package_add_import(package, &import, &index, NULL) == UASSET_OK);
    uasset_export_info data = {0};
    data.class_index = -2;
    data.object_name.index = ASSET;
    data.first_export_dependency = -1;
    REQUIRE(uasset_package_add_export(package, &data, payload, pos, &index, NULL) == UASSET_OK &&
            index == 0U);

    uint8_t* saved = NULL;
    size_t saved_size = 0U;
    uasset_write_options write = {0};
    uasset_write_options_init(&write);
    write.verify_saved_hash = 1U;
    write.verify_after_write = 1U;
    REQUIRE(uasset_package_write_memory(package, &write, &saved, &saved_size, NULL) == UASSET_OK);
    uasset_package_release(package);
    uasset_open_options open = {0};
    uasset_open_options_init(&open);
    open.verify_saved_hash = 1U;
    package = uasset_package_open_memory(saved, saved_size, &open, NULL);
    REQUIRE(package != NULL);
    const uint8_t* actual = NULL;
    size_t actual_size = 0U;
    REQUIRE(uasset_package_get_export_payload(package, 0U, &actual, &actual_size, NULL) ==
            UASSET_OK);
    REQUIRE(actual != NULL && actual_size == pos && memcmp(actual, payload, pos) == 0);

    uasset_string_container* snapshot = NULL;
    REQUIRE(uasset_package_read_string_container(package, &range, 0U, &snapshot, NULL) ==
            UASSET_OK);
    uasset_package_release(package);
    uasset_buffer_release(saved);
    uasset_container_write_node replay[10] = {0};
    uasset_fstring_value* copied_strings[LENGTH(replay)] = {0};
    REQUIRE(uasset_string_container_count(snapshot) == LENGTH(replay));
    unsigned string_count = 0U;
    for (uint32_t i = 0U; i < LENGTH(replay); ++i) {
        uasset_string_container_node_info node = {0};
        REQUIRE(uasset_string_container_get(snapshot, i, &node, NULL) == UASSET_OK);
        replay[i].kind = node.layout.kind;
        replay[i].child_count = node.layout.child_count;
        if (node.layout.kind == STRING) {
            uasset_container_fstring_wire_view wire = {0};
            REQUIRE(uasset_string_container_get_fstring_wire(snapshot, i, &wire, NULL) ==
                    UASSET_OK);
            REQUIRE(uasset_fstring_decode(wire.swapped, wire.data, wire.size,
                                          &copied_strings[string_count], NULL) == UASSET_OK);
            replay[i].value.fstring = copied_strings[string_count++];
        }
    }
    uasset_string_container_release(snapshot);
    REQUIRE(string_count == 4U);
    const int matched =
        expect_value(schema, schema_count, replay, LENGTH(replay), 0U, NULL, value, size);
    for (unsigned i = 0U; i < string_count; ++i)
        uasset_fstring_release(copied_strings[i]);
    return matched;
}

static int string_vectors(void) {
    static const uasset_container_write_schema_step schema[] = {
        {ARRAY, 0}, {OPTIONAL, 0}, {ARRAY, 0}, {STRING, 0}};
    static const uint8_t ansi[] = {0xE9, 0xFF};
    static const uint16_t surrogate_pair[] = {0xD83D, 0xDE03};
    const uasset_fstring_view views[] = {
        {.form = UASSET_FSTRING_ANSI, .units = LENGTH(ansi), .ansi = ansi},
        {.form = UASSET_FSTRING_UTF16, .units = LENGTH(surrogate_pair), .utf16 = surrogate_pair},
        {.form = UASSET_FSTRING_EMPTY}};
    const uint8_t legacy_empty[] = {1, 0, 0, 0, 0};
    uasset_fstring_value* strings[4] = {0};
    REQUIRE(uasset_fstring_create(&views[0], &strings[0], NULL) == UASSET_OK);
    REQUIRE(uasset_fstring_create(&views[1], &strings[1], NULL) == UASSET_OK);
    REQUIRE(uasset_fstring_decode(0U, legacy_empty, sizeof legacy_empty, &strings[2], NULL) ==
            UASSET_OK);
    REQUIRE(uasset_fstring_create(&views[2], &strings[3], NULL) == UASSET_OK);
    uasset_container_write_node nodes[] = {{.kind = ARRAY, .child_count = 3U},
                                           {.kind = OPTIONAL},
                                           {.kind = OPTIONAL, .child_count = 1U},
                                           {.kind = ARRAY},
                                           {.kind = OPTIONAL, .child_count = 1U},
                                           {.kind = ARRAY, .child_count = 4U},
                                           {.kind = STRING, .value.fstring = strings[0]},
                                           {.kind = STRING, .value.fstring = strings[1]},
                                           {.kind = STRING, .value.fstring = strings[2]},
                                           {.kind = STRING, .value.fstring = strings[3]}};
    static const uint8_t le[] = {
        3,    0,    0,    0,    0,    0, 0, 0, 1, 0, 0, 0,    0,    0, 0,    0,    1,
        0,    0,    0,    4,    0,    0, 0, 3, 0, 0, 0, 0xE9, 0xFF, 0, 0xFD, 0xFF, 0xFF,
        0xFF, 0x3D, 0xD8, 0x03, 0xDE, 0, 0, 1, 0, 0, 0, 0,    0,    0, 0,    0};
    static const uint8_t be[] = {
        0,    0,    0,    3,    0,    0, 0, 0, 0, 0, 0, 1,    0,    0, 0,    0,    0,
        0,    0,    1,    0,    0,    0, 4, 0, 0, 0, 3, 0xE9, 0xFF, 0, 0xFF, 0xFF, 0xFF,
        0xFD, 0xD8, 0x3D, 0xDE, 0x03, 0, 0, 0, 0, 0, 1, 0,    0,    0, 0,    0};
    REQUIRE(expect_value(schema, LENGTH(schema), nodes, LENGTH(nodes), 1U, NULL, be, sizeof be));

    uint8_t* owned = NULL;
    size_t owned_size = 0U;
    REQUIRE(uasset_encode_container_value(schema, LENGTH(schema), nodes, LENGTH(nodes), 0U, NULL,
                                          &owned, &owned_size, NULL) == UASSET_OK);
    nodes[6].value.fstring = NULL;
    REQUIRE(expect_failure(schema, LENGTH(schema), nodes, LENGTH(nodes), 0U, NULL,
                           UASSET_ERROR_INVALID_ARGUMENT));
    for (unsigned i = 0U; i < LENGTH(strings); ++i)
        uasset_fstring_release(strings[i]);
    REQUIRE(owned != NULL && owned_size == sizeof le && memcmp(owned, le, sizeof le) == 0);
    const int replayed = replay_opened_package(schema, LENGTH(schema), owned, owned_size);
    uasset_buffer_release(owned);
    REQUIRE(replayed);

    return 1;
}

static int invalid_structure(void) {
    const uasset_container_write_schema_step schema[] = {{OPTIONAL, 0}, {BOOLEAN, 0}};
    uasset_container_write_node nodes[] = {{.kind = OPTIONAL, .child_count = 1U},
                                           {.kind = BOOLEAN, .value.boolean = 1U},
                                           {.kind = BOOLEAN}};
    REQUIRE(
        expect_failure(NULL, LENGTH(schema), nodes, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(expect_failure(schema, 1U, nodes, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(
        expect_failure(schema, LENGTH(schema), NULL, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 0U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 2U, 2U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 1U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 3U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    nodes[0].child_count = 2U;
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 3U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    nodes[0].child_count = 1U;
    uint8_t* out = NULL;
    size_t size = 7U;
    REQUIRE(uasset_encode_container_value(schema, LENGTH(schema), nodes, 2U, 0U, NULL, NULL, &size,
                                          NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
            size == 7U);
    REQUIRE(uasset_encode_container_value(schema, LENGTH(schema), nodes, 2U, 0U, NULL, &out, NULL,
                                          NULL) == UASSET_ERROR_INVALID_ARGUMENT &&
            out == NULL);

    nodes[1].kind = NAME;
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    nodes[1].kind = BOOLEAN;
    nodes[1].child_count = 1U;
    REQUIRE(
        expect_failure(schema, LENGTH(schema), nodes, 2U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    nodes[0].child_count = 0U;
    const uasset_container_write_schema_step bad_schemas[][2] = {
        {{UASSET_FIXED_CONTAINER_MAP, 0}, {BOOLEAN, 0}},
        {{UASSET_FIXED_CONTAINER_SET, 0}, {BOOLEAN, 0}},
        {{BOOLEAN, 0}, {BOOLEAN, 0}},
        {{OPTIONAL, 0}, {ARRAY, 0}},
        {{OPTIONAL, 0}, {UINT32_MAX, 0}},
        {{OPTIONAL, 0}, {BOOLEAN, UASSET_NUMERIC_INT32}},
        {{OPTIONAL, UASSET_NUMERIC_INT32}, {BOOLEAN, 0}},
        {{OPTIONAL, 0}, {NUMERIC, UINT32_MAX}}};
    for (unsigned i = 0U; i < LENGTH(bad_schemas); ++i) {
        REQUIRE(
            expect_failure(bad_schemas[i], 2U, nodes, 1U, 0U, NULL, UASSET_ERROR_INVALID_ARGUMENT));
    }
    return 1;
}

static int limits(void) {
    const uasset_container_write_schema_step bool_schema[] = {{ARRAY, 0}, {BOOLEAN, 0}};
    const uasset_container_write_schema_step string_schema[] = {{ARRAY, 0}, {STRING, 0}};
    uasset_container_write_schema_step deep[34];
    for (unsigned i = 0U; i < LENGTH(deep); ++i)
        deep[i] = (uasset_container_write_schema_step){OPTIONAL, 0};
    uasset_container_write_node unset = {.kind = OPTIONAL};
    const uint8_t zero[] = {0, 0, 0, 0};
    deep[32] = (uasset_container_write_schema_step){BOOLEAN, 0};
    REQUIRE(expect_value(deep, 33U, &unset, 1U, 0U, NULL, zero, sizeof zero));
    uasset_container_write_node deep_nodes[33];
    uint8_t deep_golden[32U * 4U + 1U] = {0};
    for (unsigned i = 0U; i < 32U; ++i) {
        deep_nodes[i] = (uasset_container_write_node){.kind = OPTIONAL, .child_count = 1U};
        deep_golden[i * 4U] = 1U;
    }
    deep_nodes[32] = (uasset_container_write_node){.kind = BOOLEAN, .value.boolean = 1U};
    deep_golden[32U * 4U] = 1U;
    REQUIRE(expect_value(deep, 33U, deep_nodes, LENGTH(deep_nodes), 0U, NULL, deep_golden,
                         sizeof deep_golden));
    deep[32].kind = OPTIONAL;
    deep[33] = (uasset_container_write_schema_step){BOOLEAN, 0};
    REQUIRE(expect_failure(deep, LENGTH(deep), &unset, 1U, 0U, NULL,
                           UASSET_ERROR_UNSUPPORTED_OPERATION));

    const size_t node_limit = 65536U;
    uasset_container_write_node* nodes = calloc(node_limit + 1U, sizeof *nodes);
    uint8_t* golden = calloc(node_limit + 3U, 1U);
    REQUIRE(nodes != NULL && golden != NULL);
    nodes[0] =
        (uasset_container_write_node){.kind = ARRAY, .child_count = (uint32_t)node_limit - 1U};
    for (size_t i = 1U; i < node_limit; ++i)
        nodes[i].kind = BOOLEAN;
    golden[0] = golden[1] = 0xFFU;
    REQUIRE(expect_value(bool_schema, 2U, nodes, node_limit, 0U, NULL, golden, node_limit + 3U));
    REQUIRE(expect_failure(bool_schema, 2U, nodes, node_limit + 1U, 0U, NULL,
                           UASSET_ERROR_UNSUPPORTED_OPERATION));
    free(golden);

    uasset_fstring_value* empty = NULL;
    const uasset_fstring_view empty_view = {.form = UASSET_FSTRING_EMPTY};
    REQUIRE(uasset_fstring_create(&empty_view, &empty, NULL) == UASSET_OK);
    const size_t string_limit = 8192U;
    nodes[0].child_count = (uint32_t)string_limit;
    for (size_t i = 1U; i <= string_limit + 1U; ++i)
        nodes[i] = (uasset_container_write_node){.kind = STRING, .value.fstring = empty};
    golden = calloc((string_limit + 1U) * 4U, 1U);
    REQUIRE(golden != NULL);
    golden[1] = 0x20U;
    REQUIRE(expect_value(string_schema, 2U, nodes, string_limit + 1U, 0U, NULL, golden,
                         (string_limit + 1U) * 4U));
    nodes[0].child_count++;
    REQUIRE(expect_failure(string_schema, 2U, nodes, string_limit + 2U, 0U, NULL,
                           UASSET_ERROR_UNSUPPORTED_OPERATION));
    free(golden);

    const size_t wire_limit = 4U * 1024U * 1024U;
    const size_t wide_units = (wire_limit / 2U - 6U) / 2U; /* 4-byte count, 2-byte terminator. */
    uint16_t* wide = calloc(wide_units, sizeof *wide);
    REQUIRE(wide != NULL);
    wide[0] = 0x00E9U;
    uasset_fstring_value* large = NULL;
    const uasset_fstring_view wide_view = {
        .form = UASSET_FSTRING_UTF16, .units = wide_units, .utf16 = wide};
    REQUIRE(uasset_fstring_create(&wide_view, &large, NULL) == UASSET_OK);
    free(wide);
    nodes[0].child_count = 2U;
    nodes[1].value.fstring = nodes[2].value.fstring = large;
    uint8_t* encoded = NULL;
    size_t size = 0U;
    REQUIRE(uasset_encode_container_value(string_schema, 2U, nodes, 3U, 0U, NULL, &encoded, &size,
                                          NULL) == UASSET_OK &&
            size == wire_limit + 4U);
    REQUIRE(encoded[8] == 0xE9U && encoded[8 + wire_limit / 2U] == 0xE9U);
    uasset_buffer_release(encoded);
    nodes[0].child_count = 3U;
    REQUIRE(
        expect_failure(string_schema, 2U, nodes, 4U, 0U, NULL, UASSET_ERROR_UNSUPPORTED_OPERATION));
    uasset_fstring_release(large);
    uasset_fstring_release(empty);
    free(nodes);
    return 1;
}

int main(void) {
    return fixed_vectors() && string_vectors() && invalid_structure() && limits() ? 0 : 1;
}
