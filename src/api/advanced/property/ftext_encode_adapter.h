// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/property/ftext.h>

#include "api/advanced/property/ftext_decode_internal.h"
#include "core/error.h"
#include "property/ftext_encode_internal.h"
#include "property/ftext_number_codec.h"

namespace libuasset::c_api_detail {

/**
 * Validates optional public FText decode gates and translates them for the codec.
 *
 * A NULL source selects default gates. Validation failures return the public
 * field diagnostic with the FText decode section without mutating out gates.
 *
 * @param source Optional caller-supplied layout gates.
 * @param out Receives translated gates on success.
 * @return Empty Status or the validation Error.
 */
inline Status parse_ftext_decode_gates(const uasset_ftext_decode_gates* source,
                                       ftext_detail::DecodeGates& out) {
    out = ftext_detail::DecodeGates{};
    if (source == nullptr) {
        return {};
    }
    const auto invalid = [](const char* message) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, message, "ftext-decode"));
    };
    if (source->struct_size != 0U && source->struct_size < sizeof(uasset_ftext_decode_gates)) {
        return invalid("uasset_ftext_decode_gates.struct_size is too small");
    }
    for (std::uint8_t index = 0U; index < 7U; ++index) {
        if (source->reserved[index] != 0U) {
            return invalid("uasset_ftext_decode_gates.reserved bytes must be zero");
        }
    }
    const std::uint8_t values[] = {source->legacy_namespace_key,
                                   source->argument_name_is_fstring,
                                   source->argument_data_has_variant_type,
                                   source->argument_data_int64_support,
                                   source->options_always_sign,
                                   source->currency_code_present,
                                   source->argument_data_uint64_support};
    for (const std::uint8_t value : values) {
        if (value != ftext_detail::kGateAuto && value != ftext_detail::kGateAbsent &&
            value != ftext_detail::kGatePresent) {
            return invalid("uasset_ftext_decode_gates values must be 0, 1 or 2");
        }
    }
    if (source->named_format_hook != nullptr) {
        const uasset_ftext_named_format_hook* hook = source->named_format_hook;
        if (hook->struct_size != 0U && hook->struct_size < sizeof(uasset_ftext_named_format_hook)) {
            return invalid("uasset_ftext_named_format_hook.struct_size is too small");
        }
        if (hook->decode == nullptr) {
            return invalid("uasset_ftext_named_format_hook.decode callback is required");
        }
    }
    out.legacy_namespace_key = source->legacy_namespace_key;
    out.argument_name_is_fstring = source->argument_name_is_fstring;
    out.argument_data_has_variant_type = source->argument_data_has_variant_type;
    out.argument_data_int64_support = source->argument_data_int64_support;
    out.options_always_sign = source->options_always_sign;
    out.currency_code_present = source->currency_code_present;
    out.argument_data_uint64_support = source->argument_data_uint64_support;
    out.named_format_key_decoder = bind_named_format_key_decoder(source->named_format_hook);
    return {};
}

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
