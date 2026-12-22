#ifndef LIBUASSET_LIBUASSET_PROPERTY_DELTA_H
#define LIBUASSET_LIBUASSET_PROPERTY_DELTA_H

#include "libuasset.h"
#include "libuasset_schema.h"
#include "libuasset_values.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned logical property set produced from caller-supplied field identities,
 * encoded default value bytes and a serialized tagged stream. Nothing is
 * guessed: omitted fields become defaults only when the caller supplies exact
 * default value bytes, and PropertyGuid matches are reported as redirects.
 */
typedef struct lu_property_delta_result lu_property_delta_result;

/** Context field flags. */
typedef enum lu_property_delta_field_flag {
    /** Use field.name as the property name identity. */
    LU_PROPERTY_DELTA_HAS_NAME = 1U << 0,
    /** Use field.root_type as the root type identity. */
    LU_PROPERTY_DELTA_HAS_ROOT_TYPE = 1U << 1,
    /** Use field.property_guid for GUID matching/redirect (and omitted default). */
    LU_PROPERTY_DELTA_HAS_PROPERTY_GUID = 1U << 2,
    /** Match effective static ArrayIndex. */
    LU_PROPERTY_DELTA_HAS_ARRAY_INDEX = 1U << 3,
    /** Exact default encoded value bytes are supplied in default_value. */
    LU_PROPERTY_DELTA_HAS_DEFAULT_VALUE = 1U << 4,
    /** Field identity/type tree is resolved from schema + schema_node_index. */
    LU_PROPERTY_DELTA_HAS_SCHEMA_NODE = 1U << 5
} lu_property_delta_field_flag;

/** Result field flags. */
typedef enum lu_property_delta_result_flag {
    /** A matching serialized tag provides the field value. */
    LU_PROPERTY_DELTA_PRESENT = 1U << 0,
    /** Field was absent or skipped and its value comes from supplied default bytes. */
    LU_PROPERTY_DELTA_DEFAULT_RECONSTRUCTED = 1U << 1,
    /** Tag identity matched by PropertyGuid rather than stored property name. */
    LU_PROPERTY_DELTA_GUID_REDIRECTED = 1U << 2,
    /** More than one serialized tag matched this field; the first is used. */
    LU_PROPERTY_DELTA_DUPLICATE_TAGS = 1U << 3,
    /** A tag matched multiple context fields; assignment is withheld. */
    LU_PROPERTY_DELTA_AMBIGUOUS = 1U << 4,
    /** The matched tag was a SkippedSerialize marker. */
    LU_PROPERTY_DELTA_SKIPPED_SERIALIZE = 1U << 5,
    /** No tag matched and no default was supplied; value is unresolved. */
    LU_PROPERTY_DELTA_UNRESOLVED = 1U << 6
} lu_property_delta_result_flag;

/** One caller-supplied field identity and optional encoded default value. */
typedef struct lu_property_delta_field {
    /** Must be sizeof(lu_property_delta_field). */
    uint32_t struct_size;
    /** Bitmask of lu_property_delta_field_flag. */
    uint32_t flags;
    /** Field name identity when HAS_NAME (or schema node absent). */
    lu_name_ref name;
    /** Root type identity when HAS_ROOT_TYPE. */
    lu_name_ref root_type;
    /** Effective static array index when HAS_ARRAY_INDEX. */
    int32_t array_index;
    /** Top-level schema field node when HAS_SCHEMA_NODE. */
    uint32_t schema_node_index;
    /** Field PropertyGuid bytes when HAS_PROPERTY_GUID. */
    uint8_t property_guid[16];
    /** Exact encoded value bytes when HAS_DEFAULT_VALUE. */
    const uint8_t* default_value;
    /** Byte length of default_value. */
    size_t default_value_size;
} lu_property_delta_field;

/** Caller-supplied logical field set context (schema is passed separately). */
typedef struct lu_property_delta_context {
    /** Must be sizeof(lu_property_delta_context). */
    uint32_t struct_size;
    /** Number of field records. */
    uint32_t field_count;
    /** Contiguous field records; NULL only when field_count is zero. */
    const lu_property_delta_field* fields;
} lu_property_delta_context;

/** Summary counters for a delta resolution result. */
typedef struct lu_property_delta_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of logical fields in the context. */
    uint32_t field_count;
    /** Fields satisfied by a present serialized tag value. */
    uint32_t present_count;
    /** Fields reconstructed from supplied default bytes. */
    uint32_t reconstructed_default_count;
    /** Fields whose tag matched via PropertyGuid redirect. */
    uint32_t guid_redirected_count;
    /** Fields with more than one matching tag (first used). */
    uint32_t duplicate_tag_count;
    /** Fields whose tag matched multiple context fields. */
    uint32_t ambiguous_count;
    /** Fields whose matched tag was SkippedSerialize. */
    uint32_t skipped_tag_count;
    /** Fields with no value (no tag/default or skipped without default). */
    uint32_t unresolved_count;
    /** Serialized tags that matched no context field. */
    uint32_t unmatched_tag_count;
    /** Export table index. */
    uint32_t export_index;
    /** Nonzero when the export had a validated script block. */
    uint8_t has_script_block;
    /** Reserved, zero. */
    uint8_t reserved[3];
} lu_property_delta_summary;

/** Per-field result descriptor. */
typedef struct lu_property_delta_field_result {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** lu_property_delta_result_flag bitmask. */
    uint32_t flags;
    /** Input field ordinal. */
    uint32_t field_index;
    /** First matched non-terminating tag ordinal, or UINT32_MAX. */
    uint32_t tag_ordinal;
    /** Schema node index supplied or derived, or LU_SCHEMA_NO_INDEX. */
    uint32_t schema_node_index;
    /** Effective array index matched or context value. */
    int32_t array_index;
    /** Number of matching serialized tags observed. */
    uint32_t matched_tag_count;
    /** Effective field name identity. */
    lu_name_ref name;
    /** Effective root type identity. */
    lu_name_ref root_type;
    /** Field PropertyGuid identity when supplied. */
    uint8_t property_guid[16];
    /** Nonzero when property_guid is meaningful. */
    uint8_t has_property_guid;
    /** Nonzero when a semantic value snapshot is available. */
    uint8_t has_value;
    /** Nonzero when field identity was resolved from schema node. */
    uint8_t has_schema_identity;
    /** Stored serialized tag name reference when has_tag_identity is nonzero. */
    lu_name_ref tag_name;
    /** Stored serialized root type reference when has_tag_identity is nonzero. */
    lu_name_ref tag_root_type;
    /** Stored effective ArrayIndex when has_tag_identity is nonzero. */
    int32_t tag_array_index;
    /** Stored PropertyGuid bytes when tag_has_property_guid is nonzero. */
    uint8_t tag_property_guid[16];
    /** Nonzero when a serialized tag matched and supplied the field identity. */
    uint8_t has_tag_identity;
    /** Nonzero when the matched tag carried an ArrayIndex field. */
    uint8_t tag_has_array_index;
    /** Nonzero when the matched tag carried a PropertyGuid field. */
    uint8_t tag_has_property_guid;
    /** Reserved, zero. */
    uint8_t reserved;
} lu_property_delta_field_result;

/**
 * Resolves a logical property set for one export.
 *
 * Context fields are matched in context order against serialized tags using
 * supplied identities (name, PropertyGuid, root type/type tree, ArrayIndex).
 * A tag matching multiple fields is ambiguous and assigned to none; multiple
 * tags matching one field use the first tag and report duplicates. Omitted
 * fields with exact default bytes are decoded via the existing value decoder
 * into semantic snapshots; absent fields without defaults remain unresolved.
 * The export frame and tagged stream are validated as in property lookup.
 * On failure *out_result is unchanged. Release with
 * lu_property_delta_result_release. error may be NULL.
 */
LU_API lu_status lu_package_resolve_property_delta(
    const lu_package* package, uint32_t export_index, const lu_schema_list* schema,
    const lu_property_delta_context* context, lu_property_delta_result** out_result,
    lu_error* error);

/** Copies the result summary. */
LU_API lu_status lu_property_delta_result_get_summary(
    const lu_property_delta_result* result, lu_property_delta_summary* out_summary,
    lu_error* error);

/** Returns the number of logical fields in the result. */
LU_API uint32_t lu_property_delta_result_field_count(const lu_property_delta_result* result);

/** Copies one logical field result by input field ordinal. */
LU_API lu_status lu_property_delta_result_get_field(
    const lu_property_delta_result* result, uint32_t field_index,
    lu_property_delta_field_result* out, lu_error* error);

/**
 * Borrows the semantic value snapshot of one field. The borrowed pointer is
 * valid until the delta result is released; NULL means no value was available.
 * The caller must not release the borrowed snapshot.
 */
LU_API lu_status lu_property_delta_result_get_value(
    const lu_property_delta_result* result, uint32_t field_index,
    const lu_property_value** out_value, lu_error* error);

/** Releases a delta result and all owned value snapshots. NULL is accepted. */
LU_API void lu_property_delta_result_release(lu_property_delta_result* result);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_PROPERTY_DELTA_H */
