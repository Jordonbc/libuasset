#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "binary_io.h"
#include "blake3.h"
#include "error.h"
#include "limits.h"
#include "package.h"
#include "package_sections.h"
#include "package_writer.h"
#include "support/golden_packages.h"
#include "versioning.h"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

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
    for (std::size_t index = 24U; index < 44U; ++index) {
        bytes[index] = 0;
    }
    const std::array<std::uint8_t, 20> digest = libuasset::blake3_20(
        std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    for (std::size_t index = 0; index < 20U; ++index) {
        bytes[24U + index] = digest[index];
    }
}

std::vector<std::uint8_t> build_valid_table_block() {
    std::vector<std::uint8_t> block(64U, 0U);
    write_table_header(block, 0U, 1U, 16U, 0U, 64U);
    write_table_row(block, 16U, "nmap", 7U, 372U, 99U);
    write_table_row(block, 32U, "imap", 0U, 479U, 80U);
    // Third row has an all-zero FourCC and must be ignored.
    return block;
}

std::vector<std::uint8_t> build_package_with_offset_table() {
    const std::size_t table_offset = 308U;
    const std::size_t shift = 64U;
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
    write_u32(out, 4U, static_cast<std::uint32_t>(*packed));
    write_u32(out, 44U, 647U + 64U);   // TotalHeaderSize
    write_u32(out, 104U, 308U + 64U);  // NameOffset
    write_u32(out, 112U, 407U + 64U);  // SoftObjectPathsOffset
    write_u32(out, 124U, 407U + 64U);  // GatherableTextDataOffset
    write_u32(out, 132U, 495U + 64U);  // ExportOffset
    write_u32(out, 140U, 415U + 64U);  // ImportOffset
    write_u32(out, 148U, 607U + 64U);  // CellExportOffset
    write_u32(out, 156U, 607U + 64U);  // CellImportOffset
    write_u32(out, 160U, 407U + 64U);  // MetaDataOffset
    write_u32(out, 164U, 607U + 64U);  // DependsOffset
    write_u32(out, 172U, 611U + 64U);  // SoftPackageReferencesOffset
    write_u32(out, 176U, 611U + 64U);  // SearchableNamesOffset
    write_u32(out, 188U, 615U + 64U);  // ImportTypeHierarchiesOffset
    write_u32(out, 264U, 619U + 64U);  // AssetRegistryDataOffset
    write_u64(out, 268U, 660U + 64U);  // BulkDataStartOffset
    write_u32(out, 288U, 647U + 64U);  // PreloadDependencyOffset
    write_u64(out, 531U + 64U, 647U + 64U); // Export[0].SerialOffset
    write_u64(out, 619U + 64U, 631U + 64U); // Asset registry DependencyDataOffset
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
    std::vector<std::uint8_t> data(256U, 0U);
    const std::size_t table_offset = 16U;
    write_table_header(data, table_offset, 1U, 16U, 0U, 64U);
    write_table_row(data, table_offset + 16U, "nmap", 7U, 0x80U, 0x20U);
    write_table_row(data, table_offset + 32U, "emap", 0U, 0xC0U, 0x40U);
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
    CHECK(table.entry_size == 16U);
    CHECK(table.overflow_offset == 0U);
    CHECK(table.end_offset == table_offset + 64U);
    CHECK(table.table_offsets.size() == 1U);
    if (table.table_offsets.size() == 1U) {
        CHECK(table.table_offsets[0] == table_offset);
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
    std::vector<std::uint8_t> data(256U, 0U);
    write_table_header(data, 16U, 1U, 16U, 160U, 32U);
    write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
    write_table_header(data, 160U, 1U, 16U, 0U, 32U);
    write_table_row(data, 176U, "text", 0U, 0x40U, 0x18U);
    libuasset::BinaryReader reader(data);
    libuasset::OffsetTable table;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status = table.read(reader, 16U, data.size(), limits, diagnostics);
    CHECK(status.has_value());
    CHECK(table.present);
    CHECK(table.overflow_offset == 160U);
    CHECK(table.end_offset == 48U);
    CHECK(table.table_offsets.size() == 2U);
    if (table.table_offsets.size() == 2U) {
        CHECK(table.table_offsets[0] == 16U);
        CHECK(table.table_offsets[1] == 160U);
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
        ++g_failures;
    }
}

void test_direct_offset_table_rejections() {
    const libuasset::ParseLimits limits;
    {
        std::vector<std::uint8_t> data(64U, 0U);
        expect_offset_table_read_failure(data, 64U, limits, "table offset outside file");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 17U, 1U, 16U, 0U, 16U);
        expect_offset_table_read_failure(data, 17U, limits, "unaligned table offset");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 0U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
        data[16] = static_cast<std::uint8_t>('X');
        expect_offset_table_read_failure(data, 16U, limits, "bad FourCC");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 2U, 16U, 0U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
        expect_offset_table_read_failure(data, 16U, limits, "unsupported table version");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 15U, 0U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
        expect_offset_table_read_failure(data, 16U, limits, "entry size below 16");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 0U, 17U);
        expect_offset_table_read_failure(data, 16U, limits, "invalid header size");
    }
    {
        std::vector<std::uint8_t> data(64U, 0U);
        write_table_header(data, 16U, 1U, 16U, 0U, 64U);
        expect_offset_table_read_failure(data, 16U, limits, "table extends beyond file");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 0U, 48U);
        write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
        write_table_row(data, 48U, "imap", 0U, 0x40U, 0x10U);
        libuasset::ParseLimits tight;
        tight.max_section_entries = 1U;
        expect_offset_table_read_failure(data, 16U, tight, "row count exceeds limit");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 0U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0x100U, 1U);
        expect_offset_table_read_failure(data, 16U, limits, "row span past file end");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 0U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0U, 1U);
        data[32U + 6U] = 1U; // OffsetHigh bit 32 set: overflowing offset.
        expect_offset_table_read_failure(data, 16U, limits, "row offset high byte overflow");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 16U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
        expect_offset_table_read_failure(data, 16U, limits, "overflow chain cycle");
    }
    {
        std::vector<std::uint8_t> data(256U, 0U);
        write_table_header(data, 16U, 1U, 16U, 161U, 32U);
        write_table_row(data, 32U, "nmap", 0U, 0x20U, 0x10U);
        write_table_header(data, 161U, 1U, 16U, 0U, 16U);
        expect_offset_table_read_failure(data, 16U, limits, "unaligned overflow offset");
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
    CHECK(loaded->summary.legacy_unpacked.offset_table_offset == 308);
    CHECK(loaded->summary.legacy_unpacked.had_packed_offset);
    CHECK(loaded->summary.total_header_size == 711);
    CHECK(loaded->summary.name_offset == 372);
    CHECK(loaded->summary.import_offset == 479);
    CHECK(loaded->summary.export_offset == 559);
    CHECK(loaded->summary.asset_registry_data_offset == 683);
    CHECK(loaded->summary.bulk_data_start_offset == 724);
    CHECK(loaded->end_tag_offset == 724U);
    CHECK(loaded->offset_table.present);
    CHECK(loaded->offset_table.offset == 308U);
    CHECK(loaded->offset_table.version == 1U);
    CHECK(loaded->offset_table.entry_size == 16U);
    CHECK(loaded->offset_table.overflow_offset == 0U);
    CHECK(loaded->offset_table.end_offset == 372U);
    CHECK(loaded->offset_table.table_offsets.size() == 1U);
    CHECK(loaded->offset_table.rows.size() == 2U);
    if (loaded->offset_table.rows.size() == 2U) {
        CHECK(fourcc_equals(loaded->offset_table.rows[0].fourcc, "nmap"));
        CHECK(loaded->offset_table.rows[0].reserved == 7U);
        CHECK(loaded->offset_table.rows[0].offset == 372U);
        CHECK(loaded->offset_table.rows[0].size == 99U);
        CHECK(fourcc_equals(loaded->offset_table.rows[1].fourcc, "imap"));
        CHECK(loaded->offset_table.rows[1].offset == 479U);
        CHECK(loaded->offset_table.rows[1].size == 80U);
    }
    CHECK(loaded->names.entries().size() == 6U);
    CHECK(loaded->exports.entries().size() == 1U);
    if (loaded->exports.entries().size() == 1U) {
        CHECK(loaded->exports.entries()[0].serial_offset == 711);
        CHECK(loaded->exports.entries()[0].serial_size == 13);
    }
    CHECK(loaded->asset_registry.dependency.present);
    CHECK(loaded->asset_registry.dependency.offset == 695U);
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

void test_package_offset_table_rejections() {
    const std::vector<std::uint8_t> valid = build_package_with_offset_table();
    {
        std::vector<std::uint8_t> bytes = valid;
        libuasset::ValueResult<std::int32_t> packed =
            libuasset::pack_legacy_file_version(-9, 100);
        CHECK(packed.has_value());
        if (packed) {
            write_u32(bytes, 4U, static_cast<std::uint32_t>(*packed));
        }
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        libuasset::ValueResult<std::int32_t> packed =
            libuasset::pack_legacy_file_version(-9, 712);
        CHECK(packed.has_value());
        if (packed) {
            write_u32(bytes, 4U, static_cast<std::uint32_t>(*packed));
        }
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        write_u8(bytes, 308U, static_cast<std::uint8_t>('X'));
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        write_u8(bytes, 308U + 4U, 2U);
        libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category ==
                  libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        write_u8(bytes, 308U + 16U + 6U, 1U);
        CHECK(!load_package(bytes, false).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = valid;
        write_u32(bytes, 308U + 12U, 0xFFFFU);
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

    if (g_failures == 0) {
        std::cout << "[PASS] unit.offset_table\n";
        return 0;
    }
    std::cerr << g_failures << " offset table check(s) failed\n";
    return 1;
}
