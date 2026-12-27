// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/limits.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

#define REQUIRE_OK(expression)                                                                     \
    do {                                                                                           \
        uasset_status status_ = (expression);                                                      \
        CHECK(status_ == UASSET_OK);                                                               \
    } while (0)

static const uasset_custom_version_key GSyntheticCustomVersionKey = {0x11223344U, 0x55667788U,
                                                                     0x99AABBCCU, 0xDDEEFF01U};
static const int32_t GSyntheticCustomVersionValue = 7;
static const uint32_t GUnsupportedInspectionFlag = 0x10000U;

static void patch_i32(uint8_t* data, size_t offset, int32_t value) {
    const uint32_t raw = (uint32_t)value;
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        data[offset + shift / 8U] = (uint8_t)((raw >> shift) & 0xFFU);
    }
}

static void patch_u32(uint8_t* data, size_t offset, uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        data[offset + shift / 8U] = (uint8_t)((value >> shift) & 0xFFU);
    }
}

static int contains(const char* text, const char* needle) {
    return text != NULL && strstr(text, needle) != NULL;
}

static int find_section(uasset_package* package, const char* wanted, uasset_section_info* out) {
    const uint32_t count = uasset_package_section_count(package);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_string name = {0};
        uasset_section_info info;
        uasset_error error;
        memset(&info, 0, sizeof(info));
        if (uasset_package_get_section(package, index, &name, &info, &error) != UASSET_OK) {
            return 0;
        }
        const int match = name.data != NULL && strcmp(name.data, wanted) == 0;
        uasset_string_release(&name);
        if (match) {
            *out = info;
            return 1;
        }
    }
    return 0;
}

typedef struct fixture_info {
    uint8_t* bytes;
    size_t size;
    uasset_section_info import_table;
    uasset_section_info export_table;
    uasset_section_info depends_map;
} fixture_info;

static int build_fixture(fixture_info* out) {
    uasset_error error;
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != NULL);
    REQUIRE_OK(uasset_package_declare_custom_version(package, GSyntheticCustomVersionKey,
                                                     GSyntheticCustomVersionValue, &error));
    static const char* names[] = {"/Script/CoreUObject", "Class", "Object", "FixtureAsset"};
    uint32_t indexes[4] = {0};
    for (uint32_t index = 0U; index < 4U; ++index) {
        REQUIRE_OK(uasset_package_add_name(package, names[index], &indexes[index], &error));
    }
    CHECK(indexes[0] == 1U && indexes[3] == 4U);

    uasset_import_info import_info;
    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)indexes[0];
    import_info.class_name.index = (int32_t)indexes[1];
    import_info.outer_index = 0;
    import_info.object_name.index = (int32_t)indexes[0];
    uint32_t import_index = 0U;
    REQUIRE_OK(uasset_package_add_import(package, &import_info, &import_index, &error));
    CHECK(import_index == 0U);

    static const uint8_t payload[4] = {0x11U, 0x22U, 0x33U, 0x44U};
    uasset_export_info export_info;
    memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = -1;
    export_info.outer_index = 0;
    export_info.object_name.index = (int32_t)indexes[3];
    export_info.first_export_dependency = -1;
    uint32_t export_index = 0U;
    REQUIRE_OK(uasset_package_add_export(package, &export_info, payload, sizeof(payload),
                                         &export_index, &error));
    CHECK(export_index == 0U);

    uasset_write_options write_options;
    uasset_write_options_init(&write_options);
    REQUIRE_OK(
        uasset_package_write_memory(package, &write_options, &out->bytes, &out->size, &error));
    uasset_package_release(package);
    CHECK(out->bytes != NULL && out->size > 32U);

    uasset_package* reopened = uasset_package_open_memory(out->bytes, out->size, NULL, &error);
    CHECK(reopened != NULL);
    CHECK(find_section(reopened, "import table", &out->import_table));
    CHECK(find_section(reopened, "export table", &out->export_table));
    CHECK(find_section(reopened, "depends map", &out->depends_map));
    CHECK(out->import_table.present && out->import_table.size >= 40U);
    CHECK(out->export_table.present && out->export_table.size >= 100U);
    CHECK(out->depends_map.present && out->depends_map.size >= 4U);
    uasset_package_release(reopened);
    return 0;
}

static int test_full_inspection(const fixture_info* fixture) {
    uasset_error error;
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_ALL, NULL, &error);
    CHECK(inspection != NULL);
    CHECK(error.code == UASSET_OK);

    uasset_package_inspection_summary summary;
    memset(&summary, 0xAA, sizeof(summary));
    REQUIRE_OK(uasset_package_inspection_get_summary(inspection, &summary, &error));
    CHECK(summary.struct_size == (uint32_t)sizeof(summary));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_ALL);
    CHECK(summary.loaded_sections == (uint32_t)UASSET_INSPECTION_ALL);
    CHECK(summary.file_size == (uint64_t)fixture->size);
    CHECK(summary.name_count == 5U && summary.import_count == 1U && summary.export_count == 1U);
    CHECK(summary.soft_package_reference_count == 0U);
    CHECK(summary.preload_dependency_count == -1);
    CHECK(summary.has_saved_hash == 1U && summary.has_depends_map == 1U);
    CHECK(summary.summary_end_offset > 0U && summary.summary_end_offset < summary.file_size);
    CHECK(summary.total_header_size > 0);
    CHECK(summary.file_version_ue4 > 0);
    CHECK(summary.legacy_file_version < 0);
    CHECK(summary.custom_version_count == 1U);

    uasset_string package_name = {0};
    REQUIRE_OK(uasset_package_inspection_get_package_name(inspection, &package_name, &error));
    uasset_string_release(&package_name);

    CHECK(uasset_package_inspection_name_count(inspection) == 5U);
    uasset_string name = {0};
    REQUIRE_OK(uasset_package_inspection_get_name(inspection, 4U, &name, &error));
    CHECK(name.data != NULL && strcmp(name.data, "FixtureAsset") == 0);
    uasset_string_release(&name);

    CHECK(uasset_package_inspection_import_count(inspection) == 1U);
    uasset_import_info import_info;
    memset(&import_info, 0xAA, sizeof(import_info));
    REQUIRE_OK(uasset_package_inspection_get_import(inspection, 0U, &import_info, &error));
    CHECK(import_info.class_package.index == 1 && import_info.class_name.index == 2 &&
          import_info.object_name.index == 1 && import_info.outer_index == 0);

    CHECK(uasset_package_inspection_export_count(inspection) == 1U);
    uasset_export_info export_info;
    memset(&export_info, 0xAA, sizeof(export_info));
    REQUIRE_OK(uasset_package_inspection_get_export(inspection, 0U, &export_info, &error));
    CHECK(export_info.class_index == -1 && export_info.object_name.index == 4 &&
          export_info.first_export_dependency == -1 && export_info.serial_size == 4);

    CHECK(uasset_package_inspection_depends_export_count(inspection) == 1U);
    CHECK(uasset_package_inspection_depends_count(inspection, 0U, &error) == 0U);
    CHECK(uasset_package_inspection_preload_dependency_count(inspection) == 0U);
    CHECK(uasset_package_inspection_soft_package_reference_count(inspection) == 0U);
    int32_t dependency = 99;
    CHECK(uasset_package_inspection_get_depends(inspection, 0U, 0U, &dependency, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(dependency == 99);

    uasset_package_inspection_release(inspection);
    uasset_package_inspection_release(NULL);
    return 0;
}

static int test_dependency_closure(const fixture_info* fixture) {
    uasset_error error;
    uasset_package_inspection* exports_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_EXPORTS, NULL, &error);
    CHECK(exports_only != NULL);
    uasset_package_inspection_summary summary;
    REQUIRE_OK(uasset_package_inspection_get_summary(exports_only, &summary, &error));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_EXPORTS);
    CHECK(summary.loaded_sections ==
          (uint32_t)(UASSET_INSPECTION_NAMES | UASSET_INSPECTION_IMPORTS |
                     UASSET_INSPECTION_EXPORTS | UASSET_INSPECTION_PRELOAD_DEPENDENCIES));
    CHECK(uasset_package_inspection_name_count(exports_only) == 5U);
    CHECK(uasset_package_inspection_import_count(exports_only) == 1U);
    CHECK(uasset_package_inspection_export_count(exports_only) == 1U);
    CHECK(uasset_package_inspection_preload_dependency_count(exports_only) == 0U);
    CHECK(uasset_package_inspection_depends_export_count(exports_only) == 0U);
    CHECK(uasset_package_inspection_depends_count(exports_only, 0U, &error) == 0U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_inspection_release(exports_only);

    uasset_package_inspection* depends_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_DEPENDS, NULL, &error);
    CHECK(depends_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(depends_only, &summary, &error));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_DEPENDS);
    CHECK(summary.loaded_sections == (uint32_t)UASSET_INSPECTION_DEPENDS);
    CHECK(uasset_package_inspection_name_count(depends_only) == 0U);
    CHECK(uasset_package_inspection_import_count(depends_only) == 0U);
    CHECK(uasset_package_inspection_export_count(depends_only) == 0U);
    CHECK(uasset_package_inspection_depends_export_count(depends_only) == 1U);
    uasset_string name = {0};
    CHECK(uasset_package_inspection_get_name(depends_only, 0U, &name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(name.data == NULL && contains(error.message, "Name table was not loaded"));
    uasset_package_inspection_release(depends_only);

    uasset_package_inspection* imports_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_IMPORTS, NULL, &error);
    CHECK(imports_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(imports_only, &summary, &error));
    CHECK(summary.loaded_sections ==
          (uint32_t)(UASSET_INSPECTION_NAMES | UASSET_INSPECTION_IMPORTS));
    CHECK(uasset_package_inspection_name_count(imports_only) == 5U);
    CHECK(uasset_package_inspection_import_count(imports_only) == 1U);
    CHECK(uasset_package_inspection_export_count(imports_only) == 0U);
    uasset_package_inspection_release(imports_only);

    uasset_package_inspection* soft_refs_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES, NULL,
        &error);
    CHECK(soft_refs_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(soft_refs_only, &summary, &error));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES);
    CHECK(summary.loaded_sections ==
          (uint32_t)(UASSET_INSPECTION_NAMES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES));
    CHECK(uasset_package_inspection_name_count(soft_refs_only) == 5U);
    CHECK(uasset_package_inspection_soft_package_reference_count(soft_refs_only) == 0U);
    uasset_package_inspection_release(soft_refs_only);

    uasset_package_inspection* preload_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_PRELOAD_DEPENDENCIES, NULL,
        &error);
    CHECK(preload_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(preload_only, &summary, &error));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_PRELOAD_DEPENDENCIES);
    CHECK(summary.loaded_sections == (uint32_t)UASSET_INSPECTION_PRELOAD_DEPENDENCIES);
    CHECK(uasset_package_inspection_name_count(preload_only) == 0U);
    CHECK(uasset_package_inspection_preload_dependency_count(preload_only) == 0U);
    uasset_package_inspection_release(preload_only);

    const uint32_t metadata_tables =
        (uint32_t)(UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_SEARCHABLE_NAMES |
                   UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES);
    uasset_package_inspection* metadata_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, metadata_tables, NULL, &error);
    CHECK(metadata_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(metadata_only, &summary, &error));
    CHECK(summary.requested_sections == metadata_tables);
    CHECK(summary.loaded_sections == (uint32_t)(UASSET_INSPECTION_NAMES | metadata_tables));
    CHECK(uasset_package_inspection_name_count(metadata_only) == 5U);
    CHECK(uasset_package_inspection_soft_object_path_count(metadata_only) == 0U);
    CHECK(uasset_package_inspection_searchable_name_entry_count(metadata_only) == 0U);
    CHECK(uasset_package_inspection_import_type_hierarchy_count(metadata_only) == 0U);
    uasset_package_inspection_release(metadata_only);

    uasset_package_inspection* gatherable_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_GATHERABLE_TEXT, NULL, &error);
    CHECK(gatherable_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(gatherable_only, &summary, &error));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_GATHERABLE_TEXT);
    CHECK(summary.loaded_sections == (uint32_t)UASSET_INSPECTION_GATHERABLE_TEXT);
    CHECK(uasset_package_inspection_name_count(gatherable_only) == 0U);
    CHECK(uasset_package_inspection_gatherable_text_count(gatherable_only) == 0U);
    uasset_package_inspection_release(gatherable_only);

    uasset_package_inspection* package_metadata_only = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_PACKAGE_METADATA, NULL, &error);
    CHECK(package_metadata_only != NULL);
    REQUIRE_OK(uasset_package_inspection_get_summary(package_metadata_only, &summary, &error));
    CHECK(summary.requested_sections == (uint32_t)UASSET_INSPECTION_PACKAGE_METADATA);
    CHECK(summary.loaded_sections ==
          (uint32_t)(UASSET_INSPECTION_NAMES | UASSET_INSPECTION_SOFT_OBJECT_PATHS |
                     UASSET_INSPECTION_PACKAGE_METADATA));
    CHECK(uasset_package_inspection_name_count(package_metadata_only) == 5U);
    CHECK(uasset_package_inspection_soft_object_path_count(package_metadata_only) == 0U);
    CHECK(uasset_package_inspection_metadata_object_count(package_metadata_only) == 0U);
    CHECK(uasset_package_inspection_metadata_root_count(package_metadata_only) == 0U);
    uasset_package_inspection_release(package_metadata_only);
    return 0;
}

static int open_must_fail(const fixture_info* fixture, uint8_t* bytes, uint32_t sections,
                          uasset_error* error) {
    uasset_package_inspection* inspection =
        uasset_package_inspection_open_memory(bytes, fixture->size, sections, NULL, error);
    if (inspection != NULL) {
        uasset_package_inspection_release(inspection);
        return 0;
    }
    return 1;
}

static int test_unselected_malformed_body(const fixture_info* fixture) {
    uasset_error error;

    /* Corrupt the import table's first ClassPackage NameRef index. */
    uint8_t* bad_import = (uint8_t*)malloc(fixture->size);
    CHECK(bad_import != NULL);
    memcpy(bad_import, fixture->bytes, fixture->size);
    patch_u32(bad_import, fixture->import_table.offset, 0x7FFFFFFFU);
    {
        uasset_package_inspection* names_only = uasset_package_inspection_open_memory(
            bad_import, fixture->size, (uint32_t)UASSET_INSPECTION_NAMES, NULL, &error);
        CHECK(names_only != NULL);
        CHECK(uasset_package_inspection_name_count(names_only) == 5U);
        CHECK(uasset_package_inspection_import_count(names_only) == 0U);
        uasset_package_inspection_release(names_only);

        CHECK(open_must_fail(fixture, bad_import, (uint32_t)UASSET_INSPECTION_IMPORTS, &error));
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(strcmp(error.category, "malformed-structure") == 0);
        CHECK(error.no_output == 1U);
        CHECK(open_must_fail(fixture, bad_import, (uint32_t)UASSET_INSPECTION_EXPORTS, &error));
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    free(bad_import);

    /* Corrupt the export table's ObjectName NameRef index. */
    uint8_t* bad_export = (uint8_t*)malloc(fixture->size);
    CHECK(bad_export != NULL);
    memcpy(bad_export, fixture->bytes, fixture->size);
    patch_u32(bad_export, fixture->export_table.offset + 16U, 0x7FFFFFFFU);
    {
        uasset_package_inspection* imports_only = uasset_package_inspection_open_memory(
            bad_export, fixture->size,
            (uint32_t)(UASSET_INSPECTION_NAMES | UASSET_INSPECTION_IMPORTS), NULL, &error);
        CHECK(imports_only != NULL);
        CHECK(uasset_package_inspection_import_count(imports_only) == 1U);
        CHECK(uasset_package_inspection_export_count(imports_only) == 0U);
        uasset_package_inspection_release(imports_only);

        CHECK(open_must_fail(fixture, bad_export, (uint32_t)UASSET_INSPECTION_EXPORTS, &error));
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    free(bad_export);

    /* Corrupt the depends map's per-export dependency count to -1. */
    uint8_t* bad_depends = (uint8_t*)malloc(fixture->size);
    CHECK(bad_depends != NULL);
    memcpy(bad_depends, fixture->bytes, fixture->size);
    patch_i32(bad_depends, fixture->depends_map.offset, -1);
    {
        uasset_package_inspection* exports_only = uasset_package_inspection_open_memory(
            bad_depends, fixture->size, (uint32_t)UASSET_INSPECTION_EXPORTS, NULL, &error);
        CHECK(exports_only != NULL);
        CHECK(uasset_package_inspection_export_count(exports_only) == 1U);
        CHECK(uasset_package_inspection_depends_export_count(exports_only) == 0U);
        uasset_package_inspection_release(exports_only);

        CHECK(open_must_fail(fixture, bad_depends, (uint32_t)UASSET_INSPECTION_DEPENDS, &error));
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    }
    free(bad_depends);
    return 0;
}

static int test_bounds_and_arguments(const fixture_info* fixture) {
    uasset_error error;
    CHECK(uasset_package_inspection_open_memory(NULL, 1U, 0U, NULL, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_open_memory(fixture->bytes, fixture->size,
                                                GUnsupportedInspectionFlag, NULL, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_open_memory(fixture->bytes, 4U, 0U, NULL, &error) == NULL);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.struct_size = 4U;
    CHECK(uasset_package_inspection_open_memory(fixture->bytes, fixture->size,
                                                (uint32_t)UASSET_INSPECTION_NAMES, &limits,
                                                &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_open_memory_with_limits(fixture->bytes, fixture->size, NULL, &limits,
                                                 &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_parse_limits_init(&limits);
    limits.struct_size = (uint32_t)(sizeof(uasset_parse_limits) - 1U);
    CHECK(uasset_package_inspection_open_memory(fixture->bytes, fixture->size,
                                                (uint32_t)UASSET_INSPECTION_NAMES, &limits,
                                                &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_open_memory_with_limits(fixture->bytes, fixture->size, NULL, &limits,
                                                 &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_parse_limits_init(&limits);
    limits.reserved0 = 1U;
    CHECK(uasset_package_inspection_open_memory(fixture->bytes, fixture->size,
                                                (uint32_t)UASSET_INSPECTION_NAMES, &limits,
                                                &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_open_memory_with_limits(fixture->bytes, fixture->size, NULL, &limits,
                                                 &error) == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    memset(&limits, 0, sizeof(limits));
    uasset_package_inspection* zero_limits = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_NAMES, &limits, &error);
    CHECK(zero_limits != NULL);
    uasset_package_inspection_release(zero_limits);

    uasset_parse_limits_init(&limits);
    limits.struct_size = (uint32_t)(sizeof(uasset_parse_limits) + 4U);
    uasset_package_inspection* larger_limits = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_NAMES, &limits, &error);
    CHECK(larger_limits != NULL);
    uasset_package_inspection_release(larger_limits);

    uasset_parse_limits_init(&limits);
    limits.max_section_entries = 2U;
    CHECK(uasset_package_inspection_open_memory(fixture->bytes, fixture->size,
                                                (uint32_t)UASSET_INSPECTION_NAMES, &limits,
                                                &error) == NULL);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);

    uasset_package_inspection_summary summary;
    CHECK(uasset_package_inspection_get_summary(NULL, &summary, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        fixture->bytes, fixture->size, (uint32_t)UASSET_INSPECTION_NAMES, NULL, &error);
    CHECK(inspection != NULL);
    CHECK(uasset_package_inspection_get_summary(inspection, NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string string = {0};
    CHECK(uasset_package_inspection_get_name(inspection, 99U, &string, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(string.data == NULL);
    CHECK(uasset_package_inspection_gatherable_text_count(NULL) == 0U);
    CHECK(uasset_package_inspection_metadata_object_count(NULL) == 0U);
    CHECK(uasset_package_inspection_metadata_root_count(NULL) == 0U);
    uasset_gatherable_text_info gatherable_info;
    memset(&gatherable_info, 0xAA, sizeof(gatherable_info));
    CHECK(uasset_package_inspection_get_gatherable_text(inspection, 0U, &gatherable_info, &string,
                                                        &string,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_inspection_release(inspection);
    return 0;
}

int main(void) {
    fixture_info fixture;
    memset(&fixture, 0, sizeof(fixture));
    if (build_fixture(&fixture) != 0) {
        return 1;
    }
    int failed = 0;
    failed |= test_full_inspection(&fixture);
    failed |= test_dependency_closure(&fixture);
    failed |= test_unselected_malformed_body(&fixture);
    failed |= test_bounds_and_arguments(&fixture);
    uasset_buffer_release(fixture.bytes);
    if (failed != 0) {
        return 1;
    }
    printf("[PASS] integration.c.section_inspection\n");
    return 0;
}
