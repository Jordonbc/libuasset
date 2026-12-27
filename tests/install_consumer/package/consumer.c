// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Shared synthetic fixture from repository test support; not a library header. */
#include "support/api/c_abi_acceptance_fixture.h"

/*
 * Installed-package C11 consumer regression: discovery, named decode/edit,
 * save/reopen, dependencies and ownership. The only library header used is the
 * simple API.
 */
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static unsigned GFailures;

/* Public-header property ordinals in the reference fixture export 0. */
enum {
    P_HARD_NULL = 0,
    P_WEAK_NULL = 1,
    P_LAZY_NULL = 2,
    P_CLASS_NULL = 3,
    P_INTERFACE_NULL = 4,
    P_HARD_IMPORT = 5,
    P_COUNT = 6
};

static int string_equals(const uasset_string* value, const char* expected) {
    const size_t length = strlen(expected);
    return value->data != NULL && value->length == length &&
           (length == 0U || memcmp(value->data, expected, length) == 0);
}

static uasset_package* open_fixture(const uint8_t* bytes, size_t size) {
    uasset_open_options options;
    uasset_error error = {0};
    uasset_open_options_init(&options);
    /* The synthetic fixture carries zero SavedHash placeholders. */
    options.verify_saved_hash = 0U;
    uasset_package* package = uasset_package_open_memory(bytes, size, &options, &error);
    if (package == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    CHECK(error.code == UASSET_OK);
    return package;
}

static int locate_property(uasset_property_snapshot* snapshot, const char* name,
                           uint32_t* out_ordinal) {
    uasset_property_query query = {0};
    uasset_lookup_result lookup = UASSET_LOOKUP_ABSENT;
    uasset_error error = {0};
    uint32_t matches = 0U;
    query.struct_size = sizeof(query);
    query.name = name;
    if (uasset_property_snapshot_find(snapshot, &query, &lookup, out_ordinal, &matches, &error) !=
            UASSET_OK ||
        lookup != UASSET_LOOKUP_FOUND || matches != 1U) {
        fprintf(stderr, "property lookup failed: %s\n", error.message);
        return 0;
    }
    return 1;
}

static int read_integer(uasset_package* package, uint32_t export_index, const char* property_name,
                        int64_t* out_value) {
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    uasset_value_tree* tree = NULL;
    uint32_t ordinal = 0U;
    int ok = 0;
    if (uasset_package_read_properties(package, export_index, &snapshot, &error) != UASSET_OK ||
        snapshot == NULL || !locate_property(snapshot, property_name, &ordinal)) {
        goto cleanup;
    }
    if (uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, &error) != UASSET_OK ||
        tree == NULL) {
        goto cleanup;
    }
    uasset_value_node node = {0};
    node.struct_size = sizeof(node);
    if (uasset_value_tree_get_node(tree, 0U, &node, &error) != UASSET_OK ||
        node.category != UASSET_VALUE_CATEGORY_INTEGER) {
        goto cleanup;
    }
    *out_value = node.signed_integer;
    ok = 1;
cleanup:
    uasset_value_tree_release(tree);
    uasset_property_snapshot_release(snapshot);
    return ok;
}

static int read_reference_text(uasset_package* package, uasset_property_snapshot* snapshot,
                               uint32_t ordinal, char* out, size_t capacity) {
    uasset_error error = {0};
    uasset_value_tree* tree = NULL;
    uasset_string text = {0};
    int ok = 0;
    *out = '\0';
    if (uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, &error) != UASSET_OK ||
        tree == NULL) {
        goto cleanup;
    }
    if (uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_REFERENCE, &text, &error) !=
            UASSET_OK ||
        text.length >= capacity) {
        goto cleanup;
    }
    if (text.length > 0U) {
        memcpy(out, text.data, text.length);
    }
    out[text.length] = '\0';
    ok = 1;
cleanup:
    uasset_string_release(&text);
    uasset_value_tree_release(tree);
    return ok;
}

static uasset_property_edit reference_edit(const char* path) {
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_REFERENCE;
    edit.text = path;
    return edit;
}

static void release_object_metadata(uasset_object_metadata* metadata) {
    uasset_string_release(&metadata->name);
    uasset_string_release(&metadata->path);
    uasset_string_release(&metadata->class_path);
}

static void check_discovery(uasset_package* package) {
    uasset_error error = {0};

    uasset_package_metadata metadata = {0};
    CHECK(uasset_package_get_metadata(package, &metadata, &error) == UASSET_OK);
    CHECK(metadata.struct_size == sizeof(metadata));
    CHECK(string_equals(&metadata.package_name, "/Game/Test"));
    uasset_string_release(&metadata.package_name);

    uasset_object_metadata object = {0};
    CHECK(uasset_package_get_object_metadata(package, UASSET_OBJECT_EXPORT, 2U, &object, &error) ==
          UASSET_OK);
    CHECK(object.kind == UASSET_OBJECT_EXPORT && object.index == 2U);
    /* The fixture's export-flag slot is zero for these synthetic exports. */
    CHECK(object.is_asset == 0U);
    CHECK(string_equals(&object.name, "Asset"));
    CHECK(string_equals(&object.path, "/Game/Test.Asset"));
    CHECK(string_equals(&object.class_path, "/Script/CoreUObject.Object"));
    release_object_metadata(&object);

    uasset_lookup_result lookup = UASSET_LOOKUP_ABSENT;
    uasset_object_kind kind = UASSET_OBJECT_IMPORT;
    uint32_t index = UINT32_MAX;
    uint32_t matches = 0U;
    CHECK(uasset_package_find_object_by_name(package, "Asset", &lookup, &kind, &index, &matches,
                                             &error) == UASSET_OK);
    CHECK(lookup == UASSET_LOOKUP_AMBIGUOUS && kind == UASSET_OBJECT_EXPORT && index == 0U &&
          matches == 2U);
    lookup = UASSET_LOOKUP_ABSENT;
    CHECK(uasset_package_find_object_by_name(package, "Object", &lookup, &kind, &index, &matches,
                                             &error) == UASSET_OK);
    CHECK(lookup == UASSET_LOOKUP_FOUND && kind == UASSET_OBJECT_IMPORT && index == 1U &&
          matches == 1U);
    lookup = UASSET_LOOKUP_ABSENT;
    CHECK(uasset_package_find_object_by_path(package, "/script/coreuobject.object", &lookup, &kind,
                                             &index, &matches, &error) == UASSET_OK);
    CHECK(lookup == UASSET_LOOKUP_FOUND && kind == UASSET_OBJECT_IMPORT && index == 1U &&
          matches == 1U);
    lookup = UASSET_LOOKUP_AMBIGUOUS;
    CHECK(uasset_package_find_object_by_path(package, "/Game/Test.Missing", &lookup, &kind, &index,
                                             &matches, &error) == UASSET_OK);
    CHECK(lookup == UASSET_LOOKUP_ABSENT && matches == 0U);
    lookup = UASSET_LOOKUP_ABSENT;
    CHECK(uasset_package_find_object_by_path(package, "/game/test.asset", &lookup, &kind, &index,
                                             &matches, &error) == UASSET_OK);
    CHECK(lookup == UASSET_LOOKUP_AMBIGUOUS && kind == UASSET_OBJECT_EXPORT && index == 0U &&
          matches == 2U);

    uint8_t found = 0U;
    index = UINT32_MAX;
    CHECK(uasset_package_find_export_by_path(package, "/game/test.extra", &found, &index, &error) ==
          UASSET_OK);
    CHECK(found == 1U && index == 1U);
    found = 1U;
    index = 0xDEADBEEFU;
    CHECK(uasset_package_find_export_by_path(package, "/Game/Test.Missing", &found, &index,
                                             &error) == UASSET_OK);
    CHECK(found == 0U && index == 0xDEADBEEFU);

    uasset_string path = {0};
    CHECK(uasset_package_get_export_path(package, 2U, &path, &error) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/Test.Asset"));
    uasset_string_release(&path);
    CHECK(path.data == NULL && path.length == 0U);

    uasset_reference_kind reference = UASSET_REFERENCE_INVALID;
    int32_t resolved = -99;
    CHECK(uasset_package_classify_reference(package, 3, &reference, &resolved, &error) ==
          UASSET_OK);
    CHECK(reference == UASSET_REFERENCE_EXPORT && resolved == 2);
    CHECK(uasset_package_classify_reference(package, -2, &reference, &resolved, &error) ==
          UASSET_OK);
    CHECK(reference == UASSET_REFERENCE_IMPORT && resolved == 1);
    CHECK(uasset_package_classify_reference(package, 0, &reference, &resolved, &error) ==
          UASSET_OK);
    CHECK(reference == UASSET_REFERENCE_NULL);
    uasset_string resolved_path = {0};
    CHECK(uasset_package_resolve_reference(package, -2, &resolved_path, &error) == UASSET_OK);
    CHECK(string_equals(&resolved_path, "/Script/CoreUObject.Object"));
    uasset_string_release(&resolved_path);
}

static void check_dependencies(uasset_package* package) {
    uasset_error error = {0};
    uasset_dependency_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_dependencies(package, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    if (snapshot == NULL) {
        return;
    }
    CHECK(uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD) == 1U);
    CHECK(uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT) == 0U);
    uasset_string dependency = {0};
    CHECK(uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, 0U, &dependency,
                                         &error) == UASSET_OK);
    CHECK(string_equals(&dependency, "/Script/CoreUObject"));
    uasset_string_release(&dependency);
    dependency = (uasset_string){0};
    CHECK(uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, 1U, &dependency,
                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(dependency.data == NULL);
    uasset_dependency_snapshot_release(snapshot);
    uasset_dependency_snapshot_release(NULL);
}

static void check_object_ownership(void) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    /* Caller-owned output is independent of the package handle lifetime. */
    uasset_package_metadata metadata = {0};
    CHECK(uasset_package_get_metadata(package, &metadata, &error) == UASSET_OK);
    uasset_string name_copy = metadata.package_name;
    uasset_package_release(package);
    uasset_package_release(NULL);
    uasset_string_release(&name_copy);
    uasset_string_release(NULL);
    uasset_buffer_release(NULL);
    CHECK(name_copy.data == NULL && name_copy.length == 0U);
}

static void check_property_edit(uint8_t* bytes, size_t size) {
    uasset_package* package = open_fixture(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL);
    uint32_t counter = 0U;
    int64_t value = 0;
    if (snapshot == NULL || !locate_property(snapshot, "Counter", &counter) ||
        !read_integer(package, 2U, "Counter", &value)) {
        uasset_property_snapshot_release(snapshot);
        uasset_package_release(package);
        return;
    }
    CHECK(counter == 1U && value == 7);

    uasset_property_info info = {0};
    CHECK(uasset_property_snapshot_get_info(snapshot, counter, &info, &error) == UASSET_OK);
    CHECK(string_equals(&info.name, "Counter") && string_equals(&info.type_name, "IntProperty"));
    uasset_string_release(&info.name);
    uasset_string_release(&info.type_name);

    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_INT64;
    edit.integer = 42;
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, counter, &edit, &error) ==
          UASSET_OK);
    /* The retained snapshot is stale after the successful edit. */
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, counter, &edit, &error) ==
          UASSET_ERROR_PRESERVATION);
    uasset_property_snapshot_release(snapshot);

    int64_t edited = 0;
    CHECK(read_integer(package, 2U, "Counter", &edited));
    CHECK(edited == 42);
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    uasset_package_release(package);
}

static void check_save_reopen(uint8_t* bytes, size_t size) {
    uasset_package* package = open_fixture(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 2U, &snapshot, &error) == UASSET_OK);
    uint32_t counter = 0U;
    if (snapshot == NULL || !locate_property(snapshot, "Counter", &counter)) {
        uasset_property_snapshot_release(snapshot);
        uasset_package_release(package);
        return;
    }
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_INT64;
    edit.integer = 42;
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, counter, &edit, &error) ==
          UASSET_OK);
    uasset_property_snapshot_release(snapshot);

    /* Write the activated package before relocation; preserve edited bytes. */
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    uasset_write_options write_options;
    uasset_write_options_init(&write_options);
    write_options.allow_opaque_export_relocation = 1U;
    CHECK(uasset_package_write_file(package, "consumer_edited.uasset", &write_options, &error) ==
          UASSET_OK);
    uasset_package_release(package);

    uasset_open_options open_options;
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 0U;
    uasset_package* reopened =
        uasset_package_open_file("consumer_edited.uasset", &open_options, &error);
    CHECK(reopened != NULL);
    if (reopened != NULL) {
        CHECK(uasset_package_validate(reopened, 0U, &error) == UASSET_OK);
        int64_t saved = 0;
        CHECK(read_integer(reopened, 2U, "Counter", &saved));
        CHECK(saved == 42);
        uint8_t found = 0U;
        uint32_t export_index = UINT32_MAX;
        CHECK(uasset_package_find_export_by_path(reopened, "/Game/Test.Asset", &found,
                                                 &export_index, &error) == UASSET_OK);
        CHECK(found == 1U && export_index == 0U);
        uasset_package_release(reopened);
    }
    (void)remove("consumer_edited.uasset");
}

static void check_reference_edits(uint8_t* bytes, size_t size) {
    uasset_package* package = open_fixture(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot == NULL || uasset_property_snapshot_count(snapshot) != P_COUNT) {
        uasset_property_snapshot_release(snapshot);
        uasset_package_release(package);
        return;
    }
    char text[128] = {0};
    CHECK(read_reference_text(package, snapshot, P_WEAK_NULL, text, sizeof(text)) != 0);
    CHECK(strcmp(text, "") == 0);
    CHECK(read_reference_text(package, snapshot, P_HARD_IMPORT, text, sizeof(text)) != 0);
    CHECK(strcmp(text, "/Script/CoreUObject.Object") == 0);

    /* Resolve a path to the local export target. */
    uasset_property_edit edit = reference_edit("/Game/Test.Target");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
          UASSET_OK);
    /* The retained snapshot is stale after the successful reference edit. */
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_CLASS_NULL, &edit, &error) ==
          UASSET_ERROR_PRESERVATION);
    uasset_property_snapshot_release(snapshot);

    snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot == NULL) {
        uasset_package_release(package);
        return;
    }
    CHECK(read_reference_text(package, snapshot, P_WEAK_NULL, text, sizeof(text)) != 0);
    CHECK(strcmp(text, "/Game/Test.Target") == 0);

    /* NULL clears a non-null reference. */
    edit = reference_edit(NULL);
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_HARD_IMPORT, &edit, &error) ==
          UASSET_OK);
    uasset_property_snapshot_release(snapshot);

    snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot == NULL) {
        uasset_package_release(package);
        return;
    }
    CHECK(read_reference_text(package, snapshot, P_HARD_IMPORT, text, sizeof(text)) != 0);
    CHECK(strcmp(text, "") == 0);

    /* A lazy retarget without GUID proof is refused unchanged. */
    edit = reference_edit("/Game/Test.Target");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_LAZY_NULL, &edit, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(read_reference_text(package, snapshot, P_LAZY_NULL, text, sizeof(text)) != 0);
    CHECK(strcmp(text, "") == 0);
    uasset_property_snapshot_release(snapshot);
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    uasset_package_release(package);
}

static void check_reference_save_reopen(uint8_t* bytes, size_t size) {
    uasset_package* package = open_fixture(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot == NULL) {
        uasset_package_release(package);
        return;
    }
    uasset_property_edit edit = reference_edit("/Game/Test.Target");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
          UASSET_OK);
    uasset_property_snapshot_release(snapshot);
    snapshot = NULL;
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    if (snapshot != NULL) {
        edit = reference_edit(NULL);
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_HARD_IMPORT, &edit,
                                                  &error) == UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    uasset_write_options write_options;
    uasset_write_options_init(&write_options);
    write_options.allow_opaque_export_relocation = 1U;
    CHECK(uasset_package_write_file(package, "consumer_reference.uasset", &write_options, &error) ==
          UASSET_OK);
    uasset_package_release(package);

    uasset_open_options open_options;
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 0U;
    uasset_package* reopened =
        uasset_package_open_file("consumer_reference.uasset", &open_options, &error);
    CHECK(reopened != NULL);
    if (reopened != NULL) {
        CHECK(uasset_package_validate(reopened, 0U, &error) == UASSET_OK);
        uasset_property_snapshot* reopened_snapshot = NULL;
        CHECK(uasset_package_read_properties(reopened, 0U, &reopened_snapshot, &error) ==
              UASSET_OK);
        if (reopened_snapshot != NULL) {
            char text[128] = {0};
            CHECK(read_reference_text(reopened, reopened_snapshot, P_WEAK_NULL, text,
                                      sizeof(text)) != 0);
            CHECK(strcmp(text, "/Game/Test.Target") == 0);
            CHECK(read_reference_text(reopened, reopened_snapshot, P_HARD_IMPORT, text,
                                      sizeof(text)) != 0);
            CHECK(strcmp(text, "") == 0);
            uasset_property_snapshot_release(reopened_snapshot);
        }
        uasset_package_release(reopened);
    }
    (void)remove("consumer_reference.uasset");
}

int main(void) {
    const char* project = uasset_project_name();
    const char* version = uasset_version_string();
    const char* status = uasset_status_name(UASSET_OK);
    if (project == NULL || strcmp(project, "libuasset") != 0 || version == NULL ||
        version[0] == '\0' || status == NULL || strcmp(status, "ok") != 0) {
        fprintf(stderr, "invalid library identity\n");
        return 1;
    }

    uasset_error error;
    uasset_error_clear(&error);
    uasset_package* empty = uasset_package_create(&error);
    if (empty == NULL) {
        fprintf(stderr, "package create failed: %s\n", error.message);
        return 1;
    }
    uasset_package_release(empty);

    uint8_t* bytes = NULL;
    size_t size = 0U;
    size_t script_end = 0U;
    uint8_t opaque[4] = {0};
    uasset_test_build_c_abi_acceptance_package(0, &bytes, &size, &script_end, opaque);
    CHECK(bytes != NULL && size > 0U && script_end > 0U);
    if (bytes == NULL) {
        fprintf(stderr, "synthetic fixture build failed\n");
        return 1;
    }

    uasset_package* package = open_fixture(bytes, size);
    if (package != NULL) {
        check_discovery(package);
        check_dependencies(package);
        uasset_package_release(package);
    }
    check_object_ownership();
    check_property_edit(bytes, size);
    check_save_reopen(bytes, size);
    uasset_buffer_release(bytes);

    uint8_t* reference_bytes = NULL;
    size_t reference_size = 0U;
    uasset_test_build_c_abi_reference_edit_package(0, &reference_bytes, &reference_size);
    CHECK(reference_bytes != NULL && reference_size > 0U);
    if (reference_bytes != NULL) {
        check_reference_edits(reference_bytes, reference_size);
        check_reference_save_reopen(reference_bytes, reference_size);
        uasset_buffer_release(reference_bytes);
    }

    if (GFailures != 0U) {
        fprintf(stderr, "%u installed consumer check(s) failed\n", GFailures);
        return 1;
    }
    return 0;
}
