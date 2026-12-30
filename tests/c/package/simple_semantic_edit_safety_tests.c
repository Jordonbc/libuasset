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

static uasset_package* open_bytes_with_mode(const uint8_t* bytes, size_t size, uint8_t mode,
                                            uasset_error* error) {
    uasset_open_options options;
    memset(&options, 0, sizeof(options));
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    options.validation_mode = mode;
    return uasset_package_open_memory(bytes, size, &options, error);
}

static uasset_package* reopen_with_mode(uasset_package* package, uint8_t mode,
                                        uasset_error* error) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    const uasset_status written = uasset_package_write_memory(package, NULL, &bytes, &size, error);
    uasset_package_release(package);
    CHECK(written == UASSET_OK && bytes != NULL && size > 0U);
    if (written != UASSET_OK || bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return NULL;
    }
    uasset_package* reopened = open_bytes_with_mode(bytes, size, mode, error);
    uasset_buffer_release(bytes);
    return reopened;
}

/* Builds a package holding a true EnumProperty used by callback tests. */
static uasset_package* build_callback_package(uasset_error* error) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type enum_nodes[] = {
        {PM_N_ENUM_PROPERTY, 2U}, {PM_N_ENUM_PATH, 0U}, {PM_N_BYTE_PROPERTY, 0U}};
    pm_fname_value(&value, PM_N_MUNICH, 0);
    pm_tag(&stream, PM_N_ENUM_NAME, enum_nodes, 3U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    const uasset_custom_version_key core_object = {0x375EC13CU, 0x06E448FBU, 0xB50084F0U,
                                                   0x262A717EU};
    if (uasset_package_declare_custom_version(package, core_object, 4, error) != UASSET_OK) {
        uasset_package_release(package);
        return NULL;
    }
    uint32_t export_index = 0U;
    if (pm_attach_stream_export(package, stream.bytes, stream.pos, &export_index, error) !=
            UASSET_OK ||
        export_index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static uasset_edit_property_request enum_edit(const uasset_edit_path_step* path, size_t count,
                                              const uasset_edit_value* value,
                                              uasset_edit_enum_resolver resolver) {
    uasset_edit_property_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = path;
    request.path_count = count;
    request.value = value;
    request.enum_resolver = resolver;
    return request;
}

struct ReleaseContext {
    uasset_edit_session* session;
    int invoked;
};

static uasset_status release_in_callback(void* user_data, const char* enum_type_path,
                                         const char* entry_name, uasset_error* error) {
    (void)error;
    struct ReleaseContext* context = (struct ReleaseContext*)user_data;
    context->invoked = 1;
    CHECK(strcmp(enum_type_path, "EnumPath") == 0 && strcmp(entry_name, "Munich") == 0);
    /* Reentrant release must not free the session while apply is running. */
    uasset_edit_session_release(context->session);
    return UASSET_OK;
}

static uasset_status commit_in_callback(void* user_data, const char* enum_type_path,
                                        const char* entry_name, uasset_error* error) {
    (void)error;
    uasset_edit_session* session = (uasset_edit_session*)user_data;
    CHECK(strcmp(enum_type_path, "EnumPath") == 0 && strcmp(entry_name, "Munich") == 0);
    /* Reentrant commit/rollback are rejected/no-op and must not corrupt state. */
    CHECK(uasset_edit_session_commit(session, NULL, NULL) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_edit_session_rollback(session);
    return UASSET_OK;
}

static void build_enum_path(uasset_edit_path_step* path) {
    memset(path, 0, sizeof(*path));
    path->struct_size = (uint32_t)sizeof(*path);
    path->kind = UASSET_EDIT_PATH_FIELD;
    path->name = "EnumName";
}

static void test_release_in_callback(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = build_callback_package(&error);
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
    struct ReleaseContext context = {session, 0};
    uasset_edit_path_step path;
    build_enum_path(&path);
    uasset_edit_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_EDIT_VALUE_ENUM;
    value.text = "Munich";
    uasset_edit_property_request request = enum_edit(&path, 1U, &value, release_in_callback);
    request.enum_user_data = &context;
    /* Release from inside the callback: apply must not use freed session state. */
    const uasset_status applied =
        uasset_edit_session_apply_property(session, "Asset", &request, &error);
    CHECK(context.invoked == 1);
    CHECK(applied == UASSET_OK || applied == UASSET_ERROR_INVALID_ARGUMENT);
    /* The session was released during the callback; the live package is unchanged. */
    uasset_package* reopened = reopen_with_mode(package, 0, &error);
    CHECK(reopened != NULL);
    if (reopened != NULL) {
        uasset_edit_session* retry = NULL;
        CHECK(uasset_package_edit_begin(reopened, &retry, &error) == UASSET_OK);
        if (retry != NULL) {
            uasset_edit_session_release(retry);
        }
        uasset_package_release(reopened);
    }
}

static void test_commit_rollback_in_callback(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = build_callback_package(&error);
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
    uasset_edit_path_step path;
    build_enum_path(&path);
    uasset_edit_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_EDIT_VALUE_ENUM;
    value.text = "Munich";
    uasset_edit_property_request request = enum_edit(&path, 1U, &value, commit_in_callback);
    request.enum_user_data = session;
    const uasset_status applied =
        uasset_edit_session_apply_property(session, "Asset", &request, &error);
    if (applied != UASSET_OK) {
        fprintf(stderr, "apply status %d: %s\n", (int)applied, error.message);
    }
    CHECK(applied == UASSET_OK);
    /* Session is still open and usable after the rejected reentrant calls. */
    const uasset_status committed = uasset_edit_session_commit(session, NULL, &error);
    if (committed != UASSET_OK) {
        fprintf(stderr, "commit status %d: %s\n", (int)committed, error.message);
    }
    CHECK(committed == UASSET_OK);
    uasset_edit_session_release(session);
    uasset_package_release(package);
}

int main(void) {
    test_release_in_callback();
    test_commit_rollback_in_callback();
    if (GFailures != 0) {
        fprintf(stderr, "%u simple semantic edit safety check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_semantic_edit_safety\n");
    return 0;
}
