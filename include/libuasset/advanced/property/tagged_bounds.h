#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_BOUNDS_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_BOUNDS_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/float_struct.h>
#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Stock tagged-only 2D box variants. */
typedef enum lu_tagged_box2d_kind {
    LU_TAGGED_BOX2D = 1, /**< FBox2D with FVector2D Min/Max members. */
    LU_TAGGED_BOX2F = 2  /**< FBox2f with FVector2f Min/Max members. */
} lu_tagged_box2d_kind;

/** Presence bits for decoded FBox2D/FBox2f members. */
typedef enum lu_tagged_box2d_member {
    LU_TAGGED_BOX2D_MIN = 1,
    LU_TAGGED_BOX2D_MAX = 2
} lu_tagged_box2d_member;

/** Stored tagged FBox2D/FBox2f members. An unspecified validity member and
 * unknown well-framed children remain opaque and are not interpreted. */
typedef struct lu_tagged_box2d_value {
    uint32_t kind;    /**< lu_tagged_box2d_kind value. */
    uint32_t present; /**< Bitwise union of lu_tagged_box2d_member values. */
    lu_float_struct_value min;
    lu_float_struct_value max;
} lu_tagged_box2d_value;

/** Stock tagged-only box-sphere bounds variants. */
typedef enum lu_tagged_bounds_kind {
    LU_TAGGED_BOX_SPHERE_BOUNDS = 1,  /**< FBoxSphereBounds using Vector/double schema. */
    LU_TAGGED_BOX_SPHERE_BOUNDS3F = 2 /**< FBoxSphereBounds3f using Vector3f/float schema. */
} lu_tagged_bounds_kind;

/** Presence bits for decoded FBoxSphereBounds/FBoxSphereBounds3f members. */
typedef enum lu_tagged_bounds_member {
    LU_TAGGED_BOUNDS_ORIGIN = 1,
    LU_TAGGED_BOUNDS_BOX_EXTENT = 2,
    LU_TAGGED_BOUNDS_SPHERE_RADIUS = 4
} lu_tagged_bounds_member;

/** Raw stored scalar bits for SphereRadius. width is 4 or 8 and bits store the
 * IEEE-754 word in the low bits (upper bits zero for width 4). */
typedef struct lu_tagged_bounds_scalar {
    uint32_t width;
    uint32_t reserved;
    uint64_t bits;
} lu_tagged_bounds_scalar;

/** Stored tagged FBoxSphereBounds/FBoxSphereBounds3f members. Unknown
 * well-framed children remain opaque. */
typedef struct lu_tagged_box_sphere_bounds_value {
    uint32_t kind;    /**< lu_tagged_bounds_kind value. */
    uint32_t present; /**< Bitwise union of lu_tagged_bounds_member values. */
    lu_float_struct_value origin;
    lu_float_struct_value box_extent;
    lu_tagged_bounds_scalar sphere_radius;
} lu_tagged_box_sphere_bounds_value;

/**
 * Decodes one stock Box2D or Box2f StructProperty from a verified tagged stream.
 *
 * The outer property must resolve to a stock CoreUObject Box2D/Box2f tagged
 * struct in modern complete-type or legacy StructProperty form. Its nested
 * Min and Max members must use the corresponding native Vector2D/Vector2f
 * stock struct layout; unspecified validity members and unknown well-framed
 * children are ignored without interpreting them. Duplicate or array-indexed
 * recognized members and malformed/unsupported tags fail. Skipped recognized
 * members have no presence bit and no value default is invented. Outputs are
 * unchanged on failure; error may be NULL.
 */
LU_API lu_status lu_package_get_tagged_box2d_property(lu_package* package,
                                                      const lu_tagged_stream_range* outer,
                                                      uint32_t ordinal, lu_tagged_box2d_value* out,
                                                      lu_error* error);

/**
 * Decodes one stock BoxSphereBounds or BoxSphereBounds3f StructProperty.
 *
 * Origin and BoxExtent use the corresponding native stock Vector/Vector3f
 * layouts. SphereRadius accepts the schema-prescribed FloatProperty or
 * DoubleProperty width and returns its exact stored IEEE bits without
 * conversion. The LWC gate follows the package version for
 * FBoxSphereBounds and always uses the float schema for
 * FBoxSphereBounds3f (including tag byte order). Unknown well-framed children
 * remain opaque. Duplicate or array-indexed recognized members and malformed
 * or mismatched tags fail. Skipped recognized members have no presence bit.
 * Outputs are unchanged on failure; error may be NULL.
 */
LU_API lu_status lu_package_get_tagged_box_sphere_bounds_property(
    lu_package* package, const lu_tagged_stream_range* outer, uint32_t ordinal,
    lu_tagged_box_sphere_bounds_value* out, lu_error* error);

/**
 * Replace one or more existing decoded Box2D/Box2f members in place.
 *
 * value->kind must match the stored stock property; value->present selects the
 * members to replace and must be a nonempty subset of the stored present
 * members. Omitted or skipped stored members cannot be inserted. Member kind
 * and component width must match the stored native layout. No tag, length,
 * sibling or export offset changes; unrelated bytes are preserved. On failure
 * the package is unchanged. error may be NULL.
 */
LU_API lu_status lu_package_set_tagged_box2d_property(lu_package* package,
                                                      const lu_tagged_stream_range* outer,
                                                      uint32_t ordinal,
                                                      const lu_tagged_box2d_value* value,
                                                      lu_error* error);

/**
 * Replace one or more existing decoded BoxSphereBounds/BoxSphereBounds3f
 * members in place. kind must match; present selects a nonempty subset of the
 * stored present members. SphereRadius width and component bits must match the
 * stored FloatProperty/DoubleProperty schema width. No tag, length, sibling or
 * export offset changes. On failure the package is unchanged. error may be NULL.
 */
LU_API lu_status lu_package_set_tagged_box_sphere_bounds_property(
    lu_package* package, const lu_tagged_stream_range* outer, uint32_t ordinal,
    const lu_tagged_box_sphere_bounds_value* value, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
