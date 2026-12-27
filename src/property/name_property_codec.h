// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <span>

#include "package/package.h"

namespace libuasset::property_detail {

/** A bare FName stores two signed archive words, regardless of its property caller. */
inline constexpr std::size_t GNamePropertyWireBytes = sizeof(std::int32_t) * 2U;

/** Tests only the name index; the stored signed number is preserved verbatim. */
bool name_property_index_exists(const Package& package, std::int32_t index) noexcept;

/** Validates and decodes exactly one bare FName using the source package's table and order. */
ValueResult<NameRef> read_bare_name_property(const Package& package,
                                             std::span<const std::uint8_t> wire);

/** Encodes one prevalidated existing name reference into an exact eight-byte destination. */
void write_validated_bare_name_property(const Package& package, NameRef value,
                                        std::span<std::uint8_t> wire);

} // namespace libuasset::property_detail
