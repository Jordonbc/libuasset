#ifndef LIBUASSET_ADVANCED_PROPERTY_REFERENCE_VALUES_H
#define LIBUASSET_ADVANCED_PROPERTY_REFERENCE_VALUES_H

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Stored tag type of a generalized package-index reference property. */
enum {
    /** ObjectProperty (ordinary strong object/class reference). */
    UASSET_REFERENCE_PROPERTY_OBJECT = 1,
    /** ClassProperty alias for a strong class reference. */
    UASSET_REFERENCE_PROPERTY_CLASS = 2,
    /** InterfaceProperty alias for an interface target reference. */
    UASSET_REFERENCE_PROPERTY_INTERFACE = 3,
    /** WeakObjectProperty. */
    UASSET_REFERENCE_PROPERTY_WEAK = 4,
    /** LazyObjectProperty. */
    UASSET_REFERENCE_PROPERTY_LAZY = 5
};

/** Stored tag generation that carried a generalized reference. */
enum {
    /** Modern complete-type-name tag (UE5 >= 1012). */
    UASSET_REFERENCE_TAG_MODERN = 1,
    /** Legacy type-name tag. */
    UASSET_REFERENCE_TAG_LEGACY = 2
};

/**
 * Decoded four-byte package-index reference property value.
 *
 * The value layout is identical for object, class, interface, weak and lazy
 * reference properties and for both modern and legacy tag generations.
 */
typedef struct uasset_reference_property_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** One of the UASSET_REFERENCE_PROPERTY_* constants. */
    uint32_t property_kind;
    /** UASSET_REFERENCE_TAG_MODERN or UASSET_REFERENCE_TAG_LEGACY. */
    uint32_t tag_generation;
    /** Stored signed package index; 0 is null. */
    int32_t package_index;
    /** Table classification against this package, or UASSET_REFERENCE_INVALID. */
    uasset_reference_kind reference_kind;
    /** Zero-based export/import table index, or -1 for null. */
    int32_t table_index;
} uasset_reference_property_value;

/**
 * Read one ObjectProperty, ClassProperty, InterfaceProperty,
 * WeakObjectProperty or LazyObjectProperty value by ordinal from a verified
 * tagged stream. Modern and legacy tag generations are accepted when the
 * tag carries exactly a four-byte plain value. The package index is validated
 * against the package's export and import tables. Out is unchanged on error.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_get_reference_property_value(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal,
                                                         uasset_reference_property_value* out,
                                                         uasset_error* error);

/**
 * Decoded optional lazy-object GUID annotation.
 *
 * The annotation is a four-byte generic bool presence marker followed, when
 * true, by a non-null 16-byte FGuid in native A, B, C, D word order.
 */
typedef struct uasset_lazy_guid_annotation {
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
} uasset_lazy_guid_annotation;

/**
 * Decode one optional lazy-object GUID annotation from a bounded buffer.
 *
 * The package selects the byte order. The marker must be exactly 0 or 1 and
 * a present GUID must be nonzero. Trailing bytes are allowed because the
 * annotation precedes derived native fields in an object record; consumed
 * reports the exact annotation size. Out is unchanged on error.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_lazy_guid_annotation(const uasset_package* package,
                                                        const uint8_t* data, size_t size,
                                                        uasset_lazy_guid_annotation* out,
                                                        uasset_error* error);

/**
 * Encode one plain four-byte package-index reference value.
 *
 * The value layout is shared by ObjectProperty, ClassProperty,
 * InterfaceProperty, WeakObjectProperty and LazyObjectProperty across both tag
 * generations. The package selects byte order and validates the package index
 * against its export and import tables; 0 is the null reference. The written
 * bytes are exactly four bytes and are unchanged on failure. A tag setter that
 * replaces an existing reference must match its stored tag kind.
 */
UASSET_API uasset_status uasset_package_encode_reference_value(const uasset_package* package, int32_t package_index,
                                                   uint8_t* out, size_t size, uasset_error* error);

/**
 * Encode one optional lazy-object GUID annotation.
 *
 * Writes the four-byte generic bool presence marker followed, when present, by
 * a non-zero 16-byte FGuid in native A, B, C, D word order using the package
 * byte order. has_guid must be 0 or 1; an all-zero GUID is rejected when
 * present. The required destination size is 4 (absent) or 20 (present) and no
 * output bytes change on error. Error diagnostics fail closed because the
 * specification does not define when a lazy reference carries an annotation.
 */
UASSET_API uasset_status uasset_package_encode_lazy_guid_annotation(const uasset_package* package, uint8_t has_guid,
                                                        const uint32_t guid_words[4], uint8_t* out,
                                                        size_t size, uasset_error* error);

/**
 * Replace one stored four-byte reference value of an existing supported
 * reference property, preserving its stored tag kind and generation.
 *
 * expected_property_kind must match the stored tag (Object, Class, Interface,
 * Weak or Lazy). The supplied package index must be null or already present in
 * the same package's tables; the caller owns class/interface compatibility.
 * Lazy references may only be cleared to null or kept unchanged; lazy GUID
 * annotation bytes and all other export bytes are preserved. Modern and
 * legacy plain tags with an exact four-byte value and no opaque/override
 * framing are accepted. On failure the export is unchanged; no tag, annotation
 * or table mutation occurs.
 */
UASSET_API uasset_status uasset_package_set_reference_property_value(uasset_package* package,
                                                         const uasset_tagged_stream_range* range,
                                                         uint32_t ordinal,
                                                         uint32_t expected_property_kind,
                                                         int32_t package_index, uasset_error* error);

/**
 * Retarget one stored LazyObjectProperty reference using caller-validated
 * target-object GUID annotation proof.
 *
 * For a nonzero package_index, the target must be an existing local export
 * whose authoritative script boundary is immediately followed by a present
 * nonzero lazy GUID annotation equal to target_guid_words. The caller owns
 * class compatibility, GUID uniqueness and dependency declaration updates;
 * the target annotation is verified but never written or modified. For a null
 * package_index the caller supplies zero GUID words and only clears the lazy
 * property value. Other rules match uasset_package_set_reference_property_value.
 * On failure the export is unchanged and no annotation or table mutation occurs.
 */
UASSET_API uasset_status uasset_package_set_lazy_reference_property_value_with_guid_proof(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    int32_t package_index, const uint32_t target_guid_words[4], uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
