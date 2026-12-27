// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_NATIVE_GEOMETRY_H
#define LIBUASSET_ADVANCED_PROPERTY_NATIVE_GEOMETRY_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/float_struct.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Already identified native matrix or box value layouts. */
typedef enum uasset_native_geometry_kind {
    UASSET_NATIVE_MATRIX = 1,    /**< FMatrix/FMatrix44d, four row-major 4-component rows. */
    UASSET_NATIVE_MATRIX44F = 2, /**< FMatrix44f, same row order, always binary32. */
    UASSET_NATIVE_BOX = 3,       /**< FBox/FBox3d, Min XYZ, Max XYZ, raw IsValid byte. */
    UASSET_NATIVE_BOX3F = 4      /**< FBox3f, same field order, always binary32 coordinates. */
} uasset_native_geometry_kind;

/** The caller establishes the native type and supplies exact object versions
 * and byte order. Same version/byte-order contract as uasset_float_struct_format;
 * matrix rows and box coordinates follow the LWC gate at UE5 1004. */
typedef struct uasset_native_geometry_format {
    uint32_t kind;
    int32_t file_version_ue4;
    int32_t file_version_ue5;
    uint32_t swapped;
} uasset_native_geometry_format;

/** Box axes in X,Y,Z order, and the raw last byte after both vectors.
 * is_valid_byte is not normalized or interpreted by the codec.
 * reserved bytes are ignored on encode and zeroed on decode. */
typedef struct uasset_native_box_bits {
    uint64_t min_bits[3];
    uint64_t max_bits[3];
    uint8_t is_valid_byte;
    uint8_t reserved[7];
} uasset_native_box_bits;

/** Fixed C ABI, not the wire representation. component_width is
 * UASSET_FLOAT_STRUCT_BINARY32 or UASSET_FLOAT_STRUCT_BINARY64; binary32 components
 * use only the low 32 bits. Read only the union member designated by kind. */
typedef struct uasset_native_geometry_value {
    uint32_t kind;
    uint32_t component_width;
    union {
        uint64_t matrix_row_major[16]; /**< Word index is 4 * row + column. */
        uasset_native_box_bits box;
    } value;
} uasset_native_geometry_value;

/** Exact byte count: Matrix 64/128, Matrix44f 64, Box 25/49, Box3f 25.
 * Invalid arguments/type/byte order return INVALID_ARGUMENT, unknown
 * object versions return UNSUPPORTED_VERSION. On failure out_size is
 * unchanged. error is optional throughout this header. */
UASSET_API uasset_status uasset_native_geometry_wire_size(
    const uasset_native_geometry_format* format, size_t* out_size, uasset_error* error);

/** Decode the entire already bounded native value region. Wrong length
 * returns MALFORMED_PROPERTY. No output change on failure. Scalar words can
 * be unaligned and swap independently; the box's last byte never swaps.
 * This does not inspect tags or infer types, alignment, or archive formats. */
UASSET_API uasset_status uasset_native_geometry_decode(const uasset_native_geometry_format* format,
                                                       const uint8_t* data, size_t size,
                                                       uasset_native_geometry_value* out,
                                                       uasset_error* error);

/** Encode an already identified value. A wrong output length, type,
 * component width or nonzero high bits in a binary32 lane fail with
 * INVALID_ARGUMENT and no bytes written. No numeric conversion, matrix
 * transposition, validity normalization, or reordering is applied. */
UASSET_API uasset_status uasset_native_geometry_encode(const uasset_native_geometry_format* format,
                                                       const uasset_native_geometry_value* value,
                                                       uint8_t* out, size_t size,
                                                       uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
