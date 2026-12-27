// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_section_validation.h"
#include "package/package_sections.h"
#include "package/package_validation.h"
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kTotalHeaderSizeFieldOffset = 44U;
constexpr std::size_t kLegacyVersionFieldOffset = 4U;
constexpr std::size_t kNameOffsetFieldOffset = 104U;
constexpr std::size_t kSoftPathsOffsetFieldOffset = 112U;
constexpr std::size_t kGatherableOffsetFieldOffset = 124U;
constexpr std::size_t kExportOffsetFieldOffset = 132U;
constexpr std::size_t kImportOffsetFieldOffset = 140U;
constexpr std::size_t kCellExportOffsetFieldOffset = 148U;
constexpr std::size_t kCellImportOffsetFieldOffset = 156U;
constexpr std::size_t kMetadataOffsetFieldOffset = 160U;
constexpr std::size_t kDependsOffsetFieldOffset = 164U;
constexpr std::size_t kSoftRefsOffsetFieldOffset = 172U;
constexpr std::size_t kSearchableOffsetFieldOffset = 176U;
constexpr std::size_t kImportTypeOffsetFieldOffset = 188U;
constexpr std::size_t kRegistryOffsetFieldOffset = 264U;
constexpr std::size_t kBulkStartFieldOffset = 268U;
constexpr std::size_t kPreloadOffsetFieldOffset = 288U;
constexpr std::size_t kExport0SerialOffsetFieldOffset = 531U;
constexpr std::size_t kRegistryDependencyOffsetFieldOffset = 619U;
constexpr std::size_t kBaseEmptySectionOffset = 407U;
constexpr std::size_t kBaseCellOffset = 607U;
constexpr std::size_t kBaseSoftRefsOffset = 611U;
constexpr std::size_t kBaseIthOffset = 615U;
constexpr std::size_t kBaseRegistryOffset = 619U;
constexpr std::size_t kBaseRegistryDependencyOffset = 631U;
constexpr std::size_t kOffsetTableShift = 64U;
constexpr std::size_t kOffsetTableHeaderSize = 16U;
constexpr std::size_t kOffsetTableRowSize = 16U;
constexpr std::size_t kOffsetTableBlockSize = 64U;
constexpr std::size_t kRowOffsetLowField = 8U;
constexpr std::uint32_t kNameRowIndex = 0U;

void write_u8(std::vector<std::uint8_t>& data, std::size_t offset, std::uint8_t value) {
    if (offset < data.size()) {
        data[offset] = value;
    }
}

void write_u16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value) {
    write_u8(data, offset, static_cast<std::uint8_t>(value & 0xFFU));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void write_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    for (unsigned int index = 0U; index < 4U; ++index) {
        write_u8(data, offset + index, static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void write_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    for (unsigned int index = 0U; index < 8U; ++index) {
        write_u8(data, offset + index, static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void write_table_header(std::vector<std::uint8_t>& data, std::size_t offset, std::uint8_t version,
                        std::uint8_t entry_size, std::uint64_t overflow, std::uint32_t size_low) {
    write_u8(data, offset, 'S');
    write_u8(data, offset + 1U, 'P');
    write_u8(data, offset + 2U, 'O');
    write_u8(data, offset + 3U, 'T');
    write_u8(data, offset + 4U, version);
    write_u8(data, offset + 5U, entry_size);
    write_u8(data, offset + 6U, static_cast<std::uint8_t>((overflow >> 32U) & 0xFFU));
    write_u8(data, offset + 7U, 0U);
    write_u32(data, offset + 8U, static_cast<std::uint32_t>(overflow & 0xFFFFFFFFU));
    write_u32(data, offset + 12U, size_low);
}

void write_table_row(std::vector<std::uint8_t>& data, std::size_t offset, const char* fourcc,
                     std::uint64_t row_offset, std::uint64_t row_size) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        write_u8(data, offset + index,
                 static_cast<std::uint8_t>(static_cast<unsigned char>(fourcc[index])));
    }
    write_u16(data, offset + 4U, 0U);
    write_u8(data, offset + 6U, static_cast<std::uint8_t>((row_offset >> 32U) & 0xFFU));
    write_u8(data, offset + 7U, static_cast<std::uint8_t>((row_size >> 32U) & 0xFFU));
    write_u32(data, offset + 8U, static_cast<std::uint32_t>(row_offset & 0xFFFFFFFFU));
    write_u32(data, offset + 12U, static_cast<std::uint32_t>(row_size & 0xFFFFFFFFU));
}

std::vector<std::uint8_t> build_spot_package() {
    const std::size_t table_offset = test_fixtures::kF1SummarySize;
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
    std::vector<std::uint8_t> block(kOffsetTableBlockSize, 0U);
    write_table_header(block, 0U, 1U, kOffsetTableHeaderSize, 0U, kOffsetTableBlockSize);
    write_table_row(block, kOffsetTableHeaderSize, "nmap", 372U, 99U);
    write_table_row(block, kOffsetTableHeaderSize + kOffsetTableRowSize, "imap", 479U, 80U);

    std::vector<std::uint8_t> out;
    out.reserve(base.size() + kOffsetTableShift);
    out.insert(out.end(), base.begin(), base.begin() + static_cast<std::ptrdiff_t>(table_offset));
    out.insert(out.end(), block.begin(), block.end());
    out.insert(out.end(), base.begin() + static_cast<std::ptrdiff_t>(table_offset), base.end());

    const libuasset::ValueResult<std::int32_t> packed =
        libuasset::pack_legacy_file_version(-9, static_cast<std::int64_t>(table_offset));
    CHECK(packed.has_value());
    if (!packed) {
        return out;
    }
    write_u32(out, kLegacyVersionFieldOffset, static_cast<std::uint32_t>(*packed));
    write_u32(out, kTotalHeaderSizeFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1PayloadOffset + kOffsetTableShift));
    write_u32(out, kNameOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1NameTableOffset + kOffsetTableShift));
    write_u32(out, kSoftPathsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + kOffsetTableShift));
    write_u32(out, kGatherableOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + kOffsetTableShift));
    write_u32(out, kExportOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1ExportOffset + kOffsetTableShift));
    write_u32(out, kImportOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1ImportOffset + kOffsetTableShift));
    write_u32(out, kCellExportOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + kOffsetTableShift));
    write_u32(out, kCellImportOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + kOffsetTableShift));
    write_u32(out, kMetadataOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + kOffsetTableShift));
    write_u32(out, kDependsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + kOffsetTableShift));
    write_u32(out, kSoftRefsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseSoftRefsOffset + kOffsetTableShift));
    write_u32(out, kSearchableOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseSoftRefsOffset + kOffsetTableShift));
    write_u32(out, kImportTypeOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseIthOffset + kOffsetTableShift));
    write_u32(out, kRegistryOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseRegistryOffset + kOffsetTableShift));
    write_u64(
        out, kBulkStartFieldOffset,
        static_cast<std::uint64_t>(test_fixtures::kF1BulkDataStartOffset + kOffsetTableShift));
    write_u32(out, kPreloadOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1PayloadOffset + kOffsetTableShift));
    write_u64(out, kExport0SerialOffsetFieldOffset + kOffsetTableShift,
              static_cast<std::uint64_t>(test_fixtures::kF1PayloadOffset + kOffsetTableShift));
    write_u64(out, kRegistryDependencyOffsetFieldOffset + kOffsetTableShift,
              static_cast<std::uint64_t>(kBaseRegistryDependencyOffset + kOffsetTableShift));
    return out;
}

std::vector<std::uint8_t> build_spot_package_with_overflow(bool overlap_export) {
    std::vector<std::uint8_t> out = build_spot_package();
    const std::size_t old_end_tag_offset = out.size() - 4U;
    out.insert(out.end() - 4, kOffsetTableHeaderSize, 0U);
    write_table_header(out, test_fixtures::kF1SummarySize, 1U, kOffsetTableHeaderSize,
                       old_end_tag_offset, kOffsetTableBlockSize);
    write_table_header(out, old_end_tag_offset, 1U, kOffsetTableHeaderSize, 0U,
                       kOffsetTableHeaderSize);
    if (overlap_export) {
        constexpr std::size_t kExportSerialSizeField = 28U;
        constexpr std::uint64_t kExpandedExportSize = 29U;
        constexpr std::uint64_t kExpandedBulkStart = 740U;
        write_u64(out, test_fixtures::kF1ExportOffset + kOffsetTableShift + kExportSerialSizeField,
                  kExpandedExportSize);
        write_u64(out, kBulkStartFieldOffset, kExpandedBulkStart);
    }
    return out;
}

libuasset::Package make_direct_package() {
    libuasset::Package package;
    package.loaded_from_source = true;
    package.summary = libuasset::make_default_summary();
    package.summary.summary_end_offset = 32U;
    package.summary.total_header_size = 128;
    package.summary.bulk_data_start_offset = 152;
    package.original_bytes = libuasset::ByteStorage(std::vector<std::uint8_t>(188U, 0U));
    package.end_tag_offset = 184U;
    package.name_range = libuasset::SectionRange{64U, 84U, true};
    package.import_range = libuasset::SectionRange{84U, 104U, true};
    package.export_range = libuasset::SectionRange{104U, 116U, true};
    libuasset::ExportEntry first;
    first.serial_offset = 128;
    first.serial_size = 19;
    libuasset::ExportEntry second;
    second.serial_offset = 147;
    second.serial_size = 5;
    package.exports.entries().push_back(first);
    package.exports.entries().push_back(second);
    package.offset_table.present = true;
    package.offset_table.offset = 32U;
    package.offset_table.end_offset = 64U;
    package.offset_table.rows.push_back(
        libuasset::OffsetTableRow{{'n', 'm', 'a', 'p'}, 0U, 64U, 20U, 80U});
    package.offset_table.rows.push_back(
        libuasset::OffsetTableRow{{'i', 'm', 'a', 'p'}, 0U, 84U, 20U, 96U});
    package.offset_table.rows.push_back(
        libuasset::OffsetTableRow{{'e', 'm', 'a', 'p'}, 0U, 104U, 12U, 112U});
    package.offset_table.rows.push_back(
        libuasset::OffsetTableRow{{'u', 'e', 'x', 'p'}, 0U, 128U, 24U, 128U});
    package.offset_table.rows.push_back(
        libuasset::OffsetTableRow{{'b', 'u', 'l', 'k'}, 0U, 152U, 32U, 144U});
    return package;
}

void check_malformed(const libuasset::Status& status, const char* path_fragment,
                     const char* limit_fragment) {
    CHECK(!status.has_value());
    if (status) {
        return;
    }
    CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    CHECK(status.error().section == "offset-table");
    CHECK(status.error().has_offset);
    CHECK(status.error().no_output);
    if (path_fragment != nullptr) {
        CHECK(status.error().path.find(path_fragment) != std::string::npos);
    }
    if (limit_fragment != nullptr) {
        CHECK(status.error().limit.find(limit_fragment) != std::string::npos);
    }
    CHECK(!status.error().limit.empty());
}

void test_direct_span_matching_and_mismatches() {
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_direct_package();
        package.byte_swapped = swapped;
        package.summary.byte_swapped = swapped;
        package.offset_table.rows.push_back(
            libuasset::OffsetTableRow{{'d', 'm', 'a', 'p'}, 0U, 0U, 0U, 160U});
        package.offset_table.rows.push_back(
            libuasset::OffsetTableRow{{'z', 'z', 'z', 'z'}, 0U, 10U, 5U, 176U});
        CHECK(libuasset::validate_offset_table_row_spans(package).has_value());
        CHECK(libuasset::validate_header_section_ranges(package).has_value());
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows[kNameRowIndex].offset = 65U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[0].Span",
                        "expected_offset=64");
        check_malformed(libuasset::validate_header_section_ranges(package), "rows[0].Span",
                        "expected_offset=64");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows[1U].size = 19U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[1].Span",
                        "expected_end=104");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows[2U].offset = 105U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[2].Span",
                        "expected_offset=104");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows[3U].size = 23U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[3].Span",
                        "expected_end=152");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows[4U].offset = 153U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[4].Span",
                        "expected_offset=152");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows.push_back(
            libuasset::OffsetTableRow{{'n', 'm', 'a', 'p'}, 0U, 64U, 20U, 192U});
        check_malformed(libuasset::validate_offset_table_row_spans(package), nullptr,
                        "nonoverlapping");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows = {
            libuasset::OffsetTableRow{{'n', 'm', 'a', 'p'}, 0U, 64U, 20U, 80U}};
        package.name_range = libuasset::SectionRange{84U, 64U, true};
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[0].Span",
                        "decoded_range_end");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows = {libuasset::OffsetTableRow{
            {'n', 'm', 'a', 'p'}, 0U, std::numeric_limits<std::uint64_t>::max() - 1U, 10U, 80U}};
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[0].Span",
                        "checked-64-bit-range");
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows = {
            libuasset::OffsetTableRow{{'n', 'm', 'a', 'p'}, 0U, 64U, 20U, 80U}};
        package.original_bytes = libuasset::ByteStorage(std::vector<std::uint8_t>(70U, 0U));
        package.end_tag_offset = 66U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[0].Span",
                        "file_extent");
    }
}

void test_direct_absent_and_sentinel_rows() {
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows.clear();
        package.offset_table.rows.push_back(
            libuasset::OffsetTableRow{{'s', 'o', 'b', 'j'}, 0U, 0U, 0U, 80U});
        CHECK(libuasset::validate_offset_table_row_spans(package).has_value());
    }
    {
        libuasset::Package package = make_direct_package();
        package.offset_table.rows.push_back(
            libuasset::OffsetTableRow{{'s', 'o', 'b', 'j'}, 0U, 64U, 20U, 160U});
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[5].Span",
                        "expected=absent");
    }
    {
        libuasset::Package package = make_direct_package();
        package.summary.bulk_data_start_offset = -1;
        package.offset_table.rows.pop_back();
        CHECK(libuasset::validate_offset_table_row_spans(package).has_value());
    }
    {
        libuasset::Package package = make_direct_package();
        package.summary.bulk_data_start_offset = -1;
        package.offset_table.rows.back().fourcc = {'b', 'u', 'l', 'k'};
        package.offset_table.rows.back().offset = 152U;
        package.offset_table.rows.back().size = 10U;
        check_malformed(libuasset::validate_offset_table_row_spans(package), "rows[4].Span",
                        "BulkDataStartOffset");
    }
    {
        libuasset::Package package = make_direct_package();
        package.summary.bulk_data_start_offset = -2;
        package.offset_table.rows.back() =
            libuasset::OffsetTableRow{{'b', 'u', 'l', 'k'}, 0U, 0U, 0U, 144U};
        CHECK(libuasset::validate_offset_table_row_spans(package).has_value());
    }
}

libuasset::Package make_multi_table_package() {
    libuasset::Package package = make_direct_package();
    package.summary.bulk_data_start_offset = -1;
    package.offset_table.rows.pop_back();
    package.offset_table.table_ranges = {libuasset::OffsetTableRange{32U, 64U},
                                         libuasset::OffsetTableRange{152U, 168U}};
    return package;
}

void test_physical_table_ranges() {
    for (const bool swapped : {false, true}) {
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            CHECK(libuasset::validate_offset_table_physical_ranges(package).has_value());
            CHECK(libuasset::validate_header_section_ranges(package).has_value());
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{140U, 156U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().section == "offset-table");
                CHECK(status.error().path.find("ranges[1].Span") != std::string::npos);
                CHECK(status.error().limit.find("conflict=export[0] payload") != std::string::npos);
                CHECK(status.error().has_offset && status.error().no_output);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{70U, 90U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().path.find("ranges[1].Span") != std::string::npos);
                CHECK(status.error().limit.find("name table") != std::string::npos);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{40U, 56U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().path.find("ranges[1].Span") != std::string::npos);
                CHECK(status.error().limit.find("nonoverlapping") != std::string::npos);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{184U, 188U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().path.find("ranges[1].Span") != std::string::npos);
                CHECK(status.error().message.find("end tag") != std::string::npos);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.has_trailer = true;
            package.end_tag_offset = 0U;
            package.summary.payload_toc_offset = 172;
            package.trailer.offset = 172U;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{160U, 180U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().path.find("ranges[1].Span") != std::string::npos);
                CHECK(status.error().limit.find("trailer_start=172") != std::string::npos);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{80U, 70U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().message.find("inverted") != std::string::npos);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{180U, 200U};
            const libuasset::Status status =
                libuasset::validate_offset_table_physical_ranges(package);
            CHECK(!status.has_value());
            if (!status) {
                CHECK(status.error().limit.find("file_extent=") != std::string::npos);
            }
        }
        {
            libuasset::Package package = make_multi_table_package();
            package.byte_swapped = swapped;
            package.offset_table.table_ranges.push_back(libuasset::OffsetTableRange{150U, 150U});
            CHECK(libuasset::validate_offset_table_physical_ranges(package).has_value());
        }
    }
}

void test_public_open_overflow_table_overlaps_export() {
    const std::vector<std::uint8_t> valid = build_spot_package_with_overflow(false);
    libuasset::OpenOptions options;
    const libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(valid, options);
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK(loaded->offset_table.table_ranges.size() == 2U);
    }
    const std::vector<std::uint8_t> bad = build_spot_package_with_overflow(true);
    const libuasset::ValueResult<libuasset::Package> rejected =
        libuasset::load_package_from_memory(bad, options);
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(rejected.error().section == "offset-table");
        CHECK(rejected.error().path.find("offset-table.ranges[1].Span") != std::string::npos);
        CHECK(rejected.error().limit.find("conflict=export[0] payload") != std::string::npos);
        CHECK(rejected.error().has_offset);
        CHECK(rejected.error().no_output);
    }
}

void test_public_report_and_writer_reject_overflow_overlap() {
    libuasset::OpenOptions options;
    libuasset::ValueResult<libuasset::Package> parsed =
        libuasset::load_package_from_memory(build_spot_package_with_overflow(false), options);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    parsed->offset_table.table_ranges[1U] = libuasset::OffsetTableRange{716U, 740U};
    uasset_package handle{};
    handle.package = *parsed;
    uasset_validation_report* report = nullptr;
    uasset_error error{};
    CHECK(uasset_package_validate_layers(&handle, &report, &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        bool found = false;
        for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
            uasset_validation_finding_info info{};
            uasset_string message{};
            CHECK(uasset_validation_report_get(report, index, &info, &message, nullptr) ==
                  UASSET_OK);
            const std::string section(info.section);
            const std::string path(info.path);
            if (section == "offset-table" &&
                path.find("offset-table.ranges[1].Span") != std::string::npos &&
                std::string(info.limit).find("export[0] payload") != std::string::npos) {
                found = true;
            }
            uasset_string_release(&message);
        }
        CHECK(found);
        uasset_validation_report_release(report);
    }

    libuasset::Package writer_package = *parsed;
    writer_package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{716U, 740U};
    const std::vector<std::uint8_t> replacement(
        static_cast<std::size_t>(writer_package.exports.entries()[0].serial_size), 0x5AU);
    CHECK(writer_package.set_export_payload(0U, replacement, 0, 0).has_value());
    libuasset::WriteOptions write_options;
    write_options.verify_after_write = false;
    write_options.verify_saved_hash = false;
    const libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(writer_package, write_options);
    CHECK(!written.has_value());
    if (!written) {
        CHECK((written.error().category == libuasset::ErrorCategory::malformed_structure ||
               written.error().category == libuasset::ErrorCategory::preservation));
        CHECK(written.error().section == "offset-table");
        CHECK(written.error().path.find("offset-table.ranges[1].Span") != std::string::npos);
        CHECK(!written.error().limit.empty());
        CHECK(written.error().has_offset);
    }

    libuasset::Package valid_package = *parsed;
    valid_package.offset_table.table_ranges[1U] = libuasset::OffsetTableRange{724U, 740U};
    const std::vector<std::uint8_t> valid_replacement(
        static_cast<std::size_t>(valid_package.exports.entries()[0].serial_size), 0x5AU);
    CHECK(valid_package.set_export_payload(0U, valid_replacement, 0, 0).has_value());
    const libuasset::ValueResult<libuasset::WriteResult> valid_written =
        libuasset::serialize_package(valid_package, write_options);
    CHECK(valid_written.has_value());
}

void test_public_open_rejects_offset_table_span_mismatch() {
    const std::vector<std::uint8_t> valid = build_spot_package();
    libuasset::OpenOptions options;
    const libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(valid, options);
    CHECK(loaded.has_value());

    std::vector<std::uint8_t> mutated = valid;
    const std::size_t row_offset =
        test_fixtures::kF1SummarySize + kOffsetTableHeaderSize + kRowOffsetLowField;
    write_u32(mutated, row_offset, 373U);
    const libuasset::ValueResult<libuasset::Package> rejected =
        libuasset::load_package_from_memory(mutated, options);
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(rejected.error().section == "offset-table");
        CHECK(rejected.error().path.find("rows[0].Span") != std::string::npos);
        CHECK(rejected.error().limit.find("expected_offset=372") != std::string::npos);
        CHECK(rejected.error().has_offset);
        CHECK(rejected.error().no_output);
    }
}

void test_public_validation_report_offset_table_finding() {
    libuasset::ValueResult<libuasset::Package> parsed =
        libuasset::load_package_from_memory(build_spot_package(), libuasset::OpenOptions{});
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    uasset_package handle{};
    handle.package = std::move(*parsed);
    handle.package.offset_table.rows[kNameRowIndex].offset += 1;
    uasset_validation_report* report = nullptr;
    uasset_error error{};
    CHECK(uasset_package_validate_layers(&handle, &report, &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    bool found = false;
    for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
        uasset_validation_finding_info info{};
        uasset_string message{};
        CHECK(uasset_validation_report_get(report, index, &info, &message, nullptr) == UASSET_OK);
        const std::string section(info.section);
        const std::string path(info.path);
        if (section == "offset-table" && path.find("rows[0].Span") != std::string::npos) {
            found = true;
            CHECK(info.severity == UASSET_SEVERITY_ERROR);
            CHECK(info.has_offset == 1U);
            CHECK(std::string(info.category) == "malformed-structure");
        }
        uasset_string_release(&message);
    }
    CHECK(found);
    uasset_validation_report_release(report);
}

} // namespace

int main() {
    test_direct_span_matching_and_mismatches();
    test_direct_absent_and_sentinel_rows();
    test_physical_table_ranges();
    test_public_open_overflow_table_overlaps_export();
    test_public_report_and_writer_reject_overflow_overlap();
    test_public_open_rejects_offset_table_span_mismatch();
    test_public_validation_report_offset_table_finding();
    if (GFailures == 0) {
        std::printf("[PASS] unit.offset_table_span_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d offset table span validation check(s) failed\n", GFailures);
    return 1;
}
