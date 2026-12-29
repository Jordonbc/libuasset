// SPDX-License-Identifier: MPL-2.0

#include "property/core_struct_codec.h"

#include <array>
#include <cstring>
#include <span>
#include <type_traits>

#include "format/wire_bits.h"
#include "property/numeric_scalar_codec.h"

namespace libuasset::property_detail {
namespace {

constexpr const char* GSection = "core-struct";
/** All supported layouts have at most four 32-bit words or one 64-bit word. */
constexpr std::size_t GMaxWireSize = 4U * sizeof(std::uint32_t);

/** Writes one packed field; a GUID is four words, not one byte-swapped 16-byte integer. */
template <typename T> void write_word(std::uint8_t* out, T word, bool swapped) noexcept {
    const std::make_unsigned_t<T> bits =
        wire_word(std::bit_cast<std::make_unsigned_t<T>>(word), swapped);
    std::memcpy(out, &bits, sizeof(bits));
}

/** Reads one exact-width integral lane through the shared private numeric scalar codec. */
template <typename T>
ValueResult<T> read_numeric_lane(const std::uint8_t* data, const NumericType& type, bool swapped) {
    ValueResult<NumericValue> decoded =
        decode_numeric_scalar(type, swapped, std::span<const std::uint8_t>(data, sizeof(T)));
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    if constexpr (std::is_same_v<T, std::uint32_t>) {
        return decoded->value.u32;
    } else if constexpr (std::is_same_v<T, std::int64_t>) {
        return decoded->value.i64;
    } else {
        return decoded->value.i32;
    }
}

} // namespace

std::size_t core_struct_wire_size(std::uint32_t kind) noexcept {
    switch (kind) {
    case static_cast<std::uint32_t>(CoreStructKind::guid):
    case static_cast<std::uint32_t>(CoreStructKind::int_vector4):
        return 4U * sizeof(std::uint32_t);
    case static_cast<std::uint32_t>(CoreStructKind::color):
    case static_cast<std::uint32_t>(CoreStructKind::frame_number):
        return sizeof(std::uint32_t);
    case static_cast<std::uint32_t>(CoreStructKind::int_point):
        return 2U * sizeof(std::int32_t);
    case static_cast<std::uint32_t>(CoreStructKind::int_vector):
        return 3U * sizeof(std::int32_t);
    case static_cast<std::uint32_t>(CoreStructKind::datetime):
    case static_cast<std::uint32_t>(CoreStructKind::timespan):
        return sizeof(std::int64_t);
    default:
        return 0U;
    }
}

ValueResult<CoreStructValue> decode_core_struct(std::uint32_t kind, bool swapped,
                                                std::span<const std::uint8_t> wire) {
    const std::size_t expected = core_struct_wire_size(kind);
    if (expected == 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unknown kind or invalid decode argument", GSection));
    }
    if (wire.size() != expected) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Incorrect core struct value length", GSection));
    }
    CoreStructValue result{};
    result.kind = kind;
    const NumericType uint32_type{NumericKind::uint32, "UInt32Property", sizeof(std::uint32_t)};
    const NumericType int32_type{NumericKind::int32, "IntProperty", sizeof(std::int32_t)};
    const NumericType int64_type{NumericKind::int64, "Int64Property", sizeof(std::int64_t)};
    switch (kind) {
    case static_cast<std::uint32_t>(CoreStructKind::guid): {
        for (std::size_t lane = 0U; lane < 4U; ++lane) {
            const ValueResult<std::uint32_t> word = read_numeric_lane<std::uint32_t>(
                wire.data() + lane * sizeof(std::uint32_t), uint32_type, swapped);
            if (!word) {
                return std::unexpected(word.error());
            }
            result.value.guid_words[lane] = *word;
        }
        break;
    }
    case static_cast<std::uint32_t>(CoreStructKind::color): {
        const ValueResult<std::uint32_t> word =
            read_numeric_lane<std::uint32_t>(wire.data(), uint32_type, swapped);
        if (!word) {
            return std::unexpected(word.error());
        }
        result.value.packed_color = *word;
        break;
    }
    case static_cast<std::uint32_t>(CoreStructKind::frame_number): {
        const ValueResult<std::int32_t> word =
            read_numeric_lane<std::int32_t>(wire.data(), int32_type, swapped);
        if (!word) {
            return std::unexpected(word.error());
        }
        result.value.frame_number = *word;
        break;
    }
    case static_cast<std::uint32_t>(CoreStructKind::datetime):
    case static_cast<std::uint32_t>(CoreStructKind::timespan): {
        const ValueResult<std::int64_t> word =
            read_numeric_lane<std::int64_t>(wire.data(), int64_type, swapped);
        if (!word) {
            return std::unexpected(word.error());
        }
        result.value.ticks = *word;
        break;
    }
    case static_cast<std::uint32_t>(CoreStructKind::int_point):
    case static_cast<std::uint32_t>(CoreStructKind::int_vector):
    case static_cast<std::uint32_t>(CoreStructKind::int_vector4): {
        const std::size_t lanes = expected / sizeof(std::int32_t);
        for (std::size_t lane = 0U; lane < lanes; ++lane) {
            const ValueResult<std::int32_t> word = read_numeric_lane<std::int32_t>(
                wire.data() + lane * sizeof(std::int32_t), int32_type, swapped);
            if (!word) {
                return std::unexpected(word.error());
            }
            result.value.coordinates[lane] = *word;
        }
        break;
    }
    default:
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unknown kind or invalid decode argument", GSection));
    }
    return result;
}

Status encode_core_struct(const CoreStructValue& value, bool swapped,
                          std::span<std::uint8_t> wire) {
    const std::size_t expected = core_struct_wire_size(value.kind);
    if (expected == 0U || wire.size() != expected) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unknown kind or incorrect output length", GSection));
    }
    std::array<std::uint8_t, GMaxWireSize> buffer{};
    switch (value.kind) {
    case static_cast<std::uint32_t>(CoreStructKind::guid):
        for (std::size_t lane = 0U; lane < 4U; ++lane) {
            write_word(buffer.data() + lane * sizeof(std::uint32_t), value.value.guid_words[lane],
                       swapped);
        }
        break;
    case static_cast<std::uint32_t>(CoreStructKind::color):
        write_word(buffer.data(), value.value.packed_color, swapped);
        break;
    case static_cast<std::uint32_t>(CoreStructKind::frame_number):
        write_word(buffer.data(), value.value.frame_number, swapped);
        break;
    case static_cast<std::uint32_t>(CoreStructKind::datetime):
    case static_cast<std::uint32_t>(CoreStructKind::timespan):
        write_word(buffer.data(), value.value.ticks, swapped);
        break;
    case static_cast<std::uint32_t>(CoreStructKind::int_point):
    case static_cast<std::uint32_t>(CoreStructKind::int_vector):
    case static_cast<std::uint32_t>(CoreStructKind::int_vector4):
        for (std::size_t lane = 0U; lane < expected / sizeof(std::int32_t); ++lane) {
            write_word(buffer.data() + lane * sizeof(std::int32_t), value.value.coordinates[lane],
                       swapped);
        }
        break;
    default:
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unknown kind or incorrect output length", GSection));
    }
    std::memcpy(wire.data(), buffer.data(), expected);
    return {};
}

} // namespace libuasset::property_detail
