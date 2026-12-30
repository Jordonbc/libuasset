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

/** Builds a loaded canonical package with one IntProperty "Counter" export. */
static uasset_package* open_canonical_fixture(uasset_error* error) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    pm_i32(&value, 7, 0);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, 0);
    pm_terminator(&stream, 0);
    uasset_package* built = pm_make_package(&stream, error);
    if (built == NULL) {
        return NULL;
    }
    uint8_t* bytes = NULL;
    size_t size = 0U;
    const uasset_status written = uasset_package_write_memory(built, NULL, &bytes, &size, error);
    uasset_package_release(built);
    if (written != UASSET_OK || bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return NULL;
    }
    uasset_package* loaded = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    return loaded;
}

static uasset_edit_object_request object_request(uint32_t operation, const char* path) {
    uasset_edit_object_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = operation;
    request.path = path;
    return request;
}

/** Replacement integer property request for a single top-level field. */
static uasset_edit_property_request int_request(const char* field, int64_t value,
                                                uasset_edit_path_step* step,
                                                uasset_edit_value* edit_value) {
    memset(step, 0, sizeof(*step));
    step->struct_size = (uint32_t)sizeof(*step);
    step->kind = UASSET_EDIT_PATH_FIELD;
    step->name = field;
    memset(edit_value, 0, sizeof(*edit_value));
    edit_value->struct_size = (uint32_t)sizeof(*edit_value);
    edit_value->kind = UASSET_EDIT_VALUE_INTEGER;
    edit_value->integer = value;
    uasset_edit_property_request request;
    memset(&request, 0, sizeof(request));
    request.struct_size = (uint32_t)sizeof(request);
    request.operation = UASSET_EDIT_REPLACE;
    request.path = step;
    request.path_count = 1U;
    request.value = edit_value;
    return request;
}

static int read_int_property(uasset_package* package, uint32_t export_index, const char* field,
                             int64_t* out_value) {
    uasset_property_snapshot* snapshot = NULL;
    uasset_error error;
    memset(&error, 0, sizeof(error));
    if (uasset_package_read_properties(package, export_index, &snapshot, &error) != UASSET_OK ||
        snapshot == NULL) {
        uasset_property_snapshot_release(snapshot);
        return 0;
    }
    uasset_property_query query;
    memset(&query, 0, sizeof(query));
    query.struct_size = (uint32_t)sizeof(query);
    query.name = field;
    uasset_lookup_result result = UASSET_LOOKUP_ABSENT;
    uint32_t ordinal = 0U;
    uint32_t matches = 0U;
    const uasset_status located =
        uasset_property_snapshot_find(snapshot, &query, &result, &ordinal, &matches, &error);
    uasset_value_tree* tree = NULL;
    const uasset_status decoded =
        located == UASSET_OK && result == UASSET_LOOKUP_FOUND && matches == 1U
            ? uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, &error)
            : UASSET_ERROR_INVALID_ARGUMENT;
    uasset_property_snapshot_release(snapshot);
    if (decoded != UASSET_OK || tree == NULL) {
        uasset_value_tree_release(tree);
        return 0;
    }
    uasset_value_node node;
    memset(&node, 0, sizeof(node));
    const uasset_status node_status = uasset_value_tree_get_node(tree, 0U, &node, &error);
    *out_value = node.signed_integer;
    uasset_value_tree_release(tree);
    return node_status == UASSET_OK && node.category == UASSET_VALUE_CATEGORY_INTEGER;
}

static uint32_t export_count(uasset_package* package) {
    uasset_package_metadata metadata;
    memset(&metadata, 0, sizeof(metadata));
    uasset_error error;
    memset(&error, 0, sizeof(error));
    if (uasset_package_get_metadata(package, &metadata, &error) != UASSET_OK) {
        return 0U;
    }
    uasset_string_release(&metadata.package_name);
    return metadata.export_count;
}

static uint8_t path_exists(uasset_package* package, const char* path) {
    uint8_t found = 0U;
    if (uasset_package_find_export_by_path(package, path, &found, NULL, NULL) != UASSET_OK) {
        return 0U;
    }
    return found;
}

/* Structural object ops on a loaded package compose with same-size property edits. */
static void run_compose(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = open_canonical_fixture(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    CHECK(export_count(package) == 1U);

    /* Create a structural export, then apply a same-size property edit. */
    uasset_edit_session* session = NULL;
    CHECK(uasset_package_edit_begin(package, &session, &error) == UASSET_OK);
    CHECK(session != NULL);
    if (session == NULL) {
        uasset_package_release(package);
        return;
    }
    {
        uasset_edit_object_request request =
            object_request(UASSET_EDIT_OBJECT_CREATE, "/Game/Test.NewThing");
        request.class_path = "/Script/CoreUObject.Object";
        const uasset_status created = uasset_edit_session_apply_object(session, &request, &error);
        if (created != UASSET_OK) {
            fprintf(stderr, "create status %d: %s\n", (int)created, error.message);
        }
        CHECK(created == UASSET_OK);

        uasset_edit_path_step step;
        uasset_edit_value value;
        uasset_edit_property_request property = int_request("Count", 42, &step, &value);
        const uasset_status edited =
            uasset_edit_session_apply_property(session, "Asset", &property, &error);
        if (edited != UASSET_OK) {
            fprintf(stderr, "edit after create status %d: %s\n", (int)edited, error.message);
        }
        CHECK(edited == UASSET_OK);

        /* Remove the created export, then apply a second same-size property edit. */
        request = object_request(UASSET_EDIT_OBJECT_REMOVE, "/Game/Test.NewThing");
        const uasset_status removed = uasset_edit_session_apply_object(session, &request, &error);
        if (removed != UASSET_OK) {
            fprintf(stderr, "remove status %d: %s\n", (int)removed, error.message);
        }
        CHECK(removed == UASSET_OK);
        property = int_request("Count", 99, &step, &value);
        const uasset_status edited_again =
            uasset_edit_session_apply_property(session, "Asset", &property, &error);
        if (edited_again != UASSET_OK) {
            fprintf(stderr, "edit after remove status %d: %s\n", (int)edited_again, error.message);
        }
        CHECK(edited_again == UASSET_OK);
    }
    const uasset_status committed = uasset_edit_session_commit(session, NULL, &error);
    if (committed != UASSET_OK) {
        fprintf(stderr, "commit status %d: %s\n", (int)committed, error.message);
    }
    CHECK(committed == UASSET_OK);
    uasset_edit_session_release(session);

    int64_t counter = 0;
    CHECK(read_int_property(package, 0U, "Count", &counter) && counter == 99);
    CHECK(export_count(package) == 1U);
    CHECK(!path_exists(package, "/Game/Test.NewThing"));

    uint8_t* bytes = NULL;
    size_t size = 0U;
    CHECK(uasset_package_write_memory(package, NULL, &bytes, &size, &error) == UASSET_OK);
    CHECK(bytes != NULL && size > 0U);
    uasset_package_release(package);
    if (bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return;
    }
    uasset_package* reopened = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    CHECK(reopened != NULL);
    if (reopened != NULL) {
        counter = 0;
        CHECK(read_int_property(reopened, 0U, "Count", &counter) && counter == 99);
        CHECK(export_count(reopened) == 1U);
        uasset_package_release(reopened);
    }
}

int main(void) {
    run_compose();
    if (GFailures != 0) {
        fprintf(stderr, "%u structural compose check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_structural_compose\n");
    return 0;
}
