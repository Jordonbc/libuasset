#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace libuasset {

// Thin internal wrapper around the official BLAKE3 C implementation.
// SavedHash and FIoHash use the 20-byte prefix of the BLAKE3 output stream
// (Specifications/03-Package-Summary.md section 8,
// Specifications/16-Package-Trailers.md section 3.2).
std::array<std::uint8_t, 32> blake3_32(std::span<const std::uint8_t> data);
std::array<std::uint8_t, 20> blake3_20(std::span<const std::uint8_t> data);

std::array<std::uint8_t, 32> blake3_32(const std::uint8_t* data, std::size_t size);
std::array<std::uint8_t, 20> blake3_20(const std::uint8_t* data, std::size_t size);

// Hash `data` with the byte range [zero_offset, zero_offset + zero_length)
// treated as zero bytes without allocating a copy. Used for SavedHash
// verification where the stored hash field is zero while hashing.
std::array<std::uint8_t, 20> blake3_20_with_zeroed_range(std::span<const std::uint8_t> data,
                                                         std::size_t zero_offset,
                                                         std::size_t zero_length);

} // namespace libuasset
