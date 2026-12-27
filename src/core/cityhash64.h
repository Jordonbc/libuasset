// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace libuasset {

/**
 * Computes official Google CityHash64 (v1.1-compatible algorithm) over bytes.
 *
 * The pinned upstream implementation matches Unreal Engine's CityHash v1.1
 * backend; other CityHash revisions (such as v1.0.3) produce different output.
 *
 * @param bytes Input byte span.
 * @return 64-bit CityHash64 value.
 */
std::uint64_t cityhash64(std::span<const std::uint8_t> bytes) noexcept;

/**
 * Computes official CityHash64WithSeed over bytes.
 *
 * @param bytes Input byte span.
 * @param seed 64-bit seed.
 * @return 64-bit CityHash64WithSeed value.
 */
std::uint64_t cityhash64_with_seed(std::span<const std::uint8_t> bytes,
                                   std::uint64_t seed) noexcept;

/**
 * Computes official CityHash64WithSeeds over bytes.
 *
 * @param bytes Input byte span.
 * @param seed0 First 64-bit seed.
 * @param seed1 Second 64-bit seed.
 * @return 64-bit CityHash64WithSeeds value.
 */
std::uint64_t cityhash64_with_seeds(std::span<const std::uint8_t> bytes, std::uint64_t seed0,
                                    std::uint64_t seed1) noexcept;

/**
 * Computes CityHash64 over exactly 16 bytes (FGuid size).
 *
 * @param bytes 16 input bytes.
 * @return 64-bit CityHash64 value.
 */
std::uint64_t cityhash64_16(const std::array<std::uint8_t, 16>& bytes) noexcept;

} // namespace libuasset
