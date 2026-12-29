// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "core/error.h"

namespace libuasset::property_detail {

/** Native core struct kinds shared with the public C ABI. */
enum class CoreStructKind : std::uint32_t {
    guid = 1,
    color = 2,
    datetime = 3,
    timespan = 4,
    frame_number = 5,
    int_point = 6,
    int_vector = 7,
    int_vector4 = 8,
};

/** Native value; only the member designated by kind is meaningful. */
struct CoreStructValue {
    std::uint32_t kind = 0U;
    union {
        std::uint32_t guid_words[4];
        std::uint32_t packed_color;
        std::int64_t ticks;
        std::int32_t frame_number;
        std::int32_t coordinates[4];
    } value{};
};

/** Exact wire width for kind, or zero for an unsupported kind. */
std::size_t core_struct_wire_size(std::uint32_t kind) noexcept;

/** Decodes one core struct from an exact-width wire region. */
ValueResult<CoreStructValue> decode_core_struct(std::uint32_t kind, bool swapped,
                                                std::span<const std::uint8_t> wire);

/** Encodes one core struct into an exact-width wire region; wire is unchanged on error. */
Status encode_core_struct(const CoreStructValue& value, bool swapped, std::span<std::uint8_t> wire);

} // namespace libuasset::property_detail
