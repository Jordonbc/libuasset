// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int GFailures = 0;

static void check_impl(int condition, const char* expression, int line) {
    if (condition == 0) {
        fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check_impl((expression) ? 1 : 0, #expression, __LINE__)

static const uint8_t kBasePayload[13] = {0};
static const uint8_t kModifiedPayload[13] = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t kExpandedPayload[20] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
                                             10, 11, 12, 13, 14, 15, 16, 17, 18, 19};

static int uasset_string_equals(uasset_string value, const char* expected) {
    const size_t expected_length = strlen(expected);
    int equal = 0;
    if (value.length == expected_length) {
        if (expected_length == 0) {
            equal = 1;
        } else if (value.data != NULL && memcmp(value.data, expected, expected_length) == 0) {
            equal = 1;
        }
    }
    return equal;
}

static void test_helper_functions(void) {
    uasset_error error;
    uasset_open_options open_options;
    uasset_write_options write_options;

    CHECK(uasset_project_name() != NULL);
    CHECK(strcmp(uasset_project_name(), "libuasset") == 0);
    CHECK(uasset_version_string() != NULL);
    CHECK(strlen(uasset_version_string()) > 0);
    CHECK(uasset_status_name(UASSET_OK) != NULL);
    CHECK(strcmp(uasset_status_name(UASSET_OK), "ok") == 0);
    CHECK(uasset_status_name(UASSET_ERROR_INVALID_ARGUMENT) != NULL);
    CHECK(strcmp(uasset_status_name(UASSET_ERROR_INVALID_ARGUMENT), "invalid-argument") == 0);
    CHECK(uasset_status_name(UASSET_ERROR_HASH_MISMATCH) != NULL);
    CHECK(strcmp(uasset_status_name(UASSET_ERROR_HASH_MISMATCH), "hash-mismatch") == 0);

    uasset_error_clear(NULL);
    uasset_string_release(NULL);
    uasset_buffer_release(NULL);
    uasset_package_release(NULL);
    uasset_open_options_init(NULL);
    uasset_write_options_init(NULL);

    memset(&open_options, 0xAA, sizeof(open_options));
    uasset_open_options_init(&open_options);
    CHECK(open_options.struct_size == (uint32_t)sizeof(uasset_open_options));
    CHECK(open_options.verify_saved_hash == 0U);

    memset(&write_options, 0xAA, sizeof(write_options));
    uasset_write_options_init(&write_options);
    CHECK(write_options.struct_size == (uint32_t)sizeof(uasset_write_options));
    CHECK(write_options.verify_after_write == 1U);
    CHECK(write_options.verify_saved_hash == 1U);

    uasset_error_clear(&error);
    CHECK(error.struct_size == (uint32_t)sizeof(uasset_error));
    CHECK(error.code == UASSET_OK);
    CHECK(error.message[0] == '\0');

    memset(&error, 0xAA, sizeof(error));
    uasset_error_clear(&error);
    CHECK(error.code == UASSET_OK);
    CHECK(error.category[0] == '\0');
    CHECK(error.message[0] == '\0');
    CHECK(error.section[0] == '\0');
}

static void test_invalid_open_and_null_arguments(void) {
    uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uasset_error error;
    uasset_package* package = NULL;

    uasset_error_clear(&error);
    package = uasset_package_open_memory(garbage, sizeof(garbage), NULL, &error);
    CHECK(package == NULL);
    CHECK(error.code != UASSET_OK);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');

    uasset_error_clear(&error);
    package = uasset_package_open_memory(NULL, 8, NULL, &error);
    CHECK(package == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_error_clear(&error);
    package = uasset_package_open_file(NULL, NULL, &error);
    CHECK(package == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_open_options bad_open_options;
    uasset_open_options_init(&bad_open_options);
    bad_open_options.struct_size = 1U;
    uasset_error_clear(&error);
    package = uasset_package_open_memory(garbage, sizeof(garbage), &bad_open_options, &error);
    CHECK(package == NULL);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_package_construction_and_queries(const char* output_path) {
    uasset_error error;
    uasset_package* package = NULL;
    uasset_status status;
    uint32_t name_indexes[7] = {0};
    uint32_t index = 0;
    const char* names[7] = {"None",   "/Script/CoreUObject", "Package", "Class",
                            "Object", "TestAsset",           "TestProp"};
    uasset_import_info import_info;
    uasset_export_info export_info;
    uasset_package_info info;
    uasset_string text;
    uasset_reference_kind kind = UASSET_REFERENCE_NULL;
    int32_t resolved = -1;

    uasset_error_clear(&error);
    package = uasset_package_create(&error);
    CHECK(package != NULL);
    CHECK(error.code == UASSET_OK);
    if (package == NULL) {
        return;
    }

    CHECK(uasset_package_name_count(package) == 1U);
    CHECK(uasset_package_import_count(package) == 0U);
    CHECK(uasset_package_export_count(package) == 0U);
    CHECK(uasset_package_depends_export_count(package) == 0U);
    CHECK(uasset_package_soft_package_reference_count(package) == 0U);
    CHECK(uasset_package_soft_object_path_count(package) == 0U);
    CHECK(uasset_package_diagnostic_count(package) == 0U);

    text.data = NULL;
    text.length = 0;
    status = uasset_package_get_name(package, 0, &text, &error);
    CHECK(status == UASSET_OK);
    CHECK(uasset_string_equals(text, "None"));
    uasset_string_release(&text);
    CHECK(text.data == NULL);
    CHECK(text.length == 0U);

    for (uint32_t i = 0; i < 7U; ++i) {
        status = uasset_package_add_name(package, names[i], &name_indexes[i], &error);
        CHECK(status == UASSET_OK);
        CHECK(name_indexes[i] == i);
    }
    CHECK(uasset_package_name_count(package) == 7U);

    /* Adding an existing name returns the existing index. */
    index = 99U;
    status = uasset_package_add_name(package, "None", &index, &error);
    CHECK(status == UASSET_OK);
    CHECK(index == 0U);
    CHECK(uasset_package_name_count(package) == 7U);

    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)name_indexes[1];
    import_info.class_name.index = (int32_t)name_indexes[2];
    import_info.outer_index = 0;
    import_info.object_name.index = (int32_t)name_indexes[1];
    import_info.package_name.index = 0;
    import_info.has_package_name = 0U;
    import_info.import_optional = 0U;
    status = uasset_package_add_import(package, &import_info, &index, &error);
    CHECK(status == UASSET_OK);
    CHECK(index == 0U);

    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)name_indexes[1];
    import_info.class_name.index = (int32_t)name_indexes[3];
    import_info.outer_index = -1;
    import_info.object_name.index = (int32_t)name_indexes[4];
    import_info.package_name.index = 0;
    import_info.has_package_name = 0U;
    import_info.import_optional = 0U;
    status = uasset_package_add_import(package, &import_info, &index, &error);
    CHECK(status == UASSET_OK);
    CHECK(index == 1U);
    CHECK(uasset_package_import_count(package) == 2U);

    memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = -2;
    export_info.outer_index = 0;
    export_info.object_name.index = (int32_t)name_indexes[5];
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = 9;
    status = uasset_package_add_export(package, &export_info, kBasePayload, sizeof(kBasePayload),
                                       &index, &error);
    CHECK(status == UASSET_OK);
    CHECK(index == 0U);
    CHECK(uasset_package_export_count(package) == 1U);

    uasset_error_clear(&error);
    status = uasset_package_get_info(package, &info, &error);
    CHECK(status == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(uasset_package_info));
    CHECK(info.name_count == 7U);
    CHECK(info.import_count == 2U);
    CHECK(info.export_count == 1U);
    CHECK(info.has_saved_hash == 1U);
    CHECK(info.package_flags == 0U);
    CHECK(info.effective_package_flags == 0U);

    status = uasset_package_get_info(NULL, &info, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    status = uasset_package_get_info(package, NULL, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    memset(&import_info, 0xAA, sizeof(import_info));
    status = uasset_package_get_import(package, 1, &import_info, &error);
    CHECK(status == UASSET_OK);
    CHECK(import_info.class_package.index == (int32_t)name_indexes[1]);
    CHECK(import_info.class_name.index == (int32_t)name_indexes[3]);
    CHECK(import_info.outer_index == -1);
    CHECK(import_info.object_name.index == (int32_t)name_indexes[4]);
    CHECK(import_info.has_package_name == 0U);
    CHECK(import_info.import_optional == 0U);

    status = uasset_package_get_import(package, 2, &import_info, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    memset(&export_info, 0xAA, sizeof(export_info));
    status = uasset_package_get_export(package, 0, &export_info, &error);
    CHECK(status == UASSET_OK);
    CHECK(export_info.class_index == -2);
    CHECK(export_info.super_index == 0);
    CHECK(export_info.template_index == 0);
    CHECK(export_info.outer_index == 0);
    CHECK(export_info.object_name.index == (int32_t)name_indexes[5]);
    CHECK(export_info.serial_size == 13);
    CHECK(export_info.has_script_offsets == 1U);
    CHECK(export_info.script_serialization_start_offset == 0);
    CHECK(export_info.script_serialization_end_offset == 9);

    text.data = NULL;
    text.length = 0;
    status = uasset_package_resolve_name(package, export_info.object_name, &text, &error);
    CHECK(status == UASSET_OK);
    CHECK(uasset_string_equals(text, "TestAsset"));
    uasset_string_release(&text);

    status = uasset_package_get_export(package, 1, &export_info, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    status = uasset_package_get_name(package, 7, &text, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    status = uasset_package_get_name(NULL, 0, &text, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    {
        const uint8_t* payload = NULL;
        size_t payload_size = 0;
        status = uasset_package_get_export_payload(package, 0, &payload, &payload_size, &error);
        CHECK(status == UASSET_OK);
        CHECK(payload != NULL);
        CHECK(payload_size == sizeof(kBasePayload));
        CHECK(memcmp(payload, kBasePayload, sizeof(kBasePayload)) == 0);
        status = uasset_package_get_export_payload(package, 1, &payload, &payload_size, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
        status = uasset_package_get_export_payload(NULL, 0, &payload, &payload_size, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    }

    /* Reference classification and resolution. */
    status = uasset_package_classify_reference(package, 0, &kind, &resolved, &error);
    CHECK(status == UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_NULL);

    status = uasset_package_classify_reference(package, 1, &kind, &resolved, &error);
    CHECK(status == UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_EXPORT);
    CHECK(resolved == 0);

    status = uasset_package_classify_reference(package, -2, &kind, &resolved, &error);
    CHECK(status == UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_IMPORT);
    CHECK(resolved == 1);

    status = uasset_package_classify_reference(package, 2, &kind, &resolved, &error);
    CHECK(status == UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_INVALID);

    status = uasset_package_classify_reference(package, -3, &kind, &resolved, &error);
    CHECK(status == UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_INVALID);

    status = uasset_package_classify_reference(NULL, 0, &kind, &resolved, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    text.data = NULL;
    text.length = 0;
    status = uasset_package_resolve_reference(package, 0, &text, &error);
    CHECK(status == UASSET_OK);
    CHECK(uasset_string_equals(text, ""));
    uasset_string_release(&text);

    text.data = NULL;
    text.length = 0;
    status = uasset_package_resolve_reference(package, 1, &text, &error);
    CHECK(status == UASSET_OK);
    CHECK(uasset_string_equals(text, "TestAsset"));
    uasset_string_release(&text);

    text.data = NULL;
    text.length = 0;
    status = uasset_package_resolve_reference(package, -2, &text, &error);
    CHECK(status == UASSET_OK);
    CHECK(uasset_string_equals(text, "/Script/CoreUObject.Object"));
    uasset_string_release(&text);

    text.data = NULL;
    text.length = 0;
    status = uasset_package_resolve_reference(package, 2, &text, &error);
    CHECK(status != UASSET_OK);
    CHECK(error.code != UASSET_OK);
    uasset_string_release(&text);

    /* Dependencies and soft references are empty for this package. */
    CHECK(uasset_package_depends_export_count(package) == 1U);
    uasset_error_clear(&error);
    CHECK(uasset_package_depends_count(package, 0, &error) == 0U);
    CHECK(error.code == UASSET_OK);
    CHECK(uasset_package_depends_count(package, 5, &error) == 0U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    {
        int32_t dependency = 0;
        status = uasset_package_get_depends(package, 0, 0, &dependency, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
        status = uasset_package_get_depends(NULL, 0, 0, &dependency, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    }
    CHECK(uasset_package_soft_package_reference_count(package) == 0U);
    CHECK(uasset_package_soft_object_path_count(package) == 0U);
    {
        uasset_name_ref soft_name;
        memset(&soft_name, 0, sizeof(soft_name));
        status = uasset_package_get_soft_package_reference(package, 0, &soft_name, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
        text.data = NULL;
        text.length = 0;
        status = uasset_package_get_soft_object_path(package, 0, &text, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_string_release(&text);
    }

    /* Diagnostics on a clean programmatic package. */
    {
        uasset_severity severity = UASSET_SEVERITY_INFO;
        text.data = NULL;
        text.length = 0;
        status = uasset_package_get_diagnostic(package, 0, &severity, &text, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_string_release(&text);
    }

    /* Package flag updates. */
    status = uasset_package_set_package_flags(package, 0x00000080U, &error);
    CHECK(status == UASSET_OK);
    status = uasset_package_get_info(package, &info, &error);
    CHECK(status == UASSET_OK);
    CHECK(info.package_flags == 0x00000080U);
    CHECK(info.effective_package_flags == 0x00000080U);

    status = uasset_package_set_package_flags(package, 0x00002000U, &error);
    CHECK(status == UASSET_ERROR_UNSUPPORTED_UNVERSIONED);
    status = uasset_package_get_info(package, &info, &error);
    CHECK(status == UASSET_OK);
    CHECK(info.package_flags == 0x00000080U);

    status = uasset_package_set_package_flags(package, 0x00000200U, &error);
    CHECK(status == UASSET_ERROR_UNSUPPORTED_COOKED);
    status = uasset_package_set_package_flags(package, 0x80000000U, &error);
    CHECK(status == UASSET_ERROR_UNSUPPORTED_COOKED);
    status = uasset_package_set_package_flags(NULL, 0U, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    /* Payload replacement: same length, then size-changing. */
    status = uasset_package_set_export_payload(package, 9, kModifiedPayload,
                                               sizeof(kModifiedPayload), 0, 9, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    status = uasset_package_set_export_payload(package, 0, kModifiedPayload,
                                               sizeof(kModifiedPayload), -1, 9, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    status = uasset_package_set_export_payload(package, 0, kModifiedPayload,
                                               sizeof(kModifiedPayload), 0, 9, &error);
    CHECK(status == UASSET_OK);
    {
        const uint8_t* payload = NULL;
        size_t payload_size = 0;
        status = uasset_package_get_export_payload(package, 0, &payload, &payload_size, &error);
        CHECK(status == UASSET_OK);
        CHECK(payload_size == sizeof(kModifiedPayload));
        CHECK(memcmp(payload, kModifiedPayload, sizeof(kModifiedPayload)) == 0);
        status = uasset_package_get_export(package, 0, &export_info, &error);
        CHECK(status == UASSET_OK);
        CHECK(export_info.serial_size == 13);
        CHECK(export_info.script_serialization_start_offset == 0);
        CHECK(export_info.script_serialization_end_offset == 9);
    }

    status = uasset_package_set_export_payload(package, 0, kExpandedPayload,
                                               sizeof(kExpandedPayload), 2, 15, &error);
    CHECK(status == UASSET_OK);
    {
        const uint8_t* payload = NULL;
        size_t payload_size = 0;
        status = uasset_package_get_export_payload(package, 0, &payload, &payload_size, &error);
        CHECK(status == UASSET_OK);
        CHECK(payload_size == sizeof(kExpandedPayload));
        CHECK(memcmp(payload, kExpandedPayload, sizeof(kExpandedPayload)) == 0);
        status = uasset_package_get_export(package, 0, &export_info, &error);
        CHECK(status == UASSET_OK);
        CHECK(export_info.serial_size == 20);
        CHECK(export_info.script_serialization_start_offset == 2);
        CHECK(export_info.script_serialization_end_offset == 15);
    }

    status = uasset_package_validate(package, 0U, &error);
    CHECK(status == UASSET_OK);
    status = uasset_package_validate(package, 1U, &error);
    CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION);
    status = uasset_package_validate(NULL, 0U, &error);
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    /* Write options validation and memory serialization. */
    {
        uasset_write_options bad_write_options;
        uint8_t* data = NULL;
        size_t size = 0;
        uasset_write_options_init(&bad_write_options);
        bad_write_options.struct_size = 1U;
        status = uasset_package_write_memory(package, &bad_write_options, &data, &size, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
        status = uasset_package_write_memory(NULL, NULL, &data, &size, &error);
        CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    }

    {
        uasset_write_options write_options;
        uint8_t* data = NULL;
        size_t size = 0;
        uasset_open_options open_options;
        uasset_package* reopened = NULL;

        uasset_write_options_init(&write_options);
        status = uasset_package_write_memory(package, &write_options, &data, &size, &error);
        CHECK(status == UASSET_OK);
        CHECK(data != NULL);
        CHECK(size > 32U);
        if (status == UASSET_OK && data != NULL) {
            uasset_open_options_init(&open_options);
            open_options.verify_saved_hash = 1U;
            reopened = uasset_package_open_memory(data, size, &open_options, &error);
            CHECK(reopened != NULL);
            CHECK(error.code == UASSET_OK);

            if (reopened != NULL) {
                status = uasset_package_validate(reopened, 1U, &error);
                CHECK(status == UASSET_OK);

                status = uasset_package_get_info(reopened, &info, &error);
                CHECK(status == UASSET_OK);
                CHECK(info.name_count == 7U);
                CHECK(info.import_count == 2U);
                CHECK(info.export_count == 1U);
                CHECK(info.has_saved_hash == 1U);
                CHECK(info.saved_hash_verified == 1U);
                CHECK(info.package_flags == 0x00000080U);

                text.data = NULL;
                text.length = 0;
                status = uasset_package_get_name(reopened, 6, &text, &error);
                CHECK(status == UASSET_OK);
                CHECK(uasset_string_equals(text, "TestProp"));
                uasset_string_release(&text);

                {
                    const uint8_t* payload = NULL;
                    size_t payload_size = 0;
                    status = uasset_package_get_export_payload(reopened, 0, &payload, &payload_size,
                                                               &error);
                    CHECK(status == UASSET_OK);
                    CHECK(payload_size == sizeof(kExpandedPayload));
                    CHECK(memcmp(payload, kExpandedPayload, sizeof(kExpandedPayload)) == 0);
                }

                status = uasset_package_get_export(reopened, 0, &export_info, &error);
                CHECK(status == UASSET_OK);
                CHECK(export_info.serial_size == 20);
                CHECK(export_info.script_serialization_start_offset == 2);
                CHECK(export_info.script_serialization_end_offset == 15);

                uasset_error_clear(&error);
                status = uasset_package_classify_reference(reopened, 1, &kind, &resolved, &error);
                CHECK(status == UASSET_OK);
                CHECK(kind == UASSET_REFERENCE_EXPORT);
                CHECK(resolved == 0);
                status = uasset_package_classify_reference(reopened, -2, &kind, &resolved, &error);
                CHECK(status == UASSET_OK);
                CHECK(kind == UASSET_REFERENCE_IMPORT);

                text.data = NULL;
                text.length = 0;
                status = uasset_package_resolve_reference(reopened, 1, &text, &error);
                CHECK(status == UASSET_OK);
                CHECK(uasset_string_equals(text, "TestAsset"));
                uasset_string_release(&text);

                /* Write to a file and reopen it from disk. */
                {
                    uasset_package* from_file = NULL;
                    status =
                        uasset_package_write_file(reopened, output_path, &write_options, &error);
                    CHECK(status == UASSET_OK);
                    if (status == UASSET_OK) {
                        from_file = uasset_package_open_file(output_path, &open_options, &error);
                        CHECK(from_file != NULL);
                        CHECK(error.code == UASSET_OK);
                        if (from_file != NULL) {
                            status = uasset_package_validate(from_file, 1U, &error);
                            CHECK(status == UASSET_OK);
                            CHECK(uasset_package_export_count(from_file) == 1U);
                            {
                                const uint8_t* payload = NULL;
                                size_t payload_size = 0;
                                status = uasset_package_get_export_payload(from_file, 0, &payload,
                                                                           &payload_size, &error);
                                CHECK(status == UASSET_OK);
                                CHECK(payload_size == sizeof(kExpandedPayload));
                                CHECK(memcmp(payload, kExpandedPayload, sizeof(kExpandedPayload)) ==
                                      0);
                            }
                            uasset_package_release(from_file);
                        }
                    }
                }

                /* Tampered bytes must fail hash verification. */
                {
                    uint8_t* tampered = (uint8_t*)malloc(size);
                    CHECK(tampered != NULL);
                    if (tampered != NULL) {
                        uasset_package* bad = NULL;
                        uasset_package* unchecked = NULL;
                        memcpy(tampered, data, size);
                        if (export_info.serial_offset >= 0 &&
                            (uint64_t)export_info.serial_offset < (uint64_t)size) {
                            tampered[export_info.serial_offset] ^= 0xFFU;
                        }
                        bad = uasset_package_open_memory(tampered, size, &open_options, &error);
                        CHECK(bad == NULL);
                        CHECK(error.code == UASSET_ERROR_HASH_MISMATCH);
                        CHECK(error.category[0] != '\0');
                        CHECK(error.message[0] != '\0');

                        open_options.verify_saved_hash = 0U;
                        unchecked =
                            uasset_package_open_memory(tampered, size, &open_options, &error);
                        CHECK(unchecked != NULL);
                        if (unchecked != NULL) {
                            status = uasset_package_validate(unchecked, 1U, &error);
                            CHECK(status == UASSET_ERROR_HASH_MISMATCH);
                            uasset_package_release(unchecked);
                        }
                        free(tampered);
                    }
                }

                uasset_package_release(reopened);
            }
            uasset_buffer_release(data);
        }
    }

    uasset_package_release(package);
}

static void test_null_package_queries(void) {
    uasset_error error;
    uasset_package_info info;
    uasset_import_info import_info;
    uasset_export_info export_info;
    uasset_string text;
    uasset_reference_kind kind = UASSET_REFERENCE_NULL;
    int32_t resolved = 0;
    uint32_t out_index = 0;

    uasset_error_clear(&error);
    memset(&info, 0, sizeof(info));
    memset(&import_info, 0, sizeof(import_info));
    memset(&export_info, 0, sizeof(export_info));
    text.data = NULL;
    text.length = 0;

    CHECK(uasset_package_name_count(NULL) == 0U);
    CHECK(uasset_package_import_count(NULL) == 0U);
    CHECK(uasset_package_export_count(NULL) == 0U);
    CHECK(uasset_package_depends_export_count(NULL) == 0U);
    CHECK(uasset_package_soft_package_reference_count(NULL) == 0U);
    CHECK(uasset_package_soft_object_path_count(NULL) == 0U);
    CHECK(uasset_package_diagnostic_count(NULL) == 0U);

    CHECK(uasset_package_get_name(NULL, 0, &text, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_name(NULL, (uasset_name_ref){0, 0}, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_import(NULL, 0, &import_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_export(NULL, 0, &export_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_classify_reference(NULL, 0, &kind, &resolved, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_reference(NULL, 0, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_depends_count(NULL, 0, &error) == 0U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_name(NULL, "X", &out_index, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_import(NULL, &import_info, &out_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_export(NULL, &export_info, kBasePayload, sizeof(kBasePayload),
                                    &out_index, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_write_file(NULL, "x.uasset", NULL, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

static void test_duplicate_name_diagnostics(void) {
    uasset_error error;
    uasset_package* package = NULL;
    uasset_status status;
    uint32_t core_package_index = 0;
    uint32_t class_name_index = 0;
    uint32_t object_name_index = 0;
    uint32_t duplicate_name_index = 0;
    uint32_t import_index = 0;
    uint32_t export_index = 0;
    uasset_import_info import_info;
    uasset_export_info export_info;
    uasset_write_options write_options;
    uasset_open_options open_options;
    uint8_t* data = NULL;
    size_t size = 0;
    uasset_package* reopened = NULL;
    uint32_t diagnostic_count = 0;

    uasset_error_clear(&error);
    package = uasset_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    CHECK(uasset_package_add_name(package, "/Script/CoreUObject", &core_package_index, &error) ==
          UASSET_OK);
    CHECK(core_package_index == 1U);
    CHECK(uasset_package_add_name(package, "Class", &class_name_index, &error) == UASSET_OK);
    CHECK(uasset_package_add_name(package, "Object", &object_name_index, &error) == UASSET_OK);
    CHECK(uasset_package_add_name(package, "DupAsset", &duplicate_name_index, &error) == UASSET_OK);
    CHECK(duplicate_name_index == 4U);

    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)core_package_index;
    import_info.class_name.index = (int32_t)class_name_index;
    import_info.outer_index = 0;
    import_info.object_name.index = (int32_t)core_package_index;
    CHECK(uasset_package_add_import(package, &import_info, &import_index, &error) == UASSET_OK);
    CHECK(import_index == 0U);
    (void)object_name_index;

    memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = -1;
    export_info.outer_index = 0;
    export_info.object_name.index = (int32_t)duplicate_name_index;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = 9;
    status = uasset_package_add_export(package, &export_info, kBasePayload, sizeof(kBasePayload),
                                       &export_index, &error);
    CHECK(status == UASSET_OK);
    CHECK(export_index == 0U);
    status = uasset_package_add_export(package, &export_info, kBasePayload, sizeof(kBasePayload),
                                       &export_index, &error);
    CHECK(status == UASSET_OK);
    CHECK(export_index == 1U);

    uasset_write_options_init(&write_options);
    status = uasset_package_write_memory(package, &write_options, &data, &size, &error);
    CHECK(status == UASSET_OK);
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    if (status == UASSET_OK && data != NULL) {
        reopened = uasset_package_open_memory(data, size, &open_options, &error);
        CHECK(reopened != NULL);
        if (reopened != NULL) {
            diagnostic_count = uasset_package_diagnostic_count(reopened);
            CHECK(diagnostic_count >= 1U);
            if (diagnostic_count >= 1U) {
                uasset_severity severity = UASSET_SEVERITY_INFO;
                uasset_string message;
                message.data = NULL;
                message.length = 0;
                status = uasset_package_get_diagnostic(reopened, 0, &severity, &message, &error);
                CHECK(status == UASSET_OK);
                CHECK(severity == UASSET_SEVERITY_WARNING);
                CHECK(message.length > 0U);
                CHECK(message.data != NULL);
                if (message.data != NULL) {
                    CHECK(strstr(message.data, "Duplicate") != NULL);
                }
                uasset_string_release(&message);

                message.data = NULL;
                message.length = 0;
                status = uasset_package_get_diagnostic(reopened, diagnostic_count, &severity,
                                                       &message, &error);
                CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
                uasset_string_release(&message);
            }
            uasset_package_release(reopened);
        }
        uasset_buffer_release(data);
    }
    uasset_package_release(package);
}

int main(int argc, char** argv) {
    const char* output_path = "abi_consumer_output.uasset";
    if (argc > 1 && argv[1] != NULL) {
        output_path = argv[1];
    }

    test_helper_functions();
    test_invalid_open_and_null_arguments();
    test_package_construction_and_queries(output_path);
    test_null_package_queries();
    test_duplicate_name_diagnostics();

    if (GFailures == 0) {
        printf("[PASS] integration.c.abi_consumer\n");
        return 0;
    }
    fprintf(stderr, "%d C ABI consumer check(s) failed\n", GFailures);
    return 1;
}
