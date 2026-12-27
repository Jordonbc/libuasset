// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int GFailures = 0;

void check_impl(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check_impl((expression), #expression, __LINE__)

const std::uint8_t kBasePayload[13] = {0};
const std::uint8_t kModifiedPayload[13] = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
const std::uint8_t kExpandedPayload[20] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
                                           10, 11, 12, 13, 14, 15, 16, 17, 18, 19};

std::string read_uasset_string(uasset_string* value) {
    std::string text;
    if (value->data != nullptr) {
        text.assign(value->data, value->length);
    }
    uasset_string_release(value);
    return text;
}

bool create_standard_package(std::uint32_t export_count, bool duplicate_names,
                             uasset_package** out_package, uasset_error* error) {
    uasset_package* package = uasset_package_create(error);
    if (package == nullptr) {
        return false;
    }

    const char* names[7] = {"None",   "/Script/CoreUObject", "Package", "Class",
                            "Object", "TestAsset",           "TestProp"};
    std::uint32_t name_indexes[7] = {0};
    for (std::uint32_t index = 0; index < 7U; ++index) {
        const uasset_status status =
            uasset_package_add_name(package, names[index], &name_indexes[index], error);
        if (status != UASSET_OK) {
            uasset_package_release(package);
            return false;
        }
    }

    uasset_import_info package_import{};
    package_import.class_package.index = static_cast<std::int32_t>(name_indexes[1]);
    package_import.class_name.index = static_cast<std::int32_t>(name_indexes[2]);
    package_import.outer_index = 0;
    package_import.object_name.index = static_cast<std::int32_t>(name_indexes[1]);
    package_import.package_name.index = 0;
    package_import.has_package_name = 0U;
    package_import.import_optional = 0U;
    std::uint32_t import_index = 0;
    if (uasset_package_add_import(package, &package_import, &import_index, error) != UASSET_OK ||
        import_index != 0U) {
        uasset_package_release(package);
        return false;
    }

    uasset_import_info object_import{};
    object_import.class_package.index = static_cast<std::int32_t>(name_indexes[1]);
    object_import.class_name.index = static_cast<std::int32_t>(name_indexes[3]);
    object_import.outer_index = -1;
    object_import.object_name.index = static_cast<std::int32_t>(name_indexes[4]);
    object_import.package_name.index = 0;
    object_import.has_package_name = 0U;
    object_import.import_optional = 0U;
    if (uasset_package_add_import(package, &object_import, &import_index, error) != UASSET_OK ||
        import_index != 1U) {
        uasset_package_release(package);
        return false;
    }

    for (std::uint32_t index = 0; index < export_count; ++index) {
        uasset_export_info export_info{};
        export_info.class_index = -2;
        export_info.super_index = 0;
        export_info.template_index = 0;
        export_info.outer_index = duplicate_names ? 0 : (index == 0U ? 0 : 1);
        std::uint32_t object_name_index = name_indexes[5];
        if (!duplicate_names && index > 0U) {
            object_name_index = name_indexes[6];
        }
        export_info.object_name.index = static_cast<std::int32_t>(object_name_index);
        export_info.object_flags = 0U;
        export_info.first_export_dependency = -1;
        export_info.script_serialization_start_offset = 0;
        export_info.script_serialization_end_offset = 9;
        std::uint32_t export_index = 0;
        const uasset_status status = uasset_package_add_export(
            package, &export_info, kBasePayload, sizeof(kBasePayload), &export_index, error);
        if (status != UASSET_OK || export_index != index) {
            uasset_package_release(package);
            return false;
        }
    }

    *out_package = package;
    return true;
}

void test_version_and_options() {
    CHECK(uasset_project_name() != nullptr);
    CHECK(std::string(uasset_project_name()) == "libuasset");
    CHECK(uasset_version_string() != nullptr);
    CHECK(std::string(uasset_version_string()).size() > 0U);
    CHECK(uasset_status_name(UASSET_OK) != nullptr);
    CHECK(std::string(uasset_status_name(UASSET_OK)) == "ok");
    CHECK(uasset_status_name(UASSET_ERROR_INVALID_ARGUMENT) != nullptr);
    CHECK(std::string(uasset_status_name(UASSET_ERROR_INVALID_ARGUMENT)) == "invalid-argument");
    CHECK(std::string(uasset_status_name(UASSET_ERROR_HASH_MISMATCH)) == "hash-mismatch");
    CHECK(std::string(uasset_status_name(UASSET_ERROR_INTERNAL)) == "internal-error");

    uasset_string empty_string{};
    CHECK(empty_string.data == nullptr);
    uasset_string_release(&empty_string);
    uasset_string_release(nullptr);
    uasset_buffer_release(nullptr);
    uasset_package_release(nullptr);
    uasset_error_clear(nullptr);
    uasset_open_options_init(nullptr);
    uasset_write_options_init(nullptr);

    uasset_open_options open_options;
    open_options.struct_size = 0xAAAAAAAAU;
    open_options.verify_saved_hash = 0xAAU;
    uasset_open_options_init(&open_options);
    CHECK(open_options.struct_size == static_cast<std::uint32_t>(sizeof(uasset_open_options)));
    CHECK(open_options.verify_saved_hash == 0U);

    uasset_write_options write_options;
    write_options.struct_size = 0xAAAAAAAAU;
    write_options.verify_after_write = 0U;
    write_options.verify_saved_hash = 0U;
    uasset_write_options_init(&write_options);
    CHECK(write_options.struct_size == static_cast<std::uint32_t>(sizeof(uasset_write_options)));
    CHECK(write_options.verify_after_write == 1U);
    CHECK(write_options.verify_saved_hash == 1U);

    uasset_error error;
    std::memset(&error, 0xAA, sizeof(error));
    uasset_error_clear(&error);
    CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(error.code == UASSET_OK);
    CHECK(error.category[0] == '\0');
    CHECK(error.message[0] == '\0');
    CHECK(error.section[0] == '\0');
    CHECK(error.has_offset == 0U);
}

void test_creation_queries_and_references() {
    uasset_error error;
    uasset_package* package = nullptr;
    CHECK(create_standard_package(2U, false, &package, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    CHECK(uasset_package_name_count(package) == 7U);
    CHECK(uasset_package_import_count(package) == 2U);
    CHECK(uasset_package_export_count(package) == 2U);
    CHECK(uasset_package_depends_export_count(package) == 2U);
    CHECK(uasset_package_soft_package_reference_count(package) == 0U);
    CHECK(uasset_package_soft_object_path_count(package) == 0U);
    CHECK(uasset_package_diagnostic_count(package) == 0U);

    const char* expected_names[7] = {"None",   "/Script/CoreUObject", "Package", "Class",
                                     "Object", "TestAsset",           "TestProp"};
    for (std::uint32_t index = 0; index < 7U; ++index) {
        uasset_string value{};
        const uasset_status status = uasset_package_get_name(package, index, &value, &error);
        CHECK(status == UASSET_OK);
        CHECK(error.code == UASSET_OK);
        CHECK(read_uasset_string(&value) == expected_names[index]);
    }

    uasset_string resolved_name{};
    const uasset_name_ref test_asset_name{5, 0};
    CHECK(uasset_package_resolve_name(package, test_asset_name, &resolved_name, &error) ==
          UASSET_OK);
    CHECK(read_uasset_string(&resolved_name) == "TestAsset");

    uasset_import_info import_info{};
    CHECK(uasset_package_get_import(package, 0U, &import_info, &error) == UASSET_OK);
    CHECK(import_info.class_package.index == 1);
    CHECK(import_info.class_name.index == 2);
    CHECK(import_info.outer_index == 0);
    CHECK(import_info.object_name.index == 1);
    CHECK(import_info.has_package_name == 0U);
    CHECK(import_info.import_optional == 0U);

    CHECK(uasset_package_get_import(package, 1U, &import_info, &error) == UASSET_OK);
    CHECK(import_info.class_package.index == 1);
    CHECK(import_info.class_name.index == 3);
    CHECK(import_info.outer_index == -1);
    CHECK(import_info.object_name.index == 4);
    CHECK(uasset_package_get_import(package, 2U, &import_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_export_info export_info{};
    CHECK(uasset_package_get_export(package, 0U, &export_info, &error) == UASSET_OK);
    CHECK(export_info.class_index == -2);
    CHECK(export_info.outer_index == 0);
    CHECK(export_info.object_name.index == 5);
    CHECK(export_info.serial_size == 13);
    CHECK(export_info.has_script_offsets == 1U);
    CHECK(export_info.script_serialization_start_offset == 0);
    CHECK(export_info.script_serialization_end_offset == 9);

    CHECK(uasset_package_get_export(package, 1U, &export_info, &error) == UASSET_OK);
    CHECK(export_info.outer_index == 1);
    CHECK(export_info.object_name.index == 6);
    CHECK(uasset_package_get_export(package, 2U, &export_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    for (std::uint32_t index = 0; index < 2U; ++index) {
        const std::uint8_t* payload = nullptr;
        std::size_t payload_size = 0;
        CHECK(uasset_package_get_export_payload(package, index, &payload, &payload_size, &error) ==
              UASSET_OK);
        CHECK(payload != nullptr);
        CHECK(payload_size == sizeof(kBasePayload));
        CHECK(std::memcmp(payload, kBasePayload, sizeof(kBasePayload)) == 0);
    }

    uasset_reference_kind kind = UASSET_REFERENCE_NULL;
    std::int32_t resolved_index = -1;
    const std::int32_t indexes[6] = {0, 1, 2, -2, -3, 3};
    const uasset_reference_kind expected_kinds[6] = {
        UASSET_REFERENCE_NULL,   UASSET_REFERENCE_EXPORT,  UASSET_REFERENCE_EXPORT,
        UASSET_REFERENCE_IMPORT, UASSET_REFERENCE_INVALID, UASSET_REFERENCE_INVALID};
    for (std::size_t index = 0; index < 6U; ++index) {
        const uasset_status status = uasset_package_classify_reference(
            package, indexes[index], &kind, &resolved_index, &error);
        CHECK(status == UASSET_OK);
        CHECK(kind == expected_kinds[index]);
        if (index == 1U) {
            CHECK(resolved_index == 0);
        } else if (index == 2U) {
            CHECK(resolved_index == 1);
        } else if (index == 3U) {
            CHECK(resolved_index == 1);
        }
    }

    const char* expected_paths[4] = {"", "TestAsset", "TestAsset:TestProp",
                                     "/Script/CoreUObject.Object"};
    const std::int32_t path_indexes[4] = {0, 1, 2, -2};
    for (std::size_t index = 0; index < 4U; ++index) {
        uasset_string path{};
        const uasset_status status =
            uasset_package_resolve_reference(package, path_indexes[index], &path, &error);
        CHECK(status == UASSET_OK);
        CHECK(read_uasset_string(&path) == expected_paths[index]);
    }
    uasset_string bad_path{};
    CHECK(uasset_package_resolve_reference(package, 3, &bad_path, &error) != UASSET_OK);
    CHECK(error.code != UASSET_OK);
    uasset_string_release(&bad_path);

    for (std::uint32_t index = 0; index < 2U; ++index) {
        CHECK(uasset_package_depends_count(package, index, &error) == 0U);
        CHECK(error.code == UASSET_OK);
    }
    CHECK(uasset_package_depends_count(package, 2U, &error) == 0U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    std::int32_t dependency = 0;
    CHECK(uasset_package_get_depends(package, 0U, 0U, &dependency, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_name_ref soft_name{};
    CHECK(uasset_package_get_soft_package_reference(package, 0U, &soft_name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string soft_path{};
    CHECK(uasset_package_get_soft_object_path(package, 0U, &soft_path, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string_release(&soft_path);

    uasset_severity severity = UASSET_SEVERITY_INFO;
    uasset_string diagnostic{};
    CHECK(uasset_package_get_diagnostic(package, 0U, &severity, &diagnostic, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string_release(&diagnostic);

    uasset_package_info info{};
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(uasset_package_info)));
    CHECK(info.name_count == 7U);
    CHECK(info.import_count == 2U);
    CHECK(info.export_count == 2U);
    CHECK(info.depends_export_count == 2U);
    CHECK(info.soft_package_reference_count == 0U);
    CHECK(info.soft_object_path_count == 0U);
    CHECK(info.has_saved_hash == 1U);
    CHECK(info.package_flags == 0U);

    CHECK(uasset_package_set_package_flags(package, 0x00000080U, &error) == UASSET_OK);
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.package_flags == 0x00000080U);
    CHECK(info.effective_package_flags == 0x00000080U);

    CHECK(uasset_package_set_package_flags(package, 0x00002000U, &error) ==
          UASSET_ERROR_UNSUPPORTED_UNVERSIONED);
    CHECK(uasset_package_set_package_flags(package, 0x00000200U, &error) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);
    CHECK(uasset_package_set_package_flags(package, 0x80000000U, &error) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.package_flags == 0x00000080U);

    CHECK(uasset_package_set_export_payload(package, 0U, kModifiedPayload, sizeof(kModifiedPayload),
                                            0, 9, &error) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(package, 1U, kExpandedPayload, sizeof(kExpandedPayload),
                                            2, 15, &error) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(package, 2U, kModifiedPayload, sizeof(kModifiedPayload),
                                            0, 9, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_export_payload(package, 0U, kModifiedPayload, sizeof(kModifiedPayload),
                                            -1, 9, &error) == UASSET_ERROR_INVALID_ARGUMENT);

    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_UNSUPPORTED_OPERATION);

    /* Successful calls clear the error output. */
    error.code = UASSET_ERROR_INTERNAL;
    error.message[0] = 'x';
    error.message[1] = '\0';
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(error.message[0] == '\0');

    uasset_package_release(package);
}

void test_roundtrip_and_file(const char* output_path) {
    uasset_error error;
    uasset_package* package = nullptr;
    CHECK(create_standard_package(2U, false, &package, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    CHECK(uasset_package_set_package_flags(package, 0x00000080U, &error) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(package, 0U, kModifiedPayload, sizeof(kModifiedPayload),
                                            0, 9, &error) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(package, 1U, kExpandedPayload, sizeof(kExpandedPayload),
                                            2, 15, &error) == UASSET_OK);

    uasset_write_options write_options;
    uasset_write_options_init(&write_options);
    uasset_open_options open_options;
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;

    std::uint8_t* first_bytes = nullptr;
    std::size_t first_size = 0;
    CHECK(uasset_package_write_memory(package, &write_options, &first_bytes, &first_size, &error) ==
          UASSET_OK);
    CHECK(first_bytes != nullptr);
    CHECK(first_size > 32U);
    if (first_bytes == nullptr) {
        uasset_package_release(package);
        return;
    }

    uasset_package* reopened =
        uasset_package_open_memory(first_bytes, first_size, &open_options, &error);
    CHECK(reopened != nullptr);
    CHECK(error.code == UASSET_OK);
    if (reopened == nullptr) {
        uasset_buffer_release(first_bytes);
        uasset_package_release(package);
        return;
    }

    CHECK(uasset_package_validate(reopened, 1U, &error) == UASSET_OK);

    uasset_package_info info{};
    CHECK(uasset_package_get_info(reopened, &info, &error) == UASSET_OK);
    CHECK(info.name_count == 7U);
    CHECK(info.import_count == 2U);
    CHECK(info.export_count == 2U);
    CHECK(info.depends_export_count == 2U);
    CHECK(info.has_saved_hash == 1U);
    CHECK(info.saved_hash_verified == 1U);
    CHECK(info.package_flags == 0x00000080U);
    bool hash_nonzero = false;
    for (std::size_t index = 0; index < 20U; ++index) {
        if (info.saved_hash[index] != 0U) {
            hash_nonzero = true;
        }
    }
    CHECK(hash_nonzero);

    const std::uint8_t* expected_payloads[2] = {kModifiedPayload, kExpandedPayload};
    const std::size_t expected_sizes[2] = {sizeof(kModifiedPayload), sizeof(kExpandedPayload)};
    for (std::uint32_t index = 0; index < 2U; ++index) {
        const std::uint8_t* payload = nullptr;
        std::size_t payload_size = 0;
        CHECK(uasset_package_get_export_payload(reopened, index, &payload, &payload_size, &error) ==
              UASSET_OK);
        CHECK(payload_size == expected_sizes[index]);
        CHECK(std::memcmp(payload, expected_payloads[index], expected_sizes[index]) == 0);
    }

    uasset_export_info export_info{};
    CHECK(uasset_package_get_export(reopened, 1U, &export_info, &error) == UASSET_OK);
    CHECK(export_info.serial_size == 20);
    CHECK(export_info.script_serialization_start_offset == 2);
    CHECK(export_info.script_serialization_end_offset == 15);

    CHECK(uasset_package_get_export(reopened, 0U, &export_info, &error) == UASSET_OK);
    const std::int64_t payload_offset = export_info.serial_offset;

    uasset_reference_kind kind = UASSET_REFERENCE_NULL;
    std::int32_t resolved_index = -1;
    CHECK(uasset_package_classify_reference(reopened, -2, &kind, &resolved_index, &error) ==
          UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_IMPORT);
    CHECK(resolved_index == 1);

    uasset_string path{};
    CHECK(uasset_package_resolve_reference(reopened, 2, &path, &error) == UASSET_OK);
    CHECK(read_uasset_string(&path) == "TestAsset:TestProp");

    /* A reopened package serializes byte-identically. */
    std::uint8_t* second_bytes = nullptr;
    std::size_t second_size = 0;
    CHECK(uasset_package_write_memory(reopened, &write_options, &second_bytes, &second_size,
                                      &error) == UASSET_OK);
    if (second_bytes != nullptr) {
        bool identical =
            first_size == second_size && std::memcmp(first_bytes, second_bytes, first_size) == 0;
        if (!identical) {
            std::cerr << "byte-identical roundtrip mismatch: first size " << first_size
                      << ", second size " << second_size << "\n";
            const std::size_t common = first_size < second_size ? first_size : second_size;
            for (std::size_t index = 0; index < common; ++index) {
                if (first_bytes[index] != second_bytes[index]) {
                    std::cerr << "first differing byte at offset " << index << ": "
                              << static_cast<unsigned int>(first_bytes[index]) << " vs "
                              << static_cast<unsigned int>(second_bytes[index]) << "\n";
                    break;
                }
            }
        }
        CHECK(identical);
        uasset_buffer_release(second_bytes);
    }

    /* Write to a file, reopen from disk, and verify the same data. */
    CHECK(uasset_package_write_file(reopened, output_path, &write_options, &error) == UASSET_OK);
    uasset_package* from_file = uasset_package_open_file(output_path, &open_options, &error);
    CHECK(from_file != nullptr);
    CHECK(error.code == UASSET_OK);
    if (from_file != nullptr) {
        CHECK(uasset_package_validate(from_file, 1U, &error) == UASSET_OK);
        CHECK(uasset_package_export_count(from_file) == 2U);
        CHECK(uasset_package_get_info(from_file, &info, &error) == UASSET_OK);
        CHECK(info.saved_hash_verified == 1U);
        for (std::uint32_t index = 0; index < 2U; ++index) {
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0;
            CHECK(uasset_package_get_export_payload(from_file, index, &payload, &payload_size,
                                                    &error) == UASSET_OK);
            CHECK(payload_size == expected_sizes[index]);
            CHECK(std::memcmp(payload, expected_payloads[index], expected_sizes[index]) == 0);
        }
        CHECK(uasset_package_write_file(from_file, output_path, &write_options, &error) ==
              UASSET_OK);
        uasset_package_release(from_file);
    }

    /* Tampered bytes fail hash verification on open and validation. */
    if (payload_offset >= 0 && static_cast<std::uint64_t>(payload_offset) < first_size) {
        std::vector<std::uint8_t> tampered(first_bytes, first_bytes + first_size);
        tampered[static_cast<std::size_t>(payload_offset)] ^= 0xFFU;
        uasset_error tampered_error;
        uasset_package* rejected = uasset_package_open_memory(tampered.data(), tampered.size(),
                                                              &open_options, &tampered_error);
        CHECK(rejected == nullptr);
        CHECK(tampered_error.code == UASSET_ERROR_HASH_MISMATCH);
        CHECK(tampered_error.category[0] != '\0');
        CHECK(tampered_error.message[0] != '\0');

        uasset_open_options unchecked_options;
        uasset_open_options_init(&unchecked_options);
        uasset_package* unchecked = uasset_package_open_memory(tampered.data(), tampered.size(),
                                                               &unchecked_options, &error);
        CHECK(unchecked != nullptr);
        if (unchecked != nullptr) {
            CHECK(uasset_package_validate(unchecked, 1U, &error) == UASSET_ERROR_HASH_MISMATCH);
            uasset_package_release(unchecked);
        }
    }

    uasset_package_release(reopened);
    uasset_package_release(package);
    uasset_buffer_release(first_bytes);
}

void test_diagnostics() {
    uasset_error error;
    uasset_package* package = nullptr;
    CHECK(create_standard_package(2U, true, &package, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    uasset_write_options write_options;
    uasset_write_options_init(&write_options);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const uasset_status write_status =
        uasset_package_write_memory(package, &write_options, &bytes, &size, &error);
    CHECK(write_status == UASSET_OK);
    uasset_open_options open_options;
    uasset_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    if (write_status == UASSET_OK && bytes != nullptr) {
        uasset_package* reopened = uasset_package_open_memory(bytes, size, &open_options, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            const std::uint32_t count = uasset_package_diagnostic_count(reopened);
            CHECK(count >= 1U);
            if (count >= 1U) {
                uasset_severity severity = UASSET_SEVERITY_INFO;
                uasset_string message{};
                CHECK(uasset_package_get_diagnostic(reopened, 0U, &severity, &message, &error) ==
                      UASSET_OK);
                CHECK(severity == UASSET_SEVERITY_WARNING);
                const std::string text = read_uasset_string(&message);
                CHECK(text.find("Duplicate") != std::string::npos);
                uasset_string out_of_range{};
                CHECK(uasset_package_get_diagnostic(reopened, count, &severity, &out_of_range,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
                uasset_string_release(&out_of_range);
            }
            uasset_package_release(reopened);
        }
        uasset_buffer_release(bytes);
    }
    uasset_package_release(package);
}

void test_error_handling() {
    uasset_error error;
    const std::uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};

    uasset_error_clear(&error);
    uasset_package* package = uasset_package_open_memory(garbage, sizeof(garbage), nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code != UASSET_OK);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');

    uasset_package* missing_package = uasset_package_open_memory(nullptr, 8U, nullptr, &error);
    CHECK(missing_package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    package = uasset_package_open_file(nullptr, nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    package = uasset_package_open_file("", nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_open_options bad_open_options;
    uasset_open_options_init(&bad_open_options);
    bad_open_options.struct_size = 1U;
    package = uasset_package_open_memory(garbage, sizeof(garbage), &bad_open_options, &error);
    CHECK(package == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    package = uasset_package_create(&error);
    CHECK(package != nullptr);
    CHECK(error.code == UASSET_OK);
    if (package == nullptr) {
        return;
    }

    uasset_write_options bad_write_options;
    uasset_write_options_init(&bad_write_options);
    bad_write_options.struct_size = 1U;
    std::uint8_t* out_data = nullptr;
    std::size_t out_size = 0;
    CHECK(uasset_package_write_memory(package, &bad_write_options, &out_data, &out_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_write_file(package, "unused.uasset", &bad_write_options, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package_info info{};
    uasset_import_info import_info{};
    uasset_export_info export_info{};
    uasset_name_ref soft_name{};
    uasset_string text{};
    uasset_reference_kind kind = UASSET_REFERENCE_NULL;
    std::int32_t resolved_index = 0;
    std::uint32_t name_index = 0;

    CHECK(uasset_package_get_info(nullptr, &info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_info(package, nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_name(nullptr, 0U, &text, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_name(package, 99U, &text, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_name(nullptr, uasset_name_ref{0, 0}, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_name(package, uasset_name_ref{99, 0}, &text, &error) != UASSET_OK);
    CHECK(uasset_package_get_import(nullptr, 0U, &import_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_export(nullptr, 0U, &export_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    const std::uint8_t* payload = nullptr;
    CHECK(uasset_package_get_export_payload(nullptr, 0U, &payload, &out_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_classify_reference(nullptr, 0, &kind, &resolved_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_resolve_reference(nullptr, 0, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_depends(nullptr, 0U, 0U, &resolved_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_soft_package_reference(nullptr, 0U, &soft_name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_soft_object_path(nullptr, 0U, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_severity severity = UASSET_SEVERITY_INFO;
    CHECK(uasset_package_get_diagnostic(nullptr, 0U, &severity, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate(nullptr, 0U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_export_payload(nullptr, 0U, garbage, sizeof(garbage), 0, 0, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_set_package_flags(nullptr, 0U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_name(nullptr, "X", &name_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_name(package, nullptr, &name_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_import(nullptr, &import_info, &name_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_add_export(nullptr, &export_info, garbage, sizeof(garbage), &name_index,
                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_write_memory(nullptr, nullptr, &out_data, &out_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_write_memory(package, nullptr, nullptr, &out_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_write_file(nullptr, "unused.uasset", nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_string_release(&text);
    uasset_package_release(package);
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = "abi_consumer_cpp_output.uasset";
    if (argc > 1 && argv[1] != nullptr) {
        output_path = argv[1];
    }

    test_version_and_options();
    test_creation_queries_and_references();
    test_roundtrip_and_file(output_path);
    test_diagnostics();
    test_error_handling();

    if (GFailures == 0) {
        std::cout << "[PASS] integration.cpp.abi_consumer\n";
        return 0;
    }
    std::cerr << GFailures << " C++ ABI consumer check(s) failed\n";
    return 1;
}
