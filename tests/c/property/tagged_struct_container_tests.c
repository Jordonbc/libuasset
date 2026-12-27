// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define REQUIRE(condition)                                                                         \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            return 0;                                                                              \
        }                                                                                          \
    } while (0)

enum {
    N_NONE,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_EXPORT,
    N_STRUCT_PROPERTY,
    N_STRUCT_NAME,
    N_SCRIPT_PATH,
    N_RECORD_FIELD,
    N_ARRAY_FIELD,
    N_SIBLING,
    N_INT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_OPTIONAL_PROPERTY,
    N_STRING_PROPERTY,
    N_BOOL_PROPERTY,
    N_SECOND_ARRAY_FIELD,
    N_TOTAL
};

static const char* const GNames[N_TOTAL] = {"None",
                                            "/Script/CoreUObject",
                                            "Package",
                                            "Class",
                                            "Object",
                                            "ContainerFixture",
                                            "StructProperty",
                                            "OuterRecord",
                                            "/Game/Synthetic",
                                            "RecordField",
                                            "Samples",
                                            "Unchanged",
                                            "IntProperty",
                                            "ArrayProperty",
                                            "OptionalProperty",
                                            "StrProperty",
                                            "BoolProperty",
                                            "Flags"};

static const uasset_name_ref GNone = {N_NONE, 0};

static uasset_package* make_package(void) {
    uasset_package* package = uasset_package_create(NULL);
    if (package == NULL)
        return NULL;
    for (uint32_t i = 1U; i < N_TOTAL; ++i) {
        uint32_t got = UINT32_MAX;
        if (uasset_package_add_name(package, GNames[i], &got, NULL) != UASSET_OK || got != i) {
            uasset_package_release(package);
            return NULL;
        }
    }
    return package;
}

static uasset_tagged_struct_field field(int32_t name, int32_t type, uint32_t kind) {
    uasset_tagged_struct_field result = {0};
    result.name.index = name;
    result.type_name.index = type;
    result.kind = kind;
    return result;
}

static uasset_container_write_node value(uint32_t kind, uint32_t count) {
    uasset_container_write_node result = {0};
    result.kind = kind;
    result.child_count = count;
    return result;
}

static size_t word(uint8_t* data, size_t at, uint32_t n) {
    for (unsigned i = 0U; i < 4U; ++i)
        data[at++] = (uint8_t)(n >> (8U * i));
    return at;
}

static size_t name(uint8_t* data, size_t at, uint32_t index) {
    return word(data, word(data, at, index), 0U);
}

static size_t type(uint8_t* data, size_t at, uint32_t index, uint32_t arity) {
    return word(data, name(data, at, index), arity);
}

static const uint8_t GGoldenValue[] = {
    3, 0, 0, 0,                /* Array count */
    0, 0, 0, 0,                /* Optional unset */
    1, 0, 0, 0, 0,    0, 0, 0, /* Optional present, array empty */
    1, 0, 0, 0, 1,    0, 0, 0, /* Optional present, one element */
    2, 0, 0, 0, 0xE9, 0        /* One raw ANSI unit, not interpreted as UTF-8 */
};

static size_t golden_stream(uint8_t* bytes) {
    size_t at = name(bytes, 0U, N_RECORD_FIELD);
    at = type(bytes, at, N_STRUCT_PROPERTY, 1U);
    at = type(bytes, at, N_STRUCT_NAME, 1U);
    at = type(bytes, at, N_SCRIPT_PATH, 0U);
    const size_t declared_size = at;
    at = word(bytes, at, 0U);
    bytes[at++] = 0U;
    const size_t nested_start = at;
    at = name(bytes, at, N_ARRAY_FIELD);
    at = type(bytes, at, N_ARRAY_PROPERTY, 1U);
    at = type(bytes, at, N_OPTIONAL_PROPERTY, 1U);
    at = type(bytes, at, N_ARRAY_PROPERTY, 1U);
    at = type(bytes, at, N_STRING_PROPERTY, 0U);
    at = word(bytes, at, (uint32_t)sizeof GGoldenValue);
    bytes[at++] = 0U;
    memcpy(bytes + at, GGoldenValue, sizeof GGoldenValue);
    at += sizeof GGoldenValue;

    at = name(bytes, at, N_SIBLING);
    at = type(bytes, at, N_INT_PROPERTY, 0U);
    at = word(bytes, at, 4U);
    bytes[at++] = 0U;
    at = word(bytes, at, 42U);
    at = name(bytes, at, N_NONE);
    word(bytes, declared_size, (uint32_t)(at - nested_start));
    return name(bytes, at, N_NONE);
}

static int reopen_and_read(uasset_package* package, const uint8_t* wire, size_t size) {
    uasset_import_info import = {0};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    uint32_t slot = UINT32_MAX;
    REQUIRE(uasset_package_add_import(package, &import, &slot, NULL) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = N_OBJECT;
    REQUIRE(uasset_package_add_import(package, &import, &slot, NULL) == UASSET_OK);
    uasset_export_info entry = {0};
    entry.class_index = -2;
    entry.object_name.index = N_EXPORT;
    entry.first_export_dependency = -1;
    REQUIRE(uasset_package_add_export(package, &entry, wire, size, &slot, NULL) == UASSET_OK &&
            slot == 0U);

    uasset_write_options write = {0};
    uasset_write_options_init(&write);
    write.verify_after_write = 1U;
    write.verify_saved_hash = 1U;
    uint8_t* bytes = NULL;
    size_t package_size = 0U;
    REQUIRE(uasset_package_write_memory(package, &write, &bytes, &package_size, NULL) == UASSET_OK);
    uasset_open_options open = {0};
    uasset_open_options_init(&open);
    open.verify_saved_hash = 1U;
    uasset_package* reopened = uasset_package_open_memory(bytes, package_size, &open, NULL);
    REQUIRE(reopened != NULL);
    const uint8_t* replay = NULL;
    size_t replay_size = 0U;
    REQUIRE(uasset_package_get_export_payload(reopened, 0U, &replay, &replay_size, NULL) ==
            UASSET_OK);
    REQUIRE(replay_size == size && memcmp(replay, wire, size) == 0);

    uasset_tagged_stream_range range = {.length = size, .export_index = 0U};
    uasset_tagged_property_list* tags = NULL;
    REQUIRE(uasset_package_read_tagged_properties(reopened, &range, &tags, NULL) == UASSET_OK);
    REQUIRE(uasset_tagged_property_list_count(tags) == 1U);
    uasset_tagged_property_info item = {0};
    REQUIRE(uasset_tagged_property_list_get(tags, 0U, &item, NULL) == UASSET_OK);
    REQUIRE(item.modern && item.root_type.index == N_STRUCT_PROPERTY &&
            item.value_size + item.value_offset + 8U == size);
    range.offset = item.value_offset;
    range.length = item.value_size;
    uasset_tagged_property_list_release(tags);
    tags = NULL;

    REQUIRE(uasset_package_read_tagged_properties(reopened, &range, &tags, NULL) == UASSET_OK);
    REQUIRE(uasset_tagged_property_list_count(tags) == 2U);
    REQUIRE(uasset_tagged_property_list_get(tags, 0U, &item, NULL) == UASSET_OK);
    REQUIRE(item.name.index == N_ARRAY_FIELD && item.root_type.index == N_ARRAY_PROPERTY &&
            item.declared_size == (int32_t)sizeof GGoldenValue &&
            item.value_size == sizeof GGoldenValue);
    uasset_tagged_property_list_release(tags);

    uasset_numeric_value sibling = {0};
    REQUIRE(uasset_package_get_numeric_property(reopened, &range, 1U, &sibling, NULL) ==
                UASSET_OK &&
            sibling.kind == UASSET_NUMERIC_INT32 && sibling.value.i32 == 42);
    uasset_string_container* snapshot = NULL;
    REQUIRE(uasset_package_read_string_container(reopened, &range, 0U, &snapshot, NULL) ==
            UASSET_OK);
    REQUIRE(uasset_string_container_count(snapshot) == 7U);
    uasset_package_release(reopened);
    uasset_buffer_release(bytes);

    uasset_string_container_node_info node = {0};
    REQUIRE(uasset_string_container_get(snapshot, 1U, &node, NULL) == UASSET_OK &&
            node.layout.kind == UASSET_FIXED_CONTAINER_OPTIONAL && node.layout.child_count == 0U);
    REQUIRE(uasset_string_container_get(snapshot, 2U, &node, NULL) == UASSET_OK &&
            (node.layout.flags & UASSET_FIXED_CONTAINER_OPTIONAL_PRESENT) != 0U);
    REQUIRE(uasset_string_container_get(snapshot, 3U, &node, NULL) == UASSET_OK &&
            node.layout.kind == UASSET_FIXED_CONTAINER_ARRAY && node.layout.child_count == 0U);
    REQUIRE(uasset_string_container_get(snapshot, 6U, &node, NULL) == UASSET_OK &&
            node.layout.kind == UASSET_STRING_CONTAINER_FSTRING &&
            node.string_form == UASSET_FSTRING_ANSI);
    uasset_container_fstring_wire_view str = {0};
    REQUIRE(uasset_string_container_get_fstring_wire(snapshot, 6U, &str, NULL) == UASSET_OK);
    REQUIRE(str.size == 6U && str.swapped == 0U && str.data[4] == 0xE9U && str.data[5] == 0U);
    uasset_string_container_release(snapshot);
    return 1;
}

static int rejects(uasset_package* package, const uasset_tagged_struct_field* fields, size_t count,
                   uasset_status expected) {
    uint8_t marker = 0xD2U;
    uint8_t* bytes = &marker;
    size_t size = 19U;
    uasset_error error = {0};
    REQUIRE(uasset_package_encode_tagged_struct_value(package, GNone, fields, count, &bytes, &size,
                                                      &error) == expected);
    REQUIRE(error.code == expected && bytes == &marker && size == 19U && marker == 0xD2U);
    return 1;
}

static int round_trip(void) {
    uasset_package* package = make_package();
    REQUIRE(package != NULL);
    const uasset_container_write_schema_step schema[] = {{UASSET_FIXED_CONTAINER_ARRAY, 0},
                                                         {UASSET_FIXED_CONTAINER_OPTIONAL, 0},
                                                         {UASSET_FIXED_CONTAINER_ARRAY, 0},
                                                         {UASSET_STRING_CONTAINER_FSTRING, 0}};
    uasset_name_ref type_names[] = {{N_ARRAY_PROPERTY, 0},
                                    {N_OPTIONAL_PROPERTY, 0},
                                    {N_ARRAY_PROPERTY, 0},
                                    {N_STRING_PROPERTY, 0}};
    const uint8_t opaque_ansi = 0xE9U;
    const uasset_fstring_view input = {
        .form = UASSET_FSTRING_ANSI, .units = 1U, .ansi = &opaque_ansi};
    uasset_fstring_value* text = NULL;
    REQUIRE(uasset_fstring_create(&input, &text, NULL) == UASSET_OK);
    uasset_container_write_node nodes[] = {
        value(UASSET_FIXED_CONTAINER_ARRAY, 3U),    value(UASSET_FIXED_CONTAINER_OPTIONAL, 0U),
        value(UASSET_FIXED_CONTAINER_OPTIONAL, 1U), value(UASSET_FIXED_CONTAINER_ARRAY, 0U),
        value(UASSET_FIXED_CONTAINER_OPTIONAL, 1U), value(UASSET_FIXED_CONTAINER_ARRAY, 1U),
        value(UASSET_STRING_CONTAINER_FSTRING, 0U)};
    nodes[6].value.fstring = text;
    uasset_tagged_struct_container container = {schema, type_names, COUNT(schema), nodes,
                                                COUNT(nodes)};
    uasset_tagged_struct_field children[] = {
        field(N_ARRAY_FIELD, N_ARRAY_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_CONTAINER),
        field(N_SIBLING, N_INT_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_NUMERIC)};
    children[0].value.container = &container;
    children[1].value.numeric.kind = UASSET_NUMERIC_INT32;
    children[1].value.numeric.value.i32 = 42;
    uasset_tagged_struct_field record_field =
        field(N_RECORD_FIELD, N_STRUCT_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_STRUCT);
    const uasset_name_ref outer[] = {{N_SCRIPT_PATH, 0}};
    record_field.value.children = (uasset_tagged_struct_children){
        {N_STRUCT_NAME, 0}, outer, 1U, NULL, children, COUNT(children)};

    uint8_t* out = NULL;
    size_t size = 0U;
    REQUIRE(uasset_package_encode_tagged_struct_value(package, GNone, &record_field, 1U, &out,
                                                      &size, NULL) == UASSET_OK);
    uint8_t golden[256];
    const size_t golden_size = golden_stream(golden);
    REQUIRE(out != NULL && size == golden_size && memcmp(out, golden, size) == 0);
    REQUIRE(uasset_package_name_count(package) == N_TOTAL &&
            uasset_package_export_count(package) == 0U);

    children[0].type_name.number = 1;
    REQUIRE(rejects(package, &record_field, 1U, UASSET_ERROR_INVALID_ARGUMENT));
    children[0].type_name.number = 0;
    type_names[3].index = N_INT_PROPERTY;
    REQUIRE(rejects(package, &record_field, 1U, UASSET_ERROR_INVALID_ARGUMENT));
    type_names[3].index = N_STRING_PROPERTY;
    container.nodes = NULL;
    REQUIRE(rejects(package, &record_field, 1U, UASSET_ERROR_INVALID_ARGUMENT));
    container.nodes = nodes;
    children[0].value.container = NULL;
    REQUIRE(rejects(package, &record_field, 1U, UASSET_ERROR_INVALID_ARGUMENT));
    REQUIRE(uasset_package_name_count(package) == N_TOTAL &&
            uasset_package_export_count(package) == 0U);

    uasset_fstring_release(text);
    REQUIRE(reopen_and_read(package, out, size));
    uasset_buffer_release(out);
    uasset_package_release(package);
    return 1;
}

static int global_budget(void) {
    uasset_package* package = make_package();
    REQUIRE(package != NULL);
    const uasset_container_write_schema_step schema[] = {{UASSET_FIXED_CONTAINER_ARRAY, 0},
                                                         {UASSET_FIXED_CONTAINER_BOOL, 0}};
    const uasset_name_ref type_names[] = {{N_ARRAY_PROPERTY, 0}, {N_BOOL_PROPERTY, 0}};
    const size_t exact = 32767U;
    uasset_container_write_node* nodes = calloc(exact + 1U, sizeof *nodes);
    REQUIRE(nodes != NULL);
    nodes[0] = value(UASSET_FIXED_CONTAINER_ARRAY, (uint32_t)(exact - 1U));
    for (size_t i = 1U; i <= exact; ++i)
        nodes[i].kind = UASSET_FIXED_CONTAINER_BOOL;
    uasset_tagged_struct_container container = {schema, type_names, COUNT(schema), nodes, exact};
    uasset_tagged_struct_field fields[] = {
        field(N_ARRAY_FIELD, N_ARRAY_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_CONTAINER),
        field(N_SECOND_ARRAY_FIELD, N_ARRAY_PROPERTY, UASSET_TAGGED_STRUCT_FIELD_CONTAINER)};
    fields[0].value.container = fields[1].value.container = &container;
    uint8_t* buffer = NULL;
    size_t size = 0U;
    /* Two generic fields plus their 32767 value records each: exactly 65536. */
    REQUIRE(uasset_package_encode_tagged_struct_value(package, GNone, fields, COUNT(fields),
                                                      &buffer, &size, NULL) == UASSET_OK);
    REQUIRE(buffer != NULL && size == 2U * (37U + 4U + exact - 1U) + 8U);
    uasset_buffer_release(buffer);
    nodes[0].child_count++;
    container.node_count++;
    REQUIRE(rejects(package, fields, COUNT(fields), UASSET_ERROR_UNSUPPORTED_OPERATION));
    free(nodes);
    uasset_package_release(package);
    return 1;
}

int main(void) {
    return round_trip() && global_budget() ? 0 : 1;
}
