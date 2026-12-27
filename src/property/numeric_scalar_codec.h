// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"
#include "core/numeric_types.h"

namespace libuasset {

/** Decodes one exact-width private numeric scalar from wire bytes. */
ValueResult<NumericValue> decode_numeric_scalar(const NumericType& type, bool swapped,
                                                std::span<const std::uint8_t> wire);

/** Encodes one private numeric scalar into exact-width wire bytes; wire is unchanged on error. */
Status encode_numeric_scalar(const NumericType& type, bool swapped, const NumericValue& value,
                             std::span<std::uint8_t> wire);

} // namespace libuasset
