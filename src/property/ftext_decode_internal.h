// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "property/ftext_value_internal.h"
#include "property/property_values.h"

namespace libuasset::ftext_detail {

/**
 * Decodes one FText buffer using explicit layout gates.
 *
 * @param source Package supplying names and versions.
 * @param byte_swapped True when the record uses byte-swapped encoding.
 * @param data Serialized FText bytes.
 * @param gates Caller-supplied or derived layout gates.
 * @param property_name Optional property name to attach.
 * @param consumed Receives bytes consumed on success.
 * @return Owned decoded property value or an internal error.
 */
ValueResult<DecodedPropertyValue> decode_ftext_buffer(const Package& source, bool byte_swapped,
                                                      std::span<const std::uint8_t> data,
                                                      const DecodeGates& gates,
                                                      std::string_view property_name,
                                                      std::size_t& consumed);

} // namespace libuasset::ftext_detail
