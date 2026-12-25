#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_STOCK_STRUCT_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_STOCK_STRUCT_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Documented tagged-only stock CoreUObject struct identities. */
typedef enum lu_tagged_stock_struct_kind {
    /** Not a documented tagged-only stock struct. */
    LU_TAGGED_STOCK_STRUCT_NONE = 0,
    /** Tagged FTransform (Transform / FTransform umbrellas). */
    LU_TAGGED_STOCK_STRUCT_TRANSFORM = 1,
    /** FTransform3f. */
    LU_TAGGED_STOCK_STRUCT_TRANSFORM3F = 2,
    /** Tagged FBox2D (Box2D / FBox2D umbrellas). */
    LU_TAGGED_STOCK_STRUCT_BOX2D = 3,
    /** FBox2f. */
    LU_TAGGED_STOCK_STRUCT_BOX2F = 4,
    /** FBoxSphereBounds. */
    LU_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS = 5,
    /** FBoxSphereBounds3f. */
    LU_TAGGED_STOCK_STRUCT_BOX_SPHERE_BOUNDS3F = 6,
    /** FTopLevelAssetPath. */
    LU_TAGGED_STOCK_STRUCT_TOP_LEVEL_ASSET_PATH = 7,
    /** FFrameRate. */
    LU_TAGGED_STOCK_STRUCT_FRAME_RATE = 8,
    /** FFrameTime. */
    LU_TAGGED_STOCK_STRUCT_FRAME_TIME = 9,
    /** FQualifiedFrameTime. */
    LU_TAGGED_STOCK_STRUCT_QUALIFIED_FRAME_TIME = 10,
    /** FTimecode. */
    LU_TAGGED_STOCK_STRUCT_TIMECODE = 11,
    /** FRandomStream; reflected members are not enumerated by the specifications. */
    LU_TAGGED_STOCK_STRUCT_RANDOM_STREAM = 12,
    /** FOrientedBox; reflected members are not enumerated by the specifications. */
    LU_TAGGED_STOCK_STRUCT_ORIENTED_BOX = 13
} lu_tagged_stock_struct_kind;

/** Classification of one stored tagged-only stock StructProperty identity. */
typedef struct lu_tagged_stock_struct_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_tagged_stock_struct_kind value. */
    uint32_t kind;
    /** Stored stock struct path leaf or legacy StructName reference. */
    lu_name_ref stored_identity;
    /** Nonzero when the stored tag uses the modern complete type tree. */
    uint8_t modern_identity;
    /** Nonzero when the stored tag uses the legacy StructProperty form. */
    uint8_t legacy_tag;
    /** Nonzero when a dedicated typed member reader exists for this stock struct. */
    uint8_t dedicated_reader_available;
    /** Reserved padding; zero. */
    uint8_t reserved;
} lu_tagged_stock_struct_info;

/**
 * Classifies a StructProperty tag as a documented tagged-only stock struct.
 *
 * Matching requires the stored identity to resolve to the exact stock
 * CoreUObject path under a modern complete type tree, or to the exact legacy
 * StructName with an absent/all-zero StructGuid. Pointer/alias names outside
 * the stock CoreUObject path are not guessed. The value bytes are not decoded
 * or modified; generic nested fields remain accessible through
 * lu_package_decode_property_value by tag name without inventing schema field
 * names or order. RandomStream and OrientedBox report the documented tagged
 * identity with dedicated_reader_available == 0 because the specifications do
 * not enumerate their reflected members.
 *
 * On success out is overwritten. On failure out remains unchanged. error may
 * be NULL.
 *
 * @param package Non-NULL package handle.
 * @param stream Caller-verified tagged stream range in one export.
 * @param property_ordinal Zero-based property ordinal in the parsed stream.
 * @param out Non-NULL classification output.
 * @param error Optional structured error output.
 * @return LU_OK or an argument/parse/unsupported error.
 */
LU_API lu_status lu_package_classify_tagged_stock_struct(const lu_package* package,
                                                         const lu_tagged_stream_range* stream,
                                                         uint32_t property_ordinal,
                                                         lu_tagged_stock_struct_info* out,
                                                         lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PROPERTY_TAGGED_STOCK_STRUCT_H */
