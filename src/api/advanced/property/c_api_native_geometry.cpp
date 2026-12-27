// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/native_geometry.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"

namespace {

/** Public API section name for native geometry diagnostics. */
constexpr const char* GSection = "native-geometry";

constexpr std::size_t GMatrixRows = 4;
constexpr std::size_t GMatrixColumns = 4;
constexpr std::size_t GBoxRows = 2;
constexpr std::size_t GBoxAxes = 3;
constexpr std::size_t GValidWireWidth = sizeof(uint8_t);
constexpr std::size_t GMaxWireWidth = sizeof(uasset_native_geometry_value::value.matrix_row_major);

/** Shared scalar codec and validated exact geometry shape. */
struct Layout {
    uasset_float_struct_format row_format{};
    bool is_box = false;
    size_t rows = 0;
    size_t lanes = 0;
    size_t row_size = 0;

    /** Size of a single float/double component. */
    size_t width() const noexcept {
        return row_size / lanes;
    }
    /** Native component bytes, before optional box validity byte. */
    size_t lanes_bytes() const noexcept {
        return rows * row_size;
    }
    /** Total wire size with no host padding. */
    size_t size() const noexcept {
        return lanes_bytes() + (is_box ? GValidWireWidth : 0);
    }
};

/** Populate fixed-size public errors without throwing. */
uasset_status geometry_error(uasset_error* error, uasset_status status,
                             std::string_view message) noexcept {
    return libuasset::c_api_detail::set_bounded_error(error, status, message, GSection);
}

/** Use the same already-verified packed scalar lanes as each native vector.
 * A matrix row has four and a box corner has three, with no extra row padding. */
uasset_status layout_for(const uasset_native_geometry_format* format, Layout& layout,
                         uasset_error* error) noexcept {
    if (format == nullptr)
        return geometry_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing geometry format");
    uint32_t row_kind;
    switch (format->kind) {
    case UASSET_NATIVE_MATRIX:
        row_kind = UASSET_FLOAT_STRUCT_VECTOR4;
        break;
    case UASSET_NATIVE_MATRIX44F:
        row_kind = UASSET_FLOAT_STRUCT_VECTOR4F;
        break;
    case UASSET_NATIVE_BOX:
        row_kind = UASSET_FLOAT_STRUCT_VECTOR;
        layout.is_box = true;
        break;
    case UASSET_NATIVE_BOX3F:
        row_kind = UASSET_FLOAT_STRUCT_VECTOR3F;
        layout.is_box = true;
        break;
    default:
        return geometry_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Unknown native geometry kind");
    }
    layout.rows = layout.is_box ? GBoxRows : GMatrixRows;
    layout.lanes = layout.is_box ? GBoxAxes : GMatrixColumns;
    layout.row_format = {row_kind, format->file_version_ue4, format->file_version_ue5,
                         format->swapped};
    return uasset_float_struct_wire_size(&layout.row_format, &layout.row_size, error);
}

/** Access native lane storage in serialized order for decoding or encoding. */
template <typename Value, typename Pointer>
Pointer lanes_at(Value& value, const Layout& layout, size_t row) noexcept {
    if (!layout.is_box)
        return value.value.matrix_row_major + row * layout.lanes;
    return row == 0 ? value.value.box.min_bits : value.value.box.max_bits;
}

} // namespace

uasset_status uasset_native_geometry_wire_size(const uasset_native_geometry_format* format,
                                               size_t* out_size, uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native geometry size failure", [&]() -> uasset_status {
            if (out_size == nullptr)
                return geometry_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Missing size output");
            Layout layout;
            const uasset_status status = layout_for(format, layout, error);
            if (status == UASSET_OK)
                *out_size = layout.size();
            return status;
        });
}

uasset_status uasset_native_geometry_decode(const uasset_native_geometry_format* format,
                                            const uint8_t* data, size_t size,
                                            uasset_native_geometry_value* out,
                                            uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native geometry decode failure", [&]() -> uasset_status {
            if (data == nullptr || out == nullptr)
                return geometry_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                      "Missing geometry input or output");
            Layout layout;
            const uasset_status status = layout_for(format, layout, error);
            if (status != UASSET_OK)
                return status;
            if (size != layout.size())
                return geometry_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                      "Incorrect native geometry length");

            uasset_native_geometry_value value{};
            value.kind = format->kind;
            value.component_width = static_cast<uint32_t>(layout.width());
            if (layout.is_box) {
                value.value.box = {};
                value.value.box.is_valid_byte = data[layout.lanes_bytes()];
            }
            for (size_t row = 0; row < layout.rows; ++row) {
                uasset_float_struct_value words{};
                const uasset_status decoded =
                    uasset_float_struct_decode(&layout.row_format, data + row * layout.row_size,
                                               layout.row_size, &words, error);
                if (decoded != UASSET_OK)
                    return decoded;
                std::copy_n(words.component_bits, layout.lanes,
                            lanes_at<uasset_native_geometry_value, uint64_t*>(value, layout, row));
            }
            *out = value;
            return UASSET_OK;
        });
}

uasset_status uasset_native_geometry_encode(const uasset_native_geometry_format* format,
                                            const uasset_native_geometry_value* value, uint8_t* out,
                                            size_t size, uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected native geometry encode failure", [&]() -> uasset_status {
            if (value == nullptr || out == nullptr)
                return geometry_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                      "Missing geometry input or output");
            Layout layout;
            const uasset_status status = layout_for(format, layout, error);
            if (status != UASSET_OK)
                return status;
            if (size != layout.size() || value->kind != format->kind ||
                value->component_width != layout.width())
                return geometry_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                      "Output size, kind or IEEE-754 component width mismatch");

            std::array<uint8_t, GMaxWireWidth> buffer{};
            for (size_t row = 0; row < layout.rows; ++row) {
                uasset_float_struct_value words{};
                words.kind = layout.row_format.kind;
                words.component_width = value->component_width;
                std::copy_n(lanes_at<const uasset_native_geometry_value, const uint64_t*>(
                                *value, layout, row),
                            layout.lanes, words.component_bits);
                const uasset_status encoded = uasset_float_struct_encode(
                    &layout.row_format, &words, buffer.data() + row * layout.row_size,
                    layout.row_size, error);
                if (encoded != UASSET_OK)
                    return encoded;
            }
            if (layout.is_box)
                buffer[layout.lanes_bytes()] = value->value.box.is_valid_byte;
            std::memcpy(out, buffer.data(), size);
            return UASSET_OK;
        });
}
