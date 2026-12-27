// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "core/error.h"
#include "format/binary_io.h"

namespace libuasset::ftext_detail {

/** Logical section name reported by FNumberFormattingOptions codec failures. */
inline constexpr const char* GNumberFormattingSection = "ftext-number-formatting";

/** Private FNumberFormattingOptions wire fields. */
struct NumberFormattingOptions {
    bool always_sign = false;
    bool always_sign_serialized = false;
    bool use_grouping = false;
    std::uint8_t rounding_mode = 0U;
    std::int32_t minimum_integral_digits = 0;
    std::int32_t maximum_integral_digits = 0;
    std::int32_t minimum_fractional_digits = 0;
    std::int32_t maximum_fractional_digits = 0;
};

/** Validates private number formatting option constraints. */
Status validate_number_formatting_options(const NumberFormattingOptions& options);

/** Encodes one FNumberFormattingOptions record using the resolved AlwaysSign presence. */
Status write_number_formatting_options(BinaryWriter& writer, const NumberFormattingOptions& options,
                                       bool always_sign_serialized);

/** Standalone decoded FNumberFormattingOptions record and wire size. */
struct DecodedNumberFormattingOptions {
    NumberFormattingOptions options;
    std::size_t consumed = 0U;
};

/** Decodes one standalone FNumberFormattingOptions record from bounded wire bytes. */
ValueResult<DecodedNumberFormattingOptions>
decode_number_formatting_options(bool byte_swapped, std::span<const std::uint8_t> wire,
                                 bool always_sign_serialized);

} // namespace libuasset::ftext_detail
