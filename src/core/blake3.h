// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace libuasset {

/**
 * Thin internal wrapper around the official BLAKE3 C implementation.
 *
 * SavedHash and FIoHash use the 20-byte prefix of the BLAKE3 output stream
 * (Specifications/03-Package-Summary.md section 8,
 * Specifications/16-Package-Trailers.md section 3.2).
 *
 * @name BLAKE3 digest helpers
 * @{
 */

/**
 * Computes the 32-byte BLAKE3 digest of a byte span.
 */
std::array<std::uint8_t, 32> blake3_32(std::span<const std::uint8_t> data);
/**
 * Computes the 20-byte BLAKE3 digest prefix of a byte span.
 */
std::array<std::uint8_t, 20> blake3_20(std::span<const std::uint8_t> data);

/**
 * Computes the 32-byte BLAKE3 digest of a data pointer and length.
 */
std::array<std::uint8_t, 32> blake3_32(const std::uint8_t* data, std::size_t size);
/**
 * Computes the 20-byte BLAKE3 digest prefix of a data pointer and length.
 */
std::array<std::uint8_t, 20> blake3_20(const std::uint8_t* data, std::size_t size);

/**
 * Hashes data with the byte range [zero_offset, zero_offset + zero_length)
 * treated as zero bytes without allocating a copy. Used for SavedHash
 * verification where the stored hash field is zero while hashing.
 *
 * @param data Input bytes (covering the full hashed range).
 * @param zero_offset Start offset of the range to treat as zero.
 * @param zero_length Length of the zeroed range.
 * @return 20-byte BLAKE3 digest prefix.
 */
std::array<std::uint8_t, 20> blake3_20_with_zeroed_range(std::span<const std::uint8_t> data,
                                                         std::size_t zero_offset,
                                                         std::size_t zero_length);

/** @} */

} // namespace libuasset
