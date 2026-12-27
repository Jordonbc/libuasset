// SPDX-License-Identifier: MPL-2.0

#include "core/md5.h"

#include <md5.h>

namespace libuasset {

std::array<std::uint8_t, 16> md5_digest(std::span<const std::uint8_t> data) noexcept {
    std::array<std::uint8_t, 16> digest{};
    md5(digest.data(), data.data(), data.size());
    return digest;
}

} // namespace libuasset
