#ifndef LIBUASSET_ADVANCED_PROPERTY_LWC_H
#define LIBUASSET_ADVANCED_PROPERTY_LWC_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/native_geometry.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Explicitly widen the component bits of an already decoded pre-LWC
 * FVector, FVector2D, FVector4, FQuat or FRotator. source_format is the
 * original, versioned package's native value format, not the desired
 * destination. kind stays the same; output component width is binary64.
 *
 * Finite IEEE values are exact, including subnormals and signed zero;
 * infinities keep their sign. NaNs are refused (UNSUPPORTED_OPERATION):
 * no quieting or payload mapping is guessed. Binary32 high-bit misuse,
 * kind/width mismatch and non-pre-LWC inputs are INVALID_ARGUMENT; explicit
 * float variants and linear color are not LWC candidates and are refused.
 *
 * On failure, out is unchanged. On success, inactive components are zero.
 * The raw wire codecs do not call this. This is not a package migration,
 * a tag change, a downgrade or a reconstruction of a tagged transform.
 * error may be NULL. */
LU_API lu_status lu_lwc_promote_float_struct(const lu_float_struct_format* source_format,
                                             const lu_float_struct_value* value,
                                             lu_float_struct_value* out, lu_error* error);

/** Same explicit widening policy for row-major FMatrix or packed FBox;
 * the latter's raw IsValid byte is preserved. Matrix44f and Box3f are
 * refused. No change to source bytes or to the output on failure. */
LU_API lu_status lu_lwc_promote_native_geometry(const lu_native_geometry_format* source_format,
                                                const lu_native_geometry_value* value,
                                                lu_native_geometry_value* out, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
