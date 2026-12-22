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
class Blake3Hasher;

std::array<std::uint8_t, 32> blake3_32(std::span<const std::uint8_t> data);
std::array<std::uint8_t, 20> blake3_20(std::span<const std::uint8_t> data);

std::array<std::uint8_t, 32> blake3_32(const std::uint8_t* data, std::size_t size);
std::array<std::uint8_t, 20> blake3_20(const std::uint8_t* data, std::size_t size);

} // namespace libuasset
