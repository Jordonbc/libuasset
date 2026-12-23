#include "libuasset/libuasset_lwc.h"

#include <bit>
#include <limits>
#include <string_view>

#include "c_api_error_guard.h"
#include "c_api_internal.h"

namespace {

/** Public API section name for LWC promotion diagnostics. */
constexpr const char* GSection = "lwc-promotion";

/** IEEE-754 binary32 and binary64 field widths and exponent constants. */
constexpr unsigned int GSingleFractionBits = 23;
constexpr unsigned int GSingleSignShift = 31;
constexpr unsigned int GDoubleFractionBits = 52;
constexpr unsigned int GDoubleSignShift = 63;
constexpr uint32_t GSingleExponentMask = 0xff;
constexpr uint32_t GSingleFractionMask = (uint32_t{1} << GSingleFractionBits) - 1;
constexpr uint64_t GDoubleAllOnesExponent = 0x7ff;
constexpr uint64_t GBiasDifference = 1023 - 127;
/** A binary32 subnormal's fraction has an implicit scale of 2^-149. */
constexpr uint64_t GSubnormalEffectiveBias = 1023 - 149;

constexpr size_t GVector2Lanes = 2;
constexpr size_t GVector3Lanes = 3;
constexpr size_t GVector4Lanes = 4;
constexpr size_t GMatrixLanes = 16;

/** Report bounded public diagnostics without allocations. */
lu_status promotion_error(lu_error* error, lu_status status, std::string_view message) noexcept {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

/** Move an IEEE word into binary64 without host FP arithmetic. This keeps
 * tiny subnormals exact even on hosts using flush-to-zero arithmetic modes. */
lu_status widen(uint64_t input, uint64_t& out, lu_error* error) noexcept {
    if (input > std::numeric_limits<uint32_t>::max())
        return promotion_error(error, LU_ERROR_INVALID_ARGUMENT,
                               "Binary32 component has nonzero high bits");
    const uint32_t word = static_cast<uint32_t>(input);
    const uint64_t sign = static_cast<uint64_t>(word >> GSingleSignShift) << GDoubleSignShift;
    const uint32_t exponent = (word >> GSingleFractionBits) & GSingleExponentMask;
    const uint32_t fraction = word & GSingleFractionMask;
    if (exponent == GSingleExponentMask) {
        if (fraction != 0)
            return promotion_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                   "NaN promotion is unsupported; retain the source raw bits");
        out = sign | (GDoubleAllOnesExponent << GDoubleFractionBits);
    } else if (exponent != 0) {
        out = sign | ((exponent + GBiasDifference) << GDoubleFractionBits) |
              (static_cast<uint64_t>(fraction) << (GDoubleFractionBits - GSingleFractionBits));
    } else if (fraction != 0) {
        const unsigned int leading = std::bit_width(fraction) - 1;
        const uint64_t rest = fraction ^ (uint32_t{1} << leading);
        out = sign | ((GSubnormalEffectiveBias + leading) << GDoubleFractionBits) |
              (rest << (GDoubleFractionBits - leading));
    } else {
        out = sign;
    }
    return LU_OK;
}

/** Convert a bounded array of already identified fields, staging locally. */
lu_status widen_lanes(const uint64_t* src, uint64_t* dst, size_t lanes, lu_error* error) noexcept {
    for (size_t index = 0; index < lanes; ++index) {
        const lu_status status = widen(src[index], dst[index], error);
        if (status != LU_OK)
            return status;
    }
    return LU_OK;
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
        error, GSection, "Unexpected LWC float struct promotion failure",
        [&]() -> lu_status {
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
                widen_lanes(value->component_bits, result.component_bits, lanes, error);
            if (converted == LU_OK)
                *out = result;
            return converted;
        });
}

lu_status lu_lwc_promote_native_geometry(const lu_native_geometry_format* source_format,
                                         const lu_native_geometry_value* value,
                                         lu_native_geometry_value* out, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected LWC geometry promotion failure",
        [&]() -> lu_status {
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
                converted = widen_lanes(value->value.box.min_bits, result.value.box.min_bits,
                                        GVector3Lanes, error);
                if (converted == LU_OK)
                    converted = widen_lanes(value->value.box.max_bits, result.value.box.max_bits,
                                            GVector3Lanes, error);
            } else {
                converted = widen_lanes(value->value.matrix_row_major,
                                        result.value.matrix_row_major, GMatrixLanes, error);
            }
            if (converted == LU_OK)
                *out = result;
            return converted;
        });
}
