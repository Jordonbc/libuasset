#pragma once
#include <libuasset/advanced/property/numeric.h>
#include <string_view>

namespace libuasset::c_api_detail {

/** Name/width table shared by direct and tagged dispatch; never guess from Size. */
struct NumericType {
    uasset_numeric_kind kind;
    std::string_view name;
    std::size_t width;
};

inline constexpr NumericType GNumericTypes[]{
    {UASSET_NUMERIC_INT8, "Int8Property", sizeof(int8_t)},
    {UASSET_NUMERIC_INT16, "Int16Property", sizeof(int16_t)},
    {UASSET_NUMERIC_INT32, "IntProperty", sizeof(int32_t)},
    {UASSET_NUMERIC_INT64, "Int64Property", sizeof(int64_t)},
    {UASSET_NUMERIC_UINT16, "UInt16Property", sizeof(uint16_t)},
    {UASSET_NUMERIC_UINT32, "UInt32Property", sizeof(uint32_t)},
    {UASSET_NUMERIC_UINT64, "UInt64Property", sizeof(uint64_t)},
    {UASSET_NUMERIC_FLOAT, "FloatProperty", sizeof(float)},
    {UASSET_NUMERIC_DOUBLE, "DoubleProperty", sizeof(double)}};

inline const NumericType* numeric_type(uint32_t kind) noexcept {
    for (const auto& type : GNumericTypes)
        if (type.kind == kind)
            return &type;
    return nullptr;
}

inline const NumericType* numeric_type(std::string_view name) noexcept {
    for (const auto& type : GNumericTypes)
        if (type.name == name)
            return &type;
    return nullptr;
}

} // namespace libuasset::c_api_detail
