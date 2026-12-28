// SPDX-License-Identifier: MPL-2.0

#include "property/name_property_codec.h"

#include <cstdint>
#include <cstring>
#include <span>

#include "core/error.h"
#include "format/binary_io.h"

namespace libuasset::property_detail {

bool name_property_index_exists(const Package& package, std::int32_t index) noexcept {
    return package.names.is_valid_index(index);
}

ValueResult<NameRef> read_bare_name_property(const Package& package,
                                             std::span<const uint8_t> wire) {
    if (wire.size() != GNamePropertyWireBytes)
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "A NameProperty value must be exactly eight bytes",
                                          "name-property"));
    BinaryReader reader(wire, package.byte_swapped);
    NameRef value{};
    const Status status = reader.read_name_ref(value);
    if (!status)
        return std::unexpected(status.error());
    if (!name_property_index_exists(package, value.index))
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "NameProperty index is outside the package name table",
                                          "name-property"));
    return value;
}

/** The archive's NameRef writer preserves both signed fields and package order. */
void write_validated_bare_name_property(const Package& package, NameRef value,
                                        std::span<uint8_t> wire) {
    BinaryWriter writer(package.byte_swapped);
    writer.write_name_ref(value);
    std::memcpy(wire.data(), writer.bytes().data(), GNamePropertyWireBytes);
}

} // namespace libuasset::property_detail
