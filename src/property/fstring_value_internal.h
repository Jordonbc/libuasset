#pragma once

#include <cstddef>
#include <cstdint>

#include "core/parse_limits.h"
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/libuasset.h>

namespace libuasset::c_api_detail {

/**
 * Decodes one exact FString wire region into a newly owned public value.
 *
 * The caller must already have verified the region bounds. Parsing uses the
 * supplied package limits and rejects trailing bytes.
 *
 * @param byte_swapped True when the wire uses byte-swapped encoding.
 * @param data FString wire bytes.
 * @param size Wire byte count.
 * @param limits Package parsing limits applied to the FString.
 * @param out Receives the newly allocated owned value on success.
 * @param error Optional public error output.
 * @return UASSET_OK or the decoding/allocation failure status.
 */
uasset_status decode_fstring_value_with_limits(bool byte_swapped, const std::uint8_t* data,
                                           std::size_t size, const ParseLimits& limits,
                                           uasset_fstring_value** out, uasset_error* error);

} // namespace libuasset::c_api_detail
