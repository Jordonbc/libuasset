#ifndef LIBUASSET_REFERENCE_VALUES_H
#define LIBUASSET_REFERENCE_VALUES_H

#include "libuasset.h"
#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Stored tag type of a generalized package-index reference property. */
enum {
    /** ObjectProperty (ordinary strong object/class reference). */
    LU_REFERENCE_PROPERTY_OBJECT = 1,
    /** ClassProperty alias for a strong class reference. */
    LU_REFERENCE_PROPERTY_CLASS = 2,
    /** InterfaceProperty alias for an interface target reference. */
    LU_REFERENCE_PROPERTY_INTERFACE = 3,
    /** WeakObjectProperty. */
    LU_REFERENCE_PROPERTY_WEAK = 4,
    /** LazyObjectProperty. */
    LU_REFERENCE_PROPERTY_LAZY = 5
};

/** Stored tag generation that carried a generalized reference. */
enum {
    /** Modern complete-type-name tag (UE5 >= 1012). */
    LU_REFERENCE_TAG_MODERN = 1,
    /** Legacy type-name tag. */
    LU_REFERENCE_TAG_LEGACY = 2
};

/**
 * Decoded four-byte package-index reference property value.
 *
 * The value layout is identical for object, class, interface, weak and lazy
 * reference properties and for both modern and legacy tag generations.
 */
typedef struct lu_reference_property_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** One of the LU_REFERENCE_PROPERTY_* constants. */
    uint32_t property_kind;
    /** LU_REFERENCE_TAG_MODERN or LU_REFERENCE_TAG_LEGACY. */
    uint32_t tag_generation;
    /** Stored signed package index; 0 is null. */
    int32_t package_index;
    /** Table classification against this package, or LU_REFERENCE_INVALID. */
    lu_reference_kind reference_kind;
    /** Zero-based export/import table index, or -1 for null. */
    int32_t table_index;
} lu_reference_property_value;

/**
 * Read one ObjectProperty, ClassProperty, InterfaceProperty,
 * WeakObjectProperty or LazyObjectProperty value by ordinal from a verified
 * tagged stream. Modern and legacy tag generations are accepted when the
 * tag carries exactly a four-byte plain value. The package index is validated
 * against the package's export and import tables. Out is unchanged on error.
 * error may be NULL.
 */
LU_API lu_status lu_package_get_reference_property_value(lu_package* package,
                                                         const lu_tagged_stream_range* range,
                                                         uint32_t ordinal,
                                                         lu_reference_property_value* out,
                                                         lu_error* error);

/**
 * Decoded optional lazy-object GUID annotation.
 *
 * The annotation is a four-byte generic bool presence marker followed, when
 * true, by a non-null 16-byte FGuid in native A, B, C, D word order.
 */
typedef struct lu_lazy_guid_annotation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bHasGuid was 1 and GUID bytes follow. */
    uint8_t has_guid;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** GUID words in native byte order; all zero when has_guid is zero. */
    uint32_t guid_words[4];
    /** Exact annotation bytes consumed (4 or 20). */
    size_t consumed;
} lu_lazy_guid_annotation;

/**
 * Decode one optional lazy-object GUID annotation from a bounded buffer.
 *
 * The package selects the byte order. The marker must be exactly 0 or 1 and
 * a present GUID must be nonzero. Trailing bytes are allowed because the
 * annotation precedes derived native fields in an object record; consumed
 * reports the exact annotation size. Out is unchanged on error.
 * error may be NULL.
 */
LU_API lu_status lu_package_decode_lazy_guid_annotation(const lu_package* package,
                                                        const uint8_t* data, size_t size,
                                                        lu_lazy_guid_annotation* out,
                                                        lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
