// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>

namespace libuasset::ftext_detail {

/** Private FText encoding and decoding limits shared across codecs. */
inline constexpr std::size_t GTextMaxEncodedBytes = 16U << 20;
inline constexpr std::size_t GTextMaxFormattedArguments = 4096U;

/** Private ETextFlag bits; public ABI parity is checked at the adapters. */
inline constexpr std::uint32_t GTextFlagTransient = 0x01U;
inline constexpr std::uint32_t GTextFlagCultureInvariant = 0x02U;
inline constexpr std::uint32_t GTextFlagConvertedProperty = 0x04U;
inline constexpr std::uint32_t GTextFlagImmutable = 0x08U;
inline constexpr std::uint32_t GTextFlagInitializedFromString = 0x10U;
inline constexpr std::uint32_t GTextFlagKnownMask = 0x1fU;
inline constexpr std::uint32_t GTextFlagSaveOnlyMask =
    GTextFlagConvertedProperty | GTextFlagInitializedFromString;

/** Private ETextHistoryType wire identifiers. */
inline constexpr std::int32_t GTextHistoryNone = -1;
inline constexpr std::int32_t GTextHistoryBase = 0;
inline constexpr std::int32_t GTextHistoryNamedFormat = 1;
inline constexpr std::int32_t GTextHistoryOrderedFormat = 2;
inline constexpr std::int32_t GTextHistoryArgumentFormat = 3;
inline constexpr std::int32_t GTextHistoryAsNumber = 4;
inline constexpr std::int32_t GTextHistoryAsPercent = 5;
inline constexpr std::int32_t GTextHistoryAsCurrency = 6;
inline constexpr std::int32_t GTextHistoryAsDate = 7;
inline constexpr std::int32_t GTextHistoryAsTime = 8;
inline constexpr std::int32_t GTextHistoryAsDateTime = 9;
inline constexpr std::int32_t GTextHistoryTransform = 10;
inline constexpr std::int32_t GTextHistoryStringTableEntry = 11;
inline constexpr std::int32_t GTextHistoryTextGenerator = 12;

/** Private FNumberFormattingOptions constraints. */
inline constexpr std::uint8_t GTextRoundingModeMaximum = 6U;

} // namespace libuasset::ftext_detail
