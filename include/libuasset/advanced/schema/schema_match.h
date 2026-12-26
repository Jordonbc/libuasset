#ifndef LIBUASSET_ADVANCED_SCHEMA_SCHEMA_MATCH_H
#define LIBUASSET_ADVANCED_SCHEMA_SCHEMA_MATCH_H

#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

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
 * name redirection requires an external mapping and is not guessed. Renamed
 * struct types are matched only when the caller supplies an explicit path or
 * GUID mapping to the expected schema struct; the original stored tag
 * identity, including its stored path and GUID text, is preserved in the
 * report. Ambiguous mappings for one stored struct identity are rejected.
 * Absent schema properties are reported as omitted; defaults are not invented.
 */
typedef struct uasset_schema_match_report uasset_schema_match_report;

/** Match criteria bits in uasset_schema_match_tag_info.match_flags. */
typedef enum uasset_schema_match_flag {
    /** Property name reference matched a top-level schema field. */
    UASSET_SCHEMA_MATCH_NAME = 1U << 0,
    /** Root property type name matched the schema field type. */
    UASSET_SCHEMA_MATCH_TYPE = 1U << 1,
    /** Effective ArrayIndex fits the schema field's ArrayDim. */
    UASSET_SCHEMA_MATCH_ARRAY_INDEX = 1U << 2,
    /**
     * Complete type tree parameters are compatible: nested container
     * parameter types are compared recursively, enum identity paths and
     * underlying numeric types are checked, and struct identities are
     * compatible (including explicit rename mappings).
     */
    UASSET_SCHEMA_MATCH_TYPE_TREE = 1U << 3,
    /** Renamed struct matched through an explicit caller path mapping. */
    UASSET_SCHEMA_MATCH_STRUCT_PATH = 1U << 4,
    /** Renamed struct matched through an explicit caller GUID mapping or GUID equality. */
    UASSET_SCHEMA_MATCH_STRUCT_GUID = 1U << 5,
    /** Stored custom-struct GUID equals a caller-supplied expected schema custom GUID. */
    UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID = 1U << 6
} uasset_schema_match_flag;

/** Per-tag identity matching result. */
typedef struct uasset_schema_match_tag_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Zero-based ordinal of the non-terminating tag in the stream. */
    uint32_t tag_ordinal;
    /** Matching top-level schema node index, or UASSET_SCHEMA_NO_INDEX. */
    uint32_t schema_node_index;
    /** uasset_schema_match_flag bitmask. */
    uint32_t match_flags;
    /** Serialized tag name reference. */
    uasset_name_ref tag_name;
    /** Serialized root type name reference. */
    uasset_name_ref tag_root_type;
    /** Schema field name reference when matched; zero otherwise. */
    uasset_name_ref schema_name;
    /** Stored struct name reference for a StructProperty tag when present. */
    uasset_name_ref tag_struct_name;
    /** Stored modern struct type-tree GUID child FName when present. */
    uasset_name_ref tag_struct_guid_name;
    /** Effective static array index (stored value or zero). */
    int32_t array_index;
    /** Serialized PropertyGuid bytes when has_property_guid is nonzero. */
    uint8_t property_guid[16];
    /** Stored legacy StructGuid bytes when has_legacy_struct_guid is nonzero. */
    uint8_t tag_legacy_struct_guid[16];
    /** Nonzero when the tag carried an ArrayIndex field. */
    uint8_t has_array_index;
    /** Nonzero when the tag carried a PropertyGuid field. */
    uint8_t has_property_guid;
    /** Nonzero when the tag is a SkippedSerialize marker. */
    uint8_t skipped_serialize;
    /** Nonzero when an earlier tag already matched the same schema field. */
    uint8_t is_duplicate;
    /** Nonzero when tag_struct_name holds an original stored struct path name. */
    uint8_t has_struct_identity;
    /** Nonzero when tag_struct_guid_name holds a stored modern GUID child. */
    uint8_t has_struct_guid_name;
    /** Nonzero when tag_legacy_struct_guid holds a stored legacy StructGuid. */
    uint8_t has_legacy_struct_guid;
    /** Reserved, zero. */
    uint8_t reserved[3];
} uasset_schema_match_tag_info;

/** One top-level schema property with no matching serialized tag. */
typedef struct uasset_schema_match_omitted_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Top-level schema node index. */
    uint32_t schema_node_index;
    /** uasset_schema_property_kind. */
    uint32_t property_kind;
    /** Declared static array dimension. */
    int32_t array_dim;
    /** Schema field name reference. */
    uasset_name_ref name;
    /** Schema field type name reference. */
    uasset_name_ref type_name;
    /** Reserved, zero. */
    uint8_t reserved[4];
} uasset_schema_match_omitted_info;

/** Selector kind for one explicit caller-provided struct identity entry. */
typedef enum uasset_schema_match_struct_map_kind {
    /** Match a stored struct path short name or rendered modern type-tree path. */
    UASSET_SCHEMA_MATCH_STRUCT_MAP_PATH = 1,
    /** Match a stored modern type-tree GUID child FName text. */
    UASSET_SCHEMA_MATCH_STRUCT_MAP_MODERN_GUID = 2,
    /** Match stored legacy tag StructGuid bytes. */
    UASSET_SCHEMA_MATCH_STRUCT_MAP_LEGACY_GUID = 3,
    /**
     * Declare the expected schema struct's valid custom GUID identity using the
     * appended expected_modern_guid and/or expected_legacy_guid fields. Stored
     * tags whose valid custom GUID equals that expected GUID match implicitly.
     */
    UASSET_SCHEMA_MATCH_STRUCT_MAP_EXPECTED_GUID = 4
} uasset_schema_match_struct_map_kind;

/**
 * Explicit caller-provided struct mapping or expected GUID identity entry.
 *
 * struct_size must equal sizeof(uasset_schema_match_struct_map_entry). Older
 * smaller structure sizes are rejected rather than indexed with a mismatched
 * element stride. The expected_path field is always required.
 * PATH/MODERN_GUID require stored_text; LEGACY_GUID requires a nonzero
 * stored_legacy_guid. EXPECTED_GUID requires at least one of
 * expected_modern_guid (nonempty text) or expected_legacy_guid (nonzero bytes).
 */
typedef struct uasset_schema_match_struct_map_entry {
    /** Must be sizeof(uasset_schema_match_struct_map_entry). */
    uint32_t struct_size;
    /** uasset_schema_match_struct_map_kind. */
    uint32_t kind;
    /** Stored path or modern GUID child FName text; required for PATH/MODERN_GUID. */
    const char* stored_text;
    /** Expected schema struct object path or final short name; always required. */
    const char* expected_path;
    /** Legacy StructGuid bytes in A, B, C, D word order for LEGACY_GUID; ignored otherwise. */
    uint8_t stored_legacy_guid[16];
    /** Reserved padding, zero. */
    uint8_t reserved[4];
    /** Expected modern custom-struct GUID child FName text for EXPECTED_GUID. */
    const char* expected_modern_guid;
    /** Expected legacy custom-struct Guid bytes in A, B, C, D word order for EXPECTED_GUID. */
    uint8_t expected_legacy_guid[16];
} uasset_schema_match_struct_map_entry;

/**
 * Matches a serialized tagged stream against a decoded schema list.
 *
 * The stream range is validated and parsed with the package's version rules.
 * Every non-terminating tag produces one report entry; every top-level schema
 * field never matched produces one omitted entry. Nested container parameter
 * type trees, enum identity paths and underlying types, and struct identities
 * are compared strictly; a mismatch leaves UASSET_SCHEMA_MATCH_TYPE_TREE clear
 * while name/type/array-index flags still describe the partial match. The
 * report owns all result records and can outlive the package and schema list.
 * Renamed struct types require uasset_package_match_schema_properties_with_struct_map;
 * no implicit redirect is guessed. A tag whose name resolves to a schema field
 * with ArrayDim > 0 must have 0 <= ArrayIndex < ArrayDim; a negative or
 * out-of-range index fails closed with UASSET_ERROR_MALFORMED_PROPERTY and no
 * output report is committed. Tags matching no schema field retain skip
 * semantics for any nonnegative ArrayIndex while negative indexes are still
 * rejected. On failure *out_report is unchanged.
 * Release success with uasset_schema_match_report_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_match_schema_properties(const uasset_package* package,
                                                    const uasset_schema_list* schema,
                                                    const uasset_tagged_stream_range* stream,
                                                    uasset_schema_match_report** out_report,
                                                    uasset_error* error);

/**
 * Matches a serialized tagged stream against a decoded schema list, using
 * explicit caller-provided mappings for renamed struct identities.
 *
 * Entry kinds select stored struct path text, stored modern type-tree GUID
 * child FName text, stored legacy StructGuid bytes, or an expected schema
 * custom-struct GUID identity. Matching is attempted only when direct
 * StructProperty path matching failed, compares text paths case-insensitively
 * against the stored path/short name and expected schema object path/short
 * name, and requires a nonzero legacy GUID for GUID mapping. EXPECTED_GUID
 * entries declare the expected schema struct GUID text and/or legacy 16-byte
 * Guid; a stored valid GUID equal to it matches implicitly and sets
 * UASSET_SCHEMA_MATCH_STRUCT_EXPECTED_GUID without rewriting stored identity.
 * Duplicate selectors or simultaneously matching selectors that name different
 * expected paths are rejected as ambiguous with UASSET_ERROR_INVALID_ARGUMENT.
 * Mapped matches set UASSET_SCHEMA_MATCH_TYPE_TREE plus UASSET_SCHEMA_MATCH_STRUCT_PATH
 * or UASSET_SCHEMA_MATCH_STRUCT_GUID. Original stored identities remain in the
 * report and are never rewritten. struct_map must be NULL only when
 * struct_map_count is zero; invalid entries return UASSET_ERROR_INVALID_ARGUMENT.
 * Ownership, ArrayDim fail-closed behavior and error behavior match
 * uasset_package_match_schema_properties.
 */
UASSET_API uasset_status uasset_package_match_schema_properties_with_struct_map(
    const uasset_package* package, const uasset_schema_list* schema, const uasset_tagged_stream_range* stream,
    const uasset_schema_match_struct_map_entry* struct_map, uint32_t struct_map_count,
    uasset_schema_match_report** out_report, uasset_error* error);

/** Returns the number of matched/reported non-terminating tags. */
UASSET_API uint32_t uasset_schema_match_report_tag_count(const uasset_schema_match_report* report);

/** Copies one tag match record. out is unchanged on error. */
UASSET_API uasset_status uasset_schema_match_report_get_tag(const uasset_schema_match_report* report,
                                                uint32_t ordinal, uasset_schema_match_tag_info* out,
                                                uasset_error* error);

/**
 * Copies the original stored struct path text for one reported tag.
 *
 * The text is the rendered modern struct type-tree path (for example
 * "OldStruct(MyGame)") or the legacy StructName. It is preserved verbatim
 * even when a caller mapping matched the tag; mapping text never replaces it.
 * Returns UNSUPPORTED_OPERATION when the tag has no stored struct path and
 * INVALID_ARGUMENT for an invalid report, ordinal or output. Output is
 * unchanged on error; release success with uasset_string_release.
 */
UASSET_API uasset_status uasset_schema_match_report_get_tag_struct_path(const uasset_schema_match_report* report,
                                                            uint32_t ordinal, uasset_string* out,
                                                            uasset_error* error);

/**
 * Copies the original stored modern struct type-tree GUID child FName text.
 *
 * Returns UNSUPPORTED_OPERATION when the tag has no modern GUID child and
 * INVALID_ARGUMENT for an invalid report, ordinal or output. Output is
 * unchanged on error; release success with uasset_string_release.
 */
UASSET_API uasset_status uasset_schema_match_report_get_tag_struct_guid_name(
    const uasset_schema_match_report* report, uint32_t ordinal, uasset_string* out, uasset_error* error);

/** Returns the number of top-level schema fields not present in the stream. */
UASSET_API uint32_t uasset_schema_match_report_omitted_count(const uasset_schema_match_report* report);

/** Copies one omitted schema property record. out is unchanged on error. */
UASSET_API uasset_status uasset_schema_match_report_get_omitted(const uasset_schema_match_report* report,
                                                    uint32_t ordinal,
                                                    uasset_schema_match_omitted_info* out,
                                                    uasset_error* error);

/** Releases a match report. NULL is accepted. */
UASSET_API void uasset_schema_match_report_release(uasset_schema_match_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_SCHEMA_SCHEMA_MATCH_H */
