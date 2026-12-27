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

static uasset_package* open_fixture(const uint8_t* bytes, size_t size) {
    uasset_error error = {0};
    uasset_package* package = uasset_package_open_memory(bytes, size, NULL, &error);
    if (package == NULL) {
        fprintf(stderr, "fixture open failed: %s\n", error.message);
    }
    return package;
}

static int string_equals(const uasset_string* value, const char* expected) {
    const size_t expected_length = strlen(expected);
    return value->data != NULL && value->length == expected_length &&
           memcmp(value->data, expected, expected_length) == 0;
}

static void test_export_paths(uasset_package* package) {
    uasset_string path = {0};
    uasset_error error = {0};

    CHECK(uasset_package_get_export_path(package, 0U, &path, &error) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/Test.Asset"));
    uasset_string_release(&path);
    memset(&path, 0, sizeof(path));

    CHECK(uasset_package_get_export_path(package, 1U, &path, &error) == UASSET_OK);
    CHECK(string_equals(&path, "/Game/Test.Extra"));
    uasset_string_release(&path);

    uint8_t found = 0U;
    uint32_t export_index = UINT32_MAX;
    CHECK(uasset_package_find_export_by_path(package, "/Game/Test.Asset", &found, &export_index,
                                             &error) == UASSET_OK);
    CHECK(found == 1U && export_index == 0U);

    found = 0U;
    export_index = UINT32_MAX;
    CHECK(uasset_package_find_export_by_path(package, "/game/test.extra", &found, &export_index,
                                             &error) == UASSET_OK);
    CHECK(found == 1U && export_index == 1U);

    /* Duplicate canonical paths resolve to the first matching export. */
    found = 0U;
    export_index = UINT32_MAX;
    CHECK(uasset_package_find_export_by_path(package, "/GAME/TEST.ASSET", &found, &export_index,
                                             &error) == UASSET_OK);
    CHECK(found == 1U && export_index == 0U);

    found = 1U;
    export_index = 0xDEADBEEFU;
    CHECK(uasset_package_find_export_by_path(package, "/Game/Test.Missing", &found, &export_index,
                                             &error) == UASSET_OK);
    CHECK(found == 0U && export_index == 0xDEADBEEFU);
}

static void test_invalid_arguments(uasset_package* package) {
    char sentinel_char = 'S';
    uasset_string sentinel = {&sentinel_char, 91U};
    uasset_error error = {0};

    CHECK(uasset_package_get_export_path(package, 3U, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel.data == &sentinel_char && sentinel.length == 91U);
    CHECK(uasset_package_get_export_path(NULL, 0U, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel.data == &sentinel_char && sentinel.length == 91U);
    CHECK(uasset_package_get_export_path(package, 0U, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uint8_t found = 1U;
    uint32_t export_index = 0xCAFEBABEU;
    CHECK(uasset_package_find_export_by_path(package, "/Game/Test.Asset", &found, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(found == 1U && export_index == 0xCAFEBABEU);
    CHECK(uasset_package_find_export_by_path(package, "/Game/Test.Asset", NULL, &export_index,
                                             &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(found == 1U && export_index == 0xCAFEBABEU);
    CHECK(uasset_package_find_export_by_path(package, NULL, &found, &export_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(found == 1U && export_index == 0xCAFEBABEU);
    CHECK(uasset_package_find_export_by_path(NULL, "/Game/Test.Asset", &found, &export_index,
                                             &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(found == 1U && export_index == 0xCAFEBABEU);
}

static void test_write_reopen(const uint8_t* bytes, size_t size) {
    uasset_package* package = open_fixture(bytes, size);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    uint8_t* wire = NULL;
    size_t wire_size = 0U;
    uasset_error error = {0};
    CHECK(uasset_package_write_memory(package, NULL, &wire, &wire_size, &error) == UASSET_OK);
    CHECK(wire != NULL && wire_size > 0U);
    uasset_package_release(package);
    if (wire == NULL || wire_size == 0U) {
        uasset_buffer_release(wire);
        return;
    }

    uasset_package* reopened = open_fixture(wire, wire_size);
    uasset_buffer_release(wire);
    CHECK(reopened != NULL);
    if (reopened == NULL) {
        return;
    }
    test_export_paths(reopened);
    test_invalid_arguments(reopened);
    uasset_package_release(reopened);
}

int main(void) {
    uint8_t* bytes = NULL;
    size_t size = 0U;
    size_t script_end = 0U;
    uint8_t opaque[4] = {0};

    uasset_test_build_c_abi_acceptance_package(0, &bytes, &size, &script_end, opaque);
    CHECK(bytes != NULL && size > 0U && script_end > 0U);

    uasset_package* package = open_fixture(bytes, size);
    CHECK(package != NULL);
    if (package != NULL) {
        test_export_paths(package);
        test_invalid_arguments(package);
        uasset_package_release(package);
    }

    test_write_reopen(bytes, size);
    uasset_buffer_release(bytes);
    if (GFailures != 0) {
        fprintf(stderr, "%u simple export path check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.package.simple_export_path\n");
    return 0;
}
