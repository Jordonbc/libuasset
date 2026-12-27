// SPDX-License-Identifier: MPL-2.0

#include "core/cityhash64.h"

#include <city.h>

namespace libuasset {
namespace {

constexpr char GEmptyByte = 0;

/** Returns a non-null input pointer for an empty span. */
const char* input_pointer(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.empty()) {
        return &GEmptyByte;
    }
    return reinterpret_cast<const char*>(bytes.data());
}

} // namespace

std::uint64_t cityhash64(std::span<const std::uint8_t> bytes) noexcept {
    return static_cast<std::uint64_t>(CityHash64(input_pointer(bytes), bytes.size()));
}

std::uint64_t cityhash64_with_seed(std::span<const std::uint8_t> bytes,
                                   std::uint64_t seed) noexcept {
    return static_cast<std::uint64_t>(CityHash64WithSeed(input_pointer(bytes), bytes.size(), seed));
}

std::uint64_t cityhash64_with_seeds(std::span<const std::uint8_t> bytes, std::uint64_t seed0,
                                    std::uint64_t seed1) noexcept {
    return static_cast<std::uint64_t>(
        CityHash64WithSeeds(input_pointer(bytes), bytes.size(), seed0, seed1));
}

std::uint64_t cityhash64_16(const std::array<std::uint8_t, 16>& bytes) noexcept {
    return cityhash64(std::span<const std::uint8_t>(bytes.data(), bytes.size()));
}

} // namespace libuasset
