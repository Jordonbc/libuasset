// SPDX-License-Identifier: MPL-2.0

#include "core/blake3.h"

#include <blake3.h>

#include <array>
#include <cstddef>

namespace libuasset {

namespace {

/** Size of a full 32-byte BLAKE3 digest in bytes. */
constexpr std::size_t GDigestSizeBytes = 32U;
/** Size of the 20-byte SavedHash/FIoHash digest prefix in bytes. */
constexpr std::size_t GSavedHashSize = 20U;
/** Size of the zero buffer used when hashing a zeroed range. */
constexpr std::size_t GZeroBufferSize = 64U;

class Hasher {
  public:
    Hasher() {
        blake3_hasher_init(&hasher_);
    }

    void update(std::span<const std::uint8_t> data) {
        if (!data.empty()) {
            blake3_hasher_update(&hasher_, data.data(), data.size());
        }
    }

    std::array<std::uint8_t, GDigestSizeBytes> finalize_32() const {
        std::array<std::uint8_t, GDigestSizeBytes> output{};
        blake3_hasher_finalize(&hasher_, output.data(), output.size());
        return output;
    }

    std::array<std::uint8_t, GSavedHashSize> finalize_20() const {
        std::array<std::uint8_t, GSavedHashSize> output{};
        blake3_hasher_finalize(&hasher_, output.data(), output.size());
        return output;
    }

  private:
    blake3_hasher hasher_;
};

} // namespace

std::array<std::uint8_t, GDigestSizeBytes> blake3_32(std::span<const std::uint8_t> data) {
    Hasher hasher;
    hasher.update(data);
    return hasher.finalize_32();
}

std::array<std::uint8_t, GSavedHashSize> blake3_20(std::span<const std::uint8_t> data) {
    Hasher hasher;
    hasher.update(data);
    return hasher.finalize_20();
}

std::array<std::uint8_t, GDigestSizeBytes> blake3_32(const std::uint8_t* data, std::size_t size) {
    return blake3_32(std::span<const std::uint8_t>(data, size));
}

std::array<std::uint8_t, GSavedHashSize> blake3_20(const std::uint8_t* data, std::size_t size) {
    return blake3_20(std::span<const std::uint8_t>(data, size));
}

std::array<std::uint8_t, GSavedHashSize>
blake3_20_with_zeroed_range(std::span<const std::uint8_t> data, std::size_t zero_offset,
                            std::size_t zero_length) {
    Hasher hasher;
    const std::size_t clamped_offset = zero_offset <= data.size() ? zero_offset : data.size();
    hasher.update(data.first(clamped_offset));
    std::array<std::uint8_t, GZeroBufferSize> zeros{};
    std::size_t remaining_zeros = zero_length;
    while (remaining_zeros > 0) {
        const std::size_t chunk = remaining_zeros < zeros.size() ? remaining_zeros : zeros.size();
        hasher.update(std::span<const std::uint8_t>(zeros.data(), chunk));
        remaining_zeros -= chunk;
    }
    const std::size_t suffix_start = clamped_offset + zero_length;
    if (suffix_start < data.size()) {
        hasher.update(data.subspan(suffix_start));
    }
    return hasher.finalize_20();
}

} // namespace libuasset
