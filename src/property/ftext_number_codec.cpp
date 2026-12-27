// SPDX-License-Identifier: MPL-2.0

#include "property/ftext_number_codec.h"

#include "property/ftext_constants.h"

namespace libuasset::ftext_detail {

Status validate_number_formatting_options(const NumberFormattingOptions& options) {
    if (options.rounding_mode > GTextRoundingModeMaximum) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid FNumberFormattingOptions value",
                                          GNumberFormattingSection));
    }
    if (!options.always_sign_serialized && options.always_sign) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Unsynchronized AlwaysSign requires always_sign_serialized to be nonzero",
                       GNumberFormattingSection));
    }
    return {};
}

Status write_number_formatting_options(BinaryWriter& writer, const NumberFormattingOptions& options,
                                       bool always_sign_serialized) {
    const Status valid = validate_number_formatting_options(options);
    if (!valid) {
        return valid;
    }
    if (always_sign_serialized != options.always_sign_serialized) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "FNumberFormattingOptions AlwaysSign presence disagrees with the resolved "
                       "gate",
                       GNumberFormattingSection));
    }
    if (always_sign_serialized) {
        writer.write_bool32(options.always_sign);
    }
    writer.write_bool32(options.use_grouping);
    writer.write_i8(static_cast<std::int8_t>(options.rounding_mode));
    writer.write_i32(options.minimum_integral_digits);
    writer.write_i32(options.maximum_integral_digits);
    writer.write_i32(options.minimum_fractional_digits);
    writer.write_i32(options.maximum_fractional_digits);
    return {};
}

ValueResult<DecodedNumberFormattingOptions>
decode_number_formatting_options(bool byte_swapped, std::span<const std::uint8_t> wire,
                                 bool always_sign_serialized) {
    BinaryReader reader(wire, byte_swapped);
    NumberFormattingOptions options;
    options.always_sign_serialized = always_sign_serialized;
    if (always_sign_serialized) {
        bool value = false;
        if (!reader.read_bool32(value)) {
            return std::unexpected(make_error(ErrorCategory::malformed_property,
                                              "Invalid AlwaysSign archive bool",
                                              GNumberFormattingSection));
        }
        options.always_sign = value;
    }
    bool use_grouping = false;
    if (!reader.read_bool32(use_grouping)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Missing or invalid UseGrouping archive bool",
                                          GNumberFormattingSection));
    }
    options.use_grouping = use_grouping;
    std::int8_t rounding = 0;
    if (!reader.read_i8(rounding)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property, "Missing RoundingMode",
                                          GNumberFormattingSection));
    }
    if (rounding < 0 || static_cast<std::uint8_t>(rounding) > GTextRoundingModeMaximum) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "RoundingMode is outside 0..6",
                                          GNumberFormattingSection));
    }
    options.rounding_mode = static_cast<std::uint8_t>(rounding);
    if (!reader.read_i32(options.minimum_integral_digits) ||
        !reader.read_i32(options.maximum_integral_digits) ||
        !reader.read_i32(options.minimum_fractional_digits) ||
        !reader.read_i32(options.maximum_fractional_digits)) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Truncated FNumberFormattingOptions limits",
                                          GNumberFormattingSection));
    }
    return DecodedNumberFormattingOptions{options, static_cast<std::size_t>(reader.position())};
}

} // namespace libuasset::ftext_detail
