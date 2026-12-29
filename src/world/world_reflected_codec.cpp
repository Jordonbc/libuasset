// SPDX-License-Identifier: MPL-2.0

#include "world/world_reflected_codec.h"

#include "format/binary_io.h"

namespace libuasset {

ValueResult<std::array<std::int32_t, 3>>
decode_reflected_int_vector_wire(bool swapped, std::span<const std::uint8_t> wire) {
    if (wire.size() != GReflectedIntVectorBytes) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FIntVector struct value is not twelve wire bytes",
                                          "world-levels-reflected"));
    }
    BinaryReader reader(wire, swapped);
    std::array<std::int32_t, 3> components{};
    for (std::size_t index = 0U; index < GReflectedIntVectorComponents; ++index) {
        if (!reader.read_i32(components[index])) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "FIntVector value is truncated",
                                              "world-levels-reflected"));
        }
    }
    return components;
}

Status decode_reflected_int_vector(bool swapped, const DecodedPropertyValue& value,
                                   std::int32_t out_components[3]) {
    if (value.nodes.empty()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Property value node is unavailable",
                                          "world-levels-reflected"));
    }
    const DecodedValueNode& root = value.nodes[0U];
    if (root.value_offset > value.value_bytes.size() ||
        root.value_size > value.value_bytes.size() - root.value_offset) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FIntVector struct value is not twelve wire bytes",
                                          "world-levels-reflected"));
    }
    const std::span<const std::uint8_t> wire(value.value_bytes.data() + root.value_offset,
                                             root.value_size);
    const ValueResult<std::array<std::int32_t, 3>> decoded =
        decode_reflected_int_vector_wire(swapped, wire);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    for (std::size_t index = 0U; index < GReflectedIntVectorComponents; ++index) {
        out_components[index] = (*decoded)[index];
    }
    return {};
}

} // namespace libuasset
