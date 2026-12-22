#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++g_failures;
    }
}

#define CHECK(expression) check_impl((expression), #expression, __LINE__)

const std::uint8_t kBasePayload[13] = {0};
const std::uint8_t kModifiedPayload[13] = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
const std::uint8_t kExpandedPayload[20] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,
                                           10, 11, 12, 13, 14, 15, 16, 17, 18, 19};

std::string read_lu_string(lu_string* value) {
    std::string text;
    if (value->data != nullptr) {
        text.assign(value->data, value->length);
    }
    lu_string_release(value);
    return text;
}

bool create_standard_package(std::uint32_t export_count, bool duplicate_names,
                             lu_package** out_package, lu_error* error) {
    lu_package* package = lu_package_create(error);
    if (package == nullptr) {
        return false;
    }

    const char* names[7] = {
        "None", "/Script/CoreUObject", "Package", "Class",
        "Object", "TestAsset", "TestProp"
    };
    std::uint32_t name_indexes[7] = {0};
    for (std::uint32_t index = 0; index < 7U; ++index) {
        const lu_status status =
            lu_package_add_name(package, names[index], &name_indexes[index], error);
        if (status != LU_OK) {
            lu_package_release(package);
            return false;
        }
    }

    lu_import_info package_import{};
    package_import.class_package.index = static_cast<std::int32_t>(name_indexes[1]);
    package_import.class_name.index = static_cast<std::int32_t>(name_indexes[2]);
    package_import.outer_index = 0;
    package_import.object_name.index = static_cast<std::int32_t>(name_indexes[1]);
    package_import.package_name.index = 0;
    package_import.has_package_name = 0U;
    package_import.import_optional = 0U;
    std::uint32_t import_index = 0;
    if (lu_package_add_import(package, &package_import, &import_index, error) != LU_OK ||
        import_index != 0U) {
        lu_package_release(package);
        return false;
    }

    lu_import_info object_import{};
    object_import.class_package.index = static_cast<std::int32_t>(name_indexes[1]);
    object_import.class_name.index = static_cast<std::int32_t>(name_indexes[3]);
    object_import.outer_index = -1;
    object_import.object_name.index = static_cast<std::int32_t>(name_indexes[4]);
    object_import.package_name.index = 0;
    object_import.has_package_name = 0U;
    object_import.import_optional = 0U;
    if (lu_package_add_import(package, &object_import, &import_index, error) != LU_OK ||
        import_index != 1U) {
        lu_package_release(package);
        return false;
    }

    for (std::uint32_t index = 0; index < export_count; ++index) {
        lu_export_info export_info{};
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
        const lu_status status = lu_package_add_export(
            package, &export_info, kBasePayload, sizeof(kBasePayload), &export_index, error);
        if (status != LU_OK || export_index != index) {
            lu_package_release(package);
            return false;
        }
    }

    *out_package = package;
    return true;
}

void test_version_and_options() {
    CHECK(lu_project_name() != nullptr);
    CHECK(std::string(lu_project_name()) == "libuasset");
    CHECK(lu_version_string() != nullptr);
    CHECK(std::string(lu_version_string()).size() > 0U);
    CHECK(lu_status_name(LU_OK) != nullptr);
    CHECK(std::string(lu_status_name(LU_OK)) == "ok");
    CHECK(lu_status_name(LU_ERROR_INVALID_ARGUMENT) != nullptr);
    CHECK(std::string(lu_status_name(LU_ERROR_INVALID_ARGUMENT)) == "invalid-argument");
    CHECK(std::string(lu_status_name(LU_ERROR_HASH_MISMATCH)) == "hash-mismatch");
    CHECK(std::string(lu_status_name(LU_ERROR_INTERNAL)) == "internal-error");

    lu_string empty_string{};
    CHECK(empty_string.data == nullptr);
    lu_string_release(&empty_string);
    lu_string_release(nullptr);
    lu_buffer_release(nullptr);
    lu_package_release(nullptr);
    lu_error_clear(nullptr);
    lu_open_options_init(nullptr);
    lu_write_options_init(nullptr);

    lu_open_options open_options;
    open_options.struct_size = 0xAAAAAAAAU;
    open_options.verify_saved_hash = 0xAAU;
    lu_open_options_init(&open_options);
    CHECK(open_options.struct_size == static_cast<std::uint32_t>(sizeof(lu_open_options)));
    CHECK(open_options.verify_saved_hash == 0U);

    lu_write_options write_options;
    write_options.struct_size = 0xAAAAAAAAU;
    write_options.verify_after_write = 0U;
    write_options.verify_saved_hash = 0U;
    lu_write_options_init(&write_options);
    CHECK(write_options.struct_size == static_cast<std::uint32_t>(sizeof(lu_write_options)));
    CHECK(write_options.verify_after_write == 1U);
    CHECK(write_options.verify_saved_hash == 1U);

    lu_error error;
    std::memset(&error, 0xAA, sizeof(error));
    lu_error_clear(&error);
    CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(lu_error)));
    CHECK(error.code == LU_OK);
    CHECK(error.category[0] == '\0');
    CHECK(error.message[0] == '\0');
    CHECK(error.section[0] == '\0');
    CHECK(error.has_offset == 0U);
}

void test_creation_queries_and_references() {
    lu_error error;
    lu_package* package = nullptr;
    CHECK(create_standard_package(2U, false, &package, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    CHECK(lu_package_name_count(package) == 7U);
    CHECK(lu_package_import_count(package) == 2U);
    CHECK(lu_package_export_count(package) == 2U);
    CHECK(lu_package_depends_export_count(package) == 2U);
    CHECK(lu_package_soft_package_reference_count(package) == 0U);
    CHECK(lu_package_soft_object_path_count(package) == 0U);
    CHECK(lu_package_diagnostic_count(package) == 0U);

    const char* expected_names[7] = {
        "None", "/Script/CoreUObject", "Package", "Class",
        "Object", "TestAsset", "TestProp"
    };
    for (std::uint32_t index = 0; index < 7U; ++index) {
        lu_string value{};
        const lu_status status = lu_package_get_name(package, index, &value, &error);
        CHECK(status == LU_OK);
        CHECK(error.code == LU_OK);
        CHECK(read_lu_string(&value) == expected_names[index]);
    }

    lu_string resolved_name{};
    const lu_name_ref test_asset_name{5, 0};
    CHECK(lu_package_resolve_name(package, test_asset_name, &resolved_name, &error) == LU_OK);
    CHECK(read_lu_string(&resolved_name) == "TestAsset");

    lu_import_info import_info{};
    CHECK(lu_package_get_import(package, 0U, &import_info, &error) == LU_OK);
    CHECK(import_info.class_package.index == 1);
    CHECK(import_info.class_name.index == 2);
    CHECK(import_info.outer_index == 0);
    CHECK(import_info.object_name.index == 1);
    CHECK(import_info.has_package_name == 0U);
    CHECK(import_info.import_optional == 0U);

    CHECK(lu_package_get_import(package, 1U, &import_info, &error) == LU_OK);
    CHECK(import_info.class_package.index == 1);
    CHECK(import_info.class_name.index == 3);
    CHECK(import_info.outer_index == -1);
    CHECK(import_info.object_name.index == 4);
    CHECK(lu_package_get_import(package, 2U, &import_info, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    lu_export_info export_info{};
    CHECK(lu_package_get_export(package, 0U, &export_info, &error) == LU_OK);
    CHECK(export_info.class_index == -2);
    CHECK(export_info.outer_index == 0);
    CHECK(export_info.object_name.index == 5);
    CHECK(export_info.serial_size == 13);
    CHECK(export_info.has_script_offsets == 1U);
    CHECK(export_info.script_serialization_start_offset == 0);
    CHECK(export_info.script_serialization_end_offset == 9);

    CHECK(lu_package_get_export(package, 1U, &export_info, &error) == LU_OK);
    CHECK(export_info.outer_index == 1);
    CHECK(export_info.object_name.index == 6);
    CHECK(lu_package_get_export(package, 2U, &export_info, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    for (std::uint32_t index = 0; index < 2U; ++index) {
        const std::uint8_t* payload = nullptr;
        std::size_t payload_size = 0;
        CHECK(lu_package_get_export_payload(package, index, &payload, &payload_size, &error) ==
              LU_OK);
        CHECK(payload != nullptr);
        CHECK(payload_size == sizeof(kBasePayload));
        CHECK(std::memcmp(payload, kBasePayload, sizeof(kBasePayload)) == 0);
    }

    lu_reference_kind kind = LU_REFERENCE_NULL;
    std::int32_t resolved_index = -1;
    const std::int32_t indexes[6] = {0, 1, 2, -2, -3, 3};
    const lu_reference_kind expected_kinds[6] = {
        LU_REFERENCE_NULL, LU_REFERENCE_EXPORT, LU_REFERENCE_EXPORT,
        LU_REFERENCE_IMPORT, LU_REFERENCE_INVALID, LU_REFERENCE_INVALID
    };
    for (std::size_t index = 0; index < 6U; ++index) {
        const lu_status status = lu_package_classify_reference(
            package, indexes[index], &kind, &resolved_index, &error);
        CHECK(status == LU_OK);
        CHECK(kind == expected_kinds[index]);
        if (index == 0U) {
            CHECK(resolved_index == 0);
        } else if (index == 1U) {
            CHECK(resolved_index == 0);
        } else if (index == 2U) {
            CHECK(resolved_index == 1);
        } else if (index == 3U) {
            CHECK(resolved_index == 1);
        }
    }

    const char* expected_paths[4] = {
        "", "TestAsset", "TestAsset:TestProp", "/Script/CoreUObject.Object"
    };
    const std::int32_t path_indexes[4] = {0, 1, 2, -2};
    for (std::size_t index = 0; index < 4U; ++index) {
        lu_string path{};
        const lu_status status = lu_package_resolve_reference(package, path_indexes[index],
                                                              &path, &error);
        CHECK(status == LU_OK);
        CHECK(read_lu_string(&path) == expected_paths[index]);
    }
    lu_string bad_path{};
    CHECK(lu_package_resolve_reference(package, 3, &bad_path, &error) != LU_OK);
    CHECK(error.code != LU_OK);
    lu_string_release(&bad_path);

    for (std::uint32_t index = 0; index < 2U; ++index) {
        CHECK(lu_package_depends_count(package, index, &error) == 0U);
        CHECK(error.code == LU_OK);
    }
    CHECK(lu_package_depends_count(package, 2U, &error) == 0U);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    std::int32_t dependency = 0;
    CHECK(lu_package_get_depends(package, 0U, 0U, &dependency, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    lu_name_ref soft_name{};
    CHECK(lu_package_get_soft_package_reference(package, 0U, &soft_name, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_string soft_path{};
    CHECK(lu_package_get_soft_object_path(package, 0U, &soft_path, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&soft_path);

    lu_severity severity = LU_SEVERITY_INFO;
    lu_string diagnostic{};
    CHECK(lu_package_get_diagnostic(package, 0U, &severity, &diagnostic, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_string_release(&diagnostic);

    lu_package_info info{};
    CHECK(lu_package_get_info(package, &info, &error) == LU_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(lu_package_info)));
    CHECK(info.name_count == 7U);
    CHECK(info.import_count == 2U);
    CHECK(info.export_count == 2U);
    CHECK(info.depends_export_count == 2U);
    CHECK(info.soft_package_reference_count == 0U);
    CHECK(info.soft_object_path_count == 0U);
    CHECK(info.has_saved_hash == 1U);
    CHECK(info.package_flags == 0U);

    CHECK(lu_package_set_package_flags(package, 0x00000080U, &error) == LU_OK);
    CHECK(lu_package_get_info(package, &info, &error) == LU_OK);
    CHECK(info.package_flags == 0x00000080U);
    CHECK(info.effective_package_flags == 0x00000080U);

    CHECK(lu_package_set_package_flags(package, 0x00002000U, &error) ==
          LU_ERROR_UNSUPPORTED_UNVERSIONED);
    CHECK(lu_package_set_package_flags(package, 0x00000200U, &error) ==
          LU_ERROR_UNSUPPORTED_COOKED);
    CHECK(lu_package_set_package_flags(package, 0x80000000U, &error) ==
          LU_ERROR_UNSUPPORTED_COOKED);
    CHECK(lu_package_get_info(package, &info, &error) == LU_OK);
    CHECK(info.package_flags == 0x00000080U);

    CHECK(lu_package_set_export_payload(package, 0U, kModifiedPayload,
                                        sizeof(kModifiedPayload), 0, 9, &error) == LU_OK);
    CHECK(lu_package_set_export_payload(package, 1U, kExpandedPayload,
                                        sizeof(kExpandedPayload), 2, 15, &error) == LU_OK);
    CHECK(lu_package_set_export_payload(package, 2U, kModifiedPayload,
                                        sizeof(kModifiedPayload), 0, 9, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_set_export_payload(package, 0U, kModifiedPayload,
                                        sizeof(kModifiedPayload), -1, 9, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    CHECK(lu_package_validate(package, 0U, &error) == LU_OK);
    CHECK(lu_package_validate(package, 1U, &error) == LU_OK);

    /* Successful calls clear the error output. */
    error.code = LU_ERROR_INTERNAL;
    error.message[0] = 'x';
    error.message[1] = '\0';
    CHECK(lu_package_get_info(package, &info, &error) == LU_OK);
    CHECK(error.code == LU_OK);
    CHECK(error.message[0] == '\0');

    lu_package_release(package);
}

void test_roundtrip_and_file(const char* output_path) {
    lu_error error;
    lu_package* package = nullptr;
    CHECK(create_standard_package(2U, false, &package, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    CHECK(lu_package_set_package_flags(package, 0x00000080U, &error) == LU_OK);
    CHECK(lu_package_set_export_payload(package, 0U, kModifiedPayload,
                                        sizeof(kModifiedPayload), 0, 9, &error) == LU_OK);
    CHECK(lu_package_set_export_payload(package, 1U, kExpandedPayload,
                                        sizeof(kExpandedPayload), 2, 15, &error) == LU_OK);

    lu_write_options write_options;
    lu_write_options_init(&write_options);
    lu_open_options open_options;
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;

    std::uint8_t* first_bytes = nullptr;
    std::size_t first_size = 0;
    CHECK(lu_package_write_memory(package, &write_options, &first_bytes, &first_size, &error) ==
          LU_OK);
    CHECK(first_bytes != nullptr);
    CHECK(first_size > 32U);
    if (first_bytes == nullptr) {
        lu_package_release(package);
        return;
    }

    lu_package* reopened = lu_package_open_memory(first_bytes, first_size, &open_options, &error);
    CHECK(reopened != nullptr);
    CHECK(error.code == LU_OK);
    if (reopened == nullptr) {
        lu_buffer_release(first_bytes);
        lu_package_release(package);
        return;
    }

    CHECK(lu_package_validate(reopened, 1U, &error) == LU_OK);

    lu_package_info info{};
    CHECK(lu_package_get_info(reopened, &info, &error) == LU_OK);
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
        CHECK(lu_package_get_export_payload(reopened, index, &payload, &payload_size, &error) ==
              LU_OK);
        CHECK(payload_size == expected_sizes[index]);
        CHECK(std::memcmp(payload, expected_payloads[index], expected_sizes[index]) == 0);
    }

    lu_export_info export_info{};
    CHECK(lu_package_get_export(reopened, 1U, &export_info, &error) == LU_OK);
    CHECK(export_info.serial_size == 20);
    CHECK(export_info.script_serialization_start_offset == 2);
    CHECK(export_info.script_serialization_end_offset == 15);

    CHECK(lu_package_get_export(reopened, 0U, &export_info, &error) == LU_OK);
    const std::int64_t payload_offset = export_info.serial_offset;

    lu_reference_kind kind = LU_REFERENCE_NULL;
    std::int32_t resolved_index = -1;
    CHECK(lu_package_classify_reference(reopened, -2, &kind, &resolved_index, &error) == LU_OK);
    CHECK(kind == LU_REFERENCE_IMPORT);
    CHECK(resolved_index == 1);

    lu_string path{};
    CHECK(lu_package_resolve_reference(reopened, 2, &path, &error) == LU_OK);
    CHECK(read_lu_string(&path) == "TestAsset:TestProp");

    /* A reopened package serializes byte-identically. */
    std::uint8_t* second_bytes = nullptr;
    std::size_t second_size = 0;
    CHECK(lu_package_write_memory(reopened, &write_options, &second_bytes, &second_size, &error) ==
          LU_OK);
    if (second_bytes != nullptr) {
        bool identical = first_size == second_size &&
                         std::memcmp(first_bytes, second_bytes, first_size) == 0;
        if (!identical) {
            std::cerr << "byte-identical roundtrip mismatch: first size " << first_size
                      << ", second size " << second_size << "\n";
            const std::size_t common =
                first_size < second_size ? first_size : second_size;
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
        lu_buffer_release(second_bytes);
    }

    /* Write to a file, reopen from disk, and verify the same data. */
    CHECK(lu_package_write_file(reopened, output_path, &write_options, &error) == LU_OK);
    lu_package* from_file = lu_package_open_file(output_path, &open_options, &error);
    CHECK(from_file != nullptr);
    CHECK(error.code == LU_OK);
    if (from_file != nullptr) {
        CHECK(lu_package_validate(from_file, 1U, &error) == LU_OK);
        CHECK(lu_package_export_count(from_file) == 2U);
        CHECK(lu_package_get_info(from_file, &info, &error) == LU_OK);
        CHECK(info.saved_hash_verified == 1U);
        for (std::uint32_t index = 0; index < 2U; ++index) {
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0;
            CHECK(lu_package_get_export_payload(from_file, index, &payload, &payload_size,
                                                &error) == LU_OK);
            CHECK(payload_size == expected_sizes[index]);
            CHECK(std::memcmp(payload, expected_payloads[index], expected_sizes[index]) == 0);
        }
        CHECK(lu_package_write_file(from_file, output_path, &write_options, &error) == LU_OK);
        lu_package_release(from_file);
    }

    /* Tampered bytes fail hash verification on open and validation. */
    if (payload_offset >= 0 && static_cast<std::uint64_t>(payload_offset) < first_size) {
        std::vector<std::uint8_t> tampered(first_bytes, first_bytes + first_size);
        tampered[static_cast<std::size_t>(payload_offset)] ^= 0xFFU;
        lu_error tampered_error;
        lu_package* rejected =
            lu_package_open_memory(tampered.data(), tampered.size(), &open_options,
                                   &tampered_error);
        CHECK(rejected == nullptr);
        CHECK(tampered_error.code == LU_ERROR_HASH_MISMATCH);
        CHECK(tampered_error.category[0] != '\0');
        CHECK(tampered_error.message[0] != '\0');

        lu_open_options unchecked_options;
        lu_open_options_init(&unchecked_options);
        lu_package* unchecked = lu_package_open_memory(tampered.data(), tampered.size(),
                                                       &unchecked_options, &error);
        CHECK(unchecked != nullptr);
        if (unchecked != nullptr) {
            CHECK(lu_package_validate(unchecked, 1U, &error) == LU_ERROR_HASH_MISMATCH);
            lu_package_release(unchecked);
        }
    }

    lu_package_release(reopened);
    lu_package_release(package);
    lu_buffer_release(first_bytes);
}

void test_diagnostics() {
    lu_error error;
    lu_package* package = nullptr;
    CHECK(create_standard_package(2U, true, &package, &error));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    lu_write_options write_options;
    lu_write_options_init(&write_options);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    const lu_status write_status =
        lu_package_write_memory(package, &write_options, &bytes, &size, &error);
    CHECK(write_status == LU_OK);
    lu_open_options open_options;
    lu_open_options_init(&open_options);
    open_options.verify_saved_hash = 1U;
    if (write_status == LU_OK && bytes != nullptr) {
        lu_package* reopened = lu_package_open_memory(bytes, size, &open_options, &error);
        CHECK(reopened != nullptr);
        if (reopened != nullptr) {
            const std::uint32_t count = lu_package_diagnostic_count(reopened);
            CHECK(count >= 1U);
            if (count >= 1U) {
                lu_severity severity = LU_SEVERITY_INFO;
                lu_string message{};
                CHECK(lu_package_get_diagnostic(reopened, 0U, &severity, &message, &error) ==
                      LU_OK);
                CHECK(severity == LU_SEVERITY_WARNING);
                const std::string text = read_lu_string(&message);
                CHECK(text.find("Duplicate") != std::string::npos);
                lu_string out_of_range{};
                CHECK(lu_package_get_diagnostic(reopened, count, &severity, &out_of_range,
                                                &error) == LU_ERROR_INVALID_ARGUMENT);
                lu_string_release(&out_of_range);
            }
            lu_package_release(reopened);
        }
        lu_buffer_release(bytes);
    }
    lu_package_release(package);
}

void test_error_handling() {
    lu_error error;
    const std::uint8_t garbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};

    lu_error_clear(&error);
    lu_package* package = lu_package_open_memory(garbage, sizeof(garbage), nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code != LU_OK);
    CHECK(error.category[0] != '\0');
    CHECK(error.message[0] != '\0');

    lu_package* missing_package = lu_package_open_memory(nullptr, 8U, nullptr, &error);
    CHECK(missing_package == nullptr);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);

    package = lu_package_open_file(nullptr, nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);
    package = lu_package_open_file("", nullptr, &error);
    CHECK(package == nullptr);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);

    lu_open_options bad_open_options;
    lu_open_options_init(&bad_open_options);
    bad_open_options.struct_size = 1U;
    package = lu_package_open_memory(garbage, sizeof(garbage), &bad_open_options, &error);
    CHECK(package == nullptr);
    CHECK(error.code == LU_ERROR_INVALID_ARGUMENT);

    package = lu_package_create(&error);
    CHECK(package != nullptr);
    CHECK(error.code == LU_OK);
    if (package == nullptr) {
        return;
    }

    lu_write_options bad_write_options;
    lu_write_options_init(&bad_write_options);
    bad_write_options.struct_size = 1U;
    std::uint8_t* out_data = nullptr;
    std::size_t out_size = 0;
    CHECK(lu_package_write_memory(package, &bad_write_options, &out_data, &out_size, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_write_file(package, "unused.uasset", &bad_write_options, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    lu_package_info info{};
    lu_import_info import_info{};
    lu_export_info export_info{};
    lu_name_ref soft_name{};
    lu_string text{};
    lu_reference_kind kind = LU_REFERENCE_NULL;
    std::int32_t resolved_index = 0;
    std::uint32_t name_index = 0;

    CHECK(lu_package_get_info(nullptr, &info, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_info(package, nullptr, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_name(nullptr, 0U, &text, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_name(package, 99U, &text, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_name(nullptr, lu_name_ref{0, 0}, &text, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_name(package, lu_name_ref{99, 0}, &text, &error) != LU_OK);
    CHECK(lu_package_get_import(nullptr, 0U, &import_info, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_export(nullptr, 0U, &export_info, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    const std::uint8_t* payload = nullptr;
    CHECK(lu_package_get_export_payload(nullptr, 0U, &payload, &out_size, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_classify_reference(nullptr, 0, &kind, &resolved_index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_resolve_reference(nullptr, 0, &text, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_depends(nullptr, 0U, 0U, &resolved_index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_soft_package_reference(nullptr, 0U, &soft_name, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_get_soft_object_path(nullptr, 0U, &text, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_severity severity = LU_SEVERITY_INFO;
    CHECK(lu_package_get_diagnostic(nullptr, 0U, &severity, &text, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_validate(nullptr, 0U, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_set_export_payload(nullptr, 0U, garbage, sizeof(garbage), 0, 0, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_set_package_flags(nullptr, 0U, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_name(nullptr, "X", &name_index, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_name(package, nullptr, &name_index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_import(nullptr, &import_info, &name_index, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_add_export(nullptr, &export_info, garbage, sizeof(garbage), &name_index,
                                &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_write_memory(nullptr, nullptr, &out_data, &out_size, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_write_memory(package, nullptr, nullptr, &out_size, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_package_write_file(nullptr, "unused.uasset", nullptr, &error) ==
          LU_ERROR_INVALID_ARGUMENT);

    lu_string_release(&text);
    lu_package_release(package);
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

    if (g_failures == 0) {
        std::cout << "[PASS] cpp.abi_consumer\n";
        return 0;
    }
    std::cerr << g_failures << " C++ ABI consumer check(s) failed\n";
    return 1;
}
