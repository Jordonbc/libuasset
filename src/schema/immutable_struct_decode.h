// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "format/binary_io.h"
#include "schema/immutable_struct_schema.h"

namespace libuasset::value_detail {
struct DecodeState;
}

namespace libuasset::immutable_struct {

/** Decodes one untagged immutable field list into parent_node in field order. */
Status decode_immutable_fields(value_detail::DecodeState& state, BinaryReader& reader,
                               std::uint64_t base_offset, const std::vector<FieldSchema>& fields,
                               std::uint32_t parent_node, std::uint32_t role, std::size_t depth);

} // namespace libuasset::immutable_struct
