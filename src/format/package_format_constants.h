// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>

namespace libuasset {

/** Shared trailer layout constants (Specifications/16-Package-Trailers.md). */
inline constexpr std::uint64_t kTrailerFooterSize = 20U;
inline constexpr std::uint64_t kTrailerHeaderSize = 28U;
inline constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
inline constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
inline constexpr std::uint64_t kTrailerEntrySizeV1 = 45U;
inline constexpr std::uint64_t kTrailerEntrySizeV2 = 49U;
inline constexpr std::uint64_t kTrailerIdentifierSize = 20U;
inline constexpr std::uint16_t kTrailerKnownFilterFlagsMask = 0x001FU;
inline constexpr std::uint8_t kTrailerAccessModeLocal = 0U;
inline constexpr std::uint8_t kTrailerAccessModeReferenced = 1U;
inline constexpr std::uint8_t kTrailerAccessModeVirtualized = 2U;
inline constexpr std::int32_t kTrailerVersionZero = 0;
inline constexpr std::int32_t kTrailerVersionOne = 1;
inline constexpr std::int32_t kTrailerVersionTwo = 2;

/** Shared canonical offset-table constants (Specifications/02 §5). */
inline constexpr std::uint8_t kOffsetTableVersion = 1U;
inline constexpr std::uint8_t kOffsetTableEntrySize = 16U;
inline constexpr std::uint64_t kOffsetTableFixedHeaderSize = 16U;
inline constexpr std::uint64_t kOffsetTableAlignmentMask = 3U;
inline constexpr std::uint64_t kOffsetTableValueLimit = (std::uint64_t{1} << 40U) - 1U;
inline constexpr std::uint64_t kOffsetTableFourCcBytes = 4U;
inline constexpr std::uint32_t kOffsetTableBitsPerWord = 32U;
inline constexpr std::array<char, 4> kOffsetTableMagic{'S', 'P', 'O', 'T'};

/** Shared TBitArray storage constants. */
inline constexpr std::uint32_t kBitArrayWordBits = 32U;
inline constexpr std::uint32_t kBitArrayWordMask = kBitArrayWordBits - 1U;

} // namespace libuasset
