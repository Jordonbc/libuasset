#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "package.h"
#include "package_tables.h"
#include "package_validation.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t GFourGiB = 0x100000000ULL;
constexpr std::uint64_t GHeaderSize = 64U;
constexpr std::uint64_t GEndTagBytes = 4U;
constexpr std::uint64_t GTwoGiBOffset = GFourGiB * 2U;
constexpr std::int64_t GFourGiBExport = static_cast<std::int64_t>(GFourGiB);
constexpr std::int64_t GLargePackageSize = 64;

libuasset::Package make_package(std::uint64_t end_tag_offset) {
    libuasset::Package package;
    package.summary.total_header_size = static_cast<std::int32_t>(GHeaderSize);
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = 1018;
    package.summary.versions.licensee = 0;
    package.end_tag_offset = end_tag_offset;
    return package;
}

libuasset::ExportEntry make_export(std::int64_t offset, std::int64_t size) {
    libuasset::ExportEntry entry;
    entry.class_index = 0;
    entry.first_export_dependency = -1;
    entry.serial_offset = offset;
    entry.serial_size = size;
    return entry;
}

void test_large_valid_extents(void) {
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(make_export(GFourGiBExport, GFourGiBExport));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(make_export(GFourGiBExport, GFourGiBExport));
        package.exports.entries().push_back(
            make_export(static_cast<std::int64_t>(GTwoGiBOffset), GLargePackageSize));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(
            make_export(static_cast<std::int64_t>(package.end_tag_offset), 0));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        const std::int64_t max_positive = std::numeric_limits<std::int64_t>::max();
        libuasset::Package package =
            make_package(std::numeric_limits<std::uint64_t>::max() - 1U);
        package.exports.entries().push_back(make_export(max_positive, max_positive));
        CHECK(libuasset::validate_export_ranges(
                  package, std::numeric_limits<std::uint64_t>::max())
                  .has_value());
    }
}

void test_large_extent_rejections(void) {
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(make_export(GFourGiBExport, GFourGiBExport));
        const std::uint64_t short_file = package.end_tag_offset - 1U;
        CHECK(!libuasset::validate_export_ranges(package, short_file).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(
            make_export(GFourGiBExport, GFourGiBExport + GLargePackageSize + 1));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(!libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(
            make_export(static_cast<std::int64_t>(package.end_tag_offset + 1U), 0));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(!libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(make_export(-1, 4));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(!libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(make_export(GFourGiBExport, -1));
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(!libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        libuasset::Package package = make_package(GTwoGiBOffset + GLargePackageSize);
        package.exports.entries().push_back(make_export(GFourGiBExport, GFourGiBExport));
        package.exports.entries().push_back(make_export(
            static_cast<std::int64_t>(GTwoGiBOffset), GLargePackageSize));
        package.exports.entries().back().serial_offset =
            static_cast<std::int64_t>(GTwoGiBOffset - 8U);
        const std::uint64_t file_size = package.end_tag_offset + GEndTagBytes;
        CHECK(!libuasset::validate_export_ranges(package, file_size).has_value());
    }
    {
        const std::int64_t near_max =
            std::numeric_limits<std::int64_t>::max() - 4;
        libuasset::Package package =
            make_package(static_cast<std::uint64_t>(near_max));
        package.exports.entries().push_back(make_export(near_max, 16));
        CHECK(!libuasset::validate_export_ranges(package,
                                                 static_cast<std::uint64_t>(near_max))
                  .has_value());
    }
}

void test_payload_range_guard_without_large_allocation(void) {
    libuasset::Package package;
    package.loaded_from_source = true;
    std::vector<std::uint8_t> bytes = {0x11U, 0x22U, 0x33U, 0x44U};
    package.original_bytes = libuasset::ByteStorage(std::move(bytes));
    package.exports.entries().push_back(make_export(GFourGiBExport, 4));
    std::span<const std::uint8_t> payload;
    CHECK(!package.get_export_payload(0U, payload));
    CHECK(payload.empty());

    package.exports.entries()[0] = make_export(0, static_cast<std::int64_t>(GFourGiB));
    CHECK(!package.get_export_payload(0U, payload));
    CHECK(payload.empty());

    package.exports.entries()[0] = make_export(0, 4);
    CHECK(package.get_export_payload(0U, payload));
    CHECK(payload.size() == 4U && payload[0] == 0x11U && payload[3] == 0x44U);
}

} // namespace

int main() {
    test_large_valid_extents();
    test_large_extent_rejections();
    test_payload_range_guard_without_large_allocation();
    return GFailures == 0 ? 0 : 1;
}
