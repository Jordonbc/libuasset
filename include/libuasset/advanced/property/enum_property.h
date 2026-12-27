// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_ENUM_PROPERTY_H
#define LIBUASSET_ADVANCED_PROPERTY_ENUM_PROPERTY_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/name_property.h>
#include <libuasset/advanced/property/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The two name-backed on-disk enum descriptors. Plain ByteProperty
 * uses the separate byte accessor rather than this representation. */
typedef enum uasset_enum_property_kind {
    UASSET_ENUM_BYTE_BACKED = 1,
    UASSET_ENUM_STRONG = 2
} uasset_enum_property_kind;

/** Raw persistent enum descriptor reference, not a resolved numeric enumerator.
 * enum_path and underlying_type are raw name-table references exposed when the
 * stored tag serializes them: modern EnumProperty tags carry the enum path and
 * underlying numeric property type; enum-backed ByteProperty tags carry only
 * the enum path; legacy tags carry only EnumName, so the underlying type comes
 * from the property schema and is not reported here. */
typedef struct uasset_stored_enum_value {
    uint32_t kind;
    uasset_name_ref entry;
    /** Serialized enum type path FName when has_enum_path is nonzero. */
    uasset_name_ref enum_path;
    /** Serialized underlying numeric property type FName when
     * has_underlying_type is nonzero. */
    uasset_name_ref underlying_type;
    /** Nonzero when enum_path was serialized by the tag. */
    uint8_t has_enum_path;
    /** Nonzero when underlying_type was serialized by the tag. */
    uint8_t has_underlying_type;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_stored_enum_value;

/** Caller-supplied enum member entry for semantic name resolution. */
typedef struct uasset_enum_member {
    /** NUL-terminated UTF-8 entry name matched against resolved FName text. */
    const char* name;
    /**
     * Signed numeric enumerator value. Resolved values, bitfield masks and
     * conversion results use int64_t, so unsigned 64-bit values above
     * INT64_MAX (including bit 63) are not representable and are rejected for
     * flag bitfields.
     */
    int64_t value;
} uasset_enum_member;

/** Caller-supplied external enum member schema. */
typedef struct uasset_enum_schema {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Contiguous member entries; non-NULL with member_count >= 1. */
    const uasset_enum_member* members;
    /** Number of member entries. */
    uint32_t member_count;
    /**
     * Nonzero for a flag/bitfield enum; zero for a non-flag enum. Flag member
     * values must be non-negative and the combined mask must fit both the
     * declared underlying storage and the signed 64-bit public value range.
     */
    uint8_t is_flags;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Destination underlying storage width in bytes: 1, 2, 4, 8; 0 means 8. */
    uint8_t underlying_width;
    /** Nonzero when the destination underlying numeric type is unsigned. */
    uint8_t underlying_unsigned;
    /** Reserved padding; zero. */
    uint8_t reserved2[2];
} uasset_enum_schema;

/** How a stored enum entry was resolved against the caller schema. */
typedef enum uasset_enum_resolution_kind {
    /** Exact member name matched. */
    UASSET_ENUM_RESOLUTION_MEMBER = 1,
    /** Flag-enum combined member names joined by '|' matched. */
    UASSET_ENUM_RESOLUTION_BITFIELD = 2,
    /** Stored None sentinel mapped to zero for a flag enum. */
    UASSET_ENUM_RESOLUTION_NONE = 3,
    /** Unknown/invalid name mapped to the library-policy fallback value. */
    UASSET_ENUM_RESOLUTION_FALLBACK = 4
} uasset_enum_resolution_kind;

/** Semantic numeric result of resolving one stored enum entry name. */
typedef struct uasset_enum_resolved_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_enum_resolution_kind. */
    uint32_t resolution;
    /**
     * Signed numeric value after member/bitfield resolution or fallback.
     * Unsigned 64-bit values above INT64_MAX cannot be represented.
     */
    int64_t value;
} uasset_enum_resolved_value;

/** Resolve one stored enum entry name against a caller-supplied member schema.
 *
 * "None" is the sentinel: a flag enum resolves to zero with NONE; a non-flag
 * enum resolves to the maximum member value with FALLBACK. Flag enums accept
 * an exact member name or canonical combined names joined by '|', bitwise-ORing
 * member values; unknown or malformed names fall back to zero with FALLBACK.
 * Non-flag unknown names fall back to the maximum member value with FALLBACK.
 * These fallback values are a library policy aligned with the fallback outcomes
 * described in specification 12.1 sections 3.2 and 4.2, not proven wire-format
 * behavior; raw names are preserved and editor unknown-name tracking/fix-up is
 * not emulated. Name matching is exact UTF-8 bytes against resolved FName text.
 * Schema member names and entry names are bounded by the library name-length
 * limit. The schema requires at least one member with a non-empty unique name.
 * Out is unchanged on error. error may be NULL. */
UASSET_API uasset_status uasset_enum_resolve_name(const char* entry_name,
                                                  const uasset_enum_schema* schema,
                                                  uasset_enum_resolved_value* out,
                                                  uasset_error* error);

/** Read one stored enum property and resolve its entry name with caller schema.
 *
 * out_raw receives the unmodified stored descriptor/entry (same values as
 * uasset_package_get_enum_property), and out_resolved receives the semantic
 * numeric result. Stored bytes and the raw FName reference are never changed;
 * unknown-name fallback follows the library policy described for
 * uasset_enum_resolve_name. Both outputs remain unchanged on error. error may be
 * NULL. */
UASSET_API uasset_status uasset_package_get_enum_property_resolved(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_enum_schema* schema, uasset_stored_enum_value* out_raw,
    uasset_enum_resolved_value* out_resolved, uasset_error* error);

/** Warning/fallback status for older numeric-tag-to-enum conversion. */
typedef enum uasset_enum_conversion_warning {
    /** Stored numeric value was valid and converted without fallback. */
    UASSET_ENUM_CONVERSION_WARNING_NONE = 0,
    /** Invalid non-flag value fell back to the enum maximum. */
    UASSET_ENUM_CONVERSION_WARNING_INVALID_NON_FLAG_MAXIMUM = 1,
    /** Invalid flag value fell back to zero. */
    UASSET_ENUM_CONVERSION_WARNING_INVALID_FLAG_ZERO = 2
} uasset_enum_conversion_warning;

/** Raw preserved stored numeric value for an older numeric enum tag. */
typedef struct uasset_numeric_enum_raw_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored root numeric property type FName. */
    uasset_name_ref stored_type;
    /** 0 for plain ByteProperty, otherwise uasset_numeric_kind. */
    uint32_t stored_numeric_kind;
    /** Stored numeric value width in bytes. */
    uint32_t stored_width;
    /** Stored value bits zero-extended to 64 bits. */
    uint64_t raw_bits;
    /** Stored signed/zero-extended value when representable as int64. */
    int64_t stored_value;
    /** Exact stored value bytes in serialized wire order. */
    uint8_t raw_bytes[8];
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_numeric_enum_raw_value;

/** Result of converting an older numeric tag to an enum value. */
typedef struct uasset_enum_numeric_conversion_result {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_enum_resolution_kind for the converted/fallback value. */
    uint32_t resolution;
    /** uasset_enum_conversion_warning for invalid-value fallback tracking. */
    uint32_t warning;
    /** Destination underlying storage width in bytes. */
    uint32_t destination_width;
    /**
     * Converted enum value, or documented fallback value. Unsigned 64-bit
     * values above INT64_MAX cannot be represented.
     */
    int64_t value;
} uasset_enum_numeric_conversion_result;

/**
 * Reads an older stored integer numeric tag as an enum value using a
 * caller-supplied enum schema.
 *
 * The stored tag must be a plain integer numeric property (including plain
 * ByteProperty) and its value width must match the stored numeric type. The
 * numeric value is interpreted at its stored width and validated against the
 * schema's member range (non-flags) or allowed bitfield mask (flags). Invalid
 * values fall back to the enum maximum for non-flags or zero for flags with a
 * warning status. The converted value is checked against the schema
 * underlying_width/underlying_unsigned destination storage range.
 * Out raw value preserves exact stored bytes, width and value bits; package
 * bytes are never modified. On failure all outputs remain unchanged. error may
 * be NULL.
 */
UASSET_API uasset_status uasset_package_get_numeric_enum_property_converted(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t ordinal,
    const uasset_enum_schema* schema, uasset_numeric_enum_raw_value* out_raw,
    uasset_enum_numeric_conversion_result* out_result, uasset_error* error);

/** Decode exactly one plain ByteProperty value byte. Enum-backed ByteProperty
 * values are eight-byte FName references and use the enum value codec.
 * Out remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_byte_value_decode(const uint8_t* data, size_t size, uint8_t* out,
                                                  uasset_error* error);

/** Encode exactly one plain ByteProperty value byte. The destination must be
 * exactly one byte and remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_byte_value_encode(uint8_t value, uint8_t* out, size_t size,
                                                  uasset_error* error);

/** Decode one stored enum entry value: the exact eight-byte FName reference
 * used by strong EnumProperty and enum-backed ByteProperty values. Name index
 * must refer to an existing package name-table entry and the signed suffix is
 * preserved. Entry membership is not resolved. Out remains unchanged on
 * failure; error may be NULL. */
UASSET_API uasset_status uasset_enum_value_decode(uasset_package* package, const uint8_t* data,
                                                  size_t size, uasset_name_ref* out,
                                                  uasset_error* error);

/** Encode one stored enum entry value using the package's byte order and
 * existing name table. Size must be exactly eight bytes; the name table is
 * never mutated. Output remains unchanged on failure; error may be NULL. */
UASSET_API uasset_status uasset_enum_value_encode(uasset_package* package, uasset_name_ref value,
                                                  uint8_t* out, size_t size, uasset_error* error);

/** Read a plain one-byte ByteProperty, as distinguished by the stored type
 * tree or legacy EnumName. A one-byte size alone is not sufficient. Out
 * remains unchanged on failure. */
UASSET_API uasset_status uasset_package_get_byte_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal, uint8_t* out,
                                                          uasset_error* error);

/** Edit only the existing payload byte of a plain ByteProperty. Enum-backed
 * byte tags are never edited by this function. */
UASSET_API uasset_status uasset_package_set_byte_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal, uint8_t value,
                                                          uasset_error* error);

/** Read the exact FName stored by a strong EnumProperty or enum-backed
 * ByteProperty. Also exposes the serialized enum type path and, for modern
 * strong EnumProperty tags, the serialized underlying numeric property type as
 * raw name-table references. Resolves no enum membership or fallback
 * semantics. None and unknown but table-valid entry names are returned as
 * stored. Unsupported or ambiguous forms and old numeric conversions are not
 * decoded. Out remains unchanged on failure. */
UASSET_API uasset_status uasset_package_get_enum_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal,
                                                          uasset_stored_enum_value* out,
                                                          uasset_error* error);

/** Replace a stored enum entry with an existing name-table reference.
 * The supplied kind and entry are used; descriptor metadata fields are
 * ignored. The supplied kind must match the stored descriptor. No enum schema
 * is loaded; callers must validate semantic membership separately. Does not
 * resize the value or change surrounding bytes, tags or the name table. */
UASSET_API uasset_status uasset_package_set_enum_property(uasset_package* package,
                                                          const uasset_tagged_stream_range* range,
                                                          uint32_t ordinal,
                                                          uasset_stored_enum_value value,
                                                          uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
