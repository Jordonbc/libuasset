// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "property/property_values.h"

namespace libuasset {

/** Byte size of a wire FIntVector (three int32 words). */
inline constexpr std::size_t GReflectedIntVectorBytes = 12U;
/** Component count of a wire FIntVector. */
inline constexpr std::size_t GReflectedIntVectorComponents = 3U;

/**
 * Reads an FIntVector from an exact-width wire region using package byte order.
 *
 * @param swapped True when the wire uses byte-swapped encoding.
 * @param wire Exact stored struct value bytes (12 bytes).
 * @param out_components Receives X, Y, Z.
 * @return Empty Status on success; malformed_property for a wrong length, or
 * malformed_structure for a truncated component.
 */
ValueResult<std::array<std::int32_t, 3>>
decode_reflected_int_vector_wire(bool swapped, std::span<const std::uint8_t> wire);

/**
 * Decodes a reflected FIntVector property value node into its three components.
 *
 * Uses the root node's value offset/size into the decoded value bytes, reusing
 * the shared binary reader for endian cases.
 *
 * @param swapped Package byte order flag.
 * @param value Decoded property value containing the root node.
 * @param out_components Receives X, Y, Z on success.
 * @return Empty Status, or a malformed_property/malformed_structure error.
 */
Status decode_reflected_int_vector(bool swapped, const DecodedPropertyValue& value,
                                   std::int32_t out_components[3]);

} // namespace libuasset
