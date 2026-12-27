// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/ftext_constants.h"
#include "property/ftext_number_codec.h"
#include "property/ftext_value_internal.h"

namespace libuasset::ftext_encode_detail {

/** Maximum array/argument counts accepted by the structured encoder. */
inline constexpr std::size_t GMaxEncodeBytes = ftext_detail::GTextMaxEncodedBytes;
inline constexpr std::size_t GMaxFormattedArguments = ftext_detail::GTextMaxFormattedArguments;
/** Known FText ETextFlag bitmask accepted by the encoder. */
inline constexpr std::uint32_t GKnownFlags = ftext_detail::GTextFlagKnownMask;
/** Save-only FText flags masked on persistent save. */
inline constexpr std::uint32_t GSaveOnlyFlags = ftext_detail::GTextFlagSaveOnlyMask;
/** Culture-invariant FText flag. */
inline constexpr std::uint32_t GCultureInvariantFlag = ftext_detail::GTextFlagCultureInvariant;
/** History type selecting the non-serialized invariant branch. */
inline constexpr std::int32_t GHistoryNone = ftext_detail::GTextHistoryNone;
/** History types accepted by the structured encoder. */
inline constexpr std::int32_t GHistoryBase = ftext_detail::GTextHistoryBase;
inline constexpr std::int32_t GHistoryNamedFormat = ftext_detail::GTextHistoryNamedFormat;
inline constexpr std::int32_t GHistoryOrderedFormat = ftext_detail::GTextHistoryOrderedFormat;
inline constexpr std::int32_t GHistoryArgumentFormat = ftext_detail::GTextHistoryArgumentFormat;
inline constexpr std::int32_t GHistoryAsNumber = ftext_detail::GTextHistoryAsNumber;
inline constexpr std::int32_t GHistoryAsPercent = ftext_detail::GTextHistoryAsPercent;
inline constexpr std::int32_t GHistoryAsCurrency = ftext_detail::GTextHistoryAsCurrency;
inline constexpr std::int32_t GHistoryAsDate = ftext_detail::GTextHistoryAsDate;
inline constexpr std::int32_t GHistoryAsTime = ftext_detail::GTextHistoryAsTime;
inline constexpr std::int32_t GHistoryAsDateTime = ftext_detail::GTextHistoryAsDateTime;
inline constexpr std::int32_t GHistoryTransform = ftext_detail::GTextHistoryTransform;
inline constexpr std::int32_t GHistoryStringTableEntry = ftext_detail::GTextHistoryStringTableEntry;
inline constexpr std::int32_t GHistoryTextGenerator = ftext_detail::GTextHistoryTextGenerator;
/** Highest supported FText history type. */
inline constexpr std::int32_t GHistoryMax = GHistoryTextGenerator;
/** Maximum number formatting rounding mode. */
inline constexpr std::uint8_t GRoundingModeMaximum = ftext_detail::GTextRoundingModeMaximum;

/** Logical section name reported by FText encoding failures. */
inline constexpr const char* GSection = "ftext-encode";

/** Internal layout gates in the same representation as the decoder. */
using Gate = ftext_detail::DecodeGates;

/** Internal FText encoding description storage. */
struct EncodeDesc {
    std::uint32_t flags = 0U;
    std::int32_t history = GHistoryNone;
    bool has_none_invariant = false;
    FString none_invariant;
    bool has_base = false;
    FString base_name_space;
    FString base_key;
    FString base_source;
    FString base_dev_notes;
    std::vector<std::uint8_t> format_text;
    std::vector<std::vector<std::uint8_t>> ordered_arguments;
    std::vector<std::vector<std::uint8_t>> argument_data;
    std::vector<std::vector<std::uint8_t>> named_keys;
    std::vector<std::vector<std::uint8_t>> named_values;
    bool has_currency_code = false;
    FString currency_code;
    bool has_options = false;
    ftext_detail::NumberFormattingOptions options{};
    bool has_number_source = false;
    std::vector<std::uint8_t> number_source;
    FString culture_name;
    bool has_date_time = false;
    std::int64_t ticks = 0;
    std::uint8_t date_style = 0U;
    std::uint8_t time_style = 0U;
    bool has_custom_pattern = false;
    FString custom_pattern;
    bool has_time_zone = false;
    FString time_zone;
    bool has_transform = false;
    std::vector<std::uint8_t> transform_source;
    std::uint8_t transform_type = 0U;
    bool has_table = false;
    NameRef table_id{};
    FString table_key;
    bool has_generator = false;
    NameRef generator_id{};
    std::vector<std::uint8_t> generator_contents;
};

/** Constructs a validation error using the FText encoder section. */
inline Error encode_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

/** Validates a serialized FString against package string limits. */
Status validate_fstring_limits(const FString& value, const ParseLimits& limits);

/** Writes one FString field, validating limits before emitting bytes. */
Status write_fstring_field(BinaryWriter& writer, const FString& value, const ParseLimits& limits);

/** Writes one validated FName reference. */
Status write_name_ref_field(BinaryWriter& writer, const Package& package, NameRef reference);

/** Validates a nested FText wire record with the shared gates and depth. */
Status validate_nested_text(const Package& package, std::span<const std::uint8_t> wire,
                            const Gate& gates, std::size_t depth);

/** Validates one FFormatArgumentValue wire record with the shared gates. */
Status validate_argument_value(const Package& package, std::span<const std::uint8_t> wire,
                               const Gate& gates, std::size_t depth);

/** Validates one FFormatArgumentData wire record with the shared gates. */
Status validate_argument_data(const Package& package, std::span<const std::uint8_t> wire,
                              const Gate& gates, std::size_t depth);

/** Resolves a tri-state gate, failing closed when unresolved. */
Status resolve_encode_gate(std::uint8_t gate, const char* message, bool& out);

/** Serializes one complete structured FText record with the shared gates. */
Status write_text_record(const Package& package, const EncodeDesc& desc, const Gate& gates,
                         BinaryWriter& writer, std::size_t depth);

} // namespace libuasset::ftext_encode_detail
