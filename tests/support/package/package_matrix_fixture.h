// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <libuasset/advanced/package/custom_versions.h>

#include "core/versioning.h"
#include "format/binary_types.h"

namespace test_fixtures::package_matrix {

// Current-layout F1 package summary field offsets (Specifications/03).
inline constexpr std::size_t kTagOffset = 0;
inline constexpr std::size_t kLegacyVersionOffset = 4, kUe3VersionOffset = 8;
inline constexpr std::size_t kUe4VersionOffset = 12, kUe5VersionOffset = 16;
inline constexpr std::size_t kLicenseeVersionOffset = 20, kSavedHashOffset = 24;
inline constexpr std::size_t kSavedHashSize = 20, kTotalHeaderSizeOffset = 44;
inline constexpr std::size_t kCustomVersionCountOffset = 48, kCustomVersionEntryOffset = 52;
inline constexpr std::size_t kCustomVersionEntrySize = 20, kCustomVersionEntryWords = 5;
inline constexpr std::size_t kPackageNameLengthOffset = 92, kPackageFlagsOffset = 96;
inline constexpr std::size_t kSummaryScalarWordsEnd = 220;
inline constexpr std::size_t kSavedEngineVersionOffset = 220, kCompatibleEngineVersionOffset = 234;
inline constexpr std::size_t kEngineVersionSize = 14;
inline constexpr std::size_t kCompressionFlagsOffset = 248, kCompressedChunksCountOffset = 252;
inline constexpr std::size_t kPackageSourceOffset = 256, kAdditionalCookCountOffset = 260;
inline constexpr std::size_t kAssetRegistryFieldOffset = 264, kBulkDataStartFieldOffset = 268;
inline constexpr std::size_t kWorldTileFieldOffset = 276, kChunkIdsCountFieldOffset = 280;
inline constexpr std::size_t kPreloadCountFieldOffset = 284, kPreloadOffsetFieldOffset = 288;
inline constexpr std::size_t kNamesRefCountFieldOffset = 292, kPayloadTocFieldOffset = 296;
inline constexpr std::size_t kDataResourceFieldOffset = 304;

// Package table layout constants used by the F1-like fixtures.
inline constexpr std::size_t kU16Size = 2, kU32Size = 4, kU64Size = 8;
inline constexpr std::size_t kGuidSize = 16, kBitsPerByte = 8;
inline constexpr std::uint32_t kU32Bits = 32, kU64Bits = 64, kByteMask = 0xFFU;
inline constexpr std::size_t kF1NameCount = 6, kF1ImportCount = 2, kF1ExportCount = 1;
inline constexpr std::size_t kCustomVersionCount = 2;
inline constexpr std::size_t kImportEntrySize = 40, kExportEntrySize = 112;
inline constexpr std::size_t kNameTableMetadataSize = 8;
inline constexpr std::size_t kRegistryWordCount = 5;
inline constexpr std::size_t kExportScalarWordsBeforeSizes = 7;
inline constexpr std::size_t kExportSerialSizeOffset = 28, kExportSerialOffsetOffset = 36;
inline constexpr std::size_t kExportFlagsAndDepsOffset = 44, kExportFlagsAndDepsWords = 13;
inline constexpr std::size_t kExportScriptStartOffset = 96, kExportScriptEndOffset = 104;
inline constexpr std::size_t kFnameSize = 8, kFnameNumberOffset = 4, kPayloadRootSize = 1;
inline constexpr std::size_t kRegistryDependencyWords = 5;

// Synthetic summary/version test values.
inline constexpr std::int32_t kLegacyMinus4 = -4, kLegacyTexture = -6;
inline constexpr std::int32_t kLegacyNoTexture = -7, kLegacyWithUe5 = -8;
inline constexpr std::int32_t kLegacyTestUe4 = 400;
inline constexpr std::uint32_t kHistoricalLegacyZeroOffsetRaw = 0x000000F7U;
inline constexpr std::int32_t kInvalidLegacyGeneration = -10;
inline constexpr std::int32_t kCoreCustomVersion = 4, kEditorCustomVersion = 3;
inline constexpr std::int32_t kLegacyAssetRegistryOffset = 0x1234;
inline constexpr std::int32_t kLoopAssetRegistryOffset = 0x2345;
inline constexpr std::uint32_t kLegacyPackageSource = 0xDEADBEEFU;
inline constexpr std::int64_t kLegacyBulkStart = 0x0102030405060708LL;
inline constexpr std::int64_t kLegacyAltBulkStart = 0x1122334455667788LL;
inline constexpr std::int32_t kTextureAllocationsValue = 0x55;
inline constexpr std::int64_t kPackedOffsetTableLocation = 0x40;
inline constexpr std::uint32_t kHistoricalChangelistThreshold = 12740027U;
inline constexpr std::uint32_t kHistoricalChangelistBelow = 12740026U;
inline constexpr std::uint32_t kLicenseeFlag = 0x80000000U;
inline constexpr std::uint32_t kChangelistNumberMask = 0x7FFFFFFFU;
inline constexpr std::uint16_t kHistoricalEngineMajor = 4, kHistoricalEngineMinor = 26;
inline constexpr std::int32_t kPreCorrectionUe4 = libuasset::ue4_version::kCorrectLicenseeFlag - 1;
inline constexpr std::size_t kF2HeaderSize = 867, kF2NameCount = 9;
inline constexpr std::size_t kF2SoftPathOffset = 471, kF2ImportOffset = 479;
inline constexpr std::size_t kF2ExportOffset = 599, kF2MapSectionOffset = 823;
inline constexpr std::size_t kF2SoftRefOffset = 831, kF2IthOffset = 835;
inline constexpr std::size_t kF2RegistryOffset = 839, kF2ImportCount = 3, kF2ExportCount = 2;
inline constexpr std::size_t kF2GenerationExportCount = 2, kF2GenerationNameCount = 9;
inline constexpr std::size_t kAdvisoryMinimumPackageSize = 32;
inline constexpr std::size_t kTruncatedSummaryBytes = 100;

inline void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < kU32Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

inline void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

inline void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < kU64Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

inline void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0);
}

inline void append_fstring_ascii(std::vector<std::uint8_t>& out, const std::string& text) {
    if (text.empty()) {
        append_i32(out, 0);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
    out.push_back(0);
}

inline void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid) {
    append_u32(out, guid.a);
    append_u32(out, guid.b);
    append_u32(out, guid.c);
    append_u32(out, guid.d);
}

inline std::uint32_t read_u32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + kU32Size > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << kBitsPerByte) |
           (static_cast<std::uint32_t>(bytes[offset + kU16Size]) << (kU16Size * kBitsPerByte)) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << (3U * kBitsPerByte));
}

inline std::int32_t read_i32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::int32_t>(read_u32_le(bytes, offset));
}

} // namespace test_fixtures::package_matrix
