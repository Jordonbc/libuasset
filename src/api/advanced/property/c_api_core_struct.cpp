// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/core_struct.h>

#include <cstring>
#include <span>
#include <string_view>
#include <utility>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "property/core_struct_codec.h"

namespace {

/** Public API section name for core struct diagnostics. */
constexpr const char* GSection = "core-struct";

/** Report errors without allocating, even through the public C boundary. */
uasset_status core_error(uasset_error* error, uasset_status status, std::string_view message) {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

using libuasset::Status;
using libuasset::ValueResult;
using libuasset::property_detail::CoreStructValue;

CoreStructValue to_private(const uasset_core_struct_value& value) noexcept {
    CoreStructValue converted{};
    converted.kind = value.kind;
    switch (value.kind) {
    case UASSET_CORE_GUID:
        std::memcpy(converted.value.guid_words, value.value.guid_words,
                    sizeof(converted.value.guid_words));
        break;
    case UASSET_CORE_COLOR:
        converted.value.packed_color = value.value.packed_color;
        break;
    case UASSET_CORE_DATETIME:
    case UASSET_CORE_TIMESPAN:
        converted.value.ticks = value.value.ticks;
        break;
    case UASSET_CORE_FRAME_NUMBER:
        converted.value.frame_number = value.value.frame_number;
        break;
    case UASSET_CORE_INT_POINT:
    case UASSET_CORE_INT_VECTOR:
    case UASSET_CORE_INT_VECTOR4:
        std::memcpy(converted.value.coordinates, value.value.coordinates,
                    sizeof(converted.value.coordinates));
        break;
    default:
        break;
    }
    return converted;
}

uasset_core_struct_value to_public(const CoreStructValue& value) noexcept {
    uasset_core_struct_value converted{};
    converted.kind = value.kind;
    switch (value.kind) {
    case UASSET_CORE_GUID:
        std::memcpy(converted.value.guid_words, value.value.guid_words,
                    sizeof(converted.value.guid_words));
        break;
    case UASSET_CORE_COLOR:
        converted.value.packed_color = value.value.packed_color;
        break;
    case UASSET_CORE_DATETIME:
    case UASSET_CORE_TIMESPAN:
        converted.value.ticks = value.value.ticks;
        break;
    case UASSET_CORE_FRAME_NUMBER:
        converted.value.frame_number = value.value.frame_number;
        break;
    case UASSET_CORE_INT_POINT:
    case UASSET_CORE_INT_VECTOR:
    case UASSET_CORE_INT_VECTOR4:
        std::memcpy(converted.value.coordinates, value.value.coordinates,
                    sizeof(converted.value.coordinates));
        break;
    default:
        break;
    }
    return converted;
}

} // namespace

size_t uasset_core_struct_wire_size(uint32_t kind) {
    return libuasset::property_detail::core_struct_wire_size(kind);
}

uasset_status uasset_core_struct_decode(uint32_t kind, uint8_t swapped, const uint8_t* data,
                                        size_t size, uasset_core_struct_value* out,
                                        uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected core struct decode failure", [&]() -> uasset_status {
            if (swapped > 1 || data == nullptr || out == nullptr)
                return core_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                  "Unknown kind or invalid decode argument");
            if (libuasset::property_detail::core_struct_wire_size(kind) == 0U)
                return core_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                  "Unknown kind or invalid decode argument");
            const ValueResult<CoreStructValue> decoded =
                libuasset::property_detail::decode_core_struct(
                    kind, swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!decoded)
                return libuasset::c_api_detail::set_error(error, decoded.error());
            *out = to_public(*decoded);
            return UASSET_OK;
        });
}

uasset_status uasset_core_struct_encode(const uasset_core_struct_value* value, uint8_t swapped,
                                        uint8_t* out, size_t size, uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected core struct encode failure", [&]() -> uasset_status {
            if (value == nullptr || swapped > 1 || out == nullptr)
                return core_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Invalid encode argument");
            const Status encoded = libuasset::property_detail::encode_core_struct(
                to_private(*value), swapped != 0U, std::span<std::uint8_t>(out, size));
            if (!encoded)
                return libuasset::c_api_detail::set_error(error, encoded.error());
            return UASSET_OK;
        });
}
