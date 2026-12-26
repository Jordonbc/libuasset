#ifndef LIBUASSET_ADVANCED_PROPERTY_PROPERTY_LOOKUP_H
#define LIBUASSET_ADVANCED_PROPERTY_PROPERTY_LOOKUP_H

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned result of identity-based lookup of top-level tagged properties in one
 * export. Matches are deterministic and preserve wire order; multiple matching
 * tags (including duplicate names) are all reported in ordinal order and an
 * absent property yields an empty result, never a partial value.
 */
typedef struct uasset_property_lookup_result uasset_property_lookup_result;

/** Optional criteria bits in uasset_property_lookup_key.flags. */
typedef enum uasset_property_lookup_key_flag {
    /** Match exact property Name FName (index and number). */
    UASSET_PROPERTY_KEY_HAS_NAME = 1U << 0,
    /** Match stored PropertyGuid bytes. */
    UASSET_PROPERTY_KEY_HAS_PROPERTY_GUID = 1U << 1,
    /** Match effective ArrayIndex (missing index is zero). */
    UASSET_PROPERTY_KEY_HAS_ARRAY_INDEX = 1U << 2,
    /** Match complete type-tree root type FName. */
    UASSET_PROPERTY_KEY_HAS_ROOT_TYPE = 1U << 3
} uasset_property_lookup_key_flag;

/** Caller-supplied identity criteria; at least one criteria bit is required. */
typedef struct uasset_property_lookup_key {
    /** Size of this structure in bytes, set by the caller. */
    uint32_t struct_size;
    /** Bitmask of uasset_property_lookup_key_flag. */
    uint32_t flags;
    /** Property name FName when HAS_NAME is set. */
    uasset_name_ref name;
    /** Root type FName when HAS_ROOT_TYPE is set. */
    uasset_name_ref root_type;
    /** Effective ArrayIndex when HAS_ARRAY_INDEX is set. */
    int32_t array_index;
    /** PropertyGuid bytes (same word layout as uasset_value_node_info). */
    uint8_t property_guid[16];
    /** Reserved, zero. */
    uint8_t reserved[4];
} uasset_property_lookup_key;

/** One matched top-level property tag. */
typedef struct uasset_property_lookup_match {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based non-terminating tag ordinal for value decoding. */
    uint32_t property_ordinal;
    /** Criteria bits that matched (all criteria requested by the key). */
    uint32_t match_flags;
    /** Declared tag value Size field. */
    int32_t declared_size;
    /** Serialized tag name reference. */
    uasset_name_ref name;
    /** Serialized root type name reference. */
    uasset_name_ref root_type;
    /** Effective static ArrayIndex (stored value or zero). */
    int32_t array_index;
    /** Tag offset relative to the export payload start. */
    uint64_t tag_offset;
    /** Tag header byte length (excluding value bytes). */
    uint64_t tag_size;
    /** Value region offset relative to the export payload start. */
    uint64_t value_offset;
    /** Value region byte length. */
    uint64_t value_size;
    /** Stored PropertyGuid bytes when has_property_guid is nonzero. */
    uint8_t property_guid[16];
    /** Nonzero when the tag carried an ArrayIndex field. */
    uint8_t has_array_index;
    /** Nonzero when the tag carried a PropertyGuid field. */
    uint8_t has_property_guid;
    /** Nonzero when the tag is a SkippedSerialize marker. */
    uint8_t skipped_serialize;
    /** Nonzero when the tag carries a value byte region. */
    uint8_t has_value_bytes;
    /** Nonzero when another match with the same identity exists. */
    uint8_t ambiguous;
    /** Nonzero when an earlier match had the same property ordinal identity. */
    uint8_t duplicate_name;
    /** Reserved, zero. */
    uint8_t reserved[2];
} uasset_property_lookup_match;

/**
 * Looks up top-level tagged properties of one export by identity.
 *
 * Uses the generic object payload framing (authoritative UE5 script offsets,
 * or the documented legacy exact frames). A frame with no script block returns
 * an empty result. The export's complete tagged stream is parsed and validated
 * before any match is reported; malformed framing or streams fail without
 * output. Duplicate/ambiguous matches are all returned in wire order.
 * Release the result with uasset_property_lookup_result_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_lookup_export_properties(const uasset_package* package,
                                                     uint32_t export_index,
                                                     const uasset_property_lookup_key* key,
                                                     uasset_property_lookup_result** out_result,
                                                     uasset_error* error);

/** Returns the number of matching top-level tags; zero for NULL. */
UASSET_API uint32_t uasset_property_lookup_result_count(const uasset_property_lookup_result* result);

/** Copies one match record. out is unchanged on error. */
UASSET_API uasset_status uasset_property_lookup_result_get(const uasset_property_lookup_result* result,
                                               uint32_t match_index, uasset_property_lookup_match* out,
                                               uasset_error* error);

/**
 * Materializes one matched property's semantic value using the existing
 * property-value snapshot decoder. The matched tag's value is decoded with its
 * full stored type tree; unsupported shapes preserve exact wire bytes as
 * UASSET_VALUE_UNKNOWN or return an error exactly like value decoding. On success
 * release with uasset_property_value_release. out is unchanged on error.
 */
UASSET_API uasset_status uasset_property_lookup_result_decode_value(const uasset_package* package,
                                                        const uasset_property_lookup_result* result,
                                                        uint32_t match_index,
                                                        uasset_property_value** out_value,
                                                        uasset_error* error);

/** Releases a lookup result. NULL is accepted. */
UASSET_API void uasset_property_lookup_result_release(uasset_property_lookup_result* result);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_PROPERTY_LOOKUP_H */
