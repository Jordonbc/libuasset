// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/ftext.h>

#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "property/ftext_constants.h"
#include "property/ftext_number_codec.h"

static_assert(libuasset::ftext_detail::GTextFlagKnownMask == UASSET_FTEXT_FLAG_KNOWN_MASK);
static_assert(libuasset::ftext_detail::GTextFlagSaveOnlyMask == UASSET_FTEXT_FLAG_SAVE_ONLY_MASK);

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = ftext_detail::GNumberFormattingSection;
} // namespace

uasset_status uasset_ftext_mask_save_only_flags(uint32_t stored_flags, uint32_t* out_masked,
                                                uasset_error* error) {
    if (out_masked == nullptr)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Output is required", GSection);
    if ((stored_flags & ~ftext_detail::GTextFlagKnownMask) != 0U)
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Stored FText flags contain undefined bits", GSection);
    *out_masked = stored_flags & ~ftext_detail::GTextFlagSaveOnlyMask;
    if (error != nullptr)
        uasset_error_clear(error);
    return UASSET_OK;
}

uasset_status uasset_ftext_decode_number_formatting_options(const uasset_package* package,
                                                            const uint8_t* data, size_t size,
                                                            uint8_t always_sign_serialized,
                                                            uasset_number_formatting_options* out,
                                                            size_t* consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || data == nullptr || out == nullptr || consumed == nullptr)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input, output and consumed are required", GSection);
            if (always_sign_serialized > 1U)
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "always_sign_serialized must be 0 or 1", GSection);
            const ValueResult<ftext_detail::DecodedNumberFormattingOptions> decoded =
                ftext_detail::decode_number_formatting_options(
                    package->package.byte_swapped, std::span<const std::uint8_t>(data, size),
                    always_sign_serialized != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_number_formatting_options result{};
            result.struct_size = sizeof(result);
            result.always_sign = decoded->options.always_sign ? 1U : 0U;
            result.use_grouping = decoded->options.use_grouping ? 1U : 0U;
            result.rounding_mode = decoded->options.rounding_mode;
            result.always_sign_serialized = always_sign_serialized;
            result.minimum_integral_digits = decoded->options.minimum_integral_digits;
            result.maximum_integral_digits = decoded->options.maximum_integral_digits;
            result.minimum_fractional_digits = decoded->options.minimum_fractional_digits;
            result.maximum_fractional_digits = decoded->options.maximum_fractional_digits;
            *out = result;
            *consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected number formatting options error");
}
