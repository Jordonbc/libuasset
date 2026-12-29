// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/alignment_inspection.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <libuasset/advanced/package/offset_table.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "support/schema/class_import_fixture.h"

enum {
    PAYLOAD_BYTES = 3,
    EXTRA_ALIGNMENT_BYTES = 3,
    TABLE_ENTRY_BYTES = 16,
    PRIMARY_TABLE_SLOTS = 17,
    EXPECTED_PRIMARY_BLOCK_BYTES = TABLE_ENTRY_BYTES * PRIMARY_TABLE_SLOTS,
    ALIGNMENT_BYTES = 4
};

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

static int find_span(const uasset_package* package, uint32_t kind, uint32_t item_index,
                     uasset_alignment_span_info* out) {
    const uint32_t count = uasset_package_alignment_span_count(package);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_alignment_span_info span;
        memset(&span, 0, sizeof(span));
        if (uasset_package_get_alignment_span(package, index, &span, NULL) != UASSET_OK) {
            return 0;
        }
        if (span.kind == kind && span.item_index == item_index) {
            if (out != NULL) {
                *out = span;
            }
            return 1;
        }
    }
    return 0;
}

static void test_loaded_layout_report(void) {
    uasset_error error;
    memset(&error, 0, sizeof(error));
    uasset_package* source = uasset_package_create(&error);
    CHECK(source != NULL);
    if (source == NULL) {
        return;
    }
    uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(source, "Asset", &name_index, &error) == UASSET_OK);
    int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(source, &class_index, &error) == UASSET_OK);
    uasset_export_info entry;
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = (int32_t)name_index;
    entry.first_export_dependency = -1;
    uint32_t export_index = 0U;
    const uint8_t payload[PAYLOAD_BYTES] = {0x01U, 0x02U, 0x03U};
    CHECK(uasset_package_add_export(source, &entry, payload, PAYLOAD_BYTES, &export_index,
                                    &error) == UASSET_OK);
    CHECK(uasset_package_set_primary_offset_table(source, 1U, &error) == UASSET_OK);
    uint8_t* bytes = NULL;
    size_t byte_size = 0U;
    CHECK(uasset_package_write_memory(source, NULL, &bytes, &byte_size, &error) == UASSET_OK);
    uasset_package_release(source);
    if (bytes == NULL) {
        return;
    }
    uasset_package* package = uasset_package_open_memory(bytes, byte_size, NULL, &error);
    uasset_buffer_release(bytes);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    uasset_alignment_report_info report;
    memset(&report, 0, sizeof(report));
    CHECK(uasset_package_get_alignment_report(package, &report, &error) == UASSET_OK);
    CHECK(report.struct_size == sizeof(report));
    CHECK(report.applicable == 1U && report.alignment_checks_passed == 1U);
    CHECK(report.offset_table_present == 1U && report.offset_table_block_count == 1U);
    CHECK(report.alignment_padding_count <= 1U);
    CHECK(report.file_size == (uint64_t)byte_size);
    CHECK(report.offset_table_offset % ALIGNMENT_BYTES == 0U);
    CHECK(report.offset_table_end_offset ==
          report.offset_table_offset + EXPECTED_PRIMARY_BLOCK_BYTES);
    CHECK(report.span_count == uasset_package_alignment_span_count(package));

    uasset_alignment_span_info summary;
    memset(&summary, 0, sizeof(summary));
    CHECK(find_span(package, UASSET_ALIGNMENT_SPAN_SUMMARY, 0U, &summary));
    CHECK(summary.offset == 0U && summary.size == report.summary_end_offset);
    CHECK(summary.requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE && summary.aligned == 1U);

    uasset_alignment_span_info primary;
    memset(&primary, 0, sizeof(primary));
    CHECK(find_span(package, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY, 0U, &primary));
    CHECK(primary.offset == report.offset_table_offset);
    CHECK(primary.size == EXPECTED_PRIMARY_BLOCK_BYTES);
    CHECK(primary.requirement == UASSET_ALIGNMENT_REQUIREMENT_4_BYTE && primary.aligned == 1U);

    if (report.alignment_padding_count == 1U) {
        uasset_alignment_span_info padding;
        memset(&padding, 0, sizeof(padding));
        CHECK(find_span(package, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING, 0U, &padding));
        CHECK(padding.offset == report.summary_end_offset);
        CHECK(padding.offset + padding.size == report.offset_table_offset);
        CHECK(padding.size <= EXTRA_ALIGNMENT_BYTES &&
              padding.requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE);
    }

    uasset_export_info export_info;
    memset(&export_info, 0, sizeof(export_info));
    CHECK(uasset_package_get_export(package, export_index, &export_info, &error) == UASSET_OK);
    uasset_alignment_span_info export_span;
    memset(&export_span, 0, sizeof(export_span));
    CHECK(find_span(package, UASSET_ALIGNMENT_SPAN_EXPORT_PAYLOAD, export_index, &export_span));
    CHECK(export_span.offset == (uint64_t)export_info.serial_offset);
    CHECK(export_span.size == (uint64_t)export_info.serial_size);
    CHECK(export_span.requirement == UASSET_ALIGNMENT_REQUIREMENT_NONE &&
          export_span.aligned == 1U);

    CHECK(uasset_package_validate_alignment(package, &error) == UASSET_OK);
    CHECK(uasset_package_alignment_span_count(NULL) == 0U);
    CHECK(uasset_package_get_alignment_span(NULL, 0U, &summary, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_alignment_span(package, report.span_count, &summary, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_alignment_report(NULL, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_alignment(NULL, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

static void test_programmatic_package_not_applicable(void) {
    uasset_package* package = uasset_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    uasset_alignment_report_info report;
    memset(&report, 0, sizeof(report));
    CHECK(uasset_package_get_alignment_report(package, &report, NULL) == UASSET_OK);
    CHECK(report.struct_size == sizeof(report));
    CHECK(report.applicable == 0U && report.alignment_checks_passed == 0U);
    CHECK(report.offset_table_present == 0U && report.span_count == 0U);
    CHECK(uasset_package_alignment_span_count(package) == 0U);
    CHECK(uasset_package_validate_alignment(package, NULL) == UASSET_OK);
    uasset_package_release(package);
}

int main(void) {
    test_loaded_layout_report();
    test_programmatic_package_not_applicable();
    if (GFailures == 0) {
        printf("[PASS] integration.c.alignment_inspection\n");
        return 0;
    }
    fprintf(stderr, "%d alignment inspection check(s) failed\n", GFailures);
    return 1;
}
