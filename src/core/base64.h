// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "core/error.h"

namespace libuasset {

/**
 * Decodes standard Base64 text into raw bytes.
 *
 * Uses the pinned simdutf SIMD implementation. Accepts the standard alphabet
 * A-Z a-z 0-9 + / with optional trailing '=' padding; whitespace and other
 * characters are rejected. Input length must be a multiple of four and
 * padding length must match the input. An empty input decodes to empty bytes.
 *
 * @param text Base64 text.
 * @return Decoded bytes or malformed_structure Error.
 */
ValueResult<std::string> decode_base64(std::string_view text);

/**
 * Encodes raw bytes as standard Base64 text with padding.
 *
 * Uses the pinned simdutf SIMD implementation.
 *
 * @param bytes Input bytes.
 * @return Base64 text.
 */
std::string encode_base64(std::span<const std::uint8_t> bytes);

} // namespace libuasset
