#pragma once

#include <cstdint>
#include <span>

#include "core/error.h"
#include "core/numeric_types.h"
#include <libuasset/advanced/property/numeric.h>

namespace libuasset {

/** Decodes one exact-width numeric scalar from wire bytes. */
ValueResult<uasset_numeric_value> decode_numeric_scalar(const c_api_detail::NumericType& type,
                                                    bool swapped,
                                                    std::span<const std::uint8_t> wire);

/** Encodes one numeric scalar into exact-width wire bytes; wire is unchanged on error. */
Status encode_numeric_scalar(const c_api_detail::NumericType& type, bool swapped,
                             const uasset_numeric_value& value, std::span<std::uint8_t> wire);

} // namespace libuasset
