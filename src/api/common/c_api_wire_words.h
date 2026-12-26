#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

#include "api/common/c_api_error_guard.h"
#include <libuasset/advanced/property/float_struct.h>
#include <libuasset/advanced/property/lwc.h>

/**
 * Byte-order and component conversion helpers shared by the C ABI codecs that
 * carry IEEE-754 bit patterns (float structs, native geometry and native
 * shapes).
 */
namespace libuasset::c_api_detail {

/** Width of the binary32 fraction field in bits. */
inline constexpr unsigned int GSingleFractionBits = 23U;
/** Shift of the single-precision sign bit. */
inline constexpr unsigned int GSingleSignShift = 31U;
/** Shift of the double-precision fraction field. */
inline constexpr unsigned int GDoubleFractionBits = 52U;
/** Shift of the double-precision sign bit. */
inline constexpr unsigned int GDoubleSignShift = 63U;
/** All-ones binary32 exponent value. */
inline constexpr std::uint32_t GSingleExponentMask = 0xffU;
/** Mask selecting the binary32 fraction bits. */
inline constexpr std::uint32_t GSingleFractionMask = (std::uint32_t{1} << GSingleFractionBits) - 1U;
/** All-ones binary64 exponent value. */
inline constexpr std::uint64_t GDoubleAllOnesExponent = 0x7ffU;
/** Difference between binary64 and binary32 exponent biases. */
inline constexpr std::uint64_t GBiasDifference = 1023U - 127U;
/** Effective binary64 bias of a binary32 subnormal's fraction. */
inline constexpr std::uint64_t GSubnormalEffectiveBias = 1023U - 149U;

static_assert(std::endian::native == std::endian::little ||
              std::endian::native == std::endian::big);

/** Transfers an unsigned word between wire and host byte order. */
template <typename Word> Word wire_word(Word word, bool swapped) noexcept {
    static_assert(std::is_unsigned_v<Word>);
    return swapped != (std::endian::native == std::endian::big) ? std::byteswap(word) : word;
}

/** Copies an unaligned packed unsigned word into its host representation. */
template <typename Word> Word read_wire_word(const std::uint8_t* data, bool swapped) noexcept {
    static_assert(std::is_unsigned_v<Word>);
    Word word{};
    std::memcpy(&word, data, sizeof(word));
    return wire_word(word, swapped);
}

/** Writes a packed unsigned word in the requested byte order. */
template <typename Word> void write_wire_word(std::uint8_t* out, Word word, bool swapped) noexcept {
    static_assert(std::is_unsigned_v<Word>);
    const Word ordered = wire_word(word, swapped);
    std::memcpy(out, &ordered, sizeof(ordered));
}

/**
 * Widens one binary32 bit pattern to its exact binary64 bit pattern without
 * host floating-point arithmetic, so subnormals stay exact under
 * flush-to-zero arithmetic modes.
 *
 * @param input Caller-supplied binary32 bits in the low 32 bits.
 * @param out Receives the binary64 bit pattern on success.
 * @param error Optional diagnostics output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for nonzero high bits, or
 * UASSET_ERROR_UNSUPPORTED_OPERATION for NaN payloads.
 */
inline uasset_status widen_binary64(std::uint64_t input, std::uint64_t& out,
                                    uasset_error* error) noexcept {
    if (input > std::numeric_limits<std::uint32_t>::max()) {
        return c_api_detail::set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                               "Binary32 component has nonzero high bits",
                                               "lwc-promotion");
    }
    const std::uint32_t word = static_cast<std::uint32_t>(input);
    const std::uint64_t sign = static_cast<std::uint64_t>(word >> GSingleSignShift)
                               << GDoubleSignShift;
    const std::uint32_t exponent = (word >> GSingleFractionBits) & GSingleExponentMask;
    const std::uint32_t fraction = word & GSingleFractionMask;
    if (exponent == GSingleExponentMask) {
        if (fraction != 0U) {
            return c_api_detail::set_bounded_error(
                error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                "NaN promotion is unsupported; retain the source raw bits", "lwc-promotion");
        }
        out = sign | (GDoubleAllOnesExponent << GDoubleFractionBits);
    } else if (exponent != 0U) {
        out = sign | ((exponent + GBiasDifference) << GDoubleFractionBits) |
              (static_cast<std::uint64_t>(fraction) << (GDoubleFractionBits - GSingleFractionBits));
    } else if (fraction != 0U) {
        const unsigned int leading = std::bit_width(fraction) - 1U;
        const std::uint64_t rest = fraction ^ (std::uint32_t{1} << leading);
        out = sign | ((GSubnormalEffectiveBias + leading) << GDoubleFractionBits) |
              (rest << (GDoubleFractionBits - leading));
    } else {
        out = sign;
    }
    return UASSET_OK;
}

/** Widens a bounded run of binary32 component words, staging in the output. */
inline uasset_status widen_binary64_lanes(const std::uint64_t* src, std::uint64_t* dst,
                                          std::size_t lanes, uasset_error* error) noexcept {
    for (std::size_t index = 0U; index < lanes; ++index) {
        const uasset_status status = widen_binary64(src[index], dst[index], error);
        if (status != UASSET_OK) {
            return status;
        }
    }
    return UASSET_OK;
}

} // namespace libuasset::c_api_detail
