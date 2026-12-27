// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace libuasset {

/** Exact fixed-width tagged property numeric kinds; no implicit conversions. */
enum class NumericKind : std::uint32_t {
    none = 0,
    int8 = 1,
    int16 = 2,
    int32 = 3,
    int64 = 4,
    uint16 = 5,
    uint32 = 6,
    uint64 = 7,
    float32 = 8,
    float64 = 9,
};

/** Name/width table shared by direct and tagged dispatch; never guess from Size. */
struct NumericType {
    NumericKind kind;
    std::string_view name;
    std::size_t width;
};

inline constexpr NumericType GNumericTypes[]{
    {NumericKind::int8, "Int8Property", sizeof(std::int8_t)},
    {NumericKind::int16, "Int16Property", sizeof(std::int16_t)},
    {NumericKind::int32, "IntProperty", sizeof(std::int32_t)},
    {NumericKind::int64, "Int64Property", sizeof(std::int64_t)},
    {NumericKind::uint16, "UInt16Property", sizeof(std::uint16_t)},
    {NumericKind::uint32, "UInt32Property", sizeof(std::uint32_t)},
    {NumericKind::uint64, "UInt64Property", sizeof(std::uint64_t)},
    {NumericKind::float32, "FloatProperty", sizeof(float)},
    {NumericKind::float64, "DoubleProperty", sizeof(double)},
};

/** Stored value. Only the member selected by kind is meaningful. Floating point values keep
 * their original IEEE-754 bits, including negative zero and NaN payloads. */
struct NumericValue {
    NumericKind kind = NumericKind::none;
    union {
        std::int8_t i8;
        std::int16_t i16;
        std::int32_t i32;
        std::int64_t i64;
        std::uint16_t u16;
        std::uint32_t u32;
        std::uint64_t u64;
        float f32;
        double f64;
    } value;
};

/** Converts one private kind to the stable public numeric kind value. */
inline constexpr std::uint32_t numeric_kind_id(NumericKind kind) noexcept {
    return static_cast<std::uint32_t>(kind);
}

/** Converts one raw numeric kind id into a private kind, or none when unknown. */
inline constexpr NumericKind numeric_kind_from_id(std::uint32_t id) noexcept {
    switch (id) {
    case 1U:
        return NumericKind::int8;
    case 2U:
        return NumericKind::int16;
    case 3U:
        return NumericKind::int32;
    case 4U:
        return NumericKind::int64;
    case 5U:
        return NumericKind::uint16;
    case 6U:
        return NumericKind::uint32;
    case 7U:
        return NumericKind::uint64;
    case 8U:
        return NumericKind::float32;
    case 9U:
        return NumericKind::float64;
    default:
        return NumericKind::none;
    }
}

inline constexpr const NumericType* numeric_type(NumericKind kind) noexcept {
    for (const NumericType& type : GNumericTypes) {
        if (type.kind == kind) {
            return &type;
        }
    }
    return nullptr;
}

inline constexpr const NumericType* numeric_type(std::string_view name) noexcept {
    for (const NumericType& type : GNumericTypes) {
        if (type.name == name) {
            return &type;
        }
    }
    return nullptr;
}

} // namespace libuasset
