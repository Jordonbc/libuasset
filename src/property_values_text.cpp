#include "ftext_value_internal.h"

namespace libuasset::value_detail {

ValueResult<std::uint32_t> decode_text_value(DecodeState& state, BinaryReader& reader,
                                             std::uint64_t base_offset,
                                             const PropertyTypeSpec& type,
                                             std::uint32_t parent, std::uint32_t role,
                                             std::size_t depth) {
    return ftext_detail::decode_text_value_with_gates(state, reader, base_offset, type, parent,
                                                      role, depth, ftext_detail::DecodeGates{});
}

} // namespace libuasset::value_detail
