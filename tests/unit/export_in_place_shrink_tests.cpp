#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "support/golden_packages.h"

namespace {

using CPackage = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)>;

constexpr std::uint32_t kFirstExport = 0;
constexpr std::uint32_t kSecondExport = 1;
constexpr std::uint32_t kLastExport = 2;
constexpr std::size_t kInitialSize = test_fixtures::kF5PayloadSize;
constexpr std::uint8_t kEditedByte = 0xE1U;
constexpr std::uint8_t kSentinelByte = 0xB2U;
constexpr std::size_t kScriptEnd = 9U;
/** Tag and versions precede the hash in the independent UE5.9 golden package. */
constexpr std::size_t kSavedHashOffset = 6U * sizeof(std::uint32_t);
constexpr std::size_t kSavedHashSize = 20U;
constexpr std::size_t kF5FirstSerialSizeOffset = test_fixtures::kF5ExportOffset +
                                                 test_fixtures::kF6SerialSizeFieldOffset -
                                                 test_fixtures::kF6ExportOffset;

int GFailures = 0;

/** Records a Release-safe assertion. */
void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

/** Reopens actual bytes; the input synthetic fixture has only a placeholder hash. */
CPackage open_package(std::span<const std::uint8_t> bytes, bool verify_hash, lu_error& error) {
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = verify_hash ? 1U : 0U;
    return CPackage(lu_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    lu_package_release);
}

/** Uses the public writer to establish a hash-valid independent F5 baseline. */
std::vector<std::uint8_t> canonical_f5(bool opaque_bulk = false) {
    std::vector<std::uint8_t> source = test_fixtures::build_f5_package();
    if (opaque_bulk) {
        source.insert(source.begin() + static_cast<std::ptrdiff_t>(test_fixtures::kF5EndTagOffset),
                      kSentinelByte);
    }
    lu_error error;
    CPackage package = open_package(source, false, error);
    if (!package) {
        return {};
    }
    std::uint8_t* data = nullptr;
    std::size_t length = 0;
    const lu_status status =
        lu_package_write_memory(package.get(), nullptr, &data, &length, &error);
    const CBuffer buffer(data, lu_buffer_release);
    if (status != LU_OK || data == nullptr) {
        return {};
    }
    return std::vector<std::uint8_t>(data, data + length);
}

/** Writes the replacement and proves that only its old slot and owned fields changed. */
std::vector<std::uint8_t> check_pinned_shrink(std::span<const std::uint8_t> before,
                                              std::size_t replacement_size) {
    lu_error error;
    CPackage package = open_package(before, true, error);
    CHECK(package != nullptr);
    if (!package) {
        return {};
    }
    const std::vector<std::uint8_t> replacement(replacement_size, kEditedByte);
    CHECK(lu_package_set_export_payload(package.get(), kFirstExport, replacement.data(),
                                        replacement.size(), 0,
                                        static_cast<std::int64_t>(kScriptEnd), &error) == LU_OK);
    std::uint8_t* output = nullptr;
    std::size_t length = 0;
    const lu_status status =
        lu_package_write_memory(package.get(), nullptr, &output, &length, &error);
    const CBuffer buffer(output, lu_buffer_release);
    CHECK(status == LU_OK && output != nullptr);
    if (status != LU_OK || output == nullptr) {
        std::cerr << error.message << '\n';
        return {};
    }
    const std::span<const std::uint8_t> bytes(output, length);
    CHECK(length == before.size());
    if (length != before.size()) {
        return {};
    }
    // Compare the entire file outside the owned payload, SerialSize and SavedHash.
    std::vector<std::uint8_t> expected(before.begin(), before.end());
    std::ranges::copy(bytes.subspan(kSavedHashOffset, kSavedHashSize),
                      expected.begin() + static_cast<std::ptrdiff_t>(kSavedHashOffset));
    std::ranges::copy(bytes.subspan(kF5FirstSerialSizeOffset, sizeof(std::int64_t)),
                      expected.begin() + static_cast<std::ptrdiff_t>(kF5FirstSerialSizeOffset));
    std::ranges::copy(replacement, expected.begin() + static_cast<std::ptrdiff_t>(
                                                          test_fixtures::kF5PayloadOffset));
    std::fill_n(expected.begin() +
                    static_cast<std::ptrdiff_t>(test_fixtures::kF5PayloadOffset + replacement_size),
                kInitialSize - replacement_size, 0U);
    CHECK(std::ranges::equal(bytes, expected));
    CPackage reopened = open_package(bytes, true, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        return {};
    }
    CPackage original_package = open_package(before, true, error);
    CHECK(original_package != nullptr);
    if (!original_package) {
        return {};
    }
    for (std::uint32_t index : {kFirstExport, kSecondExport, kLastExport}) {
        lu_export_info original{}, edited{};
        CHECK(lu_package_get_export(original_package.get(), index, &original, &error) == LU_OK);
        CHECK(lu_package_get_export(reopened.get(), index, &edited, &error) == LU_OK);
        CHECK(original.serial_offset == edited.serial_offset);
        CHECK(edited.serial_size ==
              static_cast<std::int64_t>(index == kFirstExport ? replacement_size : kInitialSize));
        const std::size_t offset = static_cast<std::size_t>(edited.serial_offset);
        CHECK(offset + kInitialSize <= bytes.size());
        if (offset > bytes.size() || kInitialSize > bytes.size() - offset) {
            return {};
        }
        if (index == kFirstExport) {
            CHECK(std::ranges::equal(bytes.subspan(offset, replacement_size), replacement));
            CHECK(std::ranges::all_of(
                bytes.subspan(offset + replacement_size, kInitialSize - replacement_size),
                [](std::uint8_t value) { return value == 0U; }));
        } else {
            CHECK(std::ranges::equal(bytes.subspan(offset, kInitialSize),
                                     before.subspan(offset, kInitialSize)));
        }
    }
    return std::vector<std::uint8_t>(bytes.begin(), bytes.end());
}

/** An unsafe edit must not allocate output or replace a destination. */
void check_resize_refused(std::span<const std::uint8_t> before, const char* path,
                          std::size_t replacement_size) {
    lu_error error;
    CPackage package = open_package(before, true, error);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const std::vector<std::uint8_t> replacement(replacement_size, kEditedByte);
    CHECK(lu_package_set_export_payload(package.get(), kFirstExport, replacement.data(),
                                        replacement.size(), 0,
                                        static_cast<std::int64_t>(kScriptEnd), &error) == LU_OK);
    lu_write_options options;
    lu_write_options_init(&options);
    options.verify_after_write = 0;
    std::uint8_t* output = nullptr;
    std::size_t length = 0;
    CHECK(lu_package_write_memory(package.get(), &options, &output, &length, &error) ==
          LU_ERROR_PRESERVATION);
    const CBuffer buffer(output, lu_buffer_release);
    CHECK(output == nullptr && length == 0);

    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.put(static_cast<char>(kSentinelByte));
        CHECK(static_cast<bool>(file));
    }
    CHECK(lu_package_write_file(package.get(), path, &options, &error) == LU_ERROR_PRESERVATION);
    {
        std::ifstream file(path, std::ios::binary);
        CHECK(file.get() == kSentinelByte);
        CHECK(file.peek() == std::char_traits<char>::eof());
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    const std::vector<std::uint8_t> baseline = canonical_f5();
    CHECK(!baseline.empty());
    if (!baseline.empty()) {
        check_resize_refused(baseline, argv[1], kInitialSize + 1U);
        const std::vector<std::uint8_t> shrunk = check_pinned_shrink(baseline, kInitialSize - 1U);
        if (!shrunk.empty()) {
            check_pinned_shrink(shrunk, kInitialSize - 2U);
        }
    }
    const std::vector<std::uint8_t> with_bulk = canonical_f5(true);
    CHECK(!with_bulk.empty());
    if (!with_bulk.empty()) {
        check_resize_refused(with_bulk, argv[1], kInitialSize - 1U);
    }
    return GFailures == 0 ? 0 : 1;
}
