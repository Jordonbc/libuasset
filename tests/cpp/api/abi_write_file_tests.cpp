// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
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

constexpr const char* kPredictableTempSuffix = ".libuasset-tmp";
constexpr const char* kUniqueTempSuffix = ".libuasset-tmp-";
constexpr const char* kSentinelText = "pre-existing unrelated sentinel";
constexpr const char* kStaleDestinationText = "old destination contents";
constexpr std::uint32_t kNameCount = 7U;
constexpr std::uint32_t kExportCount = 1U;

std::vector<std::uint8_t> read_file_bytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return {};
    }
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(stream),
                                     std::istreambuf_iterator<char>());
}

bool write_text_file(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(stream);
}

std::size_t count_unique_temp_files(const std::filesystem::path& directory,
                                    const std::filesystem::path& destination) {
    const std::string prefix = destination.filename().string() + kUniqueTempSuffix;
    std::size_t count = 0;
    std::error_code iterator_error;
    std::filesystem::directory_iterator entry(directory, iterator_error);
    const std::filesystem::directory_iterator end;
    while (!iterator_error && entry != end) {
        const std::string name = entry->path().filename().string();
        if (name.size() >= prefix.size() && name.compare(0, prefix.size(), prefix) == 0) {
            ++count;
        }
        entry.increment(iterator_error);
    }
    return count;
}

bool create_package(uasset_package** out_package, uasset_error* error) {
    uasset_package* package = uasset_package_create(error);
    if (package == nullptr) {
        return false;
    }
    const char* names[kNameCount] = {"None",   "/Script/CoreUObject", "Package", "Class",
                                     "Object", "TestAsset",           "TestProp"};
    std::uint32_t name_indexes[kNameCount] = {0};
    for (std::uint32_t index = 0; index < kNameCount; ++index) {
        if (uasset_package_add_name(package, names[index], &name_indexes[index], error) !=
            UASSET_OK) {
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
    if (uasset_package_add_import(package, &object_import, &import_index, error) != UASSET_OK ||
        import_index != 1U) {
        uasset_package_release(package);
        return false;
    }
    const std::uint8_t payload[1] = {0x11U};
    for (std::uint32_t index = 0; index < kExportCount; ++index) {
        uasset_export_info export_info{};
        export_info.class_index = -2;
        export_info.super_index = 0;
        export_info.template_index = 0;
        export_info.outer_index = 0;
        export_info.object_name.index = static_cast<std::int32_t>(name_indexes[5]);
        export_info.first_export_dependency = -1;
        export_info.script_serialization_start_offset = 0;
        export_info.script_serialization_end_offset = 1;
        std::uint32_t export_index = 0;
        if (uasset_package_add_export(package, &export_info, payload, sizeof(payload),
                                      &export_index, error) != UASSET_OK ||
            export_index != index) {
            uasset_package_release(package);
            return false;
        }
    }
    *out_package = package;
    return true;
}

std::vector<std::uint8_t> serialize_to_memory(uasset_package* package, uasset_error* error) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    if (uasset_package_write_memory(package, nullptr, &data, &size, error) != UASSET_OK) {
        return {};
    }
    std::vector<std::uint8_t> bytes;
    if (data != nullptr && size != 0) {
        bytes.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return bytes;
}

void test_preserves_unrelated_predictable_temp_and_replaces_destination(
    const std::filesystem::path& work_directory) {
    const std::filesystem::path destination = work_directory / "abi_write_file_dest.uasset";
    const std::filesystem::path sentinel =
        work_directory / (destination.filename().string() + kPredictableTempSuffix);

    std::error_code remove_error;
    std::filesystem::remove(destination, remove_error);
    std::filesystem::remove(sentinel, remove_error);

    CHECK(write_text_file(destination, kStaleDestinationText));
    CHECK(write_text_file(sentinel, kSentinelText));

    uasset_error error;
    uasset_package* package = nullptr;
    CHECK(create_package(&package, &error));
    if (package == nullptr) {
        return;
    }

    CHECK(uasset_package_write_file(package, destination.string().c_str(), nullptr, &error) ==
          UASSET_OK);
    CHECK(error.code == UASSET_OK);

    const std::vector<std::uint8_t> sentinel_bytes = read_file_bytes(sentinel);
    const std::string sentinel_text(sentinel_bytes.begin(), sentinel_bytes.end());
    CHECK(sentinel_text == kSentinelText);

    const std::vector<std::uint8_t> expected_first = serialize_to_memory(package, &error);
    const std::vector<std::uint8_t> written_first = read_file_bytes(destination);
    CHECK(!expected_first.empty());
    CHECK(written_first == expected_first);
    CHECK(std::string(written_first.begin(), written_first.end()) != kStaleDestinationText);
    CHECK(count_unique_temp_files(work_directory, destination) == 0U);

    /* A second write with different payload content atomically replaces the file. */
    const std::uint8_t modified_payload[1] = {0x7EU};
    CHECK(uasset_package_set_export_payload(package, 0U, modified_payload, sizeof(modified_payload),
                                            0, 1, &error) == UASSET_OK);
    CHECK(uasset_package_write_file(package, destination.string().c_str(), nullptr, &error) ==
          UASSET_OK);
    CHECK(error.code == UASSET_OK);
    const std::vector<std::uint8_t> expected_second = serialize_to_memory(package, &error);
    const std::vector<std::uint8_t> written_second = read_file_bytes(destination);
    CHECK(expected_second != expected_first);
    CHECK(written_second == expected_second);
    CHECK(count_unique_temp_files(work_directory, destination) == 0U);

    const std::vector<std::uint8_t> sentinel_final = read_file_bytes(sentinel);
    CHECK(std::string(sentinel_final.begin(), sentinel_final.end()) == kSentinelText);

    uasset_package_release(package);
    std::filesystem::remove(destination, remove_error);
    std::filesystem::remove(sentinel, remove_error);
}

void test_failed_writes_leave_no_unique_temp_files(const std::filesystem::path& work_directory) {
    uasset_error error;
    uasset_package* package = nullptr;
    CHECK(create_package(&package, &error));
    if (package == nullptr) {
        return;
    }

    /* Missing destination directory: staging cannot create a file there. */
    const std::filesystem::path missing_directory = work_directory / "abi_write_file_missing_dir";
    const std::filesystem::path missing_destination = missing_directory / "out.uasset";
    std::error_code remove_error;
    std::filesystem::remove_all(missing_directory, remove_error);
    CHECK(uasset_package_write_file(package, missing_destination.string().c_str(), nullptr,
                                    &error) == UASSET_ERROR_IO);
    CHECK(error.code == UASSET_ERROR_IO);
    CHECK(error.message[0] != '\0');
    CHECK(!std::filesystem::exists(missing_destination));
    CHECK(count_unique_temp_files(work_directory, missing_destination) == 0U);

    /* Rename onto a directory fails after staging; the staged temp must be removed. */
    const std::filesystem::path directory_target = work_directory / "abi_write_file_dir_target";
    std::filesystem::remove_all(directory_target, remove_error);
    std::filesystem::create_directories(directory_target);
    const std::size_t temp_before = count_unique_temp_files(work_directory, directory_target);
    CHECK(temp_before == 0U);
    CHECK(uasset_package_write_file(package, directory_target.string().c_str(), nullptr, &error) ==
          UASSET_ERROR_IO);
    CHECK(error.code == UASSET_ERROR_IO);
    CHECK(error.message[0] != '\0');
    CHECK(count_unique_temp_files(work_directory, directory_target) == 0U);
    CHECK(std::filesystem::is_directory(directory_target));
    std::filesystem::remove_all(directory_target, remove_error);

    uasset_package_release(package);
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path output_path = argc > 1 && argv[1] != nullptr
                                            ? std::filesystem::path(argv[1])
                                            : std::filesystem::path("abi_write_file_output.out");
    std::filesystem::path work_directory = output_path.parent_path();
    std::error_code directory_error;
    std::filesystem::create_directories(work_directory, directory_error);

    test_preserves_unrelated_predictable_temp_and_replaces_destination(work_directory);
    test_failed_writes_leave_no_unique_temp_files(work_directory);

    if (GFailures == 0) {
        std::cout << "[PASS] integration.cpp.abi_write_file\n";
        return 0;
    }
    std::cerr << GFailures << " C++ ABI write_file check(s) failed\n";
    return 1;
}
