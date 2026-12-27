// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_NATIVE_SHAPES_H
#define LIBUASSET_ADVANCED_PROPERTY_NATIVE_SHAPES_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Already identified native shape/volume value layouts. */
typedef enum uasset_native_shape_kind {
    UASSET_NATIVE_SHAPE_PLANE = 1,       /**< FPlane/FPlane4d: X, Y, Z, W (LWC gated). */
    UASSET_NATIVE_SHAPE_PLANE4F = 2,     /**< FPlane4f: X, Y, Z, W always binary32. */
    UASSET_NATIVE_SHAPE_TWO_VECTORS = 3, /**< FTwoVectors: V1 XYZ, V2 XYZ (LWC gated). */
    UASSET_NATIVE_SHAPE_SPHERE = 4,      /**< FSphere/FSphere3d: Center XYZ, W (LWC gated). */
    UASSET_NATIVE_SHAPE_SPHERE3F = 5,    /**< FSphere3f: Center XYZ, W always binary32. */
    UASSET_NATIVE_SHAPE_RAY = 6,  /**< FRay/FRay3d: Origin XYZ, Direction XYZ, MaxDistance. */
    UASSET_NATIVE_SHAPE_RAY3F = 7 /**< FRay3f: same lanes, always binary32. */
} uasset_native_shape_kind;

/** Exact package object versions and byte order supplied by the caller. */
typedef struct uasset_native_shape_format {
    uint32_t kind;
    int32_t file_version_ue4;
    int32_t file_version_ue5;
    uint32_t swapped;
} uasset_native_shape_format;

/** Fixed C ABI, not wire representation. component_width is 4 or 8.
 * For binary32 only the low 32 bits of each active lane may be nonzero.
 * Active lane count is determined by kind: Plane/Sphere 4, TwoVectors 6,
 * Ray 7. Unused lanes are ignored on encode and zero on decode. */
typedef struct uasset_native_shape_value {
    uint32_t kind;
    uint32_t component_width;
    uint64_t component_bits[7];
} uasset_native_shape_value;

/** Exact byte count for the selected kind/version. Invalid arguments or byte
 * order: INVALID_ARGUMENT; out-of-range versions: UNSUPPORTED_VERSION.
 * out_size is unchanged on failure. error may be NULL. */
UASSET_API uasset_status uasset_native_shape_wire_size(const uasset_native_shape_format* format,
                                                       size_t* out_size, uasset_error* error);

/** Decode exactly one known native shape value. Wrong length returns
 * MALFORMED_PROPERTY; out is unchanged on any failure. */
UASSET_API uasset_status uasset_native_shape_decode(const uasset_native_shape_format* format,
                                                    const uint8_t* data, size_t size,
                                                    uasset_native_shape_value* out,
                                                    uasset_error* error);

/** Encode exactly one native shape value. Invalid output length, kind/width
 * mismatch or nonzero high bits in a binary32 lane: INVALID_ARGUMENT with no
 * output bytes written. No arithmetic, normalization or precision conversion. */
UASSET_API uasset_status uasset_native_shape_encode(const uasset_native_shape_format* format,
                                                    const uasset_native_shape_value* value,
                                                    uint8_t* out, size_t size, uasset_error* error);

/** Explicitly widen a pre-LWC Plane, TwoVectors, Sphere or Ray from binary32
 * to binary64. source_format describes the original pre-LWC package.
 * Finite values, signed zero, subnormals and infinities are widened exactly;
 * NaN payloads are refused (UNSUPPORTED_OPERATION). Float-suffixed kinds,
 * binary64 inputs and non-pre-LWC versions are INVALID_ARGUMENT. */
UASSET_API uasset_status uasset_lwc_promote_native_shape(
    const uasset_native_shape_format* source_format, const uasset_native_shape_value* value,
    uasset_native_shape_value* out, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
