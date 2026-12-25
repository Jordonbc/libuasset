#include <libuasset/advanced/property/native_shapes.h>

#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <string_view>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_wire_words.h"
#include "core/versioning.h"

namespace {

using libuasset::c_api_detail::read_wire_word;
using libuasset::c_api_detail::widen_binary64_lanes;
using libuasset::c_api_detail::write_wire_word;

constexpr const char* GSection = "native-shape";
constexpr size_t GMaxLanes = 7;
constexpr size_t GMaxWireSize = sizeof(lu_native_shape_value::component_bits);
constexpr size_t GBinary32Width = LU_FLOAT_STRUCT_BINARY32;
constexpr size_t GBinary64Width = LU_FLOAT_STRUCT_BINARY64;

/** Stored kind determines lane count and LWC width behavior. */
struct ShapeLayout {
    lu_native_shape_kind kind;
    size_t lanes;
    bool lwc;
};

constexpr ShapeLayout GShapeLayouts[] = {
    {LU_NATIVE_SHAPE_PLANE, 4U, true},        {LU_NATIVE_SHAPE_PLANE4F, 4U, false},
    {LU_NATIVE_SHAPE_TWO_VECTORS, 6U, true},  {LU_NATIVE_SHAPE_SPHERE, 4U, true},
    {LU_NATIVE_SHAPE_SPHERE3F, 4U, false},    {LU_NATIVE_SHAPE_RAY, GMaxLanes, true},
    {LU_NATIVE_SHAPE_RAY3F, GMaxLanes, false}};

/** Looks up a recognized native shape kind only. */
const ShapeLayout* shape_layout(uint32_t kind) noexcept {
    for (const ShapeLayout& candidate : GShapeLayouts) {
        if (kind == candidate.kind) {
            return &candidate;
        }
    }
    return nullptr;
}

/** Established lane count and component width for one shape value. */
struct Layout {
    size_t lanes;
    size_t width;

    size_t size() const noexcept {
        return lanes * width;
    }
};

/** Builds a bounded C diagnostic without allocation. */
lu_status shape_error(lu_error* error, lu_status status, std::string_view message) noexcept {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

/** Resolves wire layout from kind and object versions, never data length. */
lu_status layout_for(const lu_native_shape_format* format, Layout& out, lu_error* error) noexcept {
    using namespace libuasset;
    if (format == nullptr || format->swapped > 1U) {
        return shape_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid format or byte order");
    }
    const ShapeLayout* type = shape_layout(format->kind);
    if (type == nullptr) {
        return shape_error(error, LU_ERROR_INVALID_ARGUMENT, "Unknown native shape kind");
    }
    const int32_t ue4 = format->file_version_ue4;
    const int32_t ue5 = format->file_version_ue5;
    if (ue4 < kOldestLoadableUE4Version || ue4 > kMaxSupportedUE4Version ||
        (ue5 != 0 && ue5 < kFirstUE5Version) || ue5 > kMaxSupportedUE5Version) {
        return shape_error(error, LU_ERROR_UNSUPPORTED_VERSION,
                           "Native shape codec object version outside supported bounds");
    }
    PackageFileVersion versions;
    versions.ue4 = ue4;
    versions.ue5 = ue5;
    out.lanes = type->lanes;
    out.width = type->lwc && versions.ue5_at_least(ue5_version::kLargeWorldCoordinates)
                    ? GBinary64Width
                    : GBinary32Width;
    return LU_OK;
}

} // namespace

lu_status lu_native_shape_wire_size(const lu_native_shape_format* format, size_t* out_size,
                                    lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native shape size failure", [&]() -> lu_status {
            if (out_size == nullptr) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT, "Missing size output");
            }
            Layout layout{};
            const lu_status status = layout_for(format, layout, error);
            if (status != LU_OK) {
                return status;
            }
            *out_size = layout.size();
            return LU_OK;
        });
}

lu_status lu_native_shape_decode(const lu_native_shape_format* format, const uint8_t* data,
                                 size_t size, lu_native_shape_value* out, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native shape decode failure", [&]() -> lu_status {
            if (data == nullptr || out == nullptr) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT,
                                   "Missing input bytes or value output");
            }
            Layout layout{};
            const lu_status status = layout_for(format, layout, error);
            if (status != LU_OK) {
                return status;
            }
            if (size != layout.size()) {
                return shape_error(error, LU_ERROR_MALFORMED_PROPERTY, "Incorrect value length");
            }
            lu_native_shape_value value{};
            value.kind = format->kind;
            value.component_width = static_cast<uint32_t>(layout.width);
            for (size_t lane = 0U; lane < layout.lanes; ++lane) {
                const uint8_t* word = data + lane * layout.width;
                value.component_bits[lane] =
                    layout.width == GBinary64Width
                        ? read_wire_word<uint64_t>(word, format->swapped != 0U)
                        : static_cast<uint64_t>(
                              read_wire_word<uint32_t>(word, format->swapped != 0U));
            }
            *out = value;
            return LU_OK;
        });
}

lu_status lu_native_shape_encode(const lu_native_shape_format* format,
                                 const lu_native_shape_value* value, uint8_t* out, size_t size,
                                 lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native shape encode failure", [&]() -> lu_status {
            if (value == nullptr || out == nullptr) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT, "Missing input or output");
            }
            Layout layout{};
            const lu_status status = layout_for(format, layout, error);
            if (status != LU_OK) {
                return status;
            }
            if (size != layout.size() || value->kind != format->kind ||
                value->component_width != layout.width) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT,
                                   "Output size, kind or component width mismatch");
            }
            std::array<uint8_t, GMaxWireSize> buffer{};
            for (size_t lane = 0U; lane < layout.lanes; ++lane) {
                uint8_t* word = buffer.data() + lane * layout.width;
                const uint64_t bits = value->component_bits[lane];
                if (layout.width == GBinary64Width) {
                    write_wire_word(word, bits, format->swapped != 0U);
                } else {
                    if (bits > std::numeric_limits<uint32_t>::max()) {
                        return shape_error(error, LU_ERROR_INVALID_ARGUMENT,
                                           "Binary32 component has nonzero high bits");
                    }
                    write_wire_word(word, static_cast<uint32_t>(bits), format->swapped != 0U);
                }
            }
            std::memcpy(out, buffer.data(), size);
            return LU_OK;
        });
}

lu_status lu_lwc_promote_native_shape(const lu_native_shape_format* source_format,
                                      const lu_native_shape_value* value,
                                      lu_native_shape_value* out, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native shape promotion failure", [&]() -> lu_status {
            if (source_format == nullptr || value == nullptr || out == nullptr) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT,
                                   "Missing format, value or output");
            }
            if (source_format->swapped > 1U) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT, "Invalid byte order");
            }
            const ShapeLayout* type = shape_layout(source_format->kind);
            if (type == nullptr) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT, "Unknown native shape kind");
            }
            const int32_t ue4 = source_format->file_version_ue4;
            const int32_t ue5 = source_format->file_version_ue5;
            if (ue4 < libuasset::kOldestLoadableUE4Version ||
                ue4 > libuasset::kMaxSupportedUE4Version ||
                (ue5 != 0 && ue5 < libuasset::kFirstUE5Version) ||
                ue5 > libuasset::kMaxSupportedUE5Version) {
                return shape_error(error, LU_ERROR_UNSUPPORTED_VERSION,
                                   "Native shape object versions outside supported bounds");
            }
            libuasset::PackageFileVersion versions;
            versions.ue4 = ue4;
            versions.ue5 = ue5;
            if (!type->lwc ||
                versions.ue5_at_least(libuasset::ue5_version::kLargeWorldCoordinates)) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT,
                                   "Promotion requires a pre-LWC wide native shape");
            }
            if (value->kind != source_format->kind || value->component_width != GBinary32Width) {
                return shape_error(error, LU_ERROR_INVALID_ARGUMENT,
                                   "Shape kind or source component width mismatch");
            }
            lu_native_shape_value result{};
            result.kind = value->kind;
            result.component_width = static_cast<uint32_t>(GBinary64Width);
            const lu_status promoted = widen_binary64_lanes(
                value->component_bits, result.component_bits, type->lanes, error);
            if (promoted != LU_OK) {
                return promoted;
            }
            *out = result;
            return LU_OK;
        });
}
