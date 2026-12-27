// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/libuasset.h>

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

#include "core/blake3.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_writer.h"
#include "package/package_writer_spot.h"
#include "support/package/golden_packages.h"
#include "support/package/offset_table_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace test_fixtures::offset_table;

bool fourcc_equals(const std::array<char, 4>& fourcc, const char* expected) {
    for (std::size_t index = 0; index < 4U; ++index) {
        if (fourcc[index] != expected[index]) {
            return false;
        }
    }
    return true;
}

libuasset::ValueResult<libuasset::Package> load_package(const std::vector<std::uint8_t>& bytes,
                                                        bool verify_saved_hash) {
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
    const libuasset::Status empty_status = empty.read(reader, 0U, data.size(), limits, diagnostics);
    CHECK(empty_status.has_value());
    CHECK(!empty.present);
    CHECK(empty.rows.empty());
}

void test_direct_offset_table_overflow_chain() {
    std::vector<std::uint8_t> data(kDirectTableBufferSize, 0U);
    constexpr std::size_t kOverflowHeaderOffset = 160U;
    constexpr std::size_t kOverflowHeaderSize = 32U;
    write_table_header(data, kOffsetTableHeaderSize, 1U, kOffsetTableHeaderSize,
                       kOverflowHeaderOffset, kOverflowHeaderSize);
    write_table_row(data, kOffsetTableHeaderSize + kOffsetTableHeaderSize, "nmap", 0U, 0x20U,
                    0x10U);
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

void expect_offset_table_read_failure(std::vector<std::uint8_t> data, std::uint64_t table_offset,
                                      const libuasset::ParseLimits& limits, const char* label) {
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
        expect_offset_table_read_failure(data, kUnalignedOffset, limits, "unaligned table offset");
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
    const libuasset::Status mutation = loaded->set_export_payload(0, replacement, 0, 9);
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
            CHECK(loaded.error().category == libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        const std::size_t row_high_byte = test_fixtures::kF1SummarySize + kOffsetTableHeaderSize +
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
    test_package_offset_table_rejections();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.offset_table\n";
        return 0;
    }
    std::cerr << GFailures << " offset table check(s) failed\n";
    return 1;
}
