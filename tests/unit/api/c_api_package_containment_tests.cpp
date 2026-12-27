// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void set_stale_error(uasset_error& error) {
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale message");
    std::strcpy(error.section, "stale-section");
    std::strcpy(error.path, "stale-path");
    std::strcpy(error.limit, "stale-limit");
    error.no_output = 0U;
    error.has_offset = 1U;
    error.offset = 77U;
}

void check_cleared(const uasset_error& error) {
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO &&
          error.category[0] == '\0' && error.message[0] == '\0' && error.section[0] == '\0' &&
          error.path[0] == '\0' && error.limit[0] == '\0' && error.no_output == 0U &&
          error.has_offset == 0U && error.offset == 0U);
}

void check_structured(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
    if (expected == UASSET_ERROR_INTERNAL) {
        CHECK(error.section[0] != '\0');
    }
}

void test_open_and_error_clearing(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    set_stale_error(error);
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    check_cleared(error);
    if (package == nullptr) {
        return;
    }

    uasset_package_info info{};
    std::memset(&info, 0x5A, sizeof(info));
    set_stale_error(error);
    CHECK(uasset_package_get_info(package.get(), &info, &error) == UASSET_OK);
    check_cleared(error);
    CHECK(info.struct_size == sizeof(info));

    uasset_string text{};
    set_stale_error(error);
    CHECK(uasset_package_get_name(package.get(), 1U, &text, &error) == UASSET_OK);
    check_cleared(error);
    CHECK(text.data != nullptr && text.length > 0U);
    uasset_string_release(&text);

    set_stale_error(error);
    CHECK(uasset_package_resolve_name(package.get(), uasset_name_ref{1U, 0U}, &text, &error) ==
          UASSET_OK);
    check_cleared(error);
    uasset_string_release(&text);

    uasset_import_info import{};
    std::memset(&import, 0x5A, sizeof(import));
    set_stale_error(error);
    CHECK(uasset_package_get_import(package.get(), 0U, &import, &error) == UASSET_OK);
    check_cleared(error);

    uasset_export_info export_info{};
    std::memset(&export_info, 0x5A, sizeof(export_info));
    set_stale_error(error);
    CHECK(uasset_package_get_export(package.get(), 0U, &export_info, &error) == UASSET_OK);
    check_cleared(error);

    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &payload, &payload_size, &error) ==
          UASSET_OK);
    check_cleared(error);
    CHECK(payload != nullptr && payload_size > 0U);

    uasset_reference_kind kind = UASSET_REFERENCE_INVALID;
    std::int32_t resolved_index = -99;
    set_stale_error(error);
    CHECK(uasset_package_classify_reference(package.get(), 0, &kind, &resolved_index, &error) ==
          UASSET_OK);
    check_cleared(error);

    std::uint8_t equal = 0U;
    set_stale_error(error);
    CHECK(uasset_object_paths_equal("/Game/Test.TestAsset", "/game/test.testasset", &equal,
                                    &error) == UASSET_OK);
    check_cleared(error);
    CHECK(equal == 1U);

    set_stale_error(error);
    CHECK(uasset_package_resolve_reference(package.get(), 0, &text, &error) == UASSET_OK);
    check_cleared(error);
    uasset_string_release(&text);

    set_stale_error(error);
    const uint32_t depends_count = uasset_package_depends_count(package.get(), 0U, &error);
    check_cleared(error);
    if (depends_count > 0U) {
        std::int32_t dependency = 0;
        set_stale_error(error);
        CHECK(uasset_package_get_depends(package.get(), 0U, 0U, &dependency, &error) == UASSET_OK);
        check_cleared(error);
    }

    if (uasset_package_soft_package_reference_count(package.get()) > 0U) {
        uasset_name_ref reference{};
        std::memset(&reference, 0x5A, sizeof(reference));
        set_stale_error(error);
        CHECK(uasset_package_get_soft_package_reference(package.get(), 0U, &reference, &error) ==
              UASSET_OK);
        check_cleared(error);
    }

    if (uasset_package_soft_object_path_count(package.get()) > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_soft_object_path(package.get(), 0U, &text, &error) == UASSET_OK);
        check_cleared(error);
        uasset_string_release(&text);
    }

    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_get_original_bytes(package.get(), &original, &original_size, &error) ==
          UASSET_OK);
    check_cleared(error);
    CHECK(original != nullptr && original_size == bytes.size());

    set_stale_error(error);
    CHECK(uasset_package_validate(package.get(), 0U, &error) == UASSET_OK);
    check_cleared(error);

    set_stale_error(error);
    CHECK(uasset_package_set_package_flags(package.get(), 0U, &error) == UASSET_OK);
    check_cleared(error);

    std::uint8_t* output = nullptr;
    std::size_t output_size = 0U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(package.get(), nullptr, &output, &output_size, &error) ==
          UASSET_OK);
    check_cleared(error);
    CHECK(output != nullptr && output_size > 0U);
    uasset_buffer_release(output);
}

void test_query_failure_sentinels(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    uasset_export_info export_sentinel{};
    std::memset(&export_sentinel, 0x5A, sizeof(export_sentinel));
    const uasset_export_info export_before = export_sentinel;
    set_stale_error(error);
    CHECK(uasset_package_get_export(package.get(), UINT32_MAX, &export_sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&export_sentinel, &export_before, sizeof(export_sentinel)) == 0);

    char string_sentinel_char = 0;
    uasset_string string_sentinel{&string_sentinel_char, 91U};
    set_stale_error(error);
    CHECK(uasset_package_get_name(package.get(), UINT32_MAX, &string_sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(string_sentinel.data == &string_sentinel_char && string_sentinel.length == 91U);

    set_stale_error(error);
    CHECK(uasset_package_resolve_reference(nullptr, 0, &string_sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(string_sentinel.data == &string_sentinel_char && string_sentinel.length == 91U);

    std::int32_t dependency_sentinel = 321;
    set_stale_error(error);
    CHECK(uasset_package_get_depends(package.get(), UINT32_MAX, 0U, &dependency_sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(dependency_sentinel == 321);

    const std::uint8_t* raw_sentinel_data = reinterpret_cast<const std::uint8_t*>(&error);
    std::size_t raw_sentinel_size = 444U;
    set_stale_error(error);
    CHECK(uasset_package_get_original_bytes(nullptr, &raw_sentinel_data, &raw_sentinel_size,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(raw_sentinel_data == reinterpret_cast<const std::uint8_t*>(&error) &&
          raw_sentinel_size == 444U);

    uasset_severity severity = UASSET_SEVERITY_WARNING;
    uasset_string diagnostic{&string_sentinel_char, 91U};
    set_stale_error(error);
    CHECK(uasset_package_get_diagnostic(package.get(), UINT32_MAX, &severity, &diagnostic,
                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(severity == UASSET_SEVERITY_WARNING && diagnostic.data == &string_sentinel_char &&
          diagnostic.length == 91U);

    uasset_package_info info_sentinel{};
    std::memset(&info_sentinel, 0x5A, sizeof(info_sentinel));
    const uasset_package_info info_before = info_sentinel;
    set_stale_error(error);
    CHECK(uasset_package_get_info(nullptr, &info_sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info_sentinel, &info_before, sizeof(info_sentinel)) == 0);
}

void test_mutation_error_clearing() {
    uasset_error error{};
    set_stale_error(error);
    PackageOwner package(uasset_package_create(&error), uasset_package_release);
    CHECK(package != nullptr);
    check_cleared(error);
    if (package == nullptr) {
        return;
    }

    uint32_t index = 0U;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), "Asset", &index, &error) == UASSET_OK);
    check_cleared(error);

    uasset_import_info import{};
    import.class_package.index = 0;
    import.class_name.index = 0;
    import.object_name.index = 0;
    set_stale_error(error);
    CHECK(uasset_package_add_import(package.get(), &import, &index, &error) == UASSET_OK);
    check_cleared(error);

    uasset_export_info export_info{};
    export_info.object_name.index = 0;
    const std::uint8_t payload[] = {1U, 2U, 3U};
    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), &export_info, payload, sizeof(payload), &index,
                                    &error) == UASSET_OK);
    check_cleared(error);
    CHECK(uasset_package_export_count(package.get()) == 1U);

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(package.get(), 0U, payload, sizeof(payload), 0, 0,
                                            &error) == UASSET_OK);
    check_cleared(error);

    std::uint32_t sentinel_index = 777U;
    set_stale_error(error);
    CHECK(uasset_package_add_name(package.get(), nullptr, &sentinel_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_index == 777U);

    set_stale_error(error);
    CHECK(uasset_package_add_import(package.get(), nullptr, &sentinel_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_index == 777U);

    set_stale_error(error);
    CHECK(uasset_package_add_export(package.get(), nullptr, payload, sizeof(payload),
                                    &sentinel_index, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_index == 777U && uasset_package_export_count(package.get()) == 1U);

    set_stale_error(error);
    CHECK(uasset_package_validate(nullptr, 0U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_set_package_flags(nullptr, 0U, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);

    set_stale_error(error);
    CHECK(uasset_package_set_export_payload(nullptr, 0U, payload, sizeof(payload), 0, 0, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);

    std::uint8_t sentinel_byte = 0U;
    std::uint8_t* output_sentinel = &sentinel_byte;
    std::size_t output_size_sentinel = 888U;
    set_stale_error(error);
    CHECK(uasset_package_write_memory(nullptr, nullptr, &output_sentinel, &output_size_sentinel,
                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(output_sentinel == &sentinel_byte && output_size_sentinel == 888U);

    set_stale_error(error);
    CHECK(uasset_package_write_file(nullptr, "unused", nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured(error, UASSET_ERROR_INVALID_ARGUMENT);
}

void test_write_file_cleanup(const std::vector<std::uint8_t>& bytes, const char* output_path) {
    std::error_code ignored;
    const std::filesystem::path directory = std::string(output_path) + ".dir";
    std::filesystem::remove_all(directory, ignored);
    std::filesystem::create_directories(directory, ignored);
    CHECK(!ignored);
    const std::filesystem::path blocked = directory / "blocked.uasset";
    std::filesystem::create_directory(blocked, ignored);
    CHECK(!ignored);

    uasset_error error{};
    set_stale_error(error);
    PackageOwner package(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error),
                         uasset_package_release);
    CHECK(package != nullptr);
    check_cleared(error);
    if (package != nullptr) {
        set_stale_error(error);
        CHECK(uasset_package_write_file(package.get(), blocked.string().c_str(), nullptr, &error) ==
              UASSET_ERROR_IO);
        check_structured(error, UASSET_ERROR_IO);
        std::size_t entry_count = 0U;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(directory)) {
            CHECK(entry.path() == blocked);
            ++entry_count;
        }
        CHECK(entry_count == 1U);
    }

    std::filesystem::remove_all(directory, ignored);
    std::filesystem::create_directories(directory, ignored);
    CHECK(!ignored);
    if (package != nullptr) {
        const std::filesystem::path valid = directory / "written.uasset";
        set_stale_error(error);
        CHECK(uasset_package_write_file(package.get(), valid.string().c_str(), nullptr, &error) ==
              UASSET_OK);
        check_cleared(error);
        CHECK(std::filesystem::exists(valid));
        error = uasset_error{};
        set_stale_error(error);
        PackageOwner reopened(uasset_package_open_file(valid.string().c_str(), nullptr, &error),
                              uasset_package_release);
        CHECK(reopened != nullptr);
        check_cleared(error);
    }
    std::filesystem::remove_all(directory, ignored);
}

} // namespace

int main(int argc, char** argv) {
    const char* output_path = argc > 1 ? argv[1] : "c_api_package_containment.out";
    const std::vector<std::uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    test_open_and_error_clearing(metadata);
    test_query_failure_sentinels(metadata);
    test_mutation_error_clearing();
    test_write_file_cleanup(f1, output_path);
    return GFailures == 0 ? 0 : 1;
}
