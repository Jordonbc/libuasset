#pragma once

#include <cstddef>
#include <libuasset/advanced/package/name_types.h>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/ftext_value_internal.h"
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/ftext.h>

namespace libuasset::ftext_encode_detail {

/** Maximum caller-supplied encoded sub-record size accepted by the encoder. */
inline constexpr std::size_t GMaxEncodeBytes = 16U << 20;
/** Maximum formatted argument count accepted in one FText history. */
inline constexpr std::size_t GMaxFormattedArguments = 4096U;
/** Known FText ETextFlag bitmask accepted by the encoder. */
inline constexpr std::uint32_t GKnownFlags = 0x1fU;
/** Save-only FText flags masked on persistent save. */
inline constexpr std::uint32_t GSaveOnlyFlags =
    UASSET_FTEXT_FLAG_CONVERTED_PROPERTY | UASSET_FTEXT_FLAG_INITIALIZED_FROM_STRING;
/** Culture-invariant FText flag. */
inline constexpr std::uint32_t GCultureInvariantFlag = UASSET_FTEXT_FLAG_CULTURE_INVARIANT;
/** History type selecting the non-serialized invariant branch. */
inline constexpr std::int32_t GHistoryNone = UASSET_FTEXT_ENCODE_HISTORY_NONE;
/** Highest supported FText history type. */
inline constexpr std::int32_t GHistoryMax = UASSET_FTEXT_ENCODE_HISTORY_TEXT_GENERATOR;

/** Logical section name reported by FText encoding failures. */
inline constexpr const char* GSection = "ftext-encode";

/** Internal layout gates in the same representation as the decoder. */
using Gate = ftext_detail::DecodeGates;

/** Caller-facing FText encoding description storage. */
struct EncodeDesc {
    std::uint32_t flags = 0U;
    std::int32_t history = UASSET_FTEXT_ENCODE_HISTORY_NONE;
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
    uasset_number_formatting_options options{};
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
    uasset_name_ref table_id{};
    FString table_key;
    bool has_generator = false;
    uasset_name_ref generator_id{};
    std::vector<std::uint8_t> generator_contents;
};

/** Constructs a validation error using the FText encoder section. */
inline Error encode_error(ErrorCategory category, std::string message) {
    return make_error(category, std::move(message), GSection);
}

/** Parses public gate values into the internal gate representation. */
Status parse_gates(const uasset_ftext_decode_gates* source, Gate& gates);

/** Copies a public FString value into an internal FString representation. */
uasset_status copy_public_fstring(const uasset_fstring_value* value, FString& out, uasset_error* error);

/** Validates a serialized FString against package string limits. */
Status validate_fstring_limits(const FString& value, const ParseLimits& limits);

/** Writes one FString field, validating limits before emitting bytes. */
Status write_fstring_field(BinaryWriter& writer, const FString& value, const ParseLimits& limits);

/** Writes one validated FName reference. */
Status write_name_ref_field(BinaryWriter& writer, const Package& package, uasset_name_ref reference);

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

/** Encodes one FNumberFormattingOptions record using a resolved AlwaysSign flag. */
Status write_number_options(BinaryWriter& writer, const uasset_number_formatting_options& options,
                            bool always_sign_serialized);

/** Validates the public FNumberFormattingOptions structure and its limits. */
Status validate_number_options(const uasset_number_formatting_options& options);

/** Returns the description storage for a public opaque description handle. */
const EncodeDesc& desc_value(const uasset_ftext_encode_desc* desc);

} // namespace libuasset::ftext_encode_detail

/** Opaque caller encoding description holding the internal tree. */
struct uasset_ftext_encode_desc {
    libuasset::ftext_encode_detail::EncodeDesc value;
};
