// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstring>
#include <optional>

#include <libuasset/advanced/property/numeric.h>

#include "core/numeric_types.h"

namespace libuasset::c_api_detail {

/** Converts a public numeric kind value into the private kind without accepting unknown ids. */
inline std::optional<NumericKind> numeric_kind_from_public(std::uint32_t raw) noexcept {
    switch (raw) {
    case UASSET_NUMERIC_INT8:
        return NumericKind::int8;
    case UASSET_NUMERIC_INT16:
        return NumericKind::int16;
    case UASSET_NUMERIC_INT32:
        return NumericKind::int32;
    case UASSET_NUMERIC_INT64:
        return NumericKind::int64;
    case UASSET_NUMERIC_UINT16:
        return NumericKind::uint16;
    case UASSET_NUMERIC_UINT32:
        return NumericKind::uint32;
    case UASSET_NUMERIC_UINT64:
        return NumericKind::uint64;
    case UASSET_NUMERIC_FLOAT:
        return NumericKind::float32;
    case UASSET_NUMERIC_DOUBLE:
        return NumericKind::float64;
    default:
        return std::nullopt;
    }
}

/** Converts a private numeric type lookup result from a public kind value. */
inline const NumericType* numeric_type_from_public(std::uint32_t raw) noexcept {
    const std::optional<NumericKind> kind = numeric_kind_from_public(raw);
    return kind ? numeric_type(*kind) : nullptr;
}

/** Converts a private numeric kind into its stable public kind value. */
inline std::uint32_t public_numeric_kind(NumericKind kind) noexcept {
    switch (kind) {
    case NumericKind::int8:
        return UASSET_NUMERIC_INT8;
    case NumericKind::int16:
        return UASSET_NUMERIC_INT16;
    case NumericKind::int32:
        return UASSET_NUMERIC_INT32;
    case NumericKind::int64:
        return UASSET_NUMERIC_INT64;
    case NumericKind::uint16:
        return UASSET_NUMERIC_UINT16;
    case NumericKind::uint32:
        return UASSET_NUMERIC_UINT32;
    case NumericKind::uint64:
        return UASSET_NUMERIC_UINT64;
    case NumericKind::float32:
        return UASSET_NUMERIC_FLOAT;
    case NumericKind::float64:
        return UASSET_NUMERIC_DOUBLE;
    case NumericKind::none:
        return 0U;
    }
    return 0U;
}

/** Translates one public numeric value into the private representation at the C boundary. */
inline NumericValue numeric_value_from_public(const uasset_numeric_value& source) noexcept {
    NumericValue result{};
    const std::optional<NumericKind> kind = numeric_kind_from_public(source.kind);
    result.kind = kind ? *kind : NumericKind::none;
    std::memcpy(&result.value, &source.value, sizeof(result.value));
    return result;
}

/** Translates one private numeric value into the public union at the C boundary. */
inline uasset_numeric_value public_numeric_value(const NumericValue& source) noexcept {
    uasset_numeric_value result{};
    result.kind = public_numeric_kind(source.kind);
    std::memcpy(&result.value, &source.value, sizeof(result.value));
    return result;
}

} // namespace libuasset::c_api_detail
