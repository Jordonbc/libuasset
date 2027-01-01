// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/comparison.h>
#include <libuasset/advanced/package/merge.h>
#include <libuasset/advanced/package/round_trip.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

static void check(int condition, const char* expression, int line) {
    if (!condition) {
        fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++g_failures;
    }
}
#define CHECK(expression) check((expression) ? 1 : 0, #expression, __LINE__)

static uint8_t* write_with_level(uasset_package* package, uasset_preservation_level* level,
                                 size_t* size) {
    uint8_t* data = NULL;
    uasset_error error;
    CHECK(uasset_package_write_memory_with_level(package, NULL, level, &data, size, &error) ==
          UASSET_OK);
    return data;
}

int main(void) {
    uasset_error error;
    uasset_package* base = uasset_package_create(NULL);
    CHECK(base != NULL);
    uasset_package* ours = uasset_package_create(NULL);
    CHECK(ours != NULL);
    uasset_package* theirs = uasset_package_create(NULL);
    CHECK(theirs != NULL);
    if (base == NULL || ours == NULL || theirs == NULL) {
        return 1;
    }

    uasset_preservation_level level = UASSET_PRESERVATION_BYTE_IDENTICAL;
    size_t base_size = 0U;
    uint8_t* base_data = write_with_level(base, &level, &base_size);
    CHECK(base_data != NULL && base_size > 0U);
    CHECK(level == UASSET_PRESERVATION_SEMANTIC);
    if (base_data == NULL) {
        return 1;
    }

    uasset_package* reopened = uasset_package_open_memory(base_data, base_size, NULL, &error);
    CHECK(reopened != NULL);

    uasset_package_comparison_report* report = NULL;
    CHECK(uasset_package_compare(base, reopened, UASSET_COMPARISON_CONTENT, &report, &error) ==
          UASSET_OK);
    CHECK(report != NULL);
    if (report != NULL) {
        uasset_comparison_summary summary;
        memset(&summary, 0, sizeof(summary));
        CHECK(uasset_package_comparison_get_summary(report, &summary, &error) == UASSET_OK);
        CHECK(summary.struct_size == sizeof(summary));
        CHECK(summary.profile == UASSET_COMPARISON_CONTENT);
        CHECK(summary.byte_identical == 1U);
        CHECK(summary.semantic_equal == 1U);
        CHECK(summary.difference_count == 0U);
        uasset_comparison_difference diff;
        CHECK(uasset_package_comparison_get_difference(report, 0U, &diff, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_comparison_report_release(report);
    }
    CHECK(uasset_package_compare(NULL, reopened, UASSET_COMPARISON_CONTENT, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_compare(base, reopened, (uasset_comparison_profile)99U, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_package_set_package_flags(ours, 0x1U, &error) == UASSET_OK);
    uasset_package_comparison_report* flags_report = NULL;
    CHECK(uasset_package_compare(base, ours, UASSET_COMPARISON_CONTENT, &flags_report, &error) ==
          UASSET_OK);
    if (flags_report != NULL) {
        uasset_comparison_summary summary;
        CHECK(uasset_package_comparison_get_summary(flags_report, &summary, &error) == UASSET_OK);
        CHECK(summary.semantic_equal == 1U);
        uasset_package_comparison_report_release(flags_report);
    }

    uasset_package_merge_report* merge_report = NULL;
    CHECK(uasset_package_merge(base, base, theirs, &merge_report, &error) == UASSET_OK);
    CHECK(merge_report != NULL);
    if (merge_report != NULL) {
        uint8_t* out_data = NULL;
        size_t out_size = 0U;
        CHECK(uasset_package_merge_report_get_output(merge_report, &out_data, &out_size, &error) ==
              UASSET_OK);
        CHECK(out_data != NULL && out_size == base_size);
        CHECK(uasset_package_merge_report_conflict_count(merge_report) == 0U);
        uasset_buffer_release(out_data);
        uasset_package_merge_report_release(merge_report);
    }
    CHECK(uasset_package_merge(NULL, base, theirs, &merge_report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package_comparison_report_release(NULL);
    uasset_package_merge_report_release(NULL);
    uasset_buffer_release(base_data);
    uasset_package_release(reopened);
    uasset_package_release(base);
    uasset_package_release(ours);
    uasset_package_release(theirs);
    if (g_failures == 0) {
        printf("[PASS] integration.c.package.spec25_comparison\n");
        return 0;
    }
    printf("%d C package comparison check(s) failed\n", g_failures);
    return 1;
}
