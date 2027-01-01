// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "property/property_values_detail.h"

namespace libuasset::value_detail {

/** Decodes one implemented 13.3 native struct value from the current reader
 * position and materializes its documented fields as child value nodes. */
ValueResult<std::uint32_t>
decode_native_struct_serializer_value(DecodeState& state, BinaryReader& reader,
                                      std::uint64_t base_offset, std::string_view struct_name,
                                      std::uint32_t parent, std::uint32_t role, std::size_t depth);

} // namespace libuasset::value_detail
