// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"

namespace libuasset {

/** Decodes one exact-width BoolProperty wire byte, accepting only 0 or 1. */
ValueResult<std::uint8_t> decode_bool_scalar(std::span<const std::uint8_t> wire);

/** Encodes one BoolProperty value byte; wire is unchanged on error. */
Status encode_bool_scalar(std::uint8_t value, std::span<std::uint8_t> wire);

/** Decodes one strict four-byte generic archive bool (uint32 0 or 1). */
ValueResult<std::uint8_t> decode_archive_bool32(bool swapped, std::span<const std::uint8_t> wire);

/** Encodes one strict four-byte generic archive bool; wire is unchanged on error. */
Status encode_archive_bool32(std::uint8_t value, bool swapped, std::span<std::uint8_t> wire);

} // namespace libuasset
