// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

libuasset::Package make_package(std::size_t file_size, bool with_trailer_gap) {
    libuasset::Package package;
    package.loaded_from_source = true;
    std::vector<std::uint8_t> bytes(file_size, 0U);
    for (std::size_t index = 0; index < file_size; ++index) {
        bytes[index] = static_cast<std::uint8_t>(index + 1U);
    }
    package.original_bytes = libuasset::ByteStorage(std::move(bytes));
    package.summary.total_header_size = 40;
    package.summary_range = libuasset::SectionRange{0U, 8U, true};
    package.name_range = libuasset::SectionRange{16U, 24U, true};
    package.end_tag_offset = 56U;
    libuasset::ExportEntry entry;
    entry.serial_offset = 32;
    entry.serial_size = 8;
    package.exports.entries().push_back(entry);
    package.original_export_offsets = {32};
    package.original_export_sizes = {8};
    if (with_trailer_gap) {
        package.summary.payload_toc_offset = 0;
    }
    return package;
}

void test_unknown_range_computation_and_public_api() {
    libuasset::Package package = make_package(68U, false);
    const std::vector<uint8_t> original = package.original_bytes.copy();
    const std::vector<libuasset::UnknownByteRange> ranges =
        libuasset::collect_unknown_ranges(package);
    CHECK(ranges.size() == 4U);
    if (ranges.size() == 4U) {
        CHECK(ranges[0].offset == 8U && ranges[0].size == 8U &&
              ranges[0].region == libuasset::UnknownRangeRegion::header_gap);
        CHECK(ranges[1].offset == 24U && ranges[1].size == 8U &&
              ranges[1].region == libuasset::UnknownRangeRegion::header_gap);
        CHECK(ranges[2].offset == 40U && ranges[2].size == 16U &&
              ranges[2].region == libuasset::UnknownRangeRegion::data_gap);
        CHECK(ranges[3].offset == 60U && ranges[3].size == 8U &&
              ranges[3].region == libuasset::UnknownRangeRegion::trailer_gap);
    }
    // Querying ranges must not modify original bytes.
    CHECK(package.original_bytes.copy() == original);

    uasset_package handle{};
    handle.package = std::move(package);
    uasset_error error{};
    CHECK(uasset_package_unknown_range_count(&handle) == 4U);
    uasset_unknown_range_info info{};
    CHECK(uasset_package_get_unknown_range(&handle, 2U, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == sizeof(uasset_unknown_range_info));
    CHECK(info.region == UASSET_UNKNOWN_RANGE_DATA);
    CHECK(info.offset == 40U && info.size == 16U);
    CHECK(uasset_package_get_unknown_range(&handle, 4U, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_unknown_range_count(nullptr) == 0U);
    CHECK(uasset_package_get_unknown_range(nullptr, 0U, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_programmatic_package_has_no_unknown_ranges() {
    libuasset::Package package;
    package.programmatic = true;
    package.original_bytes = libuasset::ByteStorage(std::vector<std::uint8_t>(64U, 0U));
    CHECK(libuasset::collect_unknown_ranges(package).empty());
}

} // namespace

int main() {
    test_unknown_range_computation_and_public_api();
    test_programmatic_package_has_no_unknown_ranges();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_unknown_ranges\n");
        return 0;
    }
    std::fprintf(stderr, "%d package unknown ranges check(s) failed\n", GFailures);
    return 1;
}
