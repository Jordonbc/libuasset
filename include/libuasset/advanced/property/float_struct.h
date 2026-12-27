// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_FLOAT_STRUCT_H
#define LIBUASSET_ADVANCED_PROPERTY_FLOAT_STRUCT_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Types of already identified native value regions; not property tag names.
 * Use the stored type, not the region length or the expected schema type. */
typedef enum uasset_float_struct_kind {
    UASSET_FLOAT_STRUCT_VECTOR = 1,   /**< FVector/FVector3d: X, Y, Z, with the LWC width gate. */
    UASSET_FLOAT_STRUCT_VECTOR3F = 2, /**< FVector3f: X, Y, Z, always binary32. */
    UASSET_FLOAT_STRUCT_QUAT = 3,     /**< FQuat/FQuat4d: X, Y, Z, W, with the LWC width gate. */
    UASSET_FLOAT_STRUCT_QUAT4F = 4,   /**< FQuat4f: X, Y, Z, W, always binary32. */
    UASSET_FLOAT_STRUCT_VECTOR2D = 5, /**< FVector2D/FVector2d: X, Y, with the LWC width gate. */
    UASSET_FLOAT_STRUCT_VECTOR2F = 6, /**< FVector2f: X, Y, always binary32. */
    UASSET_FLOAT_STRUCT_VECTOR4 =
        7, /**< FVector4/FVector4d: X, Y, Z, W, with the LWC width gate. */
    UASSET_FLOAT_STRUCT_VECTOR4F = 8, /**< FVector4f: X, Y, Z, W, always binary32. */
    UASSET_FLOAT_STRUCT_ROTATOR =
        9, /**< FRotator/FRotator3d: Pitch, Yaw, Roll, with the LWC width gate. */
    UASSET_FLOAT_STRUCT_ROTATOR3F = 10,   /**< FRotator3f: Pitch, Yaw, Roll, always binary32. */
    UASSET_FLOAT_STRUCT_LINEAR_COLOR = 11 /**< FLinearColor: R, G, B, A, always binary32. */
} uasset_float_struct_kind;

/** Width of each IEEE-754 component on the wire, in bytes. */
typedef enum uasset_float_struct_component_width {
    UASSET_FLOAT_STRUCT_BINARY32 = 4,
    UASSET_FLOAT_STRUCT_BINARY64 = 8
} uasset_float_struct_component_width;

/** Exact package object versions and byte order supplied by the caller.
 * UE5 zero means a versioned UE4 context, not an unversioned package.
 * swapped is 0 for little-endian, 1 for big-endian component words. This
 * codec does not inspect tags, identify native serializers, or provide
 * package-level byte-order conversion. */
typedef struct uasset_float_struct_format {
    uint32_t kind;
    int32_t file_version_ue4;
    int32_t file_version_ue5;
    uint32_t swapped;
} uasset_float_struct_format;

/** The stored IEEE-754 bits, without arithmetic or a host floating-point
 * conversion. For binary32 only the low 32 bits of each active word are
 * allowed to be nonzero. Inactive words are ignored on encode and set to
 * zero on decode. This fixed C ABI layout is not the serialized layout. */
typedef struct uasset_float_struct_value {
    uint32_t kind;
    uint32_t component_width;
    uint64_t component_bits[4];
} uasset_float_struct_value;

/** Resolve the exact byte count for format. Current library object-version
 * bounds apply: UE4 214..522 and UE5 zero or 1000..1018. LWC layouts change at
 * UE5 1004. Invalid kind, byte order or pointers: INVALID_ARGUMENT; versions
 * outside bounds: UNSUPPORTED_VERSION. out_size is unchanged on failure.
 * error may be NULL for every function in this header. */
UASSET_API uasset_status uasset_float_struct_wire_size(const uasset_float_struct_format* format,
                                                       size_t* out_size, uasset_error* error);

/** Decode exactly one known native value into component_bits. Unaligned wire
 * data is accepted. Wrong wire length: MALFORMED_PROPERTY. On any failure,
 * out is unchanged. The caller must separately establish that data is native,
 * rather than tagged or immutable script-property data. */
UASSET_API uasset_status uasset_float_struct_decode(const uasset_float_struct_format* format,
                                                    const uint8_t* data, size_t size,
                                                    uasset_float_struct_value* out,
                                                    uasset_error* error);

/** Encode exactly one native value. Invalid output length, kind/width
 * mismatch or nonzero high bits in a binary32 lane: INVALID_ARGUMENT. On any
 * failure no output bytes are written. Never silently convert precision,
 * normalize angles or quaternions, clamp colors or alter NaN payloads. */
UASSET_API uasset_status uasset_float_struct_encode(const uasset_float_struct_format* format,
                                                    const uasset_float_struct_value* value,
                                                    uint8_t* out, size_t size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
