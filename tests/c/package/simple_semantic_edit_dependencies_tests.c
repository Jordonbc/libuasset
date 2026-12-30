// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/references.h>
#include <libuasset/advanced/property/property_mutation.h>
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

static pm_wire build_reference_stream(int32_t target_index) {
    pm_wire stream;
    memset(&stream, 0, sizeof(stream));
    const pm_type object_nodes[] = {{PM_N_OBJECT_PROPERTY, 0U}};
    pm_wire value;
    memset(&value, 0, sizeof(value));
    pm_i32(&value, target_index, 0);
    pm_tag(&stream, PM_N_COUNT, object_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    return stream;
}

/** Attaches one export with a complete ordinary frame for the given stream. */
static uasset_status attach_export(uasset_package* package, uint32_t object_name,
                                   const pm_wire* stream, uint32_t* out_index,
                                   uasset_error* error) {
    const size_t payload_size = 1U + stream->pos + 4U;
    uint8_t* payload = (uint8_t*)calloc(payload_size, 1U);
    if (payload == NULL) {
        return UASSET_ERROR_INTERNAL;
    }
    payload[0] = 0U;
    memcpy(payload + 1U, stream->bytes, stream->pos);
    uasset_export_info entry;
    memset(&entry, 0, sizeof(entry));
    entry.class_index = -2; /* import 1 = /Script/CoreUObject.Object */
    entry.object_name.index = (int32_t)object_name;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = (int64_t)(1U + stream->pos);
    const uasset_status status =
        uasset_package_add_export(package, &entry, payload, payload_size, out_index, error);
    free(payload);
    return status;
}

/** Builds a two-export package where export 0 references export 1, plus DependsMap. */
static uasset_package* build_dependency_package(uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    /* Export 0 (Asset) references export 1 (Target) with raw package index +2. */
    pm_wire holder = build_reference_stream(2);
    uint32_t index = 0U;
    if (attach_export(package, PM_N_ASSET, &holder, &index, error) != UASSET_OK || index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    pm_wire empty;
    memset(&empty, 0, sizeof(empty));
    pm_terminator(&empty, 0);
    if (attach_export(package, PM_N_TARGET, &empty, &index, error) != UASSET_OK || index != 1U) {
        uasset_package_release(package);
        return NULL;
    }
    if (attach_export(package, PM_N_OTHER, &empty, &index, error) != UASSET_OK || index != 2U) {
        uasset_package_release(package);
        return NULL;
    }
    if (uasset_package_refresh_dependencies(package, error) != UASSET_OK) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static int dependency_row_is(uasset_package* package, uint32_t export_index,
                             const int32_t* expected, uint32_t expected_count) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    if (uasset_package_depends_count(package, export_index, &error) != expected_count) {
        return 0;
    }
    for (uint32_t index = 0U; index < expected_count; ++index) {
        int32_t value = 0;
        if (uasset_package_get_depends(package, export_index, index, &value, &error) != UASSET_OK ||
            value != expected[index]) {
            return 0;
        }
    }
    return 1;
}

static uasset_package* write_and_reopen(uasset_package* package, uasset_error* error) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    const uasset_status written = uasset_package_write_memory(package, NULL, &bytes, &size, error);
    uasset_package_release(package);
    CHECK(written == UASSET_OK && bytes != NULL && size > 0U);
    if (written != UASSET_OK || bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return NULL;
    }
    uasset_package* reopened = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    CHECK(reopened != NULL);
    return reopened;
}

static void test_simple_session_dependency_row(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* built = build_dependency_package(&error);
    CHECK(built != NULL);
    if (built == NULL) {
        return;
    }
    {
        const int32_t initial_row[1] = {2};
        CHECK(dependency_row_is(built, 0U, initial_row, 1U));
    }
    /* Reopen the serialized bytes; the initial dependency survives round-trip. */
    uasset_package* package = write_and_reopen(built, &error);
    if (package == NULL) {
        return;
    }
    const int32_t initial_row[1] = {2};
    CHECK(dependency_row_is(package, 0U, initial_row, 1U));

    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session == NULL) {
        uasset_package_release(package);
        return;
    }
    /* Retarget the reference to null (index 0); dependency row becomes empty. */
    uasset_edit_path_step path[1];
    memset(path, 0, sizeof(path));
    path[0].struct_size = (uint32_t)sizeof(path[0]);
    path[0].kind = UASSET_EDIT_PATH_FIELD;
    path[0].name = "Count";
    uasset_edit_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_EDIT_VALUE_REFERENCE;
    value.reference_is_null = 1U;
    uasset_edit_property_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = path;
    request.path_count = 1U;
    request.value = &value;
    const uasset_status applied =
        uasset_edit_session_apply_property(session, "Asset", &request, &error);
    if (applied != UASSET_OK) {
        fprintf(stderr, "apply status %d: %s\n", (int)applied, error.message);
    }
    CHECK(applied == UASSET_OK);
    const uasset_status committed = uasset_edit_session_commit(session, NULL, &error);
    if (committed != UASSET_OK) {
        fprintf(stderr, "commit status %d: %s\n", (int)committed, error.message);
    }
    CHECK(committed == UASSET_OK);
    uasset_edit_session_release(session);

    const int32_t empty_row[1] = {0};
    CHECK(dependency_row_is(package, 0U, empty_row, 0U));
    uasset_package* reopened = write_and_reopen(package, &error);
    if (reopened != NULL) {
        CHECK(dependency_row_is(reopened, 0U, empty_row, 0U));

        /* Retarget back to the target export; dependency reappears. */
        CHECK(uasset_package_edit_begin(reopened, &session, &error) == UASSET_OK);
        if (session != NULL) {
            value.reference_is_null = 0U;
            value.text = "Target";
            const uasset_status retarget =
                uasset_edit_session_apply_property(session, "Asset", &request, &error);
            if (retarget != UASSET_OK) {
                fprintf(stderr, "retarget status %d: %s\n", (int)retarget, error.message);
            }
            CHECK(retarget == UASSET_OK);
            CHECK(uasset_edit_session_commit(session, NULL, &error) == UASSET_OK);
            uasset_edit_session_release(session);
            CHECK(dependency_row_is(reopened, 0U, initial_row, 1U));

            /* Retarget to a different export (raw +3): old target removed. */
            value.text = "Other";
            uasset_edit_session* second = NULL;
            CHECK(uasset_package_edit_begin(reopened, &second, &error) == UASSET_OK);
            if (second != NULL) {
                CHECK(uasset_edit_session_apply_property(second, "Asset", &request, &error) ==
                      UASSET_OK);
                CHECK(uasset_edit_session_commit(second, NULL, &error) == UASSET_OK);
                uasset_edit_session_release(second);
                const int32_t other_row[1] = {3};
                CHECK(dependency_row_is(reopened, 0U, other_row, 1U));
            }
        }
        uasset_package_release(reopened);
    }
}

/** Programmatic package with an existing empty DependsMap row updates on null->target. */
static void test_programmatic_empty_row_update(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    pm_wire holder = build_reference_stream(0); /* initially null */
    uint32_t index = 0U;
    CHECK(attach_export(package, PM_N_ASSET, &holder, &index, &error) == UASSET_OK && index == 0U);
    pm_wire empty;
    memset(&empty, 0, sizeof(empty));
    pm_terminator(&empty, 0);
    CHECK(attach_export(package, PM_N_TARGET, &empty, &index, &error) == UASSET_OK && index == 1U);
    CHECK(attach_export(package, PM_N_OTHER, &empty, &index, &error) == UASSET_OK && index == 2U);
    const int32_t empty_row[1] = {0};
    CHECK(dependency_row_is(package, 0U, empty_row, 0U));

    uasset_property_path_segment path[1];
    memset(path, 0, sizeof(path));
    path[0].struct_size = (uint32_t)sizeof(path[0]);
    path[0].kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[0].field_name = "Count";
    uasset_property_mutation_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_PROPERTY_MUTATION_VALUE_REFERENCE;
    value.text = "Target";
    uasset_property_mutation mutation;
    memset(&mutation, 0, sizeof(mutation));
    mutation.struct_size = (uint32_t)sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = path;
    mutation.path_count = 1U;
    mutation.value = &value;
    const uasset_status applied =
        uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error);
    if (applied != UASSET_OK) {
        fprintf(stderr, "programmatic apply status %d: %s\n", (int)applied, error.message);
    }
    CHECK(applied == UASSET_OK);
    const int32_t target_row[1] = {2};
    CHECK(dependency_row_is(package, 0U, target_row, 1U));
    uasset_package_release(package);
}

/** Builds a package whose export has opaque content referenced by another property. */
static uasset_package* build_undecodable_dependency_package(uasset_error* error) {
    uasset_package* package = pm_package_create(error);
    if (package == NULL) {
        return NULL;
    }
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    const pm_type object_nodes[] = {{PM_N_OBJECT_PROPERTY, 0U}};
    const pm_type struct_nodes[] = {{PM_N_STRUCT_PROPERTY, 1U}, {PM_N_IMMUTABLE_STRUCT, 0U}};
    pm_i32(&value, 5, 0);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_i32(&value, 0, 0);
    pm_tag(&stream, PM_N_TARGET, object_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, 0);
    value.pos = 0U;
    pm_i32(&value, 0, 0);
    pm_i32(&value, 0, 0);
    pm_tag(&stream, PM_N_OUTER, struct_nodes, 2U, 0x08U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uint32_t index = 0U;
    if (attach_export(package, PM_N_ASSET, &stream, &index, error) != UASSET_OK || index != 0U) {
        uasset_package_release(package);
        return NULL;
    }
    return package;
}

static uasset_status mutate_int(uasset_package* package, const char* field, int64_t number,
                                uasset_error* error) {
    uasset_property_path_segment path[1];
    memset(path, 0, sizeof(path));
    path[0].struct_size = (uint32_t)sizeof(path[0]);
    path[0].kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[0].field_name = field;
    uasset_property_mutation_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER;
    value.signed_integer = number;
    uasset_property_mutation mutation;
    memset(&mutation, 0, sizeof(mutation));
    mutation.struct_size = (uint32_t)sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = path;
    mutation.path_count = 1U;
    mutation.value = &value;
    return uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, error);
}

static uasset_status mutate_reference(uasset_package* package, const char* field, const char* text,
                                      uasset_error* error) {
    uasset_property_path_segment path[1];
    memset(path, 0, sizeof(path));
    path[0].struct_size = (uint32_t)sizeof(path[0]);
    path[0].kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[0].field_name = field;
    uasset_property_mutation_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_PROPERTY_MUTATION_VALUE_REFERENCE;
    value.text = text;
    uasset_property_mutation mutation;
    memset(&mutation, 0, sizeof(mutation));
    mutation.struct_size = (uint32_t)sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = path;
    mutation.path_count = 1U;
    mutation.value = &value;
    return uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, error);
}

static void package_bytes(uasset_package* package, uint8_t* out, size_t capacity, size_t* out_size,
                          uasset_error* error) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_write_memory(package, NULL, &bytes, &size, error) == UASSET_OK);
    CHECK(bytes != NULL && size > 0U && size <= capacity);
    if (bytes != NULL && size <= capacity) {
        memcpy(out, bytes, size);
        *out_size = size;
    }
    uasset_buffer_release(bytes);
}

/** Existing override plus a reference edit whose refresh fails leaves state untouched. */
static void test_failed_refresh_with_existing_override(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = build_undecodable_dependency_package(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    /* Reference-free numeric edit succeeds and creates a payload override. */
    const uasset_status numeric = mutate_int(package, "Count", 7, &error);
    if (numeric != UASSET_OK) {
        fprintf(stderr, "numeric status %d: %s\n", (int)numeric, error.message);
    }
    CHECK(numeric == UASSET_OK);
    uint8_t before[4096];
    size_t before_size = 0U;
    package_bytes(package, before, sizeof(before), &before_size, &error);
    CHECK(before_size > 0U);
    const uint8_t* payload_before = NULL;
    size_t payload_size_before = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload_before, &payload_size_before,
                                            NULL) == UASSET_OK);
    uint8_t payload_copy[2048];
    CHECK(payload_size_before <= sizeof(payload_copy));
    if (payload_size_before <= sizeof(payload_copy) && payload_before != NULL) {
        memcpy(payload_copy, payload_before, payload_size_before);
    }

    /* Reference edit cannot be proven and must fail without dangling payload use. */
    const uasset_status reference =
        mutate_reference(package, "Target", "/Script/CoreUObject.Object", &error);
    CHECK(reference != UASSET_OK);

    uint8_t after[4096];
    size_t after_size = 0U;
    package_bytes(package, after, sizeof(after), &after_size, &error);
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
    const uint8_t* payload_after = NULL;
    size_t payload_size_after = 0U;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload_after, &payload_size_after,
                                            NULL) == UASSET_OK);
    CHECK(payload_size_after == payload_size_before);
    CHECK(payload_size_after <= sizeof(payload_copy) && payload_after != NULL &&
          memcmp(payload_after, payload_copy, payload_size_after) == 0);
    const int32_t empty_row[1] = {0};
    CHECK(dependency_row_is(package, 0U, empty_row, 0U));
    uasset_package_release(package);
}

/** Loaded package row growth succeeds through mutation and serialize/reopen. */
static void test_loaded_row_growth_via_advanced_mutation(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    /* Build a fresh package with an empty row from a null-reference stream. */
    uasset_package* fresh = pm_package_create(&error);
    CHECK(fresh != NULL);
    if (fresh == NULL) {
        return;
    }
    pm_wire holder = build_reference_stream(0);
    pm_wire empty;
    memset(&empty, 0, sizeof(empty));
    pm_terminator(&empty, 0);
    uint32_t index = 0U;
    CHECK(attach_export(fresh, PM_N_ASSET, &holder, &index, &error) == UASSET_OK && index == 0U);
    CHECK(attach_export(fresh, PM_N_TARGET, &empty, &index, &error) == UASSET_OK && index == 1U);
    uasset_package* package = write_and_reopen(fresh, &error);
    if (package == NULL) {
        return;
    }
    const int32_t empty_row[1] = {0};
    CHECK(dependency_row_is(package, 0U, empty_row, 0U));
    const uasset_status grown = mutate_reference(package, "Count", "Target", &error);
    if (grown != UASSET_OK) {
        fprintf(stderr, "loaded grow status %d: %s\n", (int)grown, error.message);
    }
    CHECK(grown == UASSET_OK);
    const int32_t target_row[1] = {2};
    CHECK(dependency_row_is(package, 0U, target_row, 1U));
    uasset_package* reopened = write_and_reopen(package, &error);
    if (reopened != NULL) {
        CHECK(dependency_row_is(reopened, 0U, target_row, 1U));
        uasset_package_release(reopened);
    }
}

/** Writer preflight failure after dependency row growth must not publish changes. */
static void test_preflight_failure_does_not_publish(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* built = pm_package_create(&error);
    CHECK(built != NULL);
    if (built == NULL) {
        return;
    }
    pm_wire holder = build_reference_stream(0);
    pm_wire empty;
    memset(&empty, 0, sizeof(empty));
    pm_terminator(&empty, 0);
    uint32_t index = 0U;
    CHECK(attach_export(built, PM_N_ASSET, &holder, &index, &error) == UASSET_OK && index == 0U);
    CHECK(attach_export(built, PM_N_TARGET, &empty, &index, &error) == UASSET_OK && index == 1U);
    /* Add an opaque export whose displacement proof cannot succeed. */
    {
        const uint8_t opaque[2] = {0x7FU, 0x11U};
        uasset_export_info entry;
        memset(&entry, 0, sizeof(entry));
        entry.class_index = -2;
        entry.object_name.index = (int32_t)PM_N_OTHER;
        entry.first_export_dependency = -1;
        entry.has_script_offsets = 0U;
        CHECK(uasset_package_add_export(built, &entry, opaque, sizeof(opaque), &index, &error) ==
                  UASSET_OK &&
              index == 2U);
    }
    uasset_package* package = write_and_reopen(built, &error);
    if (package == NULL) {
        return;
    }
    uint8_t before[4096];
    size_t before_size = 0U;
    package_bytes(package, before, sizeof(before), &before_size, &error);
    const uasset_status applied = mutate_reference(package, "Count", "Target", &error);
    CHECK(applied != UASSET_OK);
    uint8_t after[4096];
    size_t after_size = 0U;
    package_bytes(package, after, sizeof(after), &after_size, &error);
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
    const int32_t empty_row[1] = {0};
    CHECK(dependency_row_is(package, 0U, empty_row, 0U));
    uasset_package_release(package);
}

static void test_advanced_mutation_dependency_row(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* built = build_dependency_package(&error);
    CHECK(built != NULL);
    if (built == NULL) {
        return;
    }
    uasset_package* package = write_and_reopen(built, &error);
    if (package == NULL) {
        return;
    }
    uasset_property_path_segment path[1];
    memset(path, 0, sizeof(path));
    path[0].struct_size = (uint32_t)sizeof(path[0]);
    path[0].kind = UASSET_PROPERTY_PATH_SEGMENT_FIELD;
    path[0].field_name = "Count";
    uasset_property_mutation_value value;
    memset(&value, 0, sizeof(value));
    value.struct_size = (uint32_t)sizeof(value);
    value.kind = UASSET_PROPERTY_MUTATION_VALUE_REFERENCE;
    value.reference_is_null = 1U;
    uasset_property_mutation mutation;
    memset(&mutation, 0, sizeof(mutation));
    mutation.struct_size = (uint32_t)sizeof(mutation);
    mutation.operation = UASSET_PROPERTY_MUTATION_REPLACE;
    mutation.path = path;
    mutation.path_count = 1U;
    mutation.value = &value;
    const uasset_status applied =
        uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error);
    if (applied != UASSET_OK) {
        fprintf(stderr, "advanced mutation status %d: %s\n", (int)applied, error.message);
    }
    CHECK(applied == UASSET_OK);
    const int32_t empty_row[1] = {0};
    CHECK(dependency_row_is(package, 0U, empty_row, 0U));

    uasset_package* reopened = write_and_reopen(package, &error);
    if (reopened != NULL) {
        CHECK(dependency_row_is(reopened, 0U, empty_row, 0U));
        uasset_package_release(reopened);
    }
}

int main(void) {
    test_simple_session_dependency_row();
    test_programmatic_empty_row_update();
    test_failed_refresh_with_existing_override();
    test_loaded_row_growth_via_advanced_mutation();
    test_preflight_failure_does_not_publish();
    test_advanced_mutation_dependency_row();
    if (GFailures != 0) {
        fprintf(stderr, "%u simple semantic edit dependency check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_semantic_edit_dependencies\n");
    return 0;
}
