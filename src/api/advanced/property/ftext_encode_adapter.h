#pragma once

#include <libuasset/advanced/property/ftext.h>

#include "core/error.h"
#include "property/ftext_encode_internal.h"
#include "property/ftext_number_codec.h"

namespace libuasset::c_api_detail {

/** Parses and validates public number formatting fields into the private codec record. */
inline Status parse_number_formatting_options(const uasset_number_formatting_options& source,
                                              ftext_detail::NumberFormattingOptions& out) {
    if (source.struct_size != 0U && source.struct_size < sizeof(uasset_number_formatting_options)) {
        return std::unexpected(ftext_encode_detail::encode_error(
            ErrorCategory::invalid_argument,
            "uasset_number_formatting_options.struct_size is too small"));
    }
    if (source.always_sign > 1U || source.use_grouping > 1U || source.always_sign_serialized > 1U) {
        return std::unexpected(ftext_encode_detail::encode_error(
            ErrorCategory::invalid_argument, "Invalid FNumberFormattingOptions value"));
    }
    ftext_detail::NumberFormattingOptions options{};
    options.always_sign = source.always_sign != 0U;
    options.always_sign_serialized = source.always_sign_serialized != 0U;
    options.use_grouping = source.use_grouping != 0U;
    options.rounding_mode = source.rounding_mode;
    options.minimum_integral_digits = source.minimum_integral_digits;
    options.maximum_integral_digits = source.maximum_integral_digits;
    options.minimum_fractional_digits = source.minimum_fractional_digits;
    options.maximum_fractional_digits = source.maximum_fractional_digits;
    const Status valid = ftext_detail::validate_number_formatting_options(options);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    out = options;
    return {};
}

} // namespace libuasset::c_api_detail
