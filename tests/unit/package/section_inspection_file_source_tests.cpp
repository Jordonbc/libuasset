// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "support/allocation/allocation_failure_support.h"
#undef CHECK
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

struct SnapshotParts {
    uasset_package_inspection_summary summary{};
    std::vector<std::string> names;
    std::vector<uasset_import_info> imports;
    std::vector<uasset_export_info> exports;
};

SnapshotParts read_parts(uasset_package_inspection* inspection) {
    SnapshotParts parts{};
    uasset_error error{};
    CHECK(uasset_package_inspection_get_summary(inspection, &parts.summary, &error) == UASSET_OK);
    for (std::uint32_t index = 0U; index < parts.summary.name_count; ++index) {
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(inspection, index, &name, &error) == UASSET_OK);
        parts.names.push_back(take_string(name));
    }
    for (std::uint32_t index = 0U; index < parts.summary.import_count; ++index) {
        uasset_import_info info{};
        CHECK(uasset_package_inspection_get_import(inspection, index, &info, &error) == UASSET_OK);
        parts.imports.push_back(info);
    }
    for (std::uint32_t index = 0U; index < parts.summary.export_count; ++index) {
        uasset_export_info info{};
        CHECK(uasset_package_inspection_get_export(inspection, index, &info, &error) == UASSET_OK);
        parts.exports.push_back(info);
    }
    return parts;
}

bool same_summary(const uasset_package_inspection_summary& left,
                  const uasset_package_inspection_summary& right) {
    return left.requested_sections == right.requested_sections &&
           left.loaded_sections == right.loaded_sections && left.file_size == right.file_size &&
           left.summary_end_offset == right.summary_end_offset &&
           left.total_header_size == right.total_header_size &&
           left.name_count == right.name_count && left.import_count == right.import_count &&
           left.export_count == right.export_count && left.has_saved_hash == right.has_saved_hash &&
           left.byte_swapped == right.byte_swapped &&
           std::memcmp(left.saved_hash, right.saved_hash, sizeof(left.saved_hash)) == 0;
}

void test_equivalence(const std::filesystem::path& path) {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    write_file(path, bytes);
    uasset_error error{};
    uasset_package_inspection* memory = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), UASSET_INSPECTION_ALL, nullptr, &error);
    uasset_package_inspection* positioned = uasset_package_inspection_open_file(
        path.string().c_str(), UASSET_INSPECTION_ALL, nullptr, &error);
    uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
        path.string().c_str(), UASSET_INSPECTION_ALL, nullptr, &error);
    CHECK(memory != nullptr);
    CHECK(positioned != nullptr);
    CHECK(mapped != nullptr);
    if (memory == nullptr || positioned == nullptr || mapped == nullptr) {
        uasset_package_inspection_release(memory);
        uasset_package_inspection_release(positioned);
        uasset_package_inspection_release(mapped);
        return;
    }
    const SnapshotParts memory_parts = read_parts(memory);
    const SnapshotParts positioned_parts = read_parts(positioned);
    const SnapshotParts mapped_parts = read_parts(mapped);
    CHECK(same_summary(memory_parts.summary, positioned_parts.summary));
    CHECK(same_summary(memory_parts.summary, mapped_parts.summary));
    CHECK(memory_parts.names == positioned_parts.names);
    CHECK(memory_parts.names == mapped_parts.names);
    CHECK(memory_parts.imports.size() == positioned_parts.imports.size());
    CHECK(memory_parts.exports.size() == positioned_parts.exports.size());
    uasset_package_inspection_release(memory);
    uasset_package_inspection_release(positioned);
    uasset_package_inspection_release(mapped);
}

void test_open_errors(const std::filesystem::path& base) {
    uasset_error error{};
    CHECK(uasset_package_inspection_open_file(nullptr, 0U, nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_open_file_mapped(nullptr, 0U, nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    const std::string missing = (base.string() + ".missing.uasset");
    CHECK(uasset_package_inspection_open_file(missing.c_str(), 0U, nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_IO);
    CHECK(uasset_package_inspection_open_file_mapped(missing.c_str(), 0U, nullptr, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_IO);

    const std::string text_path = (base.string() + ".utxt");
    CHECK(uasset_package_inspection_open_file(text_path.c_str(), 0U, nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT);
    CHECK(uasset_package_inspection_open_file_mapped(text_path.c_str(), 0U, nullptr, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT);

    uasset_parse_limits invalid{};
    invalid.struct_size = 1U;
    const std::string valid = (base.string() + ".limits.uasset");
    write_file(valid, test_fixtures::build_f1_package());
    CHECK(uasset_package_inspection_open_file(valid.c_str(), 0U, &invalid, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_open_file_mapped(valid.c_str(), 0U, &invalid, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    std::filesystem::remove(valid);
}

std::size_t open_descriptor_count() {
#if defined(__linux__)
    std::size_t count = 0U;
    std::error_code error;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator("/proc/self/fd", error)) {
        (void)entry;
        ++count;
    }
    return error ? 0U : count;
#else
    return 0U;
#endif
}

void test_positioned_open_allocation_cleanup(const std::filesystem::path& path) {
    write_file(path, test_fixtures::build_f1_package());
    const std::string path_text = path.string();
    auto attempt = [&](long failure_index) {
        uasset_package_inspection* inspection = nullptr;
        uasset_error error{};
        std::memset(&error, 0x5A, sizeof(error));
        allocation_test::SweepResult result =
            allocation_test::injected_call(failure_index, [&]() -> uasset_status {
                inspection = uasset_package_inspection_open_file(
                    path_text.c_str(), UASSET_INSPECTION_NAMES, nullptr, &error);
                return inspection != nullptr ? UASSET_OK : error.code;
            });
        if (inspection != nullptr) {
            uasset_package_inspection_release(inspection);
        } else if (!result.escaped_exception) {
            CHECK(error.code == UASSET_ERROR_INTERNAL);
        }
        return result;
    };
    for (long index = 0;; ++index) {
        allocation_test::SweepResult warm = attempt(index);
        if (warm.escaped_exception || !(warm.allocation_attempts > index)) {
            break;
        }
    }
    const std::size_t descriptors = open_descriptor_count();
    const long baseline = allocation_test::live_allocations();
    allocation_test::sweep_allocation_failures(
        "uasset_package_inspection_open_file", [&](long failure_index) {
            allocation_test::SweepResult result = attempt(failure_index);
            CHECK(!result.escaped_exception);
            CHECK(allocation_test::live_allocations() == baseline);
            CHECK(open_descriptor_count() == descriptors);
            return result;
        });
}

void test_input_lifetime_and_independence(const std::filesystem::path& path) {
    uasset_error error{};
    uasset_package_inspection* first =
        uasset_package_inspection_open_file(path.string().c_str(), 0U, nullptr, &error);
    uasset_package_inspection* second = uasset_package_inspection_open_file(
        path.string().c_str(), UASSET_INSPECTION_NAMES, nullptr, &error);
    uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
        path.string().c_str(), UASSET_INSPECTION_ALL, nullptr, &error);
    CHECK(first != nullptr);
    CHECK(second != nullptr);
    CHECK(mapped != nullptr);
    CHECK(std::filesystem::remove(path));
    write_file(path, std::vector<std::uint8_t>(64U, 0U));
    if (first != nullptr && second != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(first, &summary, &error) == UASSET_OK);
        CHECK(summary.loaded_sections == 0U);
        CHECK(uasset_package_inspection_name_count(first) == 0U);
        CHECK(uasset_package_inspection_name_count(second) > 0U);
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(second, 0U, &name, &error) == UASSET_OK);
        CHECK(!take_string(name).empty());
    }
    if (mapped != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(mapped, &summary, &error) == UASSET_OK);
        CHECK(summary.loaded_sections == UASSET_INSPECTION_ALL);
        CHECK(uasset_package_inspection_name_count(mapped) == 6U);
        CHECK(uasset_package_inspection_import_count(mapped) == 2U);
        CHECK(uasset_package_inspection_export_count(mapped) == 1U);
    }
    uasset_package_inspection_release(first);
    uasset_package_inspection_release(second);
    uasset_package_inspection_release(mapped);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path base =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "section_inspection_file_source";
    const std::filesystem::path equivalence = base.string() + ".equiv.uasset";
    test_equivalence(equivalence);
    test_open_errors(base);
    test_positioned_open_allocation_cleanup(base.string() + ".sweep.uasset");
    std::filesystem::remove(base.string() + ".sweep.uasset");
    test_input_lifetime_and_independence(equivalence);
    std::filesystem::remove(equivalence);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.section_inspection_file_source\n";
        return 0;
    }
    return 1;
}
