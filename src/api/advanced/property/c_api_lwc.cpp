#include <libuasset/advanced/property/lwc.h>

#include <bit>
#include <limits>
#include <string_view>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_wire_words.h"

namespace {

using libuasset::c_api_detail::widen_binary64_lanes;

/** Public API section name for LWC promotion diagnostics. */
constexpr const char* GSection = "lwc-promotion";

constexpr size_t GVector2Lanes = 2;
constexpr size_t GVector3Lanes = 3;
constexpr size_t GVector4Lanes = 4;
constexpr size_t GMatrixLanes = 16;

/** Report bounded public diagnostics without allocations. */
lu_status promotion_error(lu_error* error, lu_status status, std::string_view message) noexcept {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

/** Only unsuffixed LWC types change their logical precision across versions. */
size_t lwc_float_lanes(uint32_t kind) noexcept {
    switch (kind) {
    case LU_FLOAT_STRUCT_VECTOR2D:
        return GVector2Lanes;
    case LU_FLOAT_STRUCT_VECTOR:
    case LU_FLOAT_STRUCT_ROTATOR:
        return GVector3Lanes;
    case LU_FLOAT_STRUCT_VECTOR4:
    case LU_FLOAT_STRUCT_QUAT:
        return GVector4Lanes;
    default:
        return 0;
    }
}

} // namespace

lu_status lu_lwc_promote_float_struct(const lu_float_struct_format* source_format,
                                      const lu_float_struct_value* value,
                                      lu_float_struct_value* out, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected LWC float struct promotion failure", [&]() -> lu_status {
            if (source_format == nullptr || value == nullptr || out == nullptr ||
                value->kind != source_format->kind ||
                value->component_width != LU_FLOAT_STRUCT_BINARY32)
                return promotion_error(error, LU_ERROR_INVALID_ARGUMENT,
                                       "Promotion requires matching binary32 float-struct input");
            size_t wire = 0;
            const lu_status layout = lu_float_struct_wire_size(source_format, &wire, error);
            if (layout != LU_OK)
                return layout;
            const size_t lanes = lwc_float_lanes(source_format->kind);
            if (lanes == 0)
                return promotion_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                       "Not an LWC float-struct kind");
            if (wire != lanes * LU_FLOAT_STRUCT_BINARY32)
                return promotion_error(error, LU_ERROR_INVALID_ARGUMENT,
                                       "Source format is not pre-LWC");

            lu_float_struct_value result{};
            result.kind = value->kind;
            result.component_width = LU_FLOAT_STRUCT_BINARY64;
            const lu_status converted =
                widen_binary64_lanes(value->component_bits, result.component_bits, lanes, error);
            if (converted == LU_OK)
                *out = result;
            return converted;
        });
}

lu_status lu_lwc_promote_native_geometry(const lu_native_geometry_format* source_format,
                                         const lu_native_geometry_value* value,
                                         lu_native_geometry_value* out, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected LWC geometry promotion failure", [&]() -> lu_status {
            if (source_format == nullptr || value == nullptr || out == nullptr ||
                value->kind != source_format->kind ||
                value->component_width != LU_FLOAT_STRUCT_BINARY32)
                return promotion_error(error, LU_ERROR_INVALID_ARGUMENT,
                                       "Promotion requires matching binary32 geometry input");
            size_t wire = 0;
            const lu_status layout = lu_native_geometry_wire_size(source_format, &wire, error);
            if (layout != LU_OK)
                return layout;
            const bool is_box = value->kind == LU_NATIVE_BOX;
            if (!is_box && value->kind != LU_NATIVE_MATRIX)
                return promotion_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                       "Not an LWC geometry kind");
            const size_t source_width =
                is_box ? 2 * GVector3Lanes * LU_FLOAT_STRUCT_BINARY32 + sizeof(uint8_t)
                       : GMatrixLanes * LU_FLOAT_STRUCT_BINARY32;
            if (wire != source_width)
                return promotion_error(error, LU_ERROR_INVALID_ARGUMENT,
                                       "Source format is not pre-LWC");

            lu_native_geometry_value result{};
            result.kind = value->kind;
            result.component_width = LU_FLOAT_STRUCT_BINARY64;
            lu_status converted;
            if (is_box) {
                result.value.box = {};
                result.value.box.is_valid_byte = value->value.box.is_valid_byte;
                converted = widen_binary64_lanes(value->value.box.min_bits,
                                                 result.value.box.min_bits, GVector3Lanes, error);
                if (converted == LU_OK) {
                    converted = widen_binary64_lanes(
                        value->value.box.max_bits, result.value.box.max_bits, GVector3Lanes, error);
                }
            } else {
                converted =
                    widen_binary64_lanes(value->value.matrix_row_major,
                                         result.value.matrix_row_major, GMatrixLanes, error);
            }
            if (converted == LU_OK)
                *out = result;
            return converted;
        });
}
