// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/api/c_abi_acceptance_fixture.h"

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static unsigned GFailures;

/* Public-header property ordinals in the reference fixture. */
enum {
    P_HARD_NULL = 0,
    P_WEAK_NULL = 1,
    P_LAZY_NULL = 2,
    P_CLASS_NULL = 3,
    P_INTERFACE_NULL = 4,
    P_HARD_IMPORT = 5,
    P_COUNT
};

static uasset_package* open_bytes(const uint8_t* bytes, size_t size) {
    uasset_open_options options = {0};
    uasset_error error = {0};
    uasset_open_options_init(&options);
    options.verify_saved_hash = 0U;
    uasset_package* package = uasset_package_open_memory(bytes, size, &options, &error);
    if (package == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    return package;
}

static uasset_property_edit reference_edit(const char* path) {
    uasset_property_edit edit = {0};
    edit.struct_size = sizeof(edit);
    edit.kind = UASSET_PROPERTY_EDIT_REFERENCE;
    edit.text = path;
    return edit;
}

static uint8_t reference_path(uasset_package* package, uasset_property_snapshot* snapshot,
                              uint32_t ordinal, char* out, size_t capacity) {
    uasset_error error = {0};
    uasset_value_tree* tree = NULL;
    *out = '\0';
    if (uasset_property_snapshot_decode(package, snapshot, ordinal, &tree, &error) != UASSET_OK ||
        tree == NULL) {
        uasset_value_tree_release(tree);
        return 0U;
    }
    uasset_string text = {0};
    const uasset_status status =
        uasset_value_tree_get_text(tree, 0U, UASSET_VALUE_TEXT_REFERENCE, &text, &error);
    const uint8_t matched = status == UASSET_OK && text.length < capacity ? 1U : 0U;
    if (matched) {
        memcpy(out, text.data, text.length);
        out[text.length] = '\0';
    }
    uasset_string_release(&text);
    uasset_value_tree_release(tree);
    return matched;
}

static void check_reference_text(uasset_package* package, uasset_property_snapshot* snapshot,
                                 uint32_t ordinal, const char* expected) {
    char text[128] = {0};
    CHECK(reference_path(package, snapshot, ordinal, text, sizeof(text)) != 0U);
    CHECK(strcmp(text, expected) == 0);
}

static uasset_property_snapshot* fresh_properties(uasset_package* package) {
    uasset_property_snapshot* snapshot = NULL;
    uasset_error error = {0};
    CHECK(uasset_package_read_properties(package, 0U, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != NULL && uasset_property_snapshot_count(snapshot) == P_COUNT);
    return snapshot;
}

static void check_saved_bytes(uasset_package* reopened) {
    uasset_property_snapshot* snapshot = fresh_properties(reopened);
    if (snapshot != NULL) {
        check_reference_text(reopened, snapshot, P_HARD_IMPORT, "");
        check_reference_text(reopened, snapshot, P_WEAK_NULL, "/Game/Test.Target");
        check_reference_text(reopened, snapshot, P_LAZY_NULL, "");
        check_reference_text(reopened, snapshot, P_CLASS_NULL, "/Script/CoreUObject.Object");
        check_reference_text(reopened, snapshot, P_INTERFACE_NULL, "");
        check_reference_text(reopened, snapshot, P_HARD_NULL, "/Game/Test.Target");
        uasset_property_snapshot_release(snapshot);
    }
}

static void run_reference_workflow(int swapped) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    uasset_test_build_c_abi_reference_edit_package(swapped, &bytes, &size);
    CHECK(bytes != NULL && size > 0U);
    if (bytes == NULL || size == 0U) {
        uasset_buffer_release(bytes);
        return;
    }
    uasset_package* package = open_bytes(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        uasset_buffer_release(bytes);
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = fresh_properties(package);
    if (snapshot == NULL) {
        uasset_package_release(package);
        uasset_buffer_release(bytes);
        return;
    }

    /* A snapshot from another package handle is refused before any mutation. */
    uasset_package* other = open_bytes(bytes, size);
    CHECK(other != NULL);
    if (other != NULL) {
        uasset_property_edit foreign = reference_edit("/Game/Test.Target");
        CHECK(uasset_property_snapshot_apply_edit(other, snapshot, P_WEAK_NULL, &foreign, &error) ==
              UASSET_ERROR_PRESERVATION);
        uasset_package_release(other);
    }

    /* Empty, absent and ambiguous paths are refused without changing bytes. */
    uasset_property_edit edit = reference_edit("");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    edit = reference_edit("/Game/Test.Missing");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    edit = reference_edit("/Game/Test.Asset");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    /* The package's own path encodes the null reference index. */
    edit = reference_edit("/Game/Test");
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
          UASSET_OK);
    uasset_property_snapshot_release(snapshot);
    snapshot = fresh_properties(package);
    if (snapshot == NULL) {
        uasset_package_release(package);
        uasset_buffer_release(bytes);
        return;
    }
    check_reference_text(package, snapshot, P_WEAK_NULL, "");

    /* A non-reference edit kind is refused for a reference tag. */
    uasset_property_edit numeric = {0};
    numeric.struct_size = sizeof(numeric);
    numeric.kind = UASSET_PROPERTY_EDIT_INT64;
    numeric.integer = 7;
    CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &numeric, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_property_snapshot_release(snapshot);

    /* Weak, class and interface tags accept resolved import and export paths. */
    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        edit = reference_edit("/game/test.target");
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
              UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }

    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        edit = reference_edit("/Script/CoreUObject.Object");
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_CLASS_NULL, &edit, &error) ==
              UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }

    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        /* NULL clears an interface reference reference that was already null. */
        edit = reference_edit(NULL);
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_INTERFACE_NULL, &edit,
                                                  &error) == UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }

    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        /* NULL clears a non-null object reference. */
        edit = reference_edit(NULL);
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_HARD_IMPORT, &edit,
                                                  &error) == UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }

    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        /* NULL is an idempotent null value for a lazy reference. */
        edit = reference_edit(NULL);
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_LAZY_NULL, &edit, &error) ==
              UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }

    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        /* A lazy retarget to a local target is refused until GUID proof exists. */
        edit = reference_edit("/Game/Test.Target");
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_LAZY_NULL, &edit, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        check_reference_text(package, snapshot, P_LAZY_NULL, "");
        uasset_property_snapshot_release(snapshot);
    }

    snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        /* struct_size 0 is accepted; the null reference resolves to one export. */
        edit = reference_edit("/Game/Test.Target");
        edit.struct_size = 0U;
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_HARD_NULL, &edit, &error) ==
              UASSET_OK);
        uasset_property_snapshot_release(snapshot);
    }

    check_saved_bytes(package);
    uasset_package_validate(package, 0U, &error);
    uint8_t* wire = NULL;
    size_t wire_size = 0U;
    CHECK(uasset_package_write_memory(package, NULL, &wire, &wire_size, &error) == UASSET_OK);
    CHECK(wire != NULL && wire_size > 0U);
    uasset_package_release(package);
    if (wire == NULL || wire_size == 0U) {
        uasset_buffer_release(wire);
        uasset_buffer_release(bytes);
        return;
    }
    uasset_package* reopened = open_bytes(wire, wire_size);
    uasset_buffer_release(wire);
    CHECK(reopened != NULL);
    if (reopened != NULL) {
        check_saved_bytes(reopened);
        uasset_package_release(reopened);
    }
    uasset_buffer_release(bytes);
}

/* A successful edit stales every ordinal of the originating snapshot. */
static void run_stale_snapshot_check(int swapped) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    uasset_test_build_c_abi_reference_edit_package(swapped, &bytes, &size);
    CHECK(bytes != NULL);
    if (bytes == NULL) {
        return;
    }
    uasset_package* package = open_bytes(bytes, size);
    uasset_buffer_release(bytes);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_error error = {0};
    uasset_property_snapshot* snapshot = fresh_properties(package);
    if (snapshot != NULL) {
        uasset_property_edit edit = reference_edit("/Game/Test.Target");
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
              UASSET_OK);
        /* Same ordinal after success. */
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_WEAK_NULL, &edit, &error) ==
              UASSET_ERROR_PRESERVATION);
        /* Any other ordinal of the stale snapshot. */
        edit = reference_edit(NULL);
        CHECK(uasset_property_snapshot_apply_edit(package, snapshot, P_CLASS_NULL, &edit, &error) ==
              UASSET_ERROR_PRESERVATION);
        uasset_property_snapshot_release(snapshot);
    }
    uasset_package_release(package);
}

int main(void) {
    run_reference_workflow(0);
    run_reference_workflow(1);
    run_stale_snapshot_check(0);
    run_stale_snapshot_check(1);
    if (GFailures != 0) {
        fprintf(stderr, "%u simple reference edit check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_reference_edit\n");
    return 0;
}
