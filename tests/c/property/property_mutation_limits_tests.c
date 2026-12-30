// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_mutation.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/property/property_mutation_fixture.h"

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static pm_wire build_count_stream(int swapped) {
    pm_wire stream;
    pm_wire value;
    memset(&stream, 0, sizeof(stream));
    memset(&value, 0, sizeof(value));
    const pm_type int_nodes[] = {{PM_N_INT_PROPERTY, 0U}};
    pm_i32(&value, 5, swapped);
    pm_tag(&stream, PM_N_COUNT, int_nodes, 1U, 0U, 0, NULL, value.bytes, value.pos, swapped);
    pm_terminator(&stream, swapped);
    return stream;
}

static void test_path_depth_and_segment_validation(void) {
    const pm_wire stream = build_count_stream(0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint8_t before[32768];
    size_t before_size = 0U;
    CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));

    uasset_property_path_segment path[65];
    for (size_t index = 0U; index < 65U; ++index) {
        path[index] = pm_field_segment("Count");
    }
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER);
    value.signed_integer = 9;
    uasset_property_mutation mutation =
        pm_mutation(path, 65U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_property_path_segment mismatch[2] = {pm_field_segment("Outer"),
                                                pm_field_segment("Count")};
    mismatch[1].struct_size = (uint32_t)(sizeof(mismatch[1]) + 8U);
    mutation.path = mismatch;
    mutation.path_count = 2U;
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_property_path_segment reserved[1] = {pm_field_segment("Count")};
    reserved[0].reserved[1] = 1U;
    mutation.path = reserved;
    mutation.path_count = 1U;
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_property_path_segment guid_flag[1] = {pm_field_segment("Count")};
    guid_flag[0].has_property_guid = 2U;
    mutation.path = guid_flag;
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uint8_t after[32768];
    size_t after_size = 0U;
    CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
    uasset_package_release(package);
}

static void test_raw_bytes_size_bound(void) {
    const pm_wire stream = build_count_stream(0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uint8_t before[32768];
    size_t before_size = 0U;
    CHECK(pm_copy_payload(package, 0U, before, sizeof(before), &before_size));

    const uasset_property_path_segment path[] = {pm_field_segment("Count")};
    const uint8_t byte = 0x5AU;
    uasset_property_mutation_value value = pm_value(UASSET_PROPERTY_MUTATION_VALUE_RAW_BYTES);
    value.bytes = &byte;
    value.bytes_size = SIZE_MAX;
    uasset_property_mutation mutation =
        pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &value);
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uint8_t after[32768];
    size_t after_size = 0U;
    CHECK(pm_copy_payload(package, 0U, after, sizeof(after), &after_size));
    CHECK(after_size == before_size && memcmp(after, before, before_size) == 0);
    uasset_package_release(package);
}

static void test_value_nesting_depth_limit(void) {
    const pm_wire stream = build_count_stream(0);
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* package = pm_make_package(&stream, &error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_property_mutation_value chain[66];
    memset(chain, 0, sizeof(chain));
    for (size_t index = 0U; index < 66U; ++index) {
        chain[index].struct_size = (uint32_t)sizeof(chain[index]);
        chain[index].kind = UASSET_PROPERTY_MUTATION_VALUE_BOOLEAN;
        chain[index].boolean = 1U;
        if (index + 1U < 66U) {
            chain[index].map_key = &chain[index + 1U];
        }
    }
    const uasset_property_path_segment path[] = {pm_field_segment("Count")};
    uasset_property_mutation mutation =
        pm_mutation(path, 1U, UASSET_PROPERTY_MUTATION_REPLACE, &chain[0]);
    memset(&error, 0, sizeof(error));
    CHECK(uasset_package_apply_property_mutation(package, 0U, &mutation, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

int main(void) {
    test_path_depth_and_segment_validation();
    test_raw_bytes_size_bound();
    test_value_nesting_depth_limit();
    if (GFailures != 0) {
        fprintf(stderr, "%d property mutation limit check(s) failed\n", GFailures);
        return 1;
    }
    printf("[PASS] integration.c.property.property_mutation_limits\n");
    return 0;
}
