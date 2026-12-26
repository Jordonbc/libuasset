#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"

namespace libuasset {

/** Decodes one exact-width BoolProperty wire byte, accepting only 0 or 1. */
ValueResult<std::uint8_t> decode_bool_scalar(std::span<const std::uint8_t> wire);

/** Encodes one BoolProperty value byte; wire is unchanged on error. */
Status encode_bool_scalar(std::uint8_t value, std::span<std::uint8_t> wire);

} // namespace libuasset
