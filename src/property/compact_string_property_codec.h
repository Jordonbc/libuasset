// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

#include "core/error.h"
#include "property/typed_property_access.h"

namespace libuasset::property_detail {

/** Compact string property encodings stored in the public ABI. */
inline constexpr std::uint32_t GCompactStringUtf8 = 1U;
inline constexpr std::uint32_t GCompactStringAnsi = 2U;

/** Validated plain compact string tag value and its replacement location. */
struct CompactStringProperty {
    std::uint32_t encoding = 0U;
    std::string bytes;
    std::size_t value_offset = 0U;
    std::span<const std::uint8_t> export_payload;
};

/** Reads one plain Utf8StrProperty/AnsiStrProperty by ordinal from a tagged stream. */
ValueResult<CompactStringProperty> read_compact_string_property(const Package& package,
                                                                PropertyStreamRange range,
                                                                std::uint32_t ordinal);

/** Replaces a compact string in place; encoding and byte count must stay identical. */
Status write_compact_string_property(Package& package, PropertyStreamRange range,
                                     std::uint32_t ordinal, std::uint32_t encoding,
                                     std::span<const std::uint8_t> bytes);

} // namespace libuasset::property_detail
