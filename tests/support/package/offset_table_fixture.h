// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/blake3.h"
#include "core/versioning.h"
#include "support/package/golden_packages.h"

namespace test_fixtures::offset_table {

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

inline void write_u8(std::vector<std::uint8_t>& data, std::size_t offset, std::uint8_t value) {
    if (offset < data.size()) {
        data[offset] = value;
    }
}

inline void write_u16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value) {
    write_u8(data, offset, static_cast<std::uint8_t>(value & 0xFFU));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

inline void write_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    write_u8(data, offset, static_cast<std::uint8_t>(value & 0xFFU));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    write_u8(data, offset + 2U, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    write_u8(data, offset + 3U, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

inline void write_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        write_u8(data, offset + (shift / 8U), static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

inline void write_table_header(std::vector<std::uint8_t>& data, std::size_t offset,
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

inline void write_table_row(std::vector<std::uint8_t>& data, std::size_t offset, const char* fourcc,
                            std::uint16_t reserved, std::uint64_t row_offset,
                            std::uint64_t row_size) {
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

inline void update_saved_hash(std::vector<std::uint8_t>& bytes) {
    for (std::size_t index = kSavedHashOffset; index < kSavedHashOffset + kSavedHashSize; ++index) {
        bytes[index] = 0;
    }
    const std::array<std::uint8_t, kSavedHashSize> digest =
        libuasset::blake3_20(std::span<const std::uint8_t>(bytes.data(), bytes.size()));
    for (std::size_t index = 0U; index < kSavedHashSize; ++index) {
        bytes[kSavedHashOffset + index] = digest[index];
    }
}

inline std::vector<std::uint8_t> build_valid_table_block() {
    std::vector<std::uint8_t> block(kOffsetTableBlockSize, 0U);
    write_table_header(block, 0U, 1U, kOffsetTableHeaderSize, 0U, kOffsetTableBlockSize);
    write_table_row(block, kOffsetTableHeaderSize, "nmap", 7U, 372U, 99U);
    write_table_row(block, kOffsetTableHeaderSize + kOffsetTableRowSize, "imap", 0U, 479U, 80U);
    // Third row has an all-zero FourCC and must be ignored.
    return block;
}

inline std::vector<std::uint8_t> build_package_with_offset_table() {
    const std::size_t table_offset = kF1SummarySize;
    const std::size_t shift = kOffsetTableShift;
    const std::vector<std::uint8_t> base = build_f1_package();
    const std::vector<std::uint8_t> block = build_valid_table_block();
    std::vector<std::uint8_t> out;
    out.reserve(base.size() + shift);
    out.insert(out.end(), base.begin(), base.begin() + static_cast<std::ptrdiff_t>(table_offset));
    out.insert(out.end(), block.begin(), block.end());
    out.insert(out.end(), base.begin() + static_cast<std::ptrdiff_t>(table_offset), base.end());

    libuasset::ValueResult<std::int32_t> packed =
        libuasset::pack_legacy_file_version(-9, static_cast<std::int64_t>(table_offset));
    if (!packed) {
        return out;
    }
    write_u32(out, kLegacyVersionFieldOffset, static_cast<std::uint32_t>(*packed));
    write_u32(out, kTotalHeaderSizeFieldOffset,
              static_cast<std::uint32_t>(kF1PayloadOffset + shift));
    write_u32(out, kNameOffsetFieldOffset, static_cast<std::uint32_t>(kF1NameTableOffset + shift));
    write_u32(out, kSoftPathsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + shift));
    write_u32(out, kGatherableTextOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + shift));
    write_u32(out, kExportOffsetFieldOffset, static_cast<std::uint32_t>(kF1ExportOffset + shift));
    write_u32(out, kImportOffsetFieldOffset, static_cast<std::uint32_t>(kF1ImportOffset + shift));
    write_u32(out, kCellExportOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + shift));
    write_u32(out, kCellImportOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseCellOffset + shift));
    write_u32(out, kMetadataOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseEmptySectionOffset + shift));
    write_u32(out, kDependsOffsetFieldOffset, static_cast<std::uint32_t>(kBaseCellOffset + shift));
    write_u32(out, kSoftRefsOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseSoftRefsOffset + shift));
    write_u32(out, kSearchableNamesOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseSoftRefsOffset + shift));
    write_u32(out, kImportTypeHierarchiesOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseImportTypeHierarchiesOffset + shift));
    write_u32(out, kAssetRegistryOffsetFieldOffset,
              static_cast<std::uint32_t>(kBaseRegistryOffset + shift));
    write_u64(out, kBulkDataStartFieldOffset,
              static_cast<std::uint64_t>(kF1BulkDataStartOffset + shift));
    write_u32(out, kPreloadDependencyOffsetFieldOffset,
              static_cast<std::uint32_t>(kF1PayloadOffset + shift));
    write_u64(out, kExport0SerialOffsetFieldOffset + shift,
              static_cast<std::uint64_t>(kF1PayloadOffset + shift));
    write_u64(out, kRegistryDependencyOffsetFieldOffset + shift,
              static_cast<std::uint64_t>(kBaseRegistryDependencyOffset + shift));
    (void)shift;
    update_saved_hash(out);
    return out;
}

} // namespace test_fixtures::offset_table
