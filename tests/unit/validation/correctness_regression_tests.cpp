// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "package/package_validation.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::uint64_t kPackageTag = 0x9E2A83C1ULL;
constexpr std::size_t kTrailerHeaderFixedSize = 28U;
constexpr std::size_t kTrailerEntryV2Size = 49U;
constexpr std::size_t kTrailerFooterSize = 20U;
constexpr std::size_t kTrailerMinSize = kTrailerHeaderFixedSize + kTrailerFooterSize;
constexpr std::uint8_t kAccessLocal = 0U;
constexpr std::uint8_t kAccessReferenced = 1U;
constexpr std::uint8_t kAccessVirtualized = 2U;
constexpr std::uint64_t kCompressedBufferHeaderSize = 64U;
constexpr std::size_t kOffsetTableHeaderSize = 16U;
constexpr std::size_t kOffsetTableRowSize = 16U;
constexpr std::size_t kOffsetTableHeaderFieldOffset = 12U;
constexpr std::uint8_t kOffsetTableSupportedEntrySize = 16U;
constexpr std::uint8_t kOffsetTableExtendedEntrySize = 32U;
constexpr std::int32_t kHistoricalUe4 = 521;
constexpr std::int32_t kLegacyNoCompatibleUe4 = 400;
constexpr std::uint32_t kLicenseeFlag = 0x80000000U;
constexpr std::uint32_t kHistoricalChangelistThreshold = 12740027U;
constexpr std::uint32_t kHistoricalChangelistBelow = 12740026U;
constexpr std::uint16_t kHistoricalEngineMajor = 4U;
constexpr std::uint16_t kHistoricalEngineMinor = 26U;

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

void write_table_header(std::vector<std::uint8_t>& data, std::size_t offset,
                        std::uint8_t entry_size, std::uint32_t size_low,
                        std::uint64_t overflow_offset = 0U) {
    write_u8(data, offset, static_cast<std::uint8_t>('S'));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>('P'));
    write_u8(data, offset + 2U, static_cast<std::uint8_t>('O'));
    write_u8(data, offset + 3U, static_cast<std::uint8_t>('T'));
    write_u8(data, offset + 4U, 1U);
    write_u8(data, offset + 5U, entry_size);
    write_u8(data, offset + 6U, static_cast<std::uint8_t>((overflow_offset >> 32U) & 0xFFU));
    write_u8(data, offset + 7U, 0U);
    write_u32(data, offset + 8U, static_cast<std::uint32_t>(overflow_offset & 0xFFFFFFFFU));
    write_u32(data, offset + kOffsetTableHeaderFieldOffset, size_low);
}

void write_table_row(std::vector<std::uint8_t>& data, std::size_t offset, const char* fourcc,
                     std::uint64_t row_offset, std::uint64_t row_size) {
    for (std::size_t index = 0; index < 4U; ++index) {
        write_u8(data, offset + index,
                 static_cast<std::uint8_t>(static_cast<unsigned char>(fourcc[index])));
    }
    write_u16(data, offset + 4U, 0U);
    write_u8(data, offset + 6U, static_cast<std::uint8_t>((row_offset >> 32U) & 0xFFU));
    write_u8(data, offset + 7U, static_cast<std::uint8_t>((row_size >> 32U) & 0xFFU));
    write_u32(data, offset + 8U, static_cast<std::uint32_t>(row_offset & 0xFFFFFFFFU));
    write_u32(data, offset + 12U, static_cast<std::uint32_t>(row_size & 0xFFFFFFFFU));
}

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        append_u8(out, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

void append_trailer_header(std::vector<std::uint8_t>& out, std::uint32_t header_length,
                           std::uint64_t payloads_data_length, std::int32_t num_payloads) {
    append_u64(out, kTrailerHeaderMagic);
    append_i32(out, 2);
    append_u32(out, header_length);
    append_u64(out, payloads_data_length);
    append_i32(out, num_payloads);
}

void append_trailer_entry(std::vector<std::uint8_t>& out, std::uint8_t access_mode,
                          std::int64_t offset_in_file, std::uint64_t compressed_size,
                          std::uint64_t raw_size) {
    for (std::size_t index = 0; index < 20U; ++index) {
        append_u8(out, static_cast<std::uint8_t>(index + 1U));
    }
    append_i64(out, offset_in_file);
    append_u64(out, compressed_size);
    append_u64(out, raw_size);
    append_u16(out, 0U);
    append_u16(out, 0U);
    append_u8(out, access_mode);
}

void append_trailer_footer(std::vector<std::uint8_t>& out, std::uint64_t trailer_length) {
    append_u64(out, kTrailerFooterMagic);
    append_u64(out, trailer_length);
    append_u32(out, static_cast<std::uint32_t>(kPackageTag));
}

libuasset::Status read_trailer(const std::vector<std::uint8_t>& bytes,
                               libuasset::PackageTrailerInfo& info) {
    libuasset::BinaryReader reader(bytes);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    return info.read(reader, 0U, bytes.size(), limits, diagnostics);
}

void add_export(libuasset::Package& package, std::int64_t offset, std::int64_t size) {
    libuasset::ExportEntry entry;
    entry.serial_offset = offset;
    entry.serial_size = size;
    package.exports.push_back(entry);
}

libuasset::Package make_export_validation_package() {
    libuasset::Package package;
    package.summary = libuasset::make_default_summary();
    package.summary.total_header_size = 64;
    package.summary.bulk_data_start_offset = -1;
    package.end_tag_offset = 500U;
    return package;
}

void test_zero_size_export_does_not_hide_overlap() {
    libuasset::Package package = make_export_validation_package();
    add_export(package, 100, 200);
    add_export(package, 150, 0);
    add_export(package, 250, 100);
    const libuasset::Status overlap = libuasset::validate_export_ranges(package, 500U);
    CHECK(!overlap.has_value());
    if (!overlap) {
        CHECK(overlap.error().category == libuasset::ErrorCategory::malformed_structure);
    }

    libuasset::Package disjoint = make_export_validation_package();
    add_export(disjoint, 100, 100);
    add_export(disjoint, 150, 0);
    add_export(disjoint, 250, 100);
    CHECK(libuasset::validate_export_ranges(disjoint, 500U).has_value());

    libuasset::Package bad_zero = make_export_validation_package();
    add_export(bad_zero, 16, 0);
    CHECK(!libuasset::validate_export_ranges(bad_zero, 500U).has_value());
}

void test_terminal_offset_table_and_extended_entry_size() {
    std::vector<std::uint8_t> data(
        kOffsetTableHeaderSize + kOffsetTableHeaderSize + kOffsetTableRowSize, 0U);
    const std::size_t table_offset = kOffsetTableHeaderSize;
    write_table_header(data, table_offset, kOffsetTableSupportedEntrySize,
                       static_cast<std::uint32_t>(kOffsetTableHeaderSize + kOffsetTableRowSize));
    write_table_row(data, table_offset + kOffsetTableHeaderSize, "nmap", 0x20U, 0x08U);
    libuasset::BinaryReader reader(data);
    libuasset::OffsetTable table;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status =
        table.read(reader, table_offset, data.size(), limits, diagnostics);
    CHECK(status.has_value());
    if (status) {
        CHECK(table.present);
        CHECK(table.rows.size() == 1U);
        CHECK(table.end_offset == data.size());
    }

    // Specifications/02-Package-Layout.md section 5.2 requires entry size >= 16;
    // wider entries keep the documented 16-byte prefix and add trailing bytes.
    std::vector<std::uint8_t> extended(kOffsetTableHeaderSize + 2U * kOffsetTableExtendedEntrySize,
                                       0U);
    write_table_header(extended, table_offset, kOffsetTableExtendedEntrySize,
                       static_cast<std::uint32_t>(2U * kOffsetTableExtendedEntrySize));
    write_table_row(extended, table_offset + kOffsetTableExtendedEntrySize, "nmap", 0x08U, 0x10U);
    libuasset::BinaryReader extended_reader(extended);
    libuasset::OffsetTable extended_table;
    const libuasset::Status extended_status =
        extended_table.read(extended_reader, table_offset, extended.size(), limits, diagnostics);
    CHECK(extended_status.has_value());
    if (extended_status) {
        CHECK(extended_table.present);
        CHECK(extended_table.entry_size == kOffsetTableExtendedEntrySize);
        CHECK(extended_table.rows.size() == 1U);
        CHECK(extended_table.end_offset == extended.size());
        if (extended_table.rows.size() == 1U) {
            CHECK(extended_table.rows[0].offset == 0x08U);
            CHECK(extended_table.rows[0].size == 0x10U);
        }
    }
    // Extended entries whose table span is not a multiple of the entry size are rejected.
    std::vector<std::uint8_t> bad_extended(kOffsetTableHeaderSize + kOffsetTableExtendedEntrySize,
                                           0U);
    write_table_header(bad_extended, table_offset, kOffsetTableExtendedEntrySize,
                       static_cast<std::uint32_t>(kOffsetTableHeaderSize + 4U));
    libuasset::BinaryReader bad_extended_reader(bad_extended);
    libuasset::OffsetTable bad_extended_table;
    CHECK(!bad_extended_table
               .read(bad_extended_reader, table_offset, bad_extended.size(), limits, diagnostics)
               .has_value());
}

void test_offset_table_primary_and_overflow_bounds() {
    const libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> data(128U, 0U);
        const std::size_t table_offset = kOffsetTableHeaderSize;
        write_table_header(data, table_offset, kOffsetTableSupportedEntrySize, 64U);
        write_table_row(data, table_offset + kOffsetTableHeaderSize, "nmap", 0x20U, 0x08U);
        write_table_row(data, table_offset + kOffsetTableHeaderSize + kOffsetTableRowSize, "imap",
                        0x30U, 0x08U);
        write_table_row(data, table_offset + kOffsetTableHeaderSize + 2U * kOffsetTableRowSize,
                        "emap", 0x40U, 0x08U);
        libuasset::BinaryReader reader(data);
        libuasset::OffsetTable table;
        const libuasset::Status status = table.read(reader, table_offset, 48U, limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        constexpr std::size_t kPrimaryOffset = 16U;
        constexpr std::size_t kOverflowOffset = 80U;
        constexpr std::size_t kOverflowSize = 32U;
        constexpr std::size_t kEndTagOffset = kOverflowOffset + kOverflowSize;
        std::vector<std::uint8_t> data(kEndTagOffset + 4U, 0U);
        write_table_header(data, kPrimaryOffset, kOffsetTableSupportedEntrySize,
                           kOffsetTableHeaderSize, kOverflowOffset);
        write_table_header(data, kOverflowOffset, kOffsetTableSupportedEntrySize, kOverflowSize);
        write_table_row(data, kOverflowOffset + kOffsetTableHeaderSize, "nmap", 0x20U, 0x08U);
        write_u32(data, kEndTagOffset, static_cast<std::uint32_t>(kPackageTag));
        libuasset::BinaryReader reader(data);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, kPrimaryOffset, 64U, limits, diagnostics);
        CHECK(status.has_value());
        if (status) {
            CHECK(table.present);
            CHECK(table.rows.size() == 1U);
            CHECK(table.table_offsets.size() == 2U);
        }
    }
    {
        constexpr std::size_t kPrimaryOffset = 16U;
        constexpr std::size_t kOverflowOffset = 80U;
        constexpr std::size_t kOverflowSize = 48U;
        std::vector<std::uint8_t> data(kOverflowOffset + kOverflowSize, 0U);
        write_table_header(data, kPrimaryOffset, kOffsetTableSupportedEntrySize,
                           kOffsetTableHeaderSize, kOverflowOffset);
        write_table_header(data, kOverflowOffset, kOffsetTableSupportedEntrySize, kOverflowSize);
        libuasset::BinaryReader reader(data);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, kPrimaryOffset, 64U, limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
}

void test_trailer_arithmetic_wrap_rejected() {
    std::vector<std::uint8_t> bytes;
    append_trailer_header(bytes, 32U, 0xFFFFFFFFFFFFFFFCULL, 0);
    append_trailer_footer(bytes, static_cast<std::uint64_t>(kTrailerMinSize));
    CHECK(bytes.size() == kTrailerMinSize);
    libuasset::PackageTrailerInfo info;
    const libuasset::Status status = read_trailer(bytes, info);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_trailer_local_entry_below_header_size_rejected() {
    const std::uint32_t header_length =
        static_cast<std::uint32_t>(kTrailerHeaderFixedSize + kTrailerEntryV2Size);
    const std::uint64_t payload_length = kCompressedBufferHeaderSize / 2U;
    std::vector<std::uint8_t> bytes;
    append_trailer_header(bytes, header_length, payload_length, 1);
    append_trailer_entry(bytes, kAccessLocal, 0, payload_length, 1U);
    bytes.insert(bytes.end(), static_cast<std::size_t>(payload_length), 0U);
    append_trailer_footer(bytes, header_length + payload_length + kTrailerFooterSize);
    libuasset::PackageTrailerInfo info;
    const libuasset::Status status = read_trailer(bytes, info);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_trailer_negative_referenced_offset_rejected() {
    const std::uint32_t header_length =
        static_cast<std::uint32_t>(kTrailerHeaderFixedSize + kTrailerEntryV2Size);
    std::vector<std::uint8_t> bytes;
    append_trailer_header(bytes, header_length, 0U, 1);
    append_trailer_entry(bytes, kAccessReferenced, -1,
                         static_cast<std::uint64_t>(kCompressedBufferHeaderSize), 0U);
    append_trailer_footer(bytes, header_length + kTrailerFooterSize);
    libuasset::PackageTrailerInfo info;
    const libuasset::Status status = read_trailer(bytes, info);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }

    std::vector<std::uint8_t> virtualized;
    append_trailer_header(virtualized, header_length, 0U, 1);
    append_trailer_entry(virtualized, kAccessVirtualized, -1,
                         std::numeric_limits<std::uint64_t>::max(), 1U);
    append_trailer_footer(virtualized, header_length + kTrailerFooterSize);
    libuasset::PackageTrailerInfo virtualized_info;
    CHECK(read_trailer(virtualized, virtualized_info).has_value());
}

libuasset::ValueResult<libuasset::PackageSummary>
parse_summary(const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

std::vector<std::uint8_t> write_summary_bytes(const libuasset::PackageSummary& summary) {
    libuasset::PackageSummary effective = summary;
    libuasset::BinaryWriter writer;
    libuasset::Status status = libuasset::write_package_summary(writer, effective);
    CHECK(status.has_value());
    if (effective.total_header_size == 0) {
        const std::size_t summary_size = writer.size();
        effective.total_header_size = static_cast<std::int32_t>(summary_size);
        libuasset::BinaryWriter sized_writer;
        status = libuasset::write_package_summary(sized_writer, effective);
        CHECK(status.has_value());
        return sized_writer.bytes();
    }
    return writer.bytes();
}

void test_engine_version_correction_preserves_stored_bytes() {
    struct VersionCase {
        std::int32_t ue4;
        std::uint32_t changelist;
        bool expect_licensee;
        bool compatible_serialized;
    };
    const VersionCase cases[] = {
        {kHistoricalUe4, kLicenseeFlag | kHistoricalChangelistThreshold, false, true},
        {kHistoricalUe4, kLicenseeFlag | kHistoricalChangelistBelow, true, true},
        {libuasset::kCurrentUE4Version, kLicenseeFlag | kHistoricalChangelistThreshold, true, true},
        {kLegacyNoCompatibleUe4, kLicenseeFlag | kHistoricalChangelistThreshold, false, false},
    };
    for (const VersionCase& test_case : cases) {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.ue4 = test_case.ue4;
        summary.versions.ue5 = 0;
        summary.saved_by_engine_version.major = kHistoricalEngineMajor;
        summary.saved_by_engine_version.minor = kHistoricalEngineMinor;
        summary.saved_by_engine_version.patch = 0;
        summary.saved_by_engine_version.changelist = test_case.changelist;
        summary.compatible_with_engine_version = summary.saved_by_engine_version;
        const std::vector<std::uint8_t> original = write_summary_bytes(summary);

        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(original);
        CHECK(parsed.has_value());
        if (!parsed) {
            continue;
        }
        CHECK(parsed->saved_by_engine_version.is_licensee_build() == test_case.expect_licensee);
        CHECK(parsed->saved_by_engine_version.changelist_number() ==
              (test_case.changelist & ~kLicenseeFlag));
        CHECK(parsed->has_raw_saved_by_engine_version);
        CHECK(parsed->raw_saved_by_engine_version.changelist == test_case.changelist);
        if (test_case.compatible_serialized) {
            CHECK(parsed->compatible_with_engine_version.is_licensee_build() ==
                  test_case.expect_licensee);
            CHECK(parsed->has_raw_compatible_with_engine_version);
            CHECK(parsed->raw_compatible_with_engine_version.changelist == test_case.changelist);
        } else {
            CHECK(!parsed->has_raw_compatible_with_engine_version);
            CHECK(parsed->compatible_with_engine_version == parsed->saved_by_engine_version);
        }
        const std::vector<std::uint8_t> rewritten = write_summary_bytes(*parsed);
        CHECK(rewritten == original);

        libuasset::ValueResult<libuasset::PackageSummary> reparsed = parse_summary(rewritten);
        CHECK(reparsed.has_value());
        if (reparsed) {
            CHECK(reparsed->saved_by_engine_version == parsed->saved_by_engine_version);
            CHECK(reparsed->compatible_with_engine_version ==
                  parsed->compatible_with_engine_version);
            CHECK(reparsed->raw_saved_by_engine_version.changelist == test_case.changelist);
        }
    }
}

} // namespace

int main() {
    test_zero_size_export_does_not_hide_overlap();
    test_terminal_offset_table_and_extended_entry_size();
    test_offset_table_primary_and_overflow_bounds();
    test_trailer_arithmetic_wrap_rejected();
    test_trailer_local_entry_below_header_size_rejected();
    test_trailer_negative_referenced_offset_rejected();
    test_engine_version_correction_preserves_stored_bytes();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.correctness_regression\n";
        return 0;
    }
    std::cerr << GFailures << " correctness regression check(s) failed\n";
    return 1;
}
