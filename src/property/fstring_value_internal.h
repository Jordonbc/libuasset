// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/parse_limits.h"
#include "format/binary_types.h"

namespace libuasset::fstring_detail {

/**
 * Decodes one exact FString wire region with the shared binary reader.
 *
 * Trailing wire bytes are rejected; parsing uses the supplied package limits.
 *
 * @param byte_swapped True when the wire uses byte-swapped encoding.
 * @param wire FString wire bytes.
 * @param limits Parsing limits applied to the FString.
 * @return Decoded stored FString or the decoding error.
 */
ValueResult<FString> decode_fstring_wire(bool byte_swapped, std::span<const std::uint8_t> wire,
                                         const ParseLimits& limits);

/** Encodes one internal FString to its exact standard wire representation. */
ValueResult<std::vector<std::uint8_t>> encode_fstring_wire(const FString& value, bool byte_swapped);

} // namespace libuasset::fstring_detail
