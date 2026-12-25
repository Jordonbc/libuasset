#include <libuasset/advanced/package/alignment_inspection.h>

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

static int find_span(const lu_package* package, uint32_t kind, uint32_t item_index,
                     lu_alignment_span_info* out) {
    const uint32_t count = lu_package_alignment_span_count(package);
    for (uint32_t index = 0U; index < count; ++index) {
        lu_alignment_span_info span;
        memset(&span, 0, sizeof(span));
        if (lu_package_get_alignment_span(package, index, &span, NULL) != LU_OK) {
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
    lu_error error;
    memset(&error, 0, sizeof(error));
    lu_package* source = lu_package_create(&error);
    CHECK(source != NULL);
    if (source == NULL) {
        return;
    }
    uint32_t name_index = 0U;
    CHECK(lu_package_add_name(source, "Asset", &name_index, &error) == LU_OK);
    int32_t class_index = 0;
    CHECK(lu_test_add_object_class_import(source, &class_index, &error) == LU_OK);
    lu_export_info entry;
    memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = (int32_t)name_index;
    entry.first_export_dependency = -1;
    uint32_t export_index = 0U;
    const uint8_t payload[PAYLOAD_BYTES] = {0x01U, 0x02U, 0x03U};
    CHECK(lu_package_add_export(source, &entry, payload, PAYLOAD_BYTES, &export_index, &error) ==
          LU_OK);
    CHECK(lu_package_set_primary_offset_table(source, 1U, &error) == LU_OK);
    uint8_t* bytes = NULL;
    size_t byte_size = 0U;
    CHECK(lu_package_write_memory(source, NULL, &bytes, &byte_size, &error) == LU_OK);
    lu_package_release(source);
    if (bytes == NULL) {
        return;
    }
    lu_package* package = lu_package_open_memory(bytes, byte_size, NULL, &error);
    lu_buffer_release(bytes);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    lu_alignment_report_info report;
    memset(&report, 0, sizeof(report));
    CHECK(lu_package_get_alignment_report(package, &report, &error) == LU_OK);
    CHECK(report.struct_size == sizeof(report));
    CHECK(report.applicable == 1U && report.alignment_checks_passed == 1U);
    CHECK(report.offset_table_present == 1U && report.offset_table_block_count == 1U);
    CHECK(report.alignment_padding_count <= 1U);
    CHECK(report.file_size == (uint64_t)byte_size);
    CHECK(report.offset_table_offset % ALIGNMENT_BYTES == 0U);
    CHECK(report.offset_table_end_offset ==
          report.offset_table_offset + EXPECTED_PRIMARY_BLOCK_BYTES);
    CHECK(report.span_count == lu_package_alignment_span_count(package));

    lu_alignment_span_info summary;
    CHECK(find_span(package, LU_ALIGNMENT_SPAN_SUMMARY, 0U, &summary));
    CHECK(summary.offset == 0U && summary.size == report.summary_end_offset);
    CHECK(summary.requirement == LU_ALIGNMENT_REQUIREMENT_NONE && summary.aligned == 1U);

    lu_alignment_span_info primary;
    CHECK(find_span(package, LU_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY, 0U, &primary));
    CHECK(primary.offset == report.offset_table_offset);
    CHECK(primary.size == EXPECTED_PRIMARY_BLOCK_BYTES);
    CHECK(primary.requirement == LU_ALIGNMENT_REQUIREMENT_4_BYTE && primary.aligned == 1U);

    if (report.alignment_padding_count == 1U) {
        lu_alignment_span_info padding;
        CHECK(find_span(package, LU_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING, 0U, &padding));
        CHECK(padding.offset == report.summary_end_offset);
        CHECK(padding.offset + padding.size == report.offset_table_offset);
        CHECK(padding.size <= EXTRA_ALIGNMENT_BYTES &&
              padding.requirement == LU_ALIGNMENT_REQUIREMENT_NONE);
    }

    lu_export_info export_info;
    memset(&export_info, 0, sizeof(export_info));
    CHECK(lu_package_get_export(package, export_index, &export_info, &error) == LU_OK);
    lu_alignment_span_info export_span;
    CHECK(find_span(package, LU_ALIGNMENT_SPAN_EXPORT_PAYLOAD, export_index, &export_span));
    CHECK(export_span.offset == (uint64_t)export_info.serial_offset);
    CHECK(export_span.size == (uint64_t)export_info.serial_size);
    CHECK(export_span.requirement == LU_ALIGNMENT_REQUIREMENT_NONE && export_span.aligned == 1U);

    CHECK(lu_package_validate_alignment(package, &error) == LU_OK);
    CHECK(lu_package_alignment_span_count(NULL) == 0U);
    CHECK(lu_package_get_alignment_span(NULL, 0U, &summary, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_alignment_span(package, report.span_count, &summary, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_alignment_report(NULL, &report, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_validate_alignment(NULL, &error) == LU_ERROR_INVALID_ARGUMENT);
    lu_package_release(package);
}

static void test_programmatic_package_not_applicable(void) {
    lu_package* package = lu_package_create(NULL);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }
    lu_alignment_report_info report;
    memset(&report, 0, sizeof(report));
    CHECK(lu_package_get_alignment_report(package, &report, NULL) == LU_OK);
    CHECK(report.struct_size == sizeof(report));
    CHECK(report.applicable == 0U && report.alignment_checks_passed == 0U);
    CHECK(report.offset_table_present == 0U && report.span_count == 0U);
    CHECK(lu_package_alignment_span_count(package) == 0U);
    CHECK(lu_package_validate_alignment(package, NULL) == LU_OK);
    lu_package_release(package);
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
