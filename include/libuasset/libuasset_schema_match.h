#ifndef LIBUASSET_LIBUASSET_SCHEMA_MATCH_H
#define LIBUASSET_LIBUASSET_SCHEMA_MATCH_H

#include "libuasset.h"
#include "libuasset_schema.h"
#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned immutable matching report between a schema property list and a
 * serialized tagged property stream.
 *
 * Tags are matched by identity, never by position: Name reference, type
 * tree/type name, and static ArrayIndex. PropertyGUID values are copied into
 * the report but schema field descriptors do not carry GUIDs, so GUID-based
 * name redirection requires an external mapping and is not guessed. Absent
 * schema properties are reported as omitted; default values are not invented.
 */
typedef struct lu_schema_match_report lu_schema_match_report;

/** Match criteria bits in lu_schema_match_tag_info.match_flags. */
typedef enum lu_schema_match_flag {
    /** Property name reference matched a top-level schema field. */
    LU_SCHEMA_MATCH_NAME = 1U << 0,
    /** Root property type name matched the schema field type. */
    LU_SCHEMA_MATCH_TYPE = 1U << 1,
    /** Effective ArrayIndex fits the schema field's ArrayDim. */
    LU_SCHEMA_MATCH_ARRAY_INDEX = 1U << 2,
    /** Type tree children (container/struct) are compatible. */
    LU_SCHEMA_MATCH_TYPE_TREE = 1U << 3
} lu_schema_match_flag;

/** Per-tag identity matching result. */
typedef struct lu_schema_match_tag_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based ordinal of the non-terminating tag in the stream. */
    uint32_t tag_ordinal;
    /** Matching top-level schema node index, or LU_SCHEMA_NO_INDEX. */
    uint32_t schema_node_index;
    /** lu_schema_match_flag bitmask. */
    uint32_t match_flags;
    /** Serialized tag name reference. */
    lu_name_ref tag_name;
    /** Serialized root type name reference. */
    lu_name_ref tag_root_type;
    /** Schema field name reference when matched; zero otherwise. */
    lu_name_ref schema_name;
    /** Effective static array index (stored value or zero). */
    int32_t array_index;
    /** Serialized PropertyGuid bytes when has_property_guid is nonzero. */
    uint8_t property_guid[16];
    /** Nonzero when the tag carried an ArrayIndex field. */
    uint8_t has_array_index;
    /** Nonzero when the tag carried a PropertyGuid field. */
    uint8_t has_property_guid;
    /** Nonzero when the tag is a SkippedSerialize marker. */
    uint8_t skipped_serialize;
    /** Nonzero when an earlier tag already matched the same schema field. */
    uint8_t is_duplicate;
    /** Reserved, zero. */
    uint8_t reserved[3];
} lu_schema_match_tag_info;

/** One top-level schema property with no matching serialized tag. */
typedef struct lu_schema_match_omitted_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Top-level schema node index. */
    uint32_t schema_node_index;
    /** lu_schema_property_kind. */
    uint32_t property_kind;
    /** Declared static array dimension. */
    int32_t array_dim;
    /** Schema field name reference. */
    lu_name_ref name;
    /** Schema field type name reference. */
    lu_name_ref type_name;
    /** Reserved, zero. */
    uint8_t reserved[4];
} lu_schema_match_omitted_info;

/**
 * Matches a serialized tagged stream against a decoded schema list.
 *
 * The stream range is validated and parsed with the package's version rules.
 * Every non-terminating tag produces one report entry; every top-level schema
 * field never matched produces one omitted entry. The report owns all result
 * records and can outlive the package and schema list. On failure *out_report
 * is unchanged. Release success with lu_schema_match_report_release. error
 * may be NULL.
 */
LU_API lu_status lu_package_match_schema_properties(const lu_package* package,
                                                    const lu_schema_list* schema,
                                                    const lu_tagged_stream_range* stream,
                                                    lu_schema_match_report** out_report,
                                                    lu_error* error);

/** Returns the number of matched/reported non-terminating tags. */
LU_API uint32_t lu_schema_match_report_tag_count(const lu_schema_match_report* report);

/** Copies one tag match record. out is unchanged on error. */
LU_API lu_status lu_schema_match_report_get_tag(const lu_schema_match_report* report,
                                                uint32_t ordinal,
                                                lu_schema_match_tag_info* out, lu_error* error);

/** Returns the number of top-level schema fields not present in the stream. */
LU_API uint32_t lu_schema_match_report_omitted_count(const lu_schema_match_report* report);

/** Copies one omitted schema property record. out is unchanged on error. */
LU_API lu_status lu_schema_match_report_get_omitted(const lu_schema_match_report* report,
                                                    uint32_t ordinal,
                                                    lu_schema_match_omitted_info* out,
                                                    lu_error* error);

/** Releases a match report. NULL is accepted. */
LU_API void lu_schema_match_report_release(lu_schema_match_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_SCHEMA_MATCH_H */
