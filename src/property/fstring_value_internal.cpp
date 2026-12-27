// SPDX-License-Identifier: MPL-2.0

#include "property/fstring_value_internal.h"

#include "format/binary_io.h"

namespace libuasset::fstring_detail {
namespace {

constexpr const char* GSection = "fstring-property";

} // namespace

ValueResult<FString> decode_fstring_wire(bool byte_swapped, std::span<const std::uint8_t> wire,
                                         const ParseLimits& limits) {
    BinaryReader reader(wire, byte_swapped);
    ValueResult<FString> value = reader.read_fstring(limits);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (reader.remaining() != 0U) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "FString does not exactly consume the value", GSection,
                                          reader.position()));
    }
    return value;
}

ValueResult<std::vector<std::uint8_t>> encode_fstring_wire(const FString& value,
                                                           bool byte_swapped) {
    BinaryWriter writer(byte_swapped);
    const Status status = writer.write_fstring(value);
    if (!status)
        return std::unexpected(status.error());
    return writer.take_bytes();
}

} // namespace libuasset::fstring_detail
