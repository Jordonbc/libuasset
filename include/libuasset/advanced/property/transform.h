#ifndef LIBUASSET_ADVANCED_PROPERTY_TRANSFORM_H
#define LIBUASSET_ADVANCED_PROPERTY_TRANSFORM_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/float_struct.h>
#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Reflected CoreUObject tagged transform kinds, not raw archive serializers. */
typedef enum lu_tagged_transform_kind {
    LU_TAGGED_TRANSFORM = 1,  /**< Transform with Quat and Vector members. */
    LU_TAGGED_TRANSFORM3F = 2 /**< Transform3f with Quat4f and Vector3f members. */
} lu_tagged_transform_kind;

/** Bits identifying independently serialized transform members. */
typedef enum lu_transform_member {
    LU_TRANSFORM_ROTATION = 1,
    LU_TRANSFORM_TRANSLATION = 2,
    LU_TRANSFORM_SCALE3D = 4
} lu_transform_member;

/** Decoded snapshot of the members actually serialized, in named slots.
 * Check present before using a member. Omitted/skipped fields are absent,
 * not inferred defaults, and their value slots are zeroed on success. */
typedef struct lu_tagged_transform_value {
    uint32_t kind;
    uint32_t present;
    lu_float_struct_value rotation;
    lu_float_struct_value translation;
    lu_float_struct_value scale3d;
} lu_tagged_transform_value;

/** Decode a stock Transform or Transform3f StructProperty in an exact,
 * caller-identified outer property stream. The ordinal excludes None.
 * Modern complete-type tags (UE5 >= 1012) and legacy StructProperty tags
 * (< 1012) with exact matching stock CoreUObject identities are supported.
 * The outer value must be tagged, not binary/native. Member flags/types and
 * field widths are checked; unrecognized, well-framed fields are ignored.
 * No schema defaults, GUID redirects, or mismatched-tag type coercion is
 * applied. Duplicate recognized fields, bad framing, or incorrect native
 * member lengths return MALFORMED_PROPERTY. Unsupported tag forms or type
 * trees return UNSUPPORTED_OPERATION. On failure out is unchanged.
 * error may be NULL. */
LU_API lu_status lu_package_get_tagged_transform(lu_package* package,
                                                 const lu_tagged_stream_range* outer,
                                                 uint32_t property_index,
                                                 lu_tagged_transform_value* out, lu_error* error);

/** Replace exactly one already serialized member selected by a single
 * LU_TRANSFORM_* value. Its kind and component width must match the stored
 * member. An omitted/skipped member cannot be inserted. This never changes
 * the export's byte length, any tag, or any other member bytes. No mutation
 * occurs on error; persist with the normal package writer. error may be NULL. */
LU_API lu_status lu_package_set_tagged_transform_member(lu_package* package,
                                                        const lu_tagged_stream_range* outer,
                                                        uint32_t property_index, uint32_t member,
                                                        const lu_float_struct_value* value,
                                                        lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
