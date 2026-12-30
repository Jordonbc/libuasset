// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/property/property_mutation_fixture.h"

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static unsigned GFailures;
static char GLastPath[64];
static int GCallbackCalls;

static uasset_status identity_resolver(void* user_data, const char* enum_type_path,
                                       const char* entry_name, uasset_error* error) {
    (void)user_data;
    (void)error;
    ++GCallbackCalls;
    snprintf(GLastPath, sizeof(GLastPath), "%s", enum_type_path != NULL ? enum_type_path : "");
    if (strcmp(enum_type_path, "EnumPath(MyGame)") == 0 && strcmp(entry_name, "Extra") == 0) {
        return UASSET_OK;
    }
    if (strcmp(enum_type_path, "EnumPath(MyGame)") == 0 && strcmp(entry_name, "None") == 0) {
        return UASSET_OK;
    }
    if (strcmp(enum_type_path, "EnumPath(OtherGame)") == 0 && strcmp(entry_name, "Target") == 0) {
        return UASSET_OK;
    }
    return UASSET_ERROR_INVALID_ARGUMENT;
}

static uasset_edit_path_step field_step(const char* name) {
    uasset_edit_path_step step;
    memset(&step, 0, sizeof(step));
    step.struct_size = (uint32_t)sizeof(step);
    step.kind = UASSET_EDIT_PATH_FIELD;
    step.name = name;
    return step;
}

static uasset_edit_path_step index_step(uint32_t kind, uint32_t index) {
    uasset_edit_path_step step;
    memset(&step, 0, sizeof(step));
    step.struct_size = (uint32_t)sizeof(step);
    step.kind = kind;
    step.index = index;
    return step;
}

static uasset_edit_value enum_value(const char* text) {
    uasset_edit_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_EDIT_VALUE_ENUM;
    value.text = text;
    return value;
}

static uasset_edit_property_request property_request(const uasset_edit_path_step* path,
                                                     size_t count, uint32_t operation,
                                                     const uasset_edit_value* value) {
    uasset_edit_property_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = operation;
    request.path = path;
    request.path_count = count;
    request.value = value;
    request.enum_resolver = identity_resolver;
    return request;
}

static uasset_package* build_qualified_enum_package(uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    const uasset_custom_version_key core_object = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U,
                                                   0x262A717EU};
    uint32_t name_index = 0U;
    if (uasset_package_declare_custom_version(package, core_object, 4, error) != UASSET_OK ||
        uasset_package_add_name(package, "MyGame", &name_index, error) != UASSET_OK ||
        uasset_package_add_name(package, "OtherGame", &name_index, error) != UASSET_OK) {
        uasset_package_release(package);
        return NULL;
    }
    const uint32_t my_game = (uint32_t)PM_N_COUNT_TOTAL;
    const uint32_t other_game = (uint32_t)PM_N_COUNT_TOTAL + 1U;
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type enum_my_nodes[] = {
        {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 1U}, {my_game, 0U}, {PM_N_BYTE_PROPERTY, 0U}};
    const pm_type enum_other_nodes[] = {
        {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 1U}, {other_game, 0U}, {PM_N_BYTE_PROPERTY, 0U}};
    const pm_type map_nodes[] = {
        {PM_N_MAP_PROPERTY, 2U}, {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 1U},
        {my_game, 0U},           {PM_N_BYTE_PROPERTY, 0U}, {PM_N_ENUM_PROPERTY, 2U},
        {PM_N_ENUM_PATH, 1U},    {other_game, 0U},         {PM_N_BYTE_PROPERTY, 0U}};
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_my_nodes, 4U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_TARGET, enum_other_nodes, 4U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_i32(&value, 0, 0);
    pm_i32(&value, 1, 0);
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_MAP_VALUE, map_nodes, 9U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream.bytes, stream.pos, &export_index, error) !=
            UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static uasset_status apply_request(uasset_edit_session* session,
                                   const uasset_edit_property_request* request,
                                   uasset_error* error) {
    return uasset_edit_session_apply_property(session, "Asset", request, error);
}

static void test_qualified_enum_identities(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = build_qualified_enum_package(&error);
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
    /* Leaf with qualified EnumPath(MyGame): only Extra is approved. */
    {
        const uasset_edit_path_step path[] = {field_step("EnumName")};
        uasset_edit_value value = enum_value("Extra");
        uasset_edit_property_request request =
            property_request(path, 1U, UASSET_EDIT_REPLACE, &value);
        CHECK(apply_request(session, &request, &error) == UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(MyGame)") == 0);
        value = enum_value("Target");
        CHECK(apply_request(session, &request, &error) != UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(MyGame)") == 0);
        /* An explicitly approved None still succeeds. */
        value = enum_value("None");
        CHECK(apply_request(session, &request, &error) == UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(MyGame)") == 0);
    }
    /* Same enum leaf name under EnumPath(OtherGame): only Target is approved. */
    {
        const uasset_edit_path_step path[] = {field_step("Target")};
        uasset_edit_value value = enum_value("Extra");
        uasset_edit_property_request request =
            property_request(path, 1U, UASSET_EDIT_REPLACE, &value);
        CHECK(apply_request(session, &request, &error) != UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(OtherGame)") == 0);
        value = enum_value("Target");
        CHECK(apply_request(session, &request, &error) == UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(OtherGame)") == 0);
    }
    /* Map key EnumPath(MyGame), value EnumPath(OtherGame). */
    {
        uasset_edit_path_step path[] = {field_step("MapValue"),
                                        index_step(UASSET_EDIT_PATH_MAP_VALUE, 0U)};
        uasset_edit_value value = enum_value("Extra");
        uasset_edit_property_request request =
            property_request(path, 2U, UASSET_EDIT_REPLACE, &value);
        CHECK(apply_request(session, &request, &error) != UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(OtherGame)") == 0);
        value = enum_value("Target");
        CHECK(apply_request(session, &request, &error) == UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(OtherGame)") == 0);
        path[1] = index_step(UASSET_EDIT_PATH_MAP_KEY, 0U);
        value = enum_value("Target");
        CHECK(apply_request(session, &request, &error) != UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(MyGame)") == 0);
        value = enum_value("Extra");
        CHECK(apply_request(session, &request, &error) == UASSET_OK);
        CHECK(strcmp(GLastPath, "EnumPath(MyGame)") == 0);
    }
    CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_OK);
    uasset_edit_session_release(session);
    uasset_package_release(package);
}

/* None in an enum map value must not bypass a rejecting callback entry. */
static void test_none_enum_value_authorization(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = build_qualified_enum_package(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    if (session == NULL) {
        uasset_package_release(package);
        return;
    }
    /* Key is an approved literal; value None is rejected by the callback. */
    uasset_edit_path_step path[] = {field_step("MapValue"),
                                    index_step(UASSET_EDIT_PATH_ELEMENT, 1U)};
    uasset_edit_value key = enum_value("Extra");
    uasset_edit_value map_value = enum_value("None");
    uasset_edit_value pair;
    memset(&pair, 0, sizeof(pair));
    pair.struct_size = (uint32_t)sizeof(pair);
    pair.kind = UASSET_EDIT_VALUE_BOOL;
    pair.map_key = &key;
    pair.map_value = &map_value;
    uasset_edit_property_request request = property_request(path, 2U, UASSET_EDIT_INSERT, &pair);
    CHECK(apply_request(session, &request, &error) != UASSET_OK);
    /* The rejected insert leaves the staged map unchanged. */
    uasset_edit_path_step replace_path[] = {field_step("MapValue"),
                                            index_step(UASSET_EDIT_PATH_MAP_VALUE, 0U)};
    uasset_edit_value allowed = enum_value("Target");
    request = property_request(replace_path, 2U, UASSET_EDIT_REPLACE, &allowed);
    CHECK(apply_request(session, &request, &error) == UASSET_OK);
    uasset_edit_session_rollback(session);
    uasset_edit_session_release(session);
    uasset_package_release(package);
}

int main(void) {
    GCallbackCalls = 0;
    test_qualified_enum_identities();
    test_none_enum_value_authorization();
    CHECK(GCallbackCalls > 0);
    if (GFailures != 0) {
        fprintf(stderr, "%u property mutation enum identity check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.property.property_mutation_enum_identity\n");
    return 0;
}
