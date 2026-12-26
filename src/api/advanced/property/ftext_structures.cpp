#include <libuasset/advanced/property/ftext.h>

#include <cstdint>
#include <span>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"

namespace {
using namespace libuasset;
using namespace libuasset::c_api_detail;

constexpr const char* GSection = "ftext-number-formatting";
constexpr std::uint8_t GRoundingModeMax = 6U;

uasset_status decode_failure(uasset_error* error, const char* message) noexcept {
    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, message, GSection);
}
} // namespace

uasset_status uasset_ftext_mask_save_only_flags(uint32_t stored_flags, uint32_t* out_masked,
                                        uasset_error* error) {
    if (out_masked == nullptr)
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Output is required", GSection);
    if ((stored_flags & ~static_cast<std::uint32_t>(UASSET_FTEXT_FLAG_KNOWN_MASK)) != 0U)
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Stored FText flags contain undefined bits", GSection);
    *out_masked = stored_flags & ~static_cast<std::uint32_t>(UASSET_FTEXT_FLAG_SAVE_ONLY_MASK);
    if (error != nullptr)
        uasset_error_clear(error);
    return UASSET_OK;
}

uasset_status uasset_ftext_decode_number_formatting_options(const uasset_package* package, const uint8_t* data,
                                                    size_t size, uint8_t always_sign_serialized,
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
            BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                package->package.byte_swapped);
            uasset_number_formatting_options result{};
            result.struct_size = sizeof(result);
            result.always_sign_serialized = always_sign_serialized;
            if (always_sign_serialized != 0U) {
                bool value = false;
                if (!reader.read_bool32(value))
                    return decode_failure(error, "Invalid AlwaysSign archive bool");
                result.always_sign = value ? 1U : 0U;
            }
            bool use_grouping = false;
            if (!reader.read_bool32(use_grouping))
                return decode_failure(error, "Missing or invalid UseGrouping archive bool");
            result.use_grouping = use_grouping ? 1U : 0U;
            std::int8_t rounding = 0;
            if (!reader.read_i8(rounding))
                return decode_failure(error, "Missing RoundingMode");
            if (rounding < 0 || static_cast<std::uint8_t>(rounding) > GRoundingModeMax)
                return decode_failure(error, "RoundingMode is outside 0..6");
            result.rounding_mode = static_cast<std::uint8_t>(rounding);
            if (!reader.read_i32(result.minimum_integral_digits) ||
                !reader.read_i32(result.maximum_integral_digits) ||
                !reader.read_i32(result.minimum_fractional_digits) ||
                !reader.read_i32(result.maximum_fractional_digits))
                return decode_failure(error, "Truncated FNumberFormattingOptions limits");
            *out = result;
            *consumed = static_cast<size_t>(reader.position());
            return UASSET_OK;
        },
        GSection, "Unexpected number formatting options error");
}
