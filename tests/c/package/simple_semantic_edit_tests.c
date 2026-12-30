// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/api/c_abi_acceptance_fixture.h"
#include "support/property/property_mutation_fixture.h"

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static unsigned GFailures;

static int string_equals(const uasset_string* value, const char* expected) {
    const size_t expected_length = strlen(expected);
    return value->data != NULL && value->length == expected_length &&
           (expected_length == 0U || memcmp(value->data, expected, expected_length) == 0);
}

static uasset_edit_path_step field_step(const char* name) {
    uasset_edit_path_step step;
    memset(&step, 0, sizeof(step));
    step.struct_size = (uint32_t)sizeof(step);
    step.kind = UASSET_EDIT_PATH_FIELD;
    step.name = name;
    return step;
}

static uasset_edit_path_step element_step(uint32_t kind, uint32_t index) {
    uasset_edit_path_step step;
    memset(&step, 0, sizeof(step));
    step.struct_size = (uint32_t)sizeof(step);
    step.kind = kind;
    step.index = index;
    return step;
}

static uasset_edit_value integer_value(int64_t value) {
    uasset_edit_value result;
    memset(&result, 0, sizeof(result));
    result.struct_size = (uint32_t)sizeof(result);
    result.kind = UASSET_EDIT_VALUE_INTEGER;
    result.integer = value;
    return result;
}

static uasset_edit_value string_value(const char* text) {
    uasset_edit_value result;
    memset(&result, 0, sizeof(result));
    result.struct_size = (uint32_t)sizeof(result);
    result.kind = UASSET_EDIT_VALUE_STRING;
    result.text = text;
    return result;
}

static uasset_edit_property_request property_request(const uasset_edit_path_step* path,
                                                     size_t path_count, uint32_t operation,
                                                     const uasset_edit_value* value) {
    uasset_edit_property_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = operation;
    request.path = path;
    request.path_count = path_count;
    request.value = value;
    return request;
}

static uasset_edit_object_request object_request(uint32_t operation, const char* path) {
    uasset_edit_object_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = operation;
    request.path = path;
    return request;
}

static uasset_value_tree* decode_named_property(uasset_package* package, uint32_t export_index,
                                                const char* name, uasset_error* error) {
    uasset_property_snapshot* snapshot = NULL;
    if (uasset_package_read_properties(package, export_index, &snapshot, error) != UASSET_OK ||
        snapshot == NULL) {
        uasset_property_snapshot_release(snapshot);
        return NULL;
    }
    uasset_property_query query;
    memset(&query, 0, sizeof(query));
    query.struct_size = (uint32_t)sizeof(query);
    query.name = name;
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    uint32_t ordinal = 0U;
    uint32_t matches = 0U;
    if (uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, error) !=
            UASSET_OK ||
        result != UASSET_LOOKUP_FOUND || matches != 1U) {
        uasset_property_snapshot_release(snapshot);
        return NULL;
    }
    uasset_value_tree* tree = NULL;
    if (uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, error) != UASSET_OK) {
        uasset_value_tree_release(tree);
        tree = NULL;
    }
    uasset_property_snapshot_release(snapshot);
    return tree;
}

static uint32_t find_child_node(const uasset_value_tree* tree, uint32_t parent, const char* name) {
    uasset_value_node node;
    memset(&node, 0, sizeof(node));
    if (uasset_value_tree_get_node(tree, parent, &node, NULL) != UASSET_OK) {
        return UINT32_MAX;
    }
    uint32_t child = node.first_child;
    while (child != UINT32_MAX) {
        uasset_string field_name = {0};
        if (uasset_value_tree_get_text(tree, child, UASSET_VALUE_TEXT_FIELD_NAME, &field_name,
                                       NULL) == UASSET_OK) {
            const int matches = string_equals(&field_name, name);
            uasset_string_release(&field_name);
            if (matches) {
                return child;
            }
        }
        uasset_value_node child_node;
        memset(&child_node, 0, sizeof(child_node));
        if (uasset_value_tree_get_node(tree, child, &child_node, NULL) != UASSET_OK) {
            return UINT32_MAX;
        }
        child = child_node.next_sibling;
    }
    return UINT32_MAX;
}

static int node_is_int(const uasset_value_tree* tree, uint32_t node, int64_t expected) {
    uasset_value_node info;
    memset(&info, 0, sizeof(info));
    if (uasset_value_tree_get_node(tree, node, &info, NULL) != UASSET_OK ||
        info.category != UASSET_VALUE_CATEGORY_INTEGER) {
        return 0;
    }
    return info.signed_integer == expected;
}

static int node_is_string(const uasset_value_tree* tree, uint32_t node, const char* expected) {
    uasset_string text = {0};
    if (uasset_value_tree_get_text(tree, node, UASSET_VALUE_TEXT_STRING, &text, NULL) !=
        UASSET_OK) {
        return 0;
    }
    const int matches = string_equals(&text, expected);
    uasset_string_release(&text);
    return matches;
}

static uasset_package* open_bytes(const uint8_t* bytes, size_t size) {
    uasset_open_options options;
    memset(&options, 0, sizeof(options));
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = uasset_package_open_memory(bytes, size, &options, &error);
    if (package == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    return package;
}

static int path_exists(uasset_package* package, const char* path, uint32_t* out_index) {
    uint8_t found = 0U;
    uint32_t index = 0U;
    if (uasset_package_find_export_by_path(package, path, &found, &index, NULL) != UASSET_OK) {
        return 0;
    }
    if (out_index != NULL) {
        *out_index = index;
    }
    return found != 0U;
}

static void check_object_paths(uasset_package* package) {
    uint32_t index = 0U;
    CHECK(path_exists(package, "/Game/Test.Asset", &index));
    CHECK(path_exists(package, "/Game/Test.Asset:Sub", &index));
    CHECK(path_exists(package, "/Game/Test.AssetClean", &index));
    CHECK(!path_exists(package, "/Game/Test.Other", NULL));
    uasset_package_metadata metadata = {0};
    uasset_error error = {0};
    CHECK(uasset_package_get_metadata(package, &metadata, &error) == UASSET_OK);
    CHECK(metadata.export_count == 3U);
    uasset_string_release(&metadata.package_name);
}

static void test_object_authoring_and_commit(uasset_package* package) {
    uasset_error error = {0};
    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session == NULL) {
        return;
    }

    /* Nested sessions on the same package are rejected with output unchanged. */
    uasset_edit_session* nested = (uasset_edit_session*)(uintptr_t)0x1234U;
    CHECK(uasset_package_edit_begin(package, &nested, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(nested == (uasset_edit_session*)(uintptr_t)0x1234U);

    uasset_edit_object_request request =
        object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.Other");
    request.class_path = "/Script/CoreUObject.Object";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    request = object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.Asset");
    request.class_path = "/Script/CoreUObject.Object";
    request.flags = UASSET_EDIT_OBJECT_HAS_IS_ASSET;
    request.is_asset = 1U;
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    request = object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.Asset:Sub");
    request.class_path = "/Script/CoreUObject.Object";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    /* Duplicate an export with no owned children. */
    request = object_request(UASSET_EDIT_OBJECT_DUPLICATE, "/Game/Test.Other");
    request.destination = "/Game/Test.OtherCopy";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);
    request = object_request(UASSET_EDIT_OBJECT_REMOVE, "/Game/Test.OtherCopy");
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    /* A parent with owned children cannot be duplicated. */
    request = object_request(UASSET_EDIT_OBJECT_DUPLICATE, "/Game/Test.Asset");
    request.destination = "/Game/Test.AssetCopy";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_ERROR_PRESERVATION);

    request = object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.AssetClean");
    request.class_path = "/Script/CoreUObject.Object";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    request = object_request(UASSET_EDIT_OBJECT_MODIFY, "/Game/Test.AssetClean");
    request.flags = UASSET_EDIT_OBJECT_HAS_IS_ASSET | UASSET_EDIT_OBJECT_HAS_SUPER;
    request.is_asset = 1U;
    request.super_path = "/Game/Test.Asset";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    request = object_request(UASSET_EDIT_OBJECT_REMOVE, "/Game/Test.Other");
    CHECK(uasset_edit_session_apply_object(session, &request, &error) == UASSET_OK);

    /* Existing target and malformed requests are rejected without staging. */
    request = object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.Asset");
    request.class_path = "/Script/CoreUObject.Object";
    CHECK(uasset_edit_session_apply_object(session, &request, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    request.reserved = 1U;
    CHECK(uasset_edit_session_apply_object(session, &request, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    /* The live package is untouched until commit. */
    CHECK(!path_exists(package, "/Game/Test.Asset", NULL));
    CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_OK);
    CHECK(uasset_edit_session_apply_object(session, &request, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_edit_session_release(session);

    uint32_t asset_index = 0U;
    CHECK(path_exists(package, "/Game/Test.Asset", &asset_index));
    check_object_paths(package);
    uasset_object_metadata metadata = {0};
    CHECK(uasset_package_get_object_metadata(package, UASSET_OBJECT_EXPORT, asset_index, &metadata,
                                             &error) == UASSET_OK);
    CHECK(string_equals(&metadata.class_path, "/Script/CoreUObject.Object"));
    CHECK(metadata.is_asset == 1U);
    uasset_string_release(&metadata.name);
    uasset_string_release(&metadata.path);
    uasset_string_release(&metadata.class_path);

    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_write_memory(package, NULL, &bytes, &size, &error) == UASSET_OK);
    CHECK(bytes != NULL && size > 0U);
    if (bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return;
    }
    uasset_package* reopened = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    check_object_paths(reopened);

    /* Rollback discards staged changes and closes the session. */
    uasset_edit_session* rolled_back = NULL;
    CHECK(uasset_package_edit_begin(reopened, &rolled_back, &error) == UASSET_OK);
    CHECK(rolled_back != NULL);
    if (rolled_back != NULL) {
        uasset_edit_object_request staged =
            object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.Temp");
        staged.class_path = "/Script/CoreUObject.Object";
        CHECK(uasset_edit_session_apply_object(rolled_back, &staged, &error) == UASSET_OK);
        uasset_edit_session_rollback(rolled_back);
        CHECK(uasset_edit_session_apply_object(rolled_back, &staged, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(!path_exists(reopened, "/Game/Test.Temp", NULL));
        uasset_edit_session_release(rolled_back);
    }
    uasset_package_release(reopened);
}

static uasset_status allow_munich(void* user_data, const char* enum_type_path,
                                  const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)error;
    return strcmp(enum_type_path, "EnumPath") == 0 && strcmp(entry_name, "Munich") == 0
               ? UASSET_OK
               : UASSET_ERROR_INVALID_ARGUMENT;
}

static void test_property_mutations_on_rich_package(void) {
    /* Reuse the rich property fixture stream with nested, container and optional values. */
    pm_wire stream;
    pm_wire body;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&body, 0, sizeof(body));
    memset(&value, 0, sizeof(value));
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_STRUCT_PROPERTY, 0U}};
    const pm_type bool_nodes[] = {{PM_N_BOOL_PROPERTY, 0U}};
    const pm_type str_nodes[] = {{PM_N_STR_PROPERTY, 0U}};
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type array_nodes[] = {{PM_N_ARRAY_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type map_nodes[] = {
        {PM_N_MAP_PROPERTY, 2U}, {PM_N_INT_PROPERTY, 0U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type optional_nodes[] = {{PM_N_OPTIONAL_PROPERTY, 1U}, {PM_N_INT_PROPERTY, 0U}};
    const pm_type enum_byte_nodes[] = {{PM_N_BYTE_PROPERTY, 1U}, {PM_N_ENUM_PATH, 0U}};

    pm_tag(&body, PM_N_FLAG, bool_nodes, 1U, 0x10U, 0, NULL, NULL, 0U, 0);
    value.pos = 0U;
    pm_fstring(&value, "abc", 0);
    pm_tag(&body, PM_N_LABEL, str_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_i32(&value, 5, 0);
    pm_tag(&body, PM_N_COUNT, int_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&body, 0);
    pm_tag(&stream, PM_N_OUTER, struct_nodes, 2U, 0U, 0, NULL, body.bytes, body.pos, 0);

    value.pos = 0U;
    pm_i32(&value, 2, 0);
    pm_i32(&value, 10, 0);
    pm_i32(&value, 20, 0);
    pm_tag(&stream, PM_N_NUMBERS, array_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_i32(&value, 1, 0);
    pm_i32(&value, 99, 0);
    pm_i32(&value, 1, 0);
    pm_i32(&value, 7, 0);
    pm_i32(&value, 8, 0);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 3U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_i32(&value, 0, 0);
    pm_tag(&stream, PM_N_OPT, optional_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_byte_nodes, 2U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);

    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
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
    const char* asset_path = "Asset";

    /* Nested struct leaf, variable-length string, field removal. */
    {
        uasset_edit_path_step path[] = {field_step("Outer"), field_step("Count")};
        uasset_edit_value value = integer_value(42);
        uasset_edit_property_request request =
            property_request(path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }
    {
        uasset_edit_path_step path[] = {field_step("Outer"), field_step("Label")};
        uasset_edit_value value = string_value("a much longer label");
        uasset_edit_property_request request =
            property_request(path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }
    {
        uasset_edit_path_step path[] = {field_step("Outer"), field_step("Flag")};
        uasset_edit_property_request request = property_request(path, 2U, UASSET_EDIT_REMOVE, NULL);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }

    /* Array replace, insert, remove. */
    {
        uasset_edit_path_step path[] = {field_step("Numbers"),
                                        element_step(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value value = integer_value(25);
        uasset_edit_property_request request =
            property_request(path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        value = integer_value(15);
        path[1].index = 1U;
        request = property_request(path, 2U, UASSET_EDIT_INSERT, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        path[1].index = 0U;
        request = property_request(path, 2U, UASSET_EDIT_REMOVE, NULL);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }

    /* Map value and key replacement. */
    {
        uasset_edit_path_step path[] = {field_step("MapValue"),
                                        element_step(UASSET_EDIT_PATH_MAP_VALUE, 0U)};
        uasset_edit_value value = integer_value(-3);
        uasset_edit_property_request request =
            property_request(path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        path[1].kind = UASSET_EDIT_PATH_MAP_KEY;
        value = integer_value(12);
        request = property_request(path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }

    /* Map entry insertion with independent key/value and removal. */
    {
        uasset_edit_path_step path[] = {field_step("MapValue"),
                                        element_step(UASSET_EDIT_PATH_ELEMENT, 1U)};
        uasset_edit_value key = integer_value(9);
        uasset_edit_value map_value = integer_value(10);
        uasset_edit_value pair;
        memset(&pair, 0, sizeof(pair));
        pair.struct_size = (uint32_t)sizeof(pair);
        pair.map_key = &key;
        pair.map_value = &map_value;
        uasset_edit_property_request request =
            property_request(path, 2U, UASSET_EDIT_INSERT, &pair);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        path[1].index = 0U;
        request = property_request(path, 2U, UASSET_EDIT_REMOVE, NULL);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }

    /* Optional set, nested value replace, unset. */
    {
        uasset_edit_path_step path[] = {field_step("Opt")};
        uasset_edit_value value = integer_value(77);
        uasset_edit_property_request request =
            property_request(path, 1U, UASSET_EDIT_OPTIONAL_SET, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        uasset_edit_path_step value_path[] = {field_step("Opt"),
                                              element_step(UASSET_EDIT_PATH_OPTIONAL_VALUE, 0U)};
        value = integer_value(88);
        request = property_request(value_path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        request = property_request(path, 1U, UASSET_EDIT_OPTIONAL_UNSET, NULL);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
    }

    /* Enum edit requires and uses the simple membership resolver. */
    {
        uasset_edit_path_step path[] = {field_step("EnumName")};
        uasset_edit_value value;
        memset(&value, 0, sizeof(value));
        value.struct_size = (uint32_t)sizeof(value);
        value.kind = UASSET_EDIT_VALUE_ENUM;
        value.text = "Munich";
        uasset_edit_property_request request =
            property_request(path, 1U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED);
        request.enum_resolver = allow_munich;
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_OK);
        value.text = "Other";
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        value.text = "Munich";
        request.enum_resolver = NULL;
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED);
    }

    /* Failed edits leave staged state untouched. */
    {
        uasset_edit_path_step missing[] = {field_step("Missing")};
        uasset_edit_value value = integer_value(1);
        uasset_edit_property_request request =
            property_request(missing, 1U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_edit_session_apply_property(session, "Missing", &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        request.reserved = 1U;
        CHECK(uasset_edit_session_apply_property(session, asset_path, &request, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }

    CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_OK);
    uasset_edit_session_release(session);

    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_write_memory(package, NULL, &bytes, &size, &error) == UASSET_OK);
    uasset_package_release(package);
    CHECK(bytes != NULL && size > 0U);
    if (bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return;
    }
    uasset_package* reopened = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    uint32_t export_index = 0U;
    CHECK(path_exists(reopened, "Asset", &export_index));
    {
        uasset_value_tree* tree = decode_named_property(reopened, export_index, "Outer", &error);
        CHECK(tree != NULL);
        if (tree != NULL) {
            const uint32_t count = find_child_node(tree, 0U, "Count");
            const uint32_t label = find_child_node(tree, 0U, "Label");
            CHECK(count != UINT32_MAX && node_is_int(tree, count, 42));
            CHECK(label != UINT32_MAX && node_is_string(tree, label, "a much longer label"));
            CHECK(find_child_node(tree, 0U, "Flag") == UINT32_MAX);
            uasset_value_tree_release(tree);
        }
    }
    {
        uasset_value_tree* tree = decode_named_property(reopened, export_index, "Numbers", &error);
        CHECK(tree != NULL);
        if (tree != NULL) {
            uasset_value_node root;
            memset(&root, 0, sizeof(root));
            CHECK(uasset_value_tree_get_node(tree, 0U, &root, &error) == UASSET_OK);
            CHECK(root.category == UASSET_VALUE_CATEGORY_ARRAY && root.child_count == 2U);
            uasset_value_node first_node;
            memset(&first_node, 0, sizeof(first_node));
            CHECK(uasset_value_tree_get_node(tree, root.first_child, &first_node, &error) ==
                  UASSET_OK);
            uasset_value_node second_node;
            memset(&second_node, 0, sizeof(second_node));
            CHECK(uasset_value_tree_get_node(tree, first_node.next_sibling, &second_node, &error) ==
                  UASSET_OK);
            CHECK(first_node.category == UASSET_VALUE_CATEGORY_INTEGER &&
                  first_node.signed_integer == 15);
            CHECK(second_node.category == UASSET_VALUE_CATEGORY_INTEGER &&
                  second_node.signed_integer == 25);
            uasset_value_tree_release(tree);
        }
    }
    {
        uasset_value_tree* tree = decode_named_property(reopened, export_index, "MapValue", &error);
        CHECK(tree != NULL);
        if (tree != NULL) {
            uasset_value_node root;
            memset(&root, 0, sizeof(root));
            CHECK(uasset_value_tree_get_node(tree, 0U, &root, &error) == UASSET_OK);
            CHECK(root.category == UASSET_VALUE_CATEGORY_MAP && root.child_count == 2U);
            uasset_value_tree_release(tree);
        }
    }
    {
        uasset_value_tree* tree = decode_named_property(reopened, export_index, "Opt", &error);
        CHECK(tree != NULL);
        if (tree != NULL) {
            uasset_value_node root;
            memset(&root, 0, sizeof(root));
            CHECK(uasset_value_tree_get_node(tree, 0U, &root, &error) == UASSET_OK);
            CHECK(root.category == UASSET_VALUE_CATEGORY_OPTIONAL);
            CHECK(root.child_count == 0U || root.first_child == UINT32_MAX);
            uasset_value_tree_release(tree);
        }
    }
    uasset_package_release(reopened);
}

static void test_reference_both_byte_orders(int swapped) {
    uint8_t* fixture_bytes = NULL;
    size_t fixture_size = 0U;
    uasset_test_build_c_abi_reference_edit_package(swapped, &fixture_bytes, &fixture_size);
    CHECK(fixture_bytes != NULL && fixture_size > 0U);
    if (fixture_bytes == NULL || fixture_size == 0U) {
        uasset_buffer_release(fixture_bytes);
        return;
    }
    uasset_package* package = open_bytes(fixture_bytes, fixture_size);
    CHECK(package != NULL);
    if (package == NULL) {
        uasset_buffer_release(fixture_bytes);
        return;
    }
    uasset_error error = {0};
    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session != NULL) {
        uasset_edit_path_step path[] = {field_step("Weak")};
        uasset_edit_value value;
        memset(&value, 0, sizeof(value));
        value.struct_size = (uint32_t)sizeof(value);
        value.kind = UASSET_EDIT_VALUE_REFERENCE;
        value.reference_is_null = 1U;
        uasset_edit_property_request request =
            property_request(path, 1U, UASSET_EDIT_REPLACE, &value);
        CHECK(uasset_edit_session_apply_property(session, "/Game/Test.Asset", &request, &error) ==
              UASSET_OK);
        /* Commit is refused because the fixture has duplicate export names. */
        CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_edit_session_rollback(session);
        uasset_edit_session_release(session);
    }
    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_write_memory(package, NULL, &bytes, &size, &error) == UASSET_OK);
    uasset_package_release(package);
    CHECK(bytes != NULL && size > 0U);
    if (bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        uasset_buffer_release(fixture_bytes);
        return;
    }
    uasset_package* reopened = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    uasset_buffer_release(fixture_bytes);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    uasset_value_tree* tree = decode_named_property(reopened, 0U, "Weak", &error);
    CHECK(tree != NULL);
    if (tree != NULL) {
        uasset_string text = {0};
        CHECK(uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_REFERENCE, &text, &error) ==
              UASSET_OK);
        CHECK(text.length == 0U);
        uasset_string_release(&text);
        uasset_value_tree_release(tree);
    }
    uasset_package_release(reopened);
}

static void test_stale_session_and_out_unchanged(void) {
    uint8_t* fixture_bytes = NULL;
    size_t fixture_size = 0U;
    uasset_test_build_c_abi_reference_edit_package(0, &fixture_bytes, &fixture_size);
    uasset_package* package = open_bytes(fixture_bytes, fixture_size);
    uasset_buffer_release(fixture_bytes);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_edit_session* sentinel = (uasset_edit_session*)(uintptr_t)0x5678U;
    CHECK(uasset_package_edit_begin(NULL, &sentinel, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel == (uasset_edit_session*)(uintptr_t)0x5678U);
    CHECK(uasset_package_edit_begin(package, NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session != NULL) {
        /* Mutate the live package directly while the session is open. */
        uasset_property_snapshot* snapshot = NULL;
        CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
        CHECK(snapshot != NULL);
        if (snapshot != NULL) {
            uasset_property_edit edit;
            memset(&edit, 0, sizeof(edit));
            edit.struct_size = (uint32_t)sizeof(edit);
            edit.kind = UASSET_PROPERTY_EDIT_REFERENCE;
            edit.text = "/Game/Test.Target";
            CHECK(uasset_property_snapshot_apply_edit(package, snapshot, 1U, &edit, &error) ==
                  UASSET_OK);
            uasset_property_snapshot_release(snapshot);
        }
        CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_ERROR_PRESERVATION);
        uasset_edit_session_rollback(session);
        uasset_edit_session_release(session);
    }
    uasset_package_release(package);
}

int main(void) {
    uasset_package* created = uasset_package_create(NULL);
    CHECK(created != NULL);
    if (created != NULL) {
        test_object_authoring_and_commit(created);
        uasset_package_release(created);
    }
    test_property_mutations_on_rich_package();
    test_reference_both_byte_orders(0);
    test_reference_both_byte_orders(1);
    test_stale_session_and_out_unchanged();
    if (GFailures != 0) {
        fprintf(stderr, "%u simple semantic edit check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_semantic_edit\n");
    return 0;
}
