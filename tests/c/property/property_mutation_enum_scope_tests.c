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

/* Names appended to the shared fixture table for this test's enum types. */
enum { KS_EXTRA_BASE = PM_N_COUNT_TOTAL };
static uint32_t GKeyEnumPath = 0U;
static uint32_t GValueEnumPath = 0U;
static uint32_t GKeyA = 0U;
static uint32_t GKeyB = 0U;
static uint32_t GValueA = 0U;
static uint32_t GValueB = 0U;
static uint32_t GShared = 0U;

static void declare_core_object_version(uasset_package* package, uasset_error* error) {
    const uasset_custom_version_key core_object = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U,
                                                   0x262A717EU};
    CHECK(uasset_package_declare_custom_version(package, core_object, 4, error) == UASSET_OK);
}

static void add_extra_name(uasset_package* package, const char* text, uint32_t expected,
                           uint32_t* out_index, uasset_error* error) {
    uint32_t added = 0U;
    CHECK(uasset_package_add_name(package, text, &added, error) == UASSET_OK && added == expected);
    *out_index = added;
}

static void add_extra_names(uasset_package* package, uasset_error* error) {
    add_extra_name(package, "EnumKeyPath", KS_EXTRA_BASE + 0U, &GKeyEnumPath, error);
    add_extra_name(package, "EnumValuePath", KS_EXTRA_BASE + 1U, &GValueEnumPath, error);
    add_extra_name(package, "KeyA", KS_EXTRA_BASE + 2U, &GKeyA, error);
    add_extra_name(package, "KeyB", KS_EXTRA_BASE + 3U, &GKeyB, error);
    add_extra_name(package, "ValueA", KS_EXTRA_BASE + 4U, &GValueA, error);
    add_extra_name(package, "ValueB", KS_EXTRA_BASE + 5U, &GValueB, error);
    add_extra_name(package, "Shared", KS_EXTRA_BASE + 6U, &GShared, error);
    /* Validate the appended entry indices are the distinct values later builders use. */
    CHECK(GValueB == GValueA + 1U && GShared == GValueB + 1U);
}

/* Map<EnumProperty(EnumKeyPath), EnumProperty(EnumValuePath)> with one entry. */
static pm_wire build_disjoint_enum_map_stream(void) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type map_nodes[] = {{PM_N_MAP_PROPERTY, 2U},  {PM_N_ENUM_PROPERTY, 2U},
                                 {GKeyEnumPath, 0U},       {PM_N_BYTE_PROPERTY, 0U},
                                 {PM_N_ENUM_PROPERTY, 2U}, {GValueEnumPath, 0U},
                                 {PM_N_BYTE_PROPERTY, 0U}};
    pm_i32(&value, 0, 0); /* no removal keys */
    pm_i32(&value, 1, 0); /* one entry */
    pm_fname_value(&value, GKeyA, 0);
    pm_fname_value(&value, GValueA, 0);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 7U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    return stream;
}

/* Map<EnumProperty(EnumKeyPath), EnumProperty(EnumKeyPath)> with one entry. */
static pm_wire build_same_enum_map_stream(void) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type map_nodes[] = {{PM_N_MAP_PROPERTY, 2U},  {PM_N_ENUM_PROPERTY, 2U},
                                 {GKeyEnumPath, 0U},       {PM_N_BYTE_PROPERTY, 0U},
                                 {PM_N_ENUM_PROPERTY, 2U}, {GKeyEnumPath, 0U},
                                 {PM_N_BYTE_PROPERTY, 0U}};
    pm_i32(&value, 0, 0); /* no removal keys */
    pm_i32(&value, 1, 0); /* one entry */
    pm_fname_value(&value, GKeyA, 0);
    pm_fname_value(&value, GKeyB, 0);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 7U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    return stream;
}

static uasset_package* make_package_with_stream(const pm_wire* stream, uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    declare_core_object_version(package, error);
    add_extra_names(package, error);
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream->bytes, stream->pos, &export_index, error) !=
            UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static uasset_package* open_same_enum_package(uasset_error* error) {
    const pm_wire stream = build_same_enum_map_stream();
    return make_package_with_stream(&stream, error);
}

static uasset_package* open_disjoint_package(uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    declare_core_object_version(package, error);
    add_extra_names(package, error);
    const pm_wire stream = build_disjoint_enum_map_stream();
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream.bytes, stream.pos, &export_index, error) !=
            UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

/* Membership callback scoped per enum type; rejects cross-type members. */
static int GResolverCalls = 0;
static int GResolverSawKeyTypeKeyB = 0;
static int GResolverSawValueTypeValueB = 0;

static uasset_status disjoint_resolver(void* user_data, const char* enum_type_path,
                                       const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)error;
    if (enum_type_path == NULL || entry_name == NULL) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    ++GResolverCalls;
    const int key_type = strcmp(enum_type_path, "EnumKeyPath") == 0;
    const int value_type = strcmp(enum_type_path, "EnumValuePath") == 0;
    if (key_type) {
        if (strcmp(entry_name, "KeyB") == 0) {
            GResolverSawKeyTypeKeyB = 1;
        }
        return strcmp(entry_name, "KeyA") == 0 || strcmp(entry_name, "KeyB") == 0
                   ? UASSET_OK
                   : UASSET_ERROR_INVALID_ARGUMENT;
    }
    if (value_type) {
        if (strcmp(entry_name, "ValueB") == 0) {
            GResolverSawValueTypeValueB = 1;
        }
        return strcmp(entry_name, "ValueA") == 0 || strcmp(entry_name, "ValueB") == 0
                   ? UASSET_OK
                   : UASSET_ERROR_INVALID_ARGUMENT;
    }
    return UASSET_ERROR_SCHEMA_UNRESOLVED;
}

static uasset_status allow_any_member(void* user_data, const char* enum_type_path,
                                      const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)entry_name;
    (void)error;
    return (strcmp(enum_type_path, "EnumKeyPath") == 0 ||
            strcmp(enum_type_path, "EnumValuePath") == 0)
               ? UASSET_OK
               : UASSET_ERROR_INVALID_ARGUMENT;
}

/* Both enum types share member "Shared" plus unique members of their own. */
static uasset_status overlapping_resolver(void* user_data, const char* enum_type_path,
                                          const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)error;
    if (enum_type_path == NULL || entry_name == NULL) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    const int key_type = strcmp(enum_type_path, "EnumKeyPath") == 0;
    const int value_type = strcmp(enum_type_path, "EnumValuePath") == 0;
    if (!key_type && !value_type) {
        return UASSET_ERROR_SCHEMA_UNRESOLVED;
    }
    if (strcmp(entry_name, "Shared") == 0) {
        return UASSET_OK;
    }
    if (key_type) {
        return strcmp(entry_name, "KeyA") == 0 || strcmp(entry_name, "KeyB") == 0
                   ? UASSET_OK
                   : UASSET_ERROR_INVALID_ARGUMENT;
    }
    return strcmp(entry_name, "ValueA") == 0 || strcmp(entry_name, "ValueB") == 0
               ? UASSET_OK
               : UASSET_ERROR_INVALID_ARGUMENT;
}

/* Fills the public error message to capacity without a NUL terminator. */
static uasset_status unbounded_message_resolver(void* user_data, const char* enum_type_path,
                                                const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)enum_type_path;
    (void)entry_name;
    if (error != NULL) {
        memset(error->message, 'x', sizeof(error->message));
    }
    return UASSET_ERROR_INVALID_ARGUMENT;
}

/* Approves KeyA/KeyB for EnumKeyPath but explicitly denies the None sentinel. */
static uasset_status deny_none_resolver(void* user_data, const char* enum_type_path,
                                        const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)error;
    if (enum_type_path == NULL || entry_name == NULL) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    if (strcmp(entry_name, "None") == 0) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    if (strcmp(enum_type_path, "EnumKeyPath") == 0) {
        return strcmp(entry_name, "KeyA") == 0 || strcmp(entry_name, "KeyB") == 0
                   ? UASSET_OK
                   : UASSET_ERROR_INVALID_ARGUMENT;
    }
    return UASSET_ERROR_INVALID_ARGUMENT;
}

/* Approves KeyA/KeyB and the None sentinel for EnumKeyPath. */
static uasset_status allow_none_resolver(void* user_data, const char* enum_type_path,
                                         const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)error;
    if (enum_type_path == NULL || entry_name == NULL ||
        strcmp(enum_type_path, "EnumKeyPath") != 0) {
        return UASSET_ERROR_INVALID_ARGUMENT;
    }
    return strcmp(entry_name, "KeyA") == 0 || strcmp(entry_name, "KeyB") == 0 ||
                   strcmp(entry_name, "None") == 0
               ? UASSET_OK
               : UASSET_ERROR_INVALID_ARGUMENT;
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

/* Map insert and replace with disjoint enum key/value types via the simple session. */
static void test_disjoint_enum_map_simple_session(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_disjoint_package(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    check_map_pair(package, 0U, "KeyA", "ValueA");
    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session == NULL) {
        uasset_package_release(package);
        return;
    }

    /* Replace key and value with entries of their own enum types. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_MAP_KEY, 0U)};
        uasset_edit_value value = edit_enum("KeyB");
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, disjoint_resolver);
        const uasset_status status =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (status != UASSET_OK) {
            fprintf(stderr, "replace map key status %d: %s\n", (int)status, error.message);
        }
        CHECK(status == UASSET_OK);
        path[1] = edit_index(UASSET_EDIT_PATH_MAP_VALUE, 0U);
        value = edit_enum("ValueB");
        request = enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, disjoint_resolver);
        const uasset_status value_status =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (value_status != UASSET_OK) {
            fprintf(stderr, "replace map value status %d: %s\n", (int)value_status, error.message);
        }
        CHECK(value_status == UASSET_OK);
    }

    /* Cross-type entries are refused without changing staged state. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_MAP_KEY, 0U)};
        uasset_edit_value value = edit_enum("ValueA");
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, disjoint_resolver);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        path[1] = edit_index(UASSET_EDIT_PATH_MAP_VALUE, 0U);
        value = edit_enum("KeyA");
        request = enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, disjoint_resolver);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    /* Insert a new entry whose key and value are distinct enum leaves of one value tree. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = edit_enum("KeyA");
        uasset_edit_value map_value = edit_enum("ValueA");
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.kind = UASSET_EDIT_VALUE_BOOL;
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, disjoint_resolver);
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
        check_map_pair(reopened, 0U, "KeyB", "ValueB");
        check_map_pair(reopened, 1U, "KeyA", "ValueA");
        uasset_package_release(reopened);
    }
}

/* Map pair value tree: both leaves validated against their own enum types. */
static void test_multiple_enum_leaves_value_tree(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_disjoint_package(&error);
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
    uasset_edit_path_step path[] = {edit_field("MapValue"),
                                    edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
    uasset_edit_value key = edit_enum("KeyB");
    uasset_edit_value map_value = edit_enum("ValueB");
    uasset_edit_value pair;
    memset(&pair, 0, sizeof(pair));
    pair.struct_size = (uint32_t)sizeof(pair);
    pair.kind = UASSET_EDIT_VALUE_BOOL;
    pair.map_key = &key;
    pair.map_value = &map_value;
    uasset_edit_property_request request =
        enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, allow_any_member);
    const uasset_status inserted =
        uasset_edit_session_apply_property(session, "Asset", &request, &error);
    if (inserted != UASSET_OK) {
        fprintf(stderr, "allow-any insert status %d: %s\n", (int)inserted, error.message);
    }
    CHECK(inserted == UASSET_OK);

    /* A cross-type entry inside one value tree is still rejected per its leaf type. */
    key = edit_enum("ValueA");
    map_value = edit_enum("ValueB");
    pair.map_key = &key;
    pair.map_value = &map_value;
    request = enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, disjoint_resolver);
    CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    const uasset_status committed = uasset_edit_session_commit(session, NULL, &error);
    if (committed != UASSET_OK) {
        fprintf(stderr, "commit status %d: %s\n", (int)committed, error.message);
    }
    CHECK(committed == UASSET_OK);
    uasset_edit_session_release(session);
    uasset_package* reopened = reopen_bytes(package, &error);
    if (reopened != NULL) {
        check_map_pair(reopened, 0U, "KeyA", "ValueA");
        check_map_pair(reopened, 1U, "KeyB", "ValueB");
        uasset_package_release(reopened);
    }
}

/* Caller sees the resolved enum type paths and exact entry text for each leaf. */
static void test_resolver_receives_scoped_type_and_entry(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_disjoint_package(&error);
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
    /* One value tree with two enum leaves of distinct types exercises both paths. */
    uasset_edit_path_step path[] = {edit_field("MapValue"),
                                    edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
    uasset_edit_value key = edit_enum("KeyB");
    uasset_edit_value map_value = edit_enum("ValueB");
    uasset_edit_value pair;
    memset(&pair, 0, sizeof(pair));
    pair.struct_size = (uint32_t)sizeof(pair);
    pair.kind = UASSET_EDIT_VALUE_BOOL;
    pair.map_key = &key;
    pair.map_value = &map_value;
    uasset_edit_property_request request =
        enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, disjoint_resolver);
    GResolverCalls = 0;
    GResolverSawKeyTypeKeyB = 0;
    GResolverSawValueTypeValueB = 0;
    const uasset_status inserted =
        uasset_edit_session_apply_property(session, "Asset", &request, &error);
    if (inserted != UASSET_OK) {
        fprintf(stderr, "two-leaf insert status %d: %s\n", (int)inserted, error.message);
    }
    CHECK(inserted == UASSET_OK);
    CHECK(GResolverCalls > 0 && GResolverSawKeyTypeKeyB && GResolverSawValueTypeValueB);
    uasset_edit_session_rollback(session);
    uasset_edit_session_release(session);
    uasset_package_release(package);
}

/* Same literal for both map key and value of one enum type is accepted. */
static void test_same_literal_key_and_value(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_same_enum_package(&error);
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
    uasset_edit_path_step path[] = {edit_field("MapValue"),
                                    edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
    uasset_edit_value key = edit_enum("KeyB");
    uasset_edit_value map_value = edit_enum("KeyB");
    uasset_edit_value pair;
    memset(&pair, 0, sizeof(pair));
    pair.struct_size = (uint32_t)sizeof(pair);
    pair.kind = UASSET_EDIT_VALUE_BOOL;
    pair.map_key = &key;
    pair.map_value = &map_value;
    {
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, disjoint_resolver);
        const uasset_status inserted =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (inserted != UASSET_OK) {
            fprintf(stderr, "same literal insert status %d: %s\n", (int)inserted, error.message);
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
        check_map_pair(reopened, 0U, "KeyA", "KeyB");
        check_map_pair(reopened, 1U, "KeyB", "KeyB");
        uasset_package_release(reopened);
    }
}

/* Overlapping member name accepted for either type; unique names stay scoped. */
static void test_overlapping_enum_types(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_disjoint_package(&error);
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
    /* "Shared" belongs to both enum types, so key and value may both use it. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = edit_enum("Shared");
        uasset_edit_value map_value = edit_enum("Shared");
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.kind = UASSET_EDIT_VALUE_BOOL;
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, overlapping_resolver);
        const uasset_status inserted =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (inserted != UASSET_OK) {
            fprintf(stderr, "shared insert status %d: %s\n", (int)inserted, error.message);
        }
        CHECK(inserted == UASSET_OK);
    }
    /* A member unique to one type is refused for the other leaf's type. */
    {
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_MAP_KEY, 0U)};
        uasset_edit_value value = edit_enum("ValueA");
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, overlapping_resolver);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        path[1] = edit_index(UASSET_EDIT_PATH_MAP_VALUE, 0U);
        value = edit_enum("KeyA");
        request = enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, overlapping_resolver);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    uasset_edit_session_rollback(session);
    uasset_edit_session_release(session);
    uasset_package_release(package);
}

/* A callback error message without a NUL terminator is copied with bounds. */
static void test_unbounded_error_message_safe(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_disjoint_package(&error);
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
    uasset_edit_path_step path[] = {edit_field("MapValue"),
                                    edit_index(UASSET_EDIT_PATH_MAP_KEY, 0U)};
    uasset_edit_value value = edit_enum("KeyB");
    uasset_edit_property_request request =
        enum_request(path, 2U, UASSET_EDIT_REPLACE, &value, unbounded_message_resolver);
    CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.message[sizeof(error.message) - 1U] == '\0');
    uasset_edit_session_rollback(session);
    uasset_edit_session_release(session);
    uasset_package_release(package);
}

/* Denying the None literal for a type must not be bypassed via flags None handling. */
static void test_denied_none_literal_rejected(void) {
    /* Key literal approved, value literal None denied: apply must fail unchanged. */
    {
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uasset_package* package = open_same_enum_package(&error);
        CHECK(package != NULL);
        if (package == NULL) {
            return;
        }
        uint8_t before[32768];
        size_t before_size = 0U;
        CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));
        uasset_edit_session* session = NULL;
        CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
        CHECK(session != NULL);
        if (session == NULL) {
            uasset_package_release(package);
            return;
        }
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = edit_enum("KeyB");
        uasset_edit_value map_value = edit_enum("None");
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.kind = UASSET_EDIT_VALUE_BOOL;
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, deny_none_resolver);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_edit_session_rollback(session);
        uasset_edit_session_release(session);
        uint8_t after[32768];
        size_t after_size = 0U;
        CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
        CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
        uasset_package_release(package);
    }
    /* Both key and value literal None denied: apply must fail unchanged. */
    {
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uasset_package* package = open_same_enum_package(&error);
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
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = edit_enum("None");
        uasset_edit_value map_value = edit_enum("None");
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.kind = UASSET_EDIT_VALUE_BOOL;
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, deny_none_resolver);
        CHECK(uasset_edit_session_apply_property(session, "Asset", &request, &error) != UASSET_OK);
        uasset_edit_session_rollback(session);
        uasset_edit_session_release(session);
        uasset_package_release(package);
    }
    /* Approved None literal for the type is accepted. */
    {
        uasset_error error;
        memset(&error, 0, sizeof(error));
        uasset_package* package = open_same_enum_package(&error);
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
        uasset_edit_path_step path[] = {edit_field("MapValue"),
                                        edit_index(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = edit_enum("KeyB");
        uasset_edit_value map_value = edit_enum("None");
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.kind = UASSET_EDIT_VALUE_BOOL;
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            enum_request(path, 2U, UASSET_EDIT_INSERT, &pair, allow_none_resolver);
        const uasset_status inserted =
            uasset_edit_session_apply_property(session, "Asset", &request, &error);
        if (inserted != UASSET_OK) {
            fprintf(stderr, "allow None insert status %d: %s\n", (int)inserted, error.message);
        }
        CHECK(inserted == UASSET_OK);
        uasset_edit_session_rollback(session);
        uasset_edit_session_release(session);
        uasset_package_release(package);
    }
}

int main(void) {
    test_disjoint_enum_map_simple_session();
    test_multiple_enum_leaves_value_tree();
    test_resolver_receives_scoped_type_and_entry();
    test_same_literal_key_and_value();
    test_overlapping_enum_types();
    test_unbounded_error_message_safe();
    test_denied_none_literal_rejected();
    if (GFailures != 0) {
        fprintf(stderr, "%d property mutation enum scope check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.property.property_mutation_enum_scope\n");
    return 0;
}
