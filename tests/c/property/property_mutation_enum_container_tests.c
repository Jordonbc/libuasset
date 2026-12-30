// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_mutation.h>
#include <libuasset/libuasset.h>

#include <stdio.h>
#include <string.h>

#include "support/property/property_mutation_fixture.h"

static int GFailures;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static uasset_enum_schema GEnumSchema;
static uasset_enum_member GEnumMembers[2];

static uasset_status enum_resolver_callback(void* user_data, const char* enum_path,
                                            const uasset_enum_schema** out_schema,
                                            uasset_error* error) {
    (void)user_data;
    (void)error;
    if (enum_path == NULL ||
        (strcmp(enum_path, "EnumPath") != 0 && strcmp(enum_path, "EnumPath(MyGame)") != 0)) {
        *out_schema = NULL;
        return UASSET_OK;
    }
    *out_schema = &GEnumSchema;
    return UASSET_OK;
}

static uasset_status allow_all(void* user_data, const char* enum_type_path, const char* entry_name,
                               uasset_error* error) {
    (void)user_data;
    (void)error;
    if (strcmp(enum_type_path, "EnumPath") != 0 || entry_name == NULL) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    return strcmp(entry_name, "Munich") == 0 || strcmp(entry_name, "Extra") == 0 ||
                   strcmp(entry_name, "Target") == 0 || strcmp(entry_name, "Other") == 0
               ? UASSET_OK
               : UASSET_ERROR_INVALID_ARGUMENT;
}

static void declare_core_object_version(uasset_package* package, uasset_error* error) {
    const uasset_custom_version_key core_object = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U,
                                                   0x262A717EU};
    CHECK(uasset_package_declare_custom_version(package, core_object, 4, error) == UASSET_OK);
}

static void check_enum_text(uasset_package* package, const char* property, const char* expected) {
    uasset_property_value* decoded = NULL;
    CHECK(pm_decode_property_named(package, 0U, property, &decoded, NULL));
    if (decoded != NULL) {
        uasset_string text = {0};
        const uasset_status status = uasset_property_value_get_name_text(decoded, 0U, &text, NULL);
        CHECK(status == UASSET_OK && pm_string_equals(&text, expected));
        uasset_property_value_release(decoded);
    }
}

static uasset_package* make_enum_package(const pm_wire* stream, uasset_error* error);

/* Modern tagged EnumProperty replacement encodes the approved entry FName. */
static void test_tagged_enum_replacement(void) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type enum_nodes[] = {
        {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 0U}, {PM_N_BYTE_PROPERTY, 0U}};
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_nodes, 3U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = make_enum_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    const uasset_property_path_segment path[] = {pm_field_segment("EnumName")};
    uasset_property_mutation_value replacement = pm_value(UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME);
    replacement.text = "Extra";
    uasset_property_mutation mutation =
        pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
    /* Without a resolver the mutation fails unchanged. */
    uint8_t before[4096];
    size_t before_size = 0U;
    CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_SCHEMA_UNRESOLVED);
    uint8_t after[4096];
    size_t after_size = 0U;
    CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);

    memset(&GEnumSchema, 0, sizeof(GEnumSchema));
    GEnumSchema.struct_size = (uint32_t)sizeof(GEnumSchema);
    GEnumMembers[0].name = "Munich";
    GEnumMembers[0].value = 1;
    GEnumMembers[1].name = "Extra";
    GEnumMembers[1].value = 2;
    GEnumSchema.members = GEnumMembers;
    GEnumSchema.member_count = 2U;
    GEnumSchema.underlying_width = 8U;
    uasset_property_mutation_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    context.enum_resolver = enum_resolver_callback;
    const uasset_status enum_status =
        uasset_package_apply_property_mutation(package, 0U, &mutation, &context, &error);
    if (enum_status != UASSET_OK) {
        fprintf(stderr, "enum status %d: %s\n", (int)enum_status, error.message);
    }
    CHECK(enum_status == UASSET_OK);
    check_enum_text(package, "EnumName", "Extra");

    /* Invalid membership is rejected leaving payload unchanged. */
    CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
    replacement.text = "NotAnEntry";
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, &context, &error) !=
          UASSET_OK);
    CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
    uasset_package_release(package);
}

/* Container map enum key/value leaves encode the approved entry FName. */
static pm_wire build_enum_map_stream(void) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type map_nodes[] = {{PM_N_MAP_PROPERTY, 2U},  {PM_N_ENUM_PROPERTY, 2U},
                                 {PM_N_ENUM_PATH, 0U},     {PM_N_BYTE_PROPERTY, 0U},
                                 {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 0U},
                                 {PM_N_BYTE_PROPERTY, 0U}};
    pm_i32(&value, 0, 0); /* no removal keys */
    pm_i32(&value, 1, 0); /* one entry */
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 7U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    return stream;
}

static uasset_package* make_enum_package(const pm_wire* stream, uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    declare_core_object_version(package, error);
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream->bytes, stream->pos, &export_index, error) !=
            UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static uasset_package* open_map_package(uasset_error* error) {
    const pm_wire stream = build_enum_map_stream();
    return make_enum_package(&stream, error);
}

static void check_map_pair(uasset_package* package, uint32_t entry_index, const char* expected_key,
                           const char* expected_value) {
    uasset_property_value* decoded = NULL;
    CHECK(pm_decode_property_named(package, 0U, "MapValue", &decoded, NULL));
    if (decoded == NULL) {
        return;
    }
    uasset_value_node_info root;
    memset(&root, 0, sizeof(root));
    CHECK(uasset_property_value_get_node(decoded, 0U, &root, NULL) == UASSET_OK);
    uint32_t entry = root.first_child;
    for (uint32_t index = 0U; index < entry_index && entry != UASSET_VALUE_NO_INDEX; ++index) {
        uasset_value_node_info info;
        memset(&info, 0, sizeof(info));
        CHECK(uasset_property_value_get_node(decoded, entry, &info, NULL) == UASSET_OK);
        entry = info.next_sibling;
    }
    CHECK(entry != UASSET_VALUE_NO_INDEX);
    if (entry != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info pair;
        memset(&pair, 0, sizeof(pair));
        CHECK(uasset_property_value_get_node(decoded, entry, &pair, NULL) == UASSET_OK);
        const uint32_t key = pair.first_child;
        uasset_value_node_info key_info;
        memset(&key_info, 0, sizeof(key_info));
        CHECK(uasset_property_value_get_node(decoded, key, &key_info, NULL) == UASSET_OK);
        const uint32_t map_value = key_info.next_sibling;
        uasset_string text = {0};
        CHECK(uasset_property_value_get_name_text(decoded, key, &text, NULL) == UASSET_OK &&
              pm_string_equals(&text, expected_key));
        CHECK(uasset_property_value_get_name_text(decoded, map_value, &text, NULL) == UASSET_OK &&
              pm_string_equals(&text, expected_value));
    }
    uasset_property_value_release(decoded);
}

/* Advanced C API replaces a map enum value; the encoded leaf is decoded after write/reopen. */
static void test_map_enum_value_via_advanced_api(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_map_package(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    const uasset_property_path_segment path[] = {
        pm_field_segment("MapValue"),
        pm_container_segment(UASSET_PROPERTY_PATH_SEGMENT_MAP_VALUE, 0U)};
    uasset_property_mutation_value replacement = pm_value(UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME);
    replacement.text = "Extra";
    uasset_property_mutation mutation =
        pm_mutation(path, 2U, UASSET_PROPERTY_MUTATION_REPLACE, &replacement);
    uasset_property_mutation_context context;
    memset(&context, 0, sizeof(context));
    context.struct_size = (uint32_t)sizeof(context);
    context.enum_resolver = enum_resolver_callback;
    memset(&GEnumSchema, 0, sizeof(GEnumSchema));
    GEnumSchema.struct_size = (uint32_t)sizeof(GEnumSchema);
    GEnumMembers[0].name = "Munich";
    GEnumMembers[0].value = 1;
    GEnumMembers[1].name = "Extra";
    GEnumMembers[1].value = 2;
    GEnumSchema.members = GEnumMembers;
    GEnumSchema.member_count = 2U;
    GEnumSchema.underlying_width = 8U;
    const uasset_status map_status =
        uasset_package_apply_property_mutation(package, 0U, &mutation, &context, &error);
    if (map_status != UASSET_OK) {
        fprintf(stderr, "map status %d: %s\n", (int)map_status, error.message);
    }
    CHECK(map_status == UASSET_OK);
    check_map_pair(package, 0U, "Munich", "Extra");

    /* Invalid membership is refused leaving the map unchanged. */
    replacement.text = "MissingEntry";
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, &context, &error) !=
          UASSET_OK);
    check_map_pair(package, 0U, "Munich", "Extra");
    uasset_package_release(package);
}

/* Simple session map key/value enum edits with a callback and reopen check. */
static uasset_edit_property_request enum_request(const uasset_edit_path_step* path,
                                                 size_t path_count, uint32_t operation,
                                                 const uasset_edit_value* value,
                                                 uasset_edit_enum_resolver resolver) {
    uasset_edit_property_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = operation;
    request.path = path;
    request.path_count = path_count;
    request.value = value;
    request.enum_resolver = resolver;
    return request;
}

static uasset_edit_path_step edit_field(const char* name) {
    uasset_edit_path_step step;
    memset(&step, 0, sizeof(step));
    step.struct_size = (uint32_t)sizeof(step);
    step.kind = UASSET_EDIT_PATH_FIELD;
    step.name = name;
    return step;
}

static uasset_edit_path_step edit_index(uint32_t kind, uint32_t index) {
    uasset_edit_path_step step;
    memset(&step, 0, sizeof(step));
    step.struct_size = (uint32_t)sizeof(step);
    step.kind = kind;
    step.index = index;
    return step;
}

static uasset_edit_value edit_enum(const char* text) {
    uasset_edit_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_EDIT_VALUE_ENUM;
    value.text = text;
    return value;
}

static uasset_package* reopen_bytes(uasset_package* package, uasset_error* error) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    const uasset_status written = uasset_package_write_memory(package, NULL, &bytes, &size, error);
    uasset_package_release(package);
    CHECK(written == UASSET_OK && bytes != NULL && size > 0U);
    if (written != UASSET_OK || bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return NULL;
    }
    uasset_open_options options;
    memset(&options, 0, sizeof(options));
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_package* reopened = uasset_package_open_memory(bytes, size, &options, error);
    uasset_buffer_release(bytes);
    CHECK(reopened != NULL);
    return reopened;
}

static void test_map_enum_via_simple_session(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_map_package(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session == NULL) {
        uasset_package_release(package);
        return;
    }
    /* Replace the map entry's key and value with enum names. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_MAP_KEY, 0U)};
        uasset_edit_value value = edit_enum("Other");
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, allow_all);
        const uasset_status key_status =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (key_status != UASSET_OK) {
            fprintf(stderr, "key status %d: %s\n", (int)key_status, error.message);
        }
        CHECK(key_status == UASSET_OK);
        path[1] = edit_index(UASSET_EDIT_PATH_MAP_VALUE, 0U);
        value = edit_enum("Extra");
        request = enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, allow_all);
        const uasset_status value_status =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (value_status != UASSET_OK) {
            fprintf(stderr, "value status %d: %s\n", (int)value_status, error.message);
        }
        CHECK(value_status == UASSET_OK);
        /* Without a resolver container enum edits are refused unchanged. */
        request.enum_resolver = NULL;
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) != UASSET_OK);
        /* Rejected membership is refused unchanged. */
        value = edit_enum("MissingEntry");
        request = enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, allow_all);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) != UASSET_OK);
    }
    /* Insert a new map entry with an enum key and value. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = edit_enum("Target");
        uasset_edit_value map_value = edit_enum("Munich");
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.kind = UASSET_EDIT_VALUE_BOOL;
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, allow_all);
        const uasset_status inserted =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (inserted != UASSET_OK) {
            fprintf(stderr, "insert status %d: %s\n", (int)inserted, error.message);
        }
        CHECK(inserted == UASSET_OK);
    }
    const uasset_status committed = uasset_edit_session_commit(session, NULL, &error);
    if (committed != UASSET_OK) {
        fprintf(stderr, "commit status %d: %s\n", (int)committed, error.message);
    }
    CHECK(committed == UASSET_OK);
    uasset_edit_session_release(session);

    uasset_package* reopened = reopen_bytes(package, &error);
    if (reopened != NULL) {
        check_map_pair(reopened, 0U, "Other", "Extra");
        check_map_pair(reopened, 1U, "Target", "Munich");
        uasset_package_release(reopened);
    }
}

static uasset_property_mutation_value raw_enum_value(const uint8_t* bytes, size_t size) {
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_RAW_BYTES);
    value.bytes = bytes;
    value.bytes_size = size;
    return value;
}

/* Raw EnumProperty insert requires an approved FName; invalid fails unchanged. */
static void test_raw_enum_insert_validation(void) {
    for (int swapped = 0; swapped < 1; ++swapped) {
        pm_wire stream;
        memset(&stream, 0, sizeof(stream));
        pm_terminator(&stream, swapped);
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uasset_package* package = make_enum_package(&stream, &error);
        CHECK(package != NULL);
        if (package == NULL) {
            continue;
        }
        memset(&GEnumSchema, 0, sizeof(GEnumSchema));
        GEnumSchema.struct_size = (uint32_t)sizeof(GEnumSchema);
        GEnumMembers[0].name = "Munich";
        GEnumMembers[0].value = 1;
        GEnumMembers[1].name = "Extra";
        GEnumMembers[1].value = 2;
        GEnumSchema.members = GEnumMembers;
        GEnumSchema.member_count = 2U;
        GEnumSchema.underlying_width = 8U;
        uasset_property_mutation_context context;
        memset(&context, 0, sizeof(context));
        context.struct_size = (uint32_t)sizeof(context);
        context.enum_resolver = enum_resolver_callback;

        const uasset_property_path_segment path[] = {pm_field_segment("EnumName")};
        uasset_property_type_node nodes[4];
        memset(nodes, 0, sizeof(nodes));
        nodes[0].name.index = PM_N_ENUM_PROPERTY;
        nodes[0].inner_count = 2;
        nodes[1].name.index = PM_N_ENUM_PATH;
        nodes[1].inner_count = 1;
        nodes[2].name.index = (uint32_t)PM_N_COUNT_TOTAL;
        nodes[3].name.index = PM_N_BYTE_PROPERTY;
        uint32_t qualified_name_index = 0U;
        CHECK(uasset_package_add_name(package, "MyGame", &qualified_name_index, &error) ==
              UASSET_OK);
        nodes[2].name.index = qualified_name_index;
        uasset_property_tag_desc tag;
        memset(&tag, 0, sizeof(tag));
        tag.struct_size = (uint32_t)sizeof(tag);
        tag.name.index = PM_N_ENUM_NAME;
        tag.type_nodes = nodes;
        tag.type_node_count = 4U;
        pm_wire raw;
        memset(&raw, 0, sizeof(raw));
        pm_fname_value(&raw, PM_N_EXTRA, 0);
        uasset_property_mutation_value value = raw_enum_value(raw.bytes, raw.pos);
        uasset_property_mutation mutation =
            pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_INSERT, &value);
        mutation.insert_tag = &tag;
        uint8_t before[4096];
        size_t before_size = 0U;
        CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
        raw.pos = 0U;
        pm_fname_value(&raw, PM_N_MUNICH, 0);
        value = raw_enum_value(raw.bytes, 7U);
        mutation.value = &value;
        CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, &context, &error) !=
              UASSET_OK);
        uint8_t after[4096];
        size_t after_size = 0U;
        CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
        CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);

        raw.pos = 0U;
        pm_fname_value(&raw, PM_N_MUNICH, swapped);
        value = raw_enum_value(raw.bytes, raw.pos);
        mutation.value = &value;
        const uasset_status inserted =
            uasset_package_apply_property_mutation(package, 0U, &mutation, &context, &error);
        if (inserted != UASSET_OK) {
            fprintf(stderr, "raw enum insert status %d: %s\n", (int)inserted, error.message);
        }
        CHECK(inserted == UASSET_OK);
        check_enum_text(package, "EnumName", "Munich");
        uasset_package_release(package);
    }
}

int main(void) {
    test_tagged_enum_replacement();
    test_map_enum_value_via_advanced_api();
    test_map_enum_via_simple_session();
    test_raw_enum_insert_validation();
    if (GFailures != 0) {
        fprintf(stderr, "%d property mutation enum container check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.property.property_mutation_enum_container\n");
    return 0;
}
