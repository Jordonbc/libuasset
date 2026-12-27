// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace libuasset {

/**
 * Computes the 128-bit MD5 digest of a byte span (RFC 1321).
 *
 * @param data Input bytes.
 * @return Digest bytes in message-digest order (A little-endian first).
 */
std::array<std::uint8_t, 16> md5_digest(std::span<const std::uint8_t> data) noexcept;

} // namespace libuasset
