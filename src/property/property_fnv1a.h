// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace libuasset::property_digest_detail {

/** Standard FNV-1a 64-bit offset basis used by property digests. */
inline constexpr std::uint64_t kFnv1aOffsetBasis = 14695981039346656037ULL;
/** Standard FNV-1a 64-bit prime. */
inline constexpr std::uint64_t kFnv1aPrime = 1099511628211ULL;

/** Mixes one little-endian 64-bit word into an FNV-1a hash. */
inline void fnv1a_mix_word(std::uint64_t& digest, std::uint64_t value) noexcept {
    for (unsigned byte = 0U; byte < 8U; ++byte) {
        digest ^= (value >> (byte * 8U)) & 0xFFU;
        digest *= kFnv1aPrime;
    }
}

/** Mixes raw bytes into an FNV-1a hash. */
inline void fnv1a_mix_bytes(std::uint64_t& digest, const std::uint8_t* data,
                            std::size_t size) noexcept {
    for (std::size_t index = 0U; index < size; ++index) {
        digest ^= data[index];
        digest *= kFnv1aPrime;
    }
}

/** Mixes a length-prefixed text span into an FNV-1a hash. */
inline void fnv1a_mix_text(std::uint64_t& digest, std::string_view text) noexcept {
    fnv1a_mix_word(digest, text.size());
    for (const char character : text) {
        digest ^= static_cast<unsigned char>(character);
        digest *= kFnv1aPrime;
    }
}

} // namespace libuasset::property_digest_detail
