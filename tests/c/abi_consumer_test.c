#include <libuasset/libuasset_metadata.h>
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

static int lu_string_equals(lu_string value, const char* expected) {
    const size_t expected_length = strlen(expected);
    int equal = 0;
    if (value.length == expected_length) {
        if (expected_length == 0) {
            equal = 1;
        } else if (value.data != NULL &&
                   memcmp(value.data, expected, expected_length) == 0) {
            equal = 1;
        }
    }
    return equal;
}

static void test_helper_functions(void) {
    lu_error error;
    lu_open_options open_options;
    lu_write_options write_options;

    CHECK(lu_project_name() != NULL);
    CHECK(strcmp(lu_project_name(), "libuasset") == 0);
    CHECK(lu_version_string() != NULL);
    CHECK(strlen(lu_version_string()) > 0);
    CHECK(lu_status_name(LU_OK) != NULL);
    CHECK(strcmp(lu_status_name(LU_OK), "ok") == 0);
    CHECK(lu_status_name(LU_ERROR_INVALID_ARGUMENT) != NULL);
    CHECK(strcmp(lu_status_name(LU_ERROR_INVALID_ARGUMENT), "invalid-argument") == 0);
    CHECK(lu_status_name(LU_ERROR_HASH_MISMATCH) != NULL);
    CHECK(strcmp(lu_status_name(LU_ERROR_HASH_MISMATCH), "hash-mismatch") == 0);

    lu_error_clear(NULL);
    lu_string_release(NULL);
    lu_buffer_release(NULL);
    lu_package_release(NULL);
    lu_open_options_init(NULL);
    lu_write_options_init(NULL);

    memset(&open_options, 0xAA, sizeof(open_options));
    lu_open_options_init(&open_options);
    CHECK(open_options.struct_size == (uint32_t)sizeof(lu_open_options));
    CHECK(open_options.verify_saved_hash == 0U);

    memset(&write_options, 0xAA, sizeof(write_options));
    lu_write_options_init(&write_options);
    CHECK(write_options.struct_size == (uint32_t)sizeof(lu_write_options));
    CHECK(write_options.verify_after_write == 1U);
    CHECK(write_options.verify_saved_hash == 1U);

    lu_error_clear(&error);
    CHECK(error.struct_size == (uint32_t)sizeof(lu_error));
    CHECK(error.code == LU_OK);
    CHECK(error.message[0] == '\0');

    memset(&error, 0xAA, sizeof(error));
    lu_error_clear(&error);
    CHECK(error.code == LU_OK);
    CHECK(error.category[0] == '\0');
    CHECK(error.message[0] == '\0');
    CHECK(error.section[0] == '\0');
}

static void test_invalid_open_and_null_arguments(void) {
    uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    lu_error error;
    lu_package* package = NULL;

    lu_error_clear(&error);
    package = lu_package_open_memory(garbage, sizeof(garbage), NULL, &error);
    CHECK(package == NULL);
    CHECK(error.code != LU_OK);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');

    lu_error_clear(&error);
    package = lu_package_open_memory(NULL, 8, NULL, &error);
    CHECK(package == NULL);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);

    lu_error_clear(&error);
    package = lu_package_open_file(NULL, NULL, &error);
    CHECK(package == NULL);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);

    lu_open_options bad_open_options;
    lu_open_options_init(&bad_open_options);
    bad_open_options.struct_size = 1U;
    lu_error_clear(&error);
    package = lu_package_open_memory(garbage, sizeof(garbage), &bad_open_options, &error);
    CHECK(package == NULL);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
}

static void test_package_construction_and_queries(const char* output_path) {
    lu_error error;
    lu_package* package = NULL;
    lu_status status;
    uint32_t name_indexes[7] = {0};
    uint32_t index = 0;
    const char* names[7] = {
        "None", "/Script/CoreUObject", "Package", "Class",
        "Object", "TestAsset", "TestProp"
    };
    lu_import_info import_info;
    lu_export_info export_info;
    lu_package_info info;
    lu_string text;
    lu_reference_kind kind = LU_REFERENCE_NULL;
    int32_t resolved = -1;

    lu_error_clear(&error);
    package = lu_package_create(&error);
    CHECK(package != NULL);
    CHECK(error.code == LU_OK);
    if (package == NULL) {
        return;
    }

    CHECK(lu_package_name_count(package) == 1U);
    CHECK(lu_package_import_count(package) == 0U);
    CHECK(lu_package_export_count(package) == 0U);
    CHECK(lu_package_depends_export_count(package) == 0U);
    CHECK(lu_package_soft_package_reference_count(package) == 0U);
    CHECK(lu_package_soft_object_path_count(package) == 0U);
    CHECK(lu_package_diagnostic_count(package) == 0U);

    text.data = NULL;
    text.length = 0;
    status = lu_package_get_name(package, 0, &text, &error);
    CHECK(status == LU_OK);
    CHECK(lu_string_equals(text, "None"));
    lu_string_release(&text);
    CHECK(text.data == NULL);
    CHECK(text.length == 0U);

    for (uint32_t i = 0; i < 7U; ++i) {
        status = lu_package_add_name(package, names[i], &name_indexes[i], &error);
        CHECK(status == LU_OK);
        CHECK(name_indexes[i] == i);
    }
    CHECK(lu_package_name_count(package) == 7U);

    /* Adding an existing name returns the existing index. */
    index = 99U;
    status = lu_package_add_name(package, "None", &index, &error);
    CHECK(status == LU_OK);
    CHECK(index == 0U);
    CHECK(lu_package_name_count(package) == 7U);

    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)name_indexes[1];
    import_info.class_name.index = (int32_t)name_indexes[2];
    import_info.outer_index = 0;
    import_info.object_name.index = (int32_t)name_indexes[1];
    import_info.package_name.index = 0;
    import_info.has_package_name = 0U;
    import_info.import_optional = 0U;
    status = lu_package_add_import(package, &import_info, &index, &error);
    CHECK(status == LU_OK);
    CHECK(index == 0U);

    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)name_indexes[1];
    import_info.class_name.index = (int32_t)name_indexes[3];
    import_info.outer_index = -1;
    import_info.object_name.index = (int32_t)name_indexes[4];
    import_info.package_name.index = 0;
    import_info.has_package_name = 0U;
    import_info.import_optional = 0U;
    status = lu_package_add_import(package, &import_info, &index, &error);
    CHECK(status == LU_OK);
    CHECK(index == 1U);
    CHECK(lu_package_import_count(package) == 2U);

    memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = -2;
    export_info.outer_index = 0;
    export_info.object_name.index = (int32_t)name_indexes[5];
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = 9;
    status = lu_package_add_export(package, &export_info, kBasePayload, sizeof(kBasePayload),
                                   &index, &error);
    CHECK(status == LU_OK);
    CHECK(index == 0U);
    CHECK(lu_package_export_count(package) == 1U);

    lu_error_clear(&error);
    status = lu_package_get_info(package, &info, &error);
    CHECK(status == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(info.struct_size == (uint32_t)sizeof(lu_package_info));
    CHECK(info.name_count == 7U);
    CHECK(info.import_count == 2U);
    CHECK(info.export_count == 1U);
    CHECK(info.has_saved_hash == 1U);
    CHECK(info.package_flags == 0U);
    CHECK(info.effective_package_flags == 0U);

    status = lu_package_get_info(NULL, &info, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    status = lu_package_get_info(package, NULL, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    memset(&import_info, 0xAA, sizeof(import_info));
    status = lu_package_get_import(package, 1, &import_info, &error);
    CHECK(status == LU_OK);
    CHECK(import_info.class_package.index == (int32_t)name_indexes[1]);
    CHECK(import_info.class_name.index == (int32_t)name_indexes[3]);
    CHECK(import_info.outer_index == -1);
    CHECK(import_info.object_name.index == (int32_t)name_indexes[4]);
    CHECK(import_info.has_package_name == 0U);
    CHECK(import_info.import_optional == 0U);

    status = lu_package_get_import(package, 2, &import_info, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    memset(&export_info, 0xAA, sizeof(export_info));
    status = lu_package_get_export(package, 0, &export_info, &error);
    CHECK(status == LU_OK);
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
    status = lu_package_resolve_name(package, export_info.object_name, &text, &error);
    CHECK(status == LU_OK);
    CHECK(lu_string_equals(text, "TestAsset"));
    lu_string_release(&text);

    status = lu_package_get_export(package, 1, &export_info, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    status = lu_package_get_name(package, 7, &text, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    status = lu_package_get_name(NULL, 0, &text, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    {
        const uint8_t* payload = NULL;
        size_t payload_size = 0;
        status = lu_package_get_export_payload(package, 0, &payload, &payload_size, &error);
        CHECK(status == LU_OK);
        CHECK(payload != NULL);
        CHECK(payload_size == sizeof(kBasePayload));
        CHECK(memcmp(payload, kBasePayload, sizeof(kBasePayload)) == 0);
        status = lu_package_get_export_payload(package, 1, &payload, &payload_size, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
        status = lu_package_get_export_payload(NULL, 0, &payload, &payload_size, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    }

    /* Reference classification and resolution. */
    status = lu_package_classify_reference(package, 0, &kind, &resolved, &error);
    CHECK(status == LU_OK);
    CHECK(kind == LU_REFERENCE_NULL);

    status = lu_package_classify_reference(package, 1, &kind, &resolved, &error);
    CHECK(status == LU_OK);
    CHECK(kind == LU_REFERENCE_EXPORT);
    CHECK(resolved == 0);

    status = lu_package_classify_reference(package, -2, &kind, &resolved, &error);
    CHECK(status == LU_OK);
    CHECK(kind == LU_REFERENCE_IMPORT);
    CHECK(resolved == 1);

    status = lu_package_classify_reference(package, 2, &kind, &resolved, &error);
    CHECK(status == LU_OK);
    CHECK(kind == LU_REFERENCE_INVALID);

    status = lu_package_classify_reference(package, -3, &kind, &resolved, &error);
    CHECK(status == LU_OK);
    CHECK(kind == LU_REFERENCE_INVALID);

    status = lu_package_classify_reference(NULL, 0, &kind, &resolved, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    text.data = NULL;
    text.length = 0;
    status = lu_package_resolve_reference(package, 0, &text, &error);
    CHECK(status == LU_OK);
    CHECK(lu_string_equals(text, ""));
    lu_string_release(&text);

    text.data = NULL;
    text.length = 0;
    status = lu_package_resolve_reference(package, 1, &text, &error);
    CHECK(status == LU_OK);
    CHECK(lu_string_equals(text, "TestAsset"));
    lu_string_release(&text);

    text.data = NULL;
    text.length = 0;
    status = lu_package_resolve_reference(package, -2, &text, &error);
    CHECK(status == LU_OK);
    CHECK(lu_string_equals(text, "/Script/CoreUObject.Object"));
    lu_string_release(&text);

    text.data = NULL;
    text.length = 0;
    status = lu_package_resolve_reference(package, 2, &text, &error);
    CHECK(status != LU_OK);
    CHECK(error.code != LU_OK);
    lu_string_release(&text);

    /* Dependencies and soft references are empty for this package. */
    CHECK(lu_package_depends_export_count(package) == 1U);
    lu_error_clear(&error);
    CHECK(lu_package_depends_count(package, 0, &error) == 0U);
    CHECK(error.code == LU_OK);
    CHECK(lu_package_depends_count(package, 5, &error) == 0U);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    {
        int32_t dependency = 0;
        status = lu_package_get_depends(package, 0, 0, &dependency, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
        status = lu_package_get_depends(NULL, 0, 0, &dependency, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    }
    CHECK(lu_package_soft_package_reference_count(package) == 0U);
    CHECK(lu_package_soft_object_path_count(package) == 0U);
    {
        lu_name_ref soft_name;
        memset(&soft_name, 0, sizeof(soft_name));
        status = lu_package_get_soft_package_reference(package, 0, &soft_name, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
        text.data = NULL;
        text.length = 0;
        status = lu_package_get_soft_object_path(package, 0, &text, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
        lu_string_release(&text);
    }

    /* Diagnostics on a clean programmatic package. */
    {
        lu_severity severity = LU_SEVERITY_INFO;
        text.data = NULL;
        text.length = 0;
        status = lu_package_get_diagnostic(package, 0, &severity, &text, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
        lu_string_release(&text);
    }

    /* Package flag updates. */
    status = lu_package_set_package_flags(package, 0x00000080U, &error);
    CHECK(status == LU_OK);
    status = lu_package_get_info(package, &info, &error);
    CHECK(status == LU_OK);
    CHECK(info.package_flags == 0x00000080U);
    CHECK(info.effective_package_flags == 0x00000080U);

    status = lu_package_set_package_flags(package, 0x00002000U, &error);
    CHECK(status == LU_ERROR_UNSUPPORTED_UNVERSIONED);
    status = lu_package_get_info(package, &info, &error);
    CHECK(status == LU_OK);
    CHECK(info.package_flags == 0x00000080U);

    status = lu_package_set_package_flags(package, 0x00000200U, &error);
    CHECK(status == LU_ERROR_UNSUPPORTED_COOKED);
    status = lu_package_set_package_flags(package, 0x80000000U, &error);
    CHECK(status == LU_ERROR_UNSUPPORTED_COOKED);
    status = lu_package_set_package_flags(NULL, 0U, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    /* Payload replacement: same length, then size-changing. */
    status = lu_package_set_export_payload(package, 9, kModifiedPayload, sizeof(kModifiedPayload),
                                           0, 9, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    status = lu_package_set_export_payload(package, 0, kModifiedPayload, sizeof(kModifiedPayload),
                                           -1, 9, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    status = lu_package_set_export_payload(package, 0, kModifiedPayload, sizeof(kModifiedPayload),
                                           0, 9, &error);
    CHECK(status == LU_OK);
    {
        const uint8_t* payload = NULL;
        size_t payload_size = 0;
        status = lu_package_get_export_payload(package, 0, &payload, &payload_size, &error);
        CHECK(status == LU_OK);
        CHECK(payload_size == sizeof(kModifiedPayload));
        CHECK(memcmp(payload, kModifiedPayload, sizeof(kModifiedPayload)) == 0);
        status = lu_package_get_export(package, 0, &export_info, &error);
        CHECK(status == LU_OK);
        CHECK(export_info.serial_size == 13);
        CHECK(export_info.script_serialization_start_offset == 0);
        CHECK(export_info.script_serialization_end_offset == 9);
    }

    status = lu_package_set_export_payload(package, 0, kExpandedPayload, sizeof(kExpandedPayload),
                                           2, 15, &error);
    CHECK(status == LU_OK);
    {
        const uint8_t* payload = NULL;
        size_t payload_size = 0;
        status = lu_package_get_export_payload(package, 0, &payload, &payload_size, &error);
        CHECK(status == LU_OK);
        CHECK(payload_size == sizeof(kExpandedPayload));
        CHECK(memcmp(payload, kExpandedPayload, sizeof(kExpandedPayload)) == 0);
        status = lu_package_get_export(package, 0, &export_info, &error);
        CHECK(status == LU_OK);
        CHECK(export_info.serial_size == 20);
        CHECK(export_info.script_serialization_start_offset == 2);
        CHECK(export_info.script_serialization_end_offset == 15);
    }

    status = lu_package_validate(package, 0U, &error);
    CHECK(status == LU_OK);
    status = lu_package_validate(package, 1U, &error);
    CHECK(status == LU_OK);
    status = lu_package_validate(NULL, 0U, &error);
    CHECK(status == LU_ERROR_INVALID_ARGUMENT);

    /* Write options validation and memory serialization. */
    {
        lu_write_options bad_write_options;
        uint8_t* data = NULL;
        size_t size = 0;
        lu_write_options_init(&bad_write_options);
        bad_write_options.struct_size = 1U;
        status = lu_package_write_memory(package, &bad_write_options, &data, &size, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
        status = lu_package_write_memory(NULL, NULL, &data, &size, &error);
        CHECK(status == LU_ERROR_INVALID_ARGUMENT);
    }

    {
        lu_write_options write_options;
        uint8_t* data = NULL;
        size_t size = 0;
        lu_open_options open_options;
        lu_package* reopened = NULL;

        lu_write_options_init(&write_options);
        status = lu_package_write_memory(package, &write_options, &data, &size, &error);
        CHECK(status == LU_OK);
        CHECK(data != NULL);
        CHECK(size > 32U);
        if (status == LU_OK && data != NULL) {
            lu_open_options_init(&open_options);
            open_options.verify_saved_hash = 1U;
            reopened = lu_package_open_memory(data, size, &open_options, &error);
            CHECK(reopened != NULL);
            CHECK(error.code == LU_OK);

            if (reopened != NULL) {
                status = lu_package_validate(reopened, 1U, &error);
                CHECK(status == LU_OK);

                status = lu_package_get_info(reopened, &info, &error);
                CHECK(status == LU_OK);
                CHECK(info.name_count == 7U);
                CHECK(info.import_count == 2U);
                CHECK(info.export_count == 1U);
                CHECK(info.has_saved_hash == 1U);
                CHECK(info.saved_hash_verified == 1U);
                CHECK(info.package_flags == 0x00000080U);

                text.data = NULL;
                text.length = 0;
                status = lu_package_get_name(reopened, 6, &text, &error);
                CHECK(status == LU_OK);
                CHECK(lu_string_equals(text, "TestProp"));
                lu_string_release(&text);

                {
                    const uint8_t* payload = NULL;
                    size_t payload_size = 0;
                    status = lu_package_get_export_payload(reopened, 0, &payload,
                                                           &payload_size, &error);
                    CHECK(status == LU_OK);
                    CHECK(payload_size == sizeof(kExpandedPayload));
                    CHECK(memcmp(payload, kExpandedPayload, sizeof(kExpandedPayload)) == 0);
                }

                status = lu_package_get_export(reopened, 0, &export_info, &error);
                CHECK(status == LU_OK);
                CHECK(export_info.serial_size == 20);
                CHECK(export_info.script_serialization_start_offset == 2);
                CHECK(export_info.script_serialization_end_offset == 15);

                lu_error_clear(&error);
                status = lu_package_classify_reference(reopened, 1, &kind, &resolved, &error);
                CHECK(status == LU_OK);
                CHECK(kind == LU_REFERENCE_EXPORT);
                CHECK(resolved == 0);
                status = lu_package_classify_reference(reopened, -2, &kind, &resolved, &error);
                CHECK(status == LU_OK);
                CHECK(kind == LU_REFERENCE_IMPORT);

                text.data = NULL;
                text.length = 0;
                status = lu_package_resolve_reference(reopened, 1, &text, &error);
                CHECK(status == LU_OK);
                CHECK(lu_string_equals(text, "TestAsset"));
                lu_string_release(&text);

                /* Write to a file and reopen it from disk. */
                {
                    lu_package* from_file = NULL;
                    status = lu_package_write_file(reopened, output_path, &write_options, &error);
                    CHECK(status == LU_OK);
                    if (status == LU_OK) {
                        from_file = lu_package_open_file(output_path, &open_options, &error);
                        CHECK(from_file != NULL);
                        CHECK(error.code == LU_OK);
                        if (from_file != NULL) {
                            status = lu_package_validate(from_file, 1U, &error);
                            CHECK(status == LU_OK);
                            CHECK(lu_package_export_count(from_file) == 1U);
                            {
                                const uint8_t* payload = NULL;
                                size_t payload_size = 0;
                                status = lu_package_get_export_payload(from_file, 0, &payload,
                                                                       &payload_size, &error);
                                CHECK(status == LU_OK);
                                CHECK(payload_size == sizeof(kExpandedPayload));
                                CHECK(memcmp(payload, kExpandedPayload,
                                             sizeof(kExpandedPayload)) == 0);
                            }
                            lu_package_release(from_file);
                        }
                    }
                }

                /* Tampered bytes must fail hash verification. */
                {
                    uint8_t* tampered = (uint8_t*)malloc(size);
                    CHECK(tampered != NULL);
                    if (tampered != NULL) {
                        lu_package* bad = NULL;
                        lu_package* unchecked = NULL;
                        memcpy(tampered, data, size);
                        if (export_info.serial_offset >= 0 &&
                            (uint64_t)export_info.serial_offset < (uint64_t)size) {
                            tampered[export_info.serial_offset] ^= 0xFFU;
                        }
                        bad = lu_package_open_memory(tampered, size, &open_options, &error);
                        CHECK(bad == NULL);
                        CHECK(error.code == LU_ERROR_HASH_MISMATCH);
                        CHECK(error.category[0] != '\0');
                        CHECK(error.message[0] != '\0');

                        open_options.verify_saved_hash = 0U;
                        unchecked = lu_package_open_memory(tampered, size, &open_options, &error);
                        CHECK(unchecked != NULL);
                        if (unchecked != NULL) {
                            status = lu_package_validate(unchecked, 1U, &error);
                            CHECK(status == LU_ERROR_HASH_MISMATCH);
                            lu_package_release(unchecked);
                        }
                        free(tampered);
                    }
                }

                lu_package_release(reopened);
            }
            lu_buffer_release(data);
        }
    }

    lu_package_release(package);
}

static void test_null_package_queries(void) {
    lu_error error;
    lu_package_info info;
    lu_import_info import_info;
    lu_export_info export_info;
    lu_string text;
    lu_reference_kind kind = LU_REFERENCE_NULL;
    int32_t resolved = 0;
    uint32_t out_index = 0;

    lu_error_clear(&error);
    memset(&info, 0, sizeof(info));
    memset(&import_info, 0, sizeof(import_info));
    memset(&export_info, 0, sizeof(export_info));
    text.data = NULL;
    text.length = 0;

    CHECK(lu_package_name_count(NULL) == 0U);
    CHECK(lu_package_import_count(NULL) == 0U);
    CHECK(lu_package_export_count(NULL) == 0U);
    CHECK(lu_package_depends_export_count(NULL) == 0U);
    CHECK(lu_package_soft_package_reference_count(NULL) == 0U);
    CHECK(lu_package_soft_object_path_count(NULL) == 0U);
    CHECK(lu_package_diagnostic_count(NULL) == 0U);

    CHECK(lu_package_get_name(NULL, 0, &text, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_name(NULL, (lu_name_ref){0, 0}, &text, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_import(NULL, 0, &import_info, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_export(NULL, 0, &export_info, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_classify_reference(NULL, 0, &kind, &resolved, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_reference(NULL, 0, &text, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_depends_count(NULL, 0, &error) == 0U);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_name(NULL, "X", &out_index, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_import(NULL, &import_info, &out_index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_export(NULL, &export_info, kBasePayload, sizeof(kBasePayload),
                                &out_index, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_write_file(NULL, "x.uasset", NULL, &error) == LU_ERROR_INVALID_ARGUMENT);
}

static void test_duplicate_name_diagnostics(void) {
    lu_error error;
    lu_package* package = NULL;
    lu_status status;
    uint32_t core_package_index = 0;
    uint32_t class_name_index = 0;
    uint32_t object_name_index = 0;
    uint32_t duplicate_name_index = 0;
    uint32_t import_index = 0;
    uint32_t export_index = 0;
    lu_import_info import_info;
    lu_export_info export_info;
    lu_write_options write_options;
    lu_open_options open_options;
    uint8_t* data = NULL;
    size_t size = 0;
    lu_package* reopened = NULL;
    uint32_t diagnostic_count = 0;

    lu_error_clear(&error);
    package = lu_package_create(&error);
    CHECK(package != NULL);
    if (package == NULL) {
        return;
    }

    CHECK(lu_package_add_name(package, "/Script/CoreUObject", &core_package_index, &error) ==
          LU_OK);
    CHECK(core_package_index == 1U);
    CHECK(lu_package_add_name(package, "Class", &class_name_index, &error) == LU_OK);
    CHECK(lu_package_add_name(package, "Object", &object_name_index, &error) == LU_OK);
    CHECK(lu_package_add_name(package, "DupAsset", &duplicate_name_index, &error) == LU_OK);
    CHECK(duplicate_name_index == 4U);

    memset(&import_info, 0, sizeof(import_info));
    import_info.class_package.index = (int32_t)core_package_index;
    import_info.class_name.index = (int32_t)class_name_index;
    import_info.outer_index = 0;
    import_info.object_name.index = (int32_t)core_package_index;
    CHECK(lu_package_add_import(package, &import_info, &import_index, &error) == LU_OK);
    CHECK(import_index == 0U);
    (void)object_name_index;

    memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = -1;
    export_info.outer_index = 0;
    export_info.object_name.index = (int32_t)duplicate_name_index;
    export_info.first_export_dependency = -1;
    export_info.script_serialization_start_offset = 0;
    export_info.script_serialization_end_offset = 9;
    status = lu_package_add_export(package, &export_info, kBasePayload, sizeof(kBasePayload),
                                   &export_index, &error);
    CHECK(status == LU_OK);
    CHECK(export_index == 0U);
    status = lu_package_add_export(package, &export_info, kBasePayload, sizeof(kBasePayload),
                                   &export_index, &error);
    CHECK(status == LU_OK);
    CHECK(export_index == 1U);

    lu_write_options_init(&write_options);
    status = lu_package_write_memory(package, &write_options, &data, &size, &error);
    CHECK(status == LU_OK);
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    if (status == LU_OK && data != NULL) {
        reopened = lu_package_open_memory(data, size, &open_options, &error);
        CHECK(reopened != NULL);
        if (reopened != NULL) {
            diagnostic_count = lu_package_diagnostic_count(reopened);
            CHECK(diagnostic_count >= 1U);
            if (diagnostic_count >= 1U) {
                lu_severity severity = LU_SEVERITY_INFO;
                lu_string message;
                message.data = NULL;
                message.length = 0;
                status = lu_package_get_diagnostic(reopened, 0, &severity, &message, &error);
                CHECK(status == LU_OK);
                CHECK(severity == LU_SEVERITY_WARNING);
                CHECK(message.length > 0U);
                CHECK(message.data != NULL);
                if (message.data != NULL) {
                    CHECK(strstr(message.data, "Duplicate") != NULL);
                }
                lu_string_release(&message);

                message.data = NULL;
                message.length = 0;
                status = lu_package_get_diagnostic(reopened, diagnostic_count, &severity,
                                                   &message, &error);
                CHECK(status == LU_ERROR_INVALID_ARGUMENT);
                lu_string_release(&message);
            }
            lu_package_release(reopened);
        }
        lu_buffer_release(data);
    }
    lu_package_release(package);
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
