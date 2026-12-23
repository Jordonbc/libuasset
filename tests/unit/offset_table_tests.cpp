#include <libuasset/libuasset.h>
#include <libuasset/libuasset_metadata_sections.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "blake3.h"
#include "error.h"
#include "package.h"
#include "package_sections.h"
#include "package_writer.h"
#include "package_writer_spot.h"
#include "parse_limits.h"
#include "support/golden_packages.h"
#include "versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kDirectTableBufferSize = 256U;
constexpr std::size_t kSmallTableBufferSize = 64U;
constexpr std::size_t kOffsetTableHeaderSize = 16U;
constexpr std::size_t kOffsetTableRowSize = 16U;
constexpr std::size_t kOffsetTableBlockSize = 64U;
constexpr std::size_t kOffsetTableShift = 64U;
constexpr std::size_t kSavedHashOffset = 24U;
constexpr std::size_t kSavedHashSize = 20U;
constexpr std::size_t kLegacyVersionFieldOffset = 4U;
constexpr std::size_t kOffsetTableVersionFieldOffset = 4U;
constexpr std::size_t kOffsetTableSizeLowFieldOffset = 12U;
constexpr std::size_t kOffsetTableRowHighByteFieldOffset = 6U;
constexpr std::size_t kTotalHeaderSizeFieldOffset = 44U;
constexpr std::size_t kNameOffsetFieldOffset = 104U;
constexpr std::size_t kSoftPathsOffsetFieldOffset = 112U;
constexpr std::size_t kGatherableTextOffsetFieldOffset = 124U;
constexpr std::size_t kExportOffsetFieldOffset = 132U;
constexpr std::size_t kImportOffsetFieldOffset = 140U;
constexpr std::size_t kCellExportOffsetFieldOffset = 148U;
constexpr std::size_t kCellImportOffsetFieldOffset = 156U;
constexpr std::size_t kMetadataOffsetFieldOffset = 160U;
constexpr std::size_t kDependsOffsetFieldOffset = 164U;
constexpr std::size_t kSoftRefsOffsetFieldOffset = 172U;
constexpr std::size_t kSearchableNamesOffsetFieldOffset = 176U;
constexpr std::size_t kImportTypeHierarchiesOffsetFieldOffset = 188U;
constexpr std::size_t kAssetRegistryOffsetFieldOffset = 264U;
constexpr std::size_t kBulkDataStartFieldOffset = 268U;
constexpr std::size_t kPreloadDependencyOffsetFieldOffset = 288U;
constexpr std::size_t kExport0SerialOffsetFieldOffset = 531U;
constexpr std::size_t kRegistryDependencyOffsetFieldOffset = 619U;
constexpr std::size_t kBaseEmptySectionOffset = 407U;
constexpr std::size_t kBaseCellOffset = 607U;
constexpr std::size_t kBaseSoftRefsOffset = 611U;
constexpr std::size_t kBaseImportTypeHierarchiesOffset = 615U;
constexpr std::size_t kBaseRegistryOffset = 619U;
constexpr std::size_t kBaseRegistryDependencyOffset = 631U;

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
    write_u8(data, offset, static_cast<std::uint8_t>(value & 0xFFU));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    write_u8(data, offset + 2U, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    write_u8(data, offset + 3U, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void write_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        write_u8(data, offset + (shift / 8U),
                 static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void write_table_header(std::vector<std::uint8_t>& data, std::size_t offset,
                        std::uint8_t version, std::uint8_t entry_size,
                        std::uint64_t overflow_offset, std::uint32_t size_low) {
    write_u8(data, offset, static_cast<std::uint8_t>('S'));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>('P'));
    write_u8(data, offset + 2U, static_cast<std::uint8_t>('O'));
    write_u8(data, offset + 3U, static_cast<std::uint8_t>('T'));
    write_u8(data, offset + 4U, version);
    write_u8(data, offset + 5U, entry_size);
    write_u8(data, offset + 6U, static_cast<std::uint8_t>((overflow_offset >> 32U) & 0xFFU));
    write_u8(data, offset + 7U, 0U);
    write_u32(data, offset + 8U, static_cast<std::uint32_t>(overflow_offset & 0xFFFFFFFFU));
    write_u32(data, offset + 12U, size_low);
}

void write_table_row(std::vector<std::uint8_t>& data, std::size_t offset, const char* fourcc,
                     std::uint16_t reserved, std::uint64_t row_offset, std::uint64_t row_size) {
    for (std::size_t index = 0; index < 4U; ++index) {
        write_u8(data, offset + index,
                 static_cast<std::uint8_t>(static_cast<unsigned char>(fourcc[index])));
    }
    write_u16(data, offset + 4U, reserved);
    write_u8(data, offset + 6U, static_cast<std::uint8_t>((row_offset >> 32U) & 0xFFU));
    write_u8(data, offset + 7U, static_cast<std::uint8_t>((row_size >> 32U) & 0xFFU));
    write_u32(data, offset + 8U, static_cast<std::uint32_t>(row_offset & 0xFFFFFFFFU));
    write_u32(data, offset + 12U, static_cast<std::uint32_t>(row_size & 0xFFFFFFFFU));
}

bool fourcc_equals(const std::array<char, 4>& fourcc, const char* expected) {
    for (std::size_t index = 0; index < 4U; ++index) {
        if (fourcc[index] != expected[index]) {
            return false;
        }
    }
    return true;
}

void update_saved_hash(std::vector<std::uint8_t>& bytes) {
    for (std::size_t index = kSavedHashOffset; index < kSavedHashOffset + kSavedHashSize;
         ++index) {
        bytes[index] = 0;
    }
    const std::array<std::uint8_t, kSavedHashSize> digest = libuasset::blake3_20(
        std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    for (std::size_t index = 0; index < kSavedHashSize; ++index) {
        bytes[kSavedHashOffset + index] = digest[index];
    }
}

std::vector<std::uint8_t> build_valid_table_block() {
    std::vector<std::uint8_t> block(kOffsetTableBlockSize, 0U);
    write_table_header(block, 0U, 1U, kOffsetTableHeaderSize, 0U, kOffsetTableBlockSize);
    write_table_row(block, kOffsetTableHeaderSize, "nmap", 7U, 372U, 99U);
    write_table_row(block, kOffsetTableHeaderSize + kOffsetTableRowSize, "imap", 0U, 479U, 80U);
    // Third row has an all-zero FourCC and must be ignored.
    return block;
}

std::vector<std::uint8_t> build_package_with_offset_table() {
    const std::size_t table_offset = test_fixtures::kF1SummarySize;
    const std::size_t shift = kOffsetTableShift;
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> block = build_valid_table_block();
    std::vector<std::uint8_t> out;
    out.reserve(base.size() + shift);
    out.insert(out.end(), base.begin(),
               base.begin() + static_cast<std::ptrdiff_t>(table_offset));
    out.insert(out.end(), block.begin(), block.end());
    out.insert(out.end(), base.begin() + static_cast<std::ptrdiff_t>(table_offset),
               base.end());

    libuasset::ValueResult<std::int32_t> packed =
        libuasset::pack_legacy_file_version(-9, static_cast<std::int64_t>(table_offset));
    if (!packed) {
        return out;
    }
    write_u32(out, kLegacyVersionFieldOffset, static_cast<std::uint32_t>(*packed));
    write_u32(out, kTotalHeaderSizeFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1PayloadOffset + shift));
    write_u32(out, kNameOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1NameTableOffset + shift));
    write_u32(out, kSoftPathsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + shift));
    write_u32(out, kGatherableTextOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + shift));
    write_u32(out, kExportOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1ExportOffset + shift));
    write_u32(out, kImportOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1ImportOffset + shift));
    write_u32(out, kCellExportOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + shift));
    write_u32(out, kCellImportOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + shift));
    write_u32(out, kMetadataOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + shift));
    write_u32(out, kDependsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + shift));
    write_u32(out, kSoftRefsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseSoftRefsOffset + shift));
    write_u32(out, kSearchableNamesOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseSoftRefsOffset + shift));
    write_u32(out, kImportTypeHierarchiesOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseImportTypeHierarchiesOffset + shift));
    write_u32(out, kAssetRegistryOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseRegistryOffset + shift));
    write_u64(out, kBulkDataStartFieldOffset,
              static_cast<std::uint64_t>(test_fixtures::kF1BulkDataStartOffset + shift));
    write_u32(out, kPreloadDependencyOffsetFieldOffset,
              static_cast<std::uint32_t>(test_fixtures::kF1PayloadOffset + shift));
    write_u64(out, kExport0SerialOffsetFieldOffset + shift,
              static_cast<std::uint64_t>(test_fixtures::kF1PayloadOffset + shift));
    write_u64(out, kRegistryDependencyOffsetFieldOffset + shift,
              static_cast<std::uint64_t>(kBaseRegistryDependencyOffset + shift));
    (void)shift;
    update_saved_hash(out);
    return out;
}

libuasset::ValueResult<libuasset::Package> load_package(
    const std::vector<std::uint8_t>& bytes, bool verify_saved_hash) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = verify_saved_hash;
    return libuasset::load_package_from_memory(bytes, options);
}

void test_direct_offset_table_parse() {
    std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
    const std::size_t table_offset = kOffsetTableHeaderSize;
    write_table_header(data, table_offset, 1U, kOffsetTableHeaderSize, 0U, kOffsetTableBlockSize);
    write_table_row(data, table_offset + kOffsetTableHeaderSize, "nmap", 7U, 0x80U, 0x20U);
    write_table_row(data, table_offset + kOffsetTableHeaderSize + kOffsetTableRowSize, "emap", 0U,
                    0xC0U, 0x40U);
    libuasset::BinaryReader reader(data);
    libuasset::OffsetTable table;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status =
        table.read(reader, table_offset, data.size(), limits, diagnostics);
    CHECK(status.has_value());
    CHECK(table.present);
    CHECK(table.offset == table_offset);
    CHECK(table.version == 1U);
    CHECK(table.entry_size == kOffsetTableHeaderSize);
    CHECK(table.overflow_offset == 0U);
    CHECK(table.end_offset == table_offset + kOffsetTableBlockSize);
    CHECK(table.table_offsets.size() == 1U);
    if (table.table_offsets.size() == 1U) {
        CHECK(table.table_offsets[0] == table_offset);
    }
    CHECK(table.table_ranges.size() == 1U);
    if (table.table_ranges.size() == 1U) {
        CHECK(table.table_ranges[0].offset == table_offset);
        CHECK(table.table_ranges[0].end == table_offset + kOffsetTableBlockSize);
    }
    CHECK(table.rows.size() == 2U);
    if (table.rows.size() == 2U) {
        CHECK(fourcc_equals(table.rows[0].fourcc, "nmap"));
        CHECK(table.rows[0].reserved == 7U);
        CHECK(table.rows[0].offset == 0x80U);
        CHECK(table.rows[0].size == 0x20U);
        CHECK(fourcc_equals(table.rows[1].fourcc, "emap"));
        CHECK(table.rows[1].offset == 0xC0U);
        CHECK(table.rows[1].size == 0x40U);
    }

    libuasset::OffsetTable empty;
    const libuasset::Status empty_status =
        empty.read(reader, 0U, data.size(), limits, diagnostics);
    CHECK(empty_status.has_value());
    CHECK(!empty.present);
    CHECK(empty.rows.empty());
}

void test_direct_offset_table_overflow_chain() {
    std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
    constexpr std::size_t kOverflowHeaderOffset = 160U;
    constexpr std::size_t kOverflowHeaderSize = 32U;
    write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, kOverflowHeaderOffset,
                       kOverflowHeaderSize);
    write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U, 0x10U);
    write_table_header(data, kOverflowHeaderOffset, 1U, kOffsetTableHeaderSize, 0U,
                       kOverflowHeaderSize);
    write_table_row(data, kOverflowHeaderOffset + kOffsetTableHeaderSize, "text", 0U, 0x40U, 0x18U);
    libuasset::BinaryReader reader(data);
    libuasset::OffsetTable table;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status =
        table.read(reader, kOffsetTableHeaderSize, data.size(), limits, diagnostics);
    CHECK(status.has_value());
    CHECK(table.present);
    CHECK(table.overflow_offset == kOverflowHeaderOffset);
    CHECK(table.end_offset == kOffsetTableHeaderSize + kOverflowHeaderSize);
    CHECK(table.table_offsets.size() == 2U);
    if (table.table_offsets.size() == 2U) {
        CHECK(table.table_offsets[0] == kOffsetTableHeaderSize);
        CHECK(table.table_offsets[1] == kOverflowHeaderOffset);
    }
    CHECK(table.table_ranges.size() == 2U);
    if (table.table_ranges.size() == 2U) {
        CHECK(table.table_ranges[0].offset == kOffsetTableHeaderSize);
        CHECK(table.table_ranges[0].end == kOffsetTableHeaderSize + kOverflowHeaderSize);
        CHECK(table.table_ranges[1].offset == kOverflowHeaderOffset);
        CHECK(table.table_ranges[1].end == kOverflowHeaderOffset + kOverflowHeaderSize);
    }
    CHECK(table.rows.size() == 2U);
    if (table.rows.size() == 2U) {
        CHECK(fourcc_equals(table.rows[0].fourcc, "nmap"));
        CHECK(fourcc_equals(table.rows[1].fourcc, "text"));
        CHECK(table.rows[1].offset == 0x40U);
        CHECK(table.rows[1].size == 0x18U);
    }
}

void expect_offset_table_read_failure(std::vector<std::uint8_t> data,
                                      std::uint64_t table_offset,
                                      const libuasset::ParseLimits& limits,
                                      const char* label) {
    libuasset::BinaryReader reader(data);
    libuasset::OffsetTable table;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status =
        table.read(reader, table_offset, data.size(), limits, diagnostics);
    if (status.has_value()) {
        std::cerr << "FAIL offset table negative case loaded: " << label << "\n";
        ++GFailures;
    }
}

void test_direct_offset_table_rejections() {
    const libuasset::ParseLimits limits;
    {
        std::vector<std::uint8_t> data(kSmallTableBufferSize, 0U);
        expect_offset_table_read_failure(data, kSmallTableBufferSize, limits,
                                         "table offset outside file");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        constexpr std::size_t kUnalignedOffset = 17U;
        write_table_header(data, kUnalignedOffset, 1U, kOffsetTableHeaderSize, 0U, 16U);
        expect_offset_table_read_failure(data, kUnalignedOffset, limits,
                                         "unaligned table offset");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, 0U, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                        0x10U);
        data[kOffsetTableHeaderSize] = static_cast<std::uint8_t>('X');
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits, "bad FourCC");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        constexpr std::uint8_t kUnsupportedVersion = 2U;
        write_table_header(data, kOffsetTableHeaderSize, kUnsupportedVersion,
                           kOffsetTableHeaderSize, 0U, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                        0x10U);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "unsupported table version");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        constexpr std::uint8_t kUndersizedEntry = 15U;
        write_table_header(data, kOffsetTableHeaderSize, 1U, kUndersizedEntry, 0U, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                        0x10U);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "entry size below 16");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, 0U, 17U);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "invalid header size");
    }
    {
        std::vector<std::uint8_t> data(kSmallTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, 0U,
                           kSmallTableBufferSize);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "table extends beyond file");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, 0U, 48U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                        0x10U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize + kOffsetTableRowSize,
                        "imap", 0U, 0x40U, 0x10U);
        libuasset::ParseLimits tight;
        tight.max_section_entries = 1U;
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, tight,
                                         "row count exceeds limit");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, 0U, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x100U,
                        1U);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "row span past file end");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize, 0U, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0U, 1U);
        const std::size_t kRowOffsetHighByteField = kOffsetTableRowHighByteFieldOffset;
        data[kOffsetTableHeaderSize + kOffsetTableHeaderSize + kRowOffsetHighByteField] = 1U;
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "row offset high byte overflow");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize,
                           kOffsetTableHeaderSize, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                        0x10U);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "overflow chain cycle");
    }
    {
        std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
        constexpr std::size_t kUnalignedOverflow = 161U;
        write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize,
                           kUnalignedOverflow, 32U);
        write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                        0x10U);
        write_table_header(data, kUnalignedOverflow, 1U, kOffsetTableHeaderSize, 0U, 16U);
        expect_offset_table_read_failure(data, kOffsetTableHeaderSize, limits,
                                         "unaligned overflow offset");
    }
}

void test_package_offset_table_load_and_preservation() {
    const std::vector<std::uint8_t> bytes = build_package_with_offset_table();
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        std::cerr << "offset table package load failed: " << loaded.error().message << "\n";
        return;
    }
    CHECK(loaded->summary.raw_legacy_file_version < 0);
    CHECK(loaded->summary.legacy_unpacked.legacy_file_version == -9);
    CHECK(loaded->summary.legacy_unpacked.offset_table_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1SummarySize));
    CHECK(loaded->summary.legacy_unpacked.had_packed_offset);
    CHECK(loaded->summary.total_header_size ==
          static_cast<std::int64_t>(test_fixtures::kF1PayloadOffset + kOffsetTableShift));
    CHECK(loaded->summary.name_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1NameTableOffset + kOffsetTableShift));
    CHECK(loaded->summary.import_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1ImportOffset + kOffsetTableShift));
    CHECK(loaded->summary.export_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1ExportOffset + kOffsetTableShift));
    CHECK(loaded->summary.asset_registry_data_offset ==
          static_cast<std::int64_t>(kBaseRegistryOffset + kOffsetTableShift));
    CHECK(loaded->summary.bulk_data_start_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1BulkDataStartOffset + kOffsetTableShift));
    CHECK(loaded->end_tag_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1BulkDataStartOffset + kOffsetTableShift));
    CHECK(loaded->offset_table.present);
    CHECK(loaded->offset_table.offset == test_fixtures::kF1SummarySize);
    CHECK(loaded->offset_table.version == 1U);
    CHECK(loaded->offset_table.entry_size == kOffsetTableHeaderSize);
    CHECK(loaded->offset_table.overflow_offset == 0U);
    CHECK(loaded->offset_table.end_offset == test_fixtures::kF1NameTableOffset + kOffsetTableShift);
    CHECK(loaded->offset_table.table_offsets.size() == 1U);
    CHECK(loaded->offset_table.rows.size() == 2U);
    if (loaded->offset_table.rows.size() == 2U) {
        CHECK(fourcc_equals(loaded->offset_table.rows[0].fourcc, "nmap"));
        CHECK(loaded->offset_table.rows[0].reserved == 7U);
        CHECK(loaded->offset_table.rows[0].offset ==
              static_cast<std::size_t>(test_fixtures::kF1NameTableOffset + kOffsetTableShift));
        CHECK(loaded->offset_table.rows[0].size == 99U);
        CHECK(fourcc_equals(loaded->offset_table.rows[1].fourcc, "imap"));
        CHECK(loaded->offset_table.rows[1].offset ==
              static_cast<std::size_t>(test_fixtures::kF1ImportOffset + kOffsetTableShift));
        CHECK(loaded->offset_table.rows[1].size == 80U);
    }
    CHECK(loaded->names.entries().size() == 6U);
    CHECK(loaded->exports.entries().size() == 1U);
    if (loaded->exports.entries().size() == 1U) {
        CHECK(loaded->exports.entries()[0].serial_offset ==
              static_cast<std::int64_t>(test_fixtures::kF1PayloadOffset + kOffsetTableShift));
        CHECK(loaded->exports.entries()[0].serial_size ==
              static_cast<std::int64_t>(test_fixtures::kF1PayloadSize));
    }
    CHECK(loaded->asset_registry.dependency.present);
    CHECK(loaded->asset_registry.dependency.offset ==
          static_cast<std::int64_t>(kBaseRegistryDependencyOffset + kOffsetTableShift));
    CHECK(loaded->saved_hash_verified);

    libuasset::WriteOptions options;
    options.verify_after_write = true;
    options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->byte_identical_to_source);
        CHECK(written->bytes == bytes);
    }
}

void test_offset_table_tail_relocation_guard() {
    const std::vector<std::uint8_t> bytes = build_package_with_offset_table();
    libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, true);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    const std::vector<std::uint8_t> replacement(14U, 0xAAU);
    const libuasset::Status mutation =
        loaded->set_export_payload(0, replacement, 0, 9);
    CHECK(mutation.has_value());
    libuasset::WriteOptions options;
    options.verify_after_write = false;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, options);
    CHECK(!written.has_value());
    if (!written) {
        CHECK(written.error().category == libuasset::ErrorCategory::preservation);
        CHECK(written.error().message.find("offset table") != std::string::npos);
    }
}

/** First/second row locations in the synthetic name/import-only SPOT fixture. */
constexpr std::size_t kNameRow = test_fixtures::kF1SummarySize + kOffsetTableHeaderSize;
constexpr std::size_t kImportRow = kNameRow + kOffsetTableRowSize;
constexpr std::size_t kPayloadRow = kImportRow + kOffsetTableRowSize;
constexpr std::size_t kOriginalPayload = test_fixtures::kF1PayloadOffset + kOffsetTableShift;
constexpr std::uint32_t kPayloadRowIndex = 2U;
constexpr std::size_t kRowReservedField = 4U;
constexpr std::size_t kRowOffsetLowField = 8U;
constexpr std::uint8_t kReplacementByte = 0xA6U;
constexpr std::uint32_t kFirstExport = 0U;

using CPackage = std::unique_ptr<lu_package, decltype(&lu_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&lu_buffer_release)>;

/** A checked, immutable SPOT fixture must have no flags/reserved data. */
std::vector<std::uint8_t> build_header_only_spot_package(bool with_payload_row = false) {
    std::vector<std::uint8_t> bytes = build_package_with_offset_table();
    write_u16(bytes, kNameRow + kRowReservedField, 0U);
    if (with_payload_row) {
        write_table_row(bytes, kPayloadRow, "uexp", 0U, kOriginalPayload,
                        test_fixtures::kF1PayloadSize);
    }
    update_saved_hash(bytes);
    return bytes;
}

/** Opens from actual serialized bytes with SavedHash verification on. */
CPackage open_checked_c_package(std::span<const std::uint8_t> bytes, lu_error& error) {
    lu_open_options options;
    lu_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(lu_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    lu_package_release);
}

/** Verified header rows stay intact; an exact payload row follows the export size. */
void test_public_spot_resize(std::size_t replacement_size, bool with_payload_row = false) {
    const std::vector<std::uint8_t> input = build_header_only_spot_package(with_payload_row);
    lu_error error;
    CPackage package = open_checked_c_package(input, error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    CHECK(lu_package_write_memory(package.get(), nullptr, &data, &size, &error) == LU_OK);
    const CBuffer unchanged(data, lu_buffer_release);
    CHECK(data != nullptr && std::ranges::equal(std::span(data, size), input));
    CHECK(lu_package_offset_table_range_count(package.get()) == 1U);
    lu_offset_table_range_info table_range{};
    std::memset(&table_range, 0xA5, sizeof(table_range));
    CHECK(lu_package_get_offset_table_range(package.get(), 0U, &table_range, &error) == LU_OK);
    CHECK(table_range.struct_size == static_cast<std::uint32_t>(sizeof(table_range)));
    CHECK(table_range.reserved0 == 0U);
    CHECK(table_range.offset == test_fixtures::kF1SummarySize);
    CHECK(table_range.end == test_fixtures::kF1NameTableOffset + kOffsetTableShift);

    const std::vector<std::uint8_t> replacement(replacement_size, kReplacementByte);
    CHECK(lu_package_set_export_payload(package.get(), kFirstExport, replacement.data(),
                                        replacement.size(), 0, 0, &error) == LU_OK);
    data = nullptr;
    size = 0;
    const lu_status result = lu_package_write_memory(package.get(), nullptr, &data, &size, &error);
    const CBuffer resized(data, lu_buffer_release);
    CHECK(result == LU_OK);
    if (result != LU_OK || data == nullptr) {
        std::cerr << error.message << '\n';
        return;
    }
    const std::span<const std::uint8_t> output(data, size);
    CPackage reopened = open_checked_c_package(output, error);
    CHECK(reopened != nullptr);
    if (reopened == nullptr) {
        return;
    }
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0;
    CHECK(lu_package_get_export_payload(reopened.get(), kFirstExport, &payload, &payload_size,
                                        &error) == LU_OK);
    CHECK(payload != nullptr && std::ranges::equal(std::span(payload, payload_size), replacement));
    CHECK(size + test_fixtures::kF1PayloadSize == input.size() + replacement_size);
    const std::size_t spot_start = test_fixtures::kF1SummarySize;
    const std::size_t header_end = test_fixtures::kF1ExportOffset + kOffsetTableShift;
    const std::size_t stable_length = header_end - spot_start;
    std::vector<std::uint8_t> expected(input.begin() + static_cast<std::ptrdiff_t>(spot_start),
                                       input.begin() + static_cast<std::ptrdiff_t>(header_end));
    if (with_payload_row) {
        lu_offset_table_row_info row{};
        CHECK(lu_package_get_offset_table_row(reopened.get(), kPayloadRowIndex, &row, &error) ==
              LU_OK);
        lu_export_info exported{};
        CHECK(lu_package_get_export(reopened.get(), kFirstExport, &exported, &error) == LU_OK);
        CHECK(row.offset == kOriginalPayload &&
              row.offset == static_cast<std::uint64_t>(exported.serial_offset) &&
              row.size == replacement_size &&
              row.size == static_cast<std::uint64_t>(exported.serial_size));
        write_u32(expected, kPayloadRow + kOffsetTableSizeLowFieldOffset - spot_start,
                  static_cast<std::uint32_t>(replacement_size));
    }
    CHECK(std::ranges::equal(output.subspan(spot_start, stable_length), expected));
}

/** Valid, non-whitelisted SPOT rows remain readable, but cannot authorize a resize. */
void check_public_spot_resize_refusal(std::vector<std::uint8_t> bytes) {
    update_saved_hash(bytes);
    lu_error error;
    CPackage package = open_checked_c_package(bytes, error);
    if (package == nullptr) {
        CHECK(error.code == LU_ERROR_MALFORMED_STRUCTURE &&
              std::string(error.section) == "offset-table" && error.has_offset != 0U &&
              error.path[0] != '\0' && error.limit[0] != '\0');
        return;
    }
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    CHECK(lu_package_write_memory(package.get(), nullptr, &data, &size, &error) == LU_OK);
    const CBuffer unchanged(data, lu_buffer_release);
    CHECK(data != nullptr && std::ranges::equal(std::span(data, size), bytes));

    const std::vector<std::uint8_t> replacement(test_fixtures::kF1PayloadSize + 1U,
                                                kReplacementByte);
    CHECK(lu_package_set_export_payload(package.get(), kFirstExport, replacement.data(),
                                        replacement.size(), 0, 0, &error) == LU_OK);
    lu_write_options options;
    lu_write_options_init(&options);
    options.verify_after_write = 0;
    data = nullptr;
    size = 0;
    CHECK(lu_package_write_memory(package.get(), &options, &data, &size, &error) ==
          LU_ERROR_PRESERVATION);
    CHECK(std::string(error.section) == "offset-table");
    const CBuffer refused(data, lu_buffer_release);
    CHECK(data == nullptr && size == 0);
}

void test_public_spot_resize_refusals() {
    const std::vector<std::uint8_t> baseline = build_header_only_spot_package();
    std::vector<std::uint8_t> unknown = baseline;
    write_u8(unknown, kNameRow, static_cast<std::uint8_t>('u'));
    check_public_spot_resize_refusal(std::move(unknown));

    std::vector<std::uint8_t> wrong_span = baseline;
    const std::size_t name_offset = test_fixtures::kF1NameTableOffset + kOffsetTableShift;
    write_u32(wrong_span, kNameRow + kRowOffsetLowField,
              static_cast<std::uint32_t>(name_offset + 1U));
    check_public_spot_resize_refusal(std::move(wrong_span));

    std::vector<std::uint8_t> overlapping = baseline;
    const std::span<const std::uint8_t> first =
        std::span(baseline).subspan(kNameRow, kOffsetTableRowSize);
    std::ranges::copy(first, overlapping.begin() + static_cast<std::ptrdiff_t>(kImportRow));
    check_public_spot_resize_refusal(std::move(overlapping));

    std::vector<std::uint8_t> tail_row = baseline;
    const std::size_t payload_offset = test_fixtures::kF1PayloadOffset + kOffsetTableShift;
    write_table_row(tail_row, kImportRow, "imap", 0U, payload_offset, 1U);
    check_public_spot_resize_refusal(std::move(tail_row));

    for (const std::size_t invalid_size : {std::size_t{0}, test_fixtures::kF1PayloadSize - 1U}) {
        std::vector<std::uint8_t> invalid_payload_row = build_header_only_spot_package(true);
        write_table_row(invalid_payload_row, kPayloadRow, "uexp", 0U, kOriginalPayload,
                        invalid_size);
        check_public_spot_resize_refusal(std::move(invalid_payload_row));
    }
    std::vector<std::uint8_t> ambiguous_payload_row = build_header_only_spot_package(true);
    write_table_row(ambiguous_payload_row, kNameRow, "uexp", 0U, kOriginalPayload,
                    test_fixtures::kF1PayloadSize);
    check_public_spot_resize_refusal(std::move(ambiguous_payload_row));

    std::vector<std::uint8_t> opaque_tail = build_header_only_spot_package(true);
    opaque_tail.insert(opaque_tail.end() - static_cast<std::ptrdiff_t>(sizeof(std::uint32_t)),
                       kReplacementByte);
    check_public_spot_resize_refusal(std::move(opaque_tail));
    std::vector<std::uint8_t> overflow = baseline;
    const std::size_t overflow_offset = test_fixtures::kF1EndTagOffset + kOffsetTableShift;
    overflow.insert(overflow.begin() + static_cast<std::ptrdiff_t>(overflow_offset),
                    kOffsetTableHeaderSize, 0U);
    write_table_header(overflow, test_fixtures::kF1SummarySize, 1U, kOffsetTableRowSize,
                       overflow_offset, kOffsetTableBlockSize);
    write_table_header(overflow, overflow_offset, 1U, kOffsetTableRowSize, 0U,
                       kOffsetTableHeaderSize);
    check_public_spot_resize_refusal(std::move(overflow));
}

/** Even a recognized row cannot authorize a changed or relocated name-table span. */
void test_spot_refuses_changed_header() {
    const std::vector<std::uint8_t> bytes = build_header_only_spot_package();
    const std::vector<std::uint8_t> replacement(test_fixtures::kF1PayloadSize + 1U,
                                                kReplacementByte);
    for (const char* name : {"Note", "LongName"}) {
        libuasset::ValueResult<libuasset::Package> package = load_package(bytes, true);
        CHECK(package.has_value());
        if (!package || package->names.entries().empty()) {
            return;
        }
        package->names.entries().front().name = libuasset::FString::from_ascii(name);
        CHECK(package->set_export_payload(kFirstExport, replacement, 0, 0).has_value());
        libuasset::WriteOptions options;
        options.verify_after_write = false;
        const libuasset::ValueResult<libuasset::WriteResult> rewritten =
            libuasset::serialize_package(*package, options);
        CHECK(!rewritten && rewritten.error().category == libuasset::ErrorCategory::preservation);
    }
}

/** Reject unrepresentable offsets/sizes before changing any row byte. */
void test_spot_span_width_limit() {
    constexpr std::uint64_t kOutside40Bits = 1ULL << 40U;
    std::vector<std::uint8_t> row(kOffsetTableRowSize, 0U);
    write_table_row(row, 0U, "uexp", 0U, 12U, 7U);
    const std::vector<std::uint8_t> original = row;
    CHECK(!libuasset::patch_spot_payload_span(row, false, kOutside40Bits, 1U));
    CHECK(!libuasset::patch_spot_payload_span(row, false, 1U, kOutside40Bits));
    CHECK(row == original);
}

void test_package_offset_table_rejections() {
    const std::vector<std::uint8_t> valid = build_package_with_offset_table();
    {
        std::vector<std::uint8_t> bytes = valid;
        libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(-9, 100);
        CHECK(packed.has_value());
        if (packed) {
            write_u32(bytes, 4U, static_cast<std::uint32_t>(*packed));
        }
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(-9, 712);
        CHECK(packed.has_value());
        if (packed) {
            write_u32(bytes, 4U, static_cast<std::uint32_t>(*packed));
        }
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        write_u8(bytes, test_fixtures::kF1SummarySize, static_cast<std::uint8_t>('X'));
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::size_t version_field =
            test_fixtures::kF1SummarySize + kOffsetTableVersionFieldOffset;
        write_u8(bytes, version_field, 2U);
        libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category ==
                  libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::size_t row_high_byte = test_fixtures::kF1SummarySize +
                                          kOffsetTableHeaderSize +
                                          kOffsetTableRowHighByteFieldOffset;
        write_u8(bytes, row_high_byte, 1U);
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::size_t size_low_field =
            test_fixtures::kF1SummarySize + kOffsetTableSizeLowFieldOffset;
        write_u32(bytes, size_low_field, 0xFFFFU);
        CHECK(!load_package(bytes, false).has_value());
    }
}

} // namespace

int main() {
    test_direct_offset_table_parse();
    test_direct_offset_table_overflow_chain();
    test_direct_offset_table_rejections();
    test_package_offset_table_load_and_preservation();
    test_offset_table_tail_relocation_guard();
    test_public_spot_resize(test_fixtures::kF1PayloadSize + 1U);
    test_public_spot_resize(test_fixtures::kF1PayloadSize - 1U);
    test_public_spot_resize(test_fixtures::kF1PayloadSize + 1U, true);
    test_public_spot_resize(test_fixtures::kF1PayloadSize - 1U, true);
    test_public_spot_resize_refusals();
    test_spot_refuses_changed_header();
    test_spot_span_width_limit();
    test_package_offset_table_rejections();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.offset_table\n";
        return 0;
    }
    std::cerr << GFailures << " offset table check(s) failed\n";
    return 1;
}
