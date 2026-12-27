// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace libuasset {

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

/** Outcome of widening one binary32 bit pattern to binary64. */
enum class Binary64WidenOutcome {
    /** Conversion succeeded. */
    ok,
    /** The input carries nonzero bits above the low 32 bits. */
    high_bits,
    /** The input is a NaN payload, which cannot be widened losslessly. */
    nan,
};

/**
 * Widens one binary32 bit pattern to its exact binary64 bit pattern without
 * host floating-point arithmetic, so subnormals stay exact under
 * flush-to-zero arithmetic modes.
 *
 * @param input Caller-supplied binary32 bits in the low 32 bits.
 * @param out Receives the binary64 bit pattern on success.
 * @return Conversion outcome; out is untouched unless ok.
 */
inline Binary64WidenOutcome widen_binary64_bits(std::uint64_t input, std::uint64_t& out) noexcept {
    if (input > std::numeric_limits<std::uint32_t>::max()) {
        return Binary64WidenOutcome::high_bits;
    }
    const std::uint32_t word = static_cast<std::uint32_t>(input);
    const std::uint64_t sign = static_cast<std::uint64_t>(word >> GSingleSignShift)
                               << GDoubleSignShift;
    const std::uint32_t exponent = (word >> GSingleFractionBits) & GSingleExponentMask;
    const std::uint32_t fraction = word & GSingleFractionMask;
    if (exponent == GSingleExponentMask) {
        if (fraction != 0U) {
            return Binary64WidenOutcome::nan;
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
    return Binary64WidenOutcome::ok;
}

} // namespace libuasset
