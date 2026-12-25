#ifndef LIBUASSET_ADVANCED_PROPERTY_PROPERTY_DELTA_H
#define LIBUASSET_ADVANCED_PROPERTY_PROPERTY_DELTA_H

#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/libuasset.h>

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
    LU_PROPERTY_DELTA_UNRESOLVED = 1U << 6,
    /** Field is omitted from tag matching/value resolution by active save-context eligibility
       rules. */
    LU_PROPERTY_DELTA_FILTERED = 1U << 7,
    /** A tag matching a filtered field was present and was not bound to it. */
    LU_PROPERTY_DELTA_FILTERED_TAG_PRESENT = 1U << 16,
    /** Caller classification marks the property transient. */
    LU_PROPERTY_DELTA_CLASSIFIED_TRANSIENT = 1U << 8,
    /** Caller classification marks the property duplicate-transient. */
    LU_PROPERTY_DELTA_CLASSIFIED_DUPLICATE_TRANSIENT = 1U << 9,
    /** Caller classification marks the property non-PIE duplicate-transient. */
    LU_PROPERTY_DELTA_CLASSIFIED_NON_PIE_DUPLICATE_TRANSIENT = 1U << 10,
    /** Caller classification marks the property deprecated. */
    LU_PROPERTY_DELTA_CLASSIFIED_DEPRECATED = 1U << 11,
    /** Caller classification marks the property non-transactional. */
    LU_PROPERTY_DELTA_CLASSIFIED_NON_TRANSACTIONAL = 1U << 12,
    /** Caller classification marks the property development-asset. */
    LU_PROPERTY_DELTA_CLASSIFIED_DEVELOPMENT_ASSET = 1U << 13,
    /** Caller classification marks the property skip-serialization. */
    LU_PROPERTY_DELTA_CLASSIFIED_SKIP_SERIALIZATION = 1U << 14,
    /** Caller classification marks the property editor-only. */
    LU_PROPERTY_DELTA_CLASSIFIED_EDITOR_ONLY = 1U << 15
} lu_property_delta_result_flag;

/**
 * Caller-supplied save-context flags controlling eligibility filtering.
 *
 * Filtering is opt-in through LU_PROPERTY_DELTA_SAVE_CONTEXT_FILTER so callers
 * that leave appended fields zero retain value-only resolution. Filtered
 * fields are excluded from serialized tag matching; a matching tag that names
 * a filtered field is reported by LU_PROPERTY_DELTA_FILTERED_TAG_PRESENT and
 * is never bound as PRESENT.
 * Transient properties are omitted from persistent delta saves unless
 * SERIALIZING_DEFAULTS is set. Duplicate-transient properties are omitted only
 * in a DUPLICATE_ARCHIVE context; non-PIE duplicate-transient properties are
 * additionally retained when DUPLICATE_FOR_PIE is set. Editor-only properties
 * are omitted when EDITOR_ONLY_FILTERING is active. The exact archive/port
 * flag rules for deprecated, non-transactional, development-asset and
 * skip-serialization properties are not enumerated by the specifications, so
 * those categories are classified and counted but never filtered here.
 */
typedef enum lu_property_delta_save_context_flag {
    /** Apply the spec-supported eligibility filtering rules. */
    LU_PROPERTY_DELTA_SAVE_CONTEXT_FILTER = 1U << 0,
    /** The stream was produced in a duplication archive context. */
    LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_ARCHIVE = 1U << 1,
    /** The duplication context is for PIE (requires DUPLICATE_ARCHIVE). */
    LU_PROPERTY_DELTA_SAVE_CONTEXT_DUPLICATE_FOR_PIE = 1U << 2,
    /** Editor-only property filtering is active. */
    LU_PROPERTY_DELTA_SAVE_CONTEXT_EDITOR_ONLY_FILTERING = 1U << 3,
    /** Defaults or archetypes are being serialized (keeps transient fields). */
    LU_PROPERTY_DELTA_SAVE_CONTEXT_SERIALIZING_DEFAULTS = 1U << 4
} lu_property_delta_save_context_flag;

/**
 * Caller-supplied property eligibility classification bits.
 *
 * The specifications name these property categories but do not enumerate the
 * numeric CPF_* PropertyFlags bits, so callers provide classification either
 * directly per field or through lu_property_delta_flag_policy masks resolved
 * against decoded schema PropertyFlags.
 */
typedef enum lu_property_delta_save_property_flag {
    /** Property is marked transient. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_TRANSIENT = 1U << 0,
    /** Property is marked duplicate-transient. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_DUPLICATE_TRANSIENT = 1U << 1,
    /** Property is marked non-PIE duplicate-transient. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_PIE_DUPLICATE_TRANSIENT = 1U << 2,
    /** Property is marked deprecated. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_DEPRECATED = 1U << 3,
    /** Property is marked non-transactional. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_NON_TRANSACTIONAL = 1U << 4,
    /** Property is marked development-asset. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_DEVELOPMENT_ASSET = 1U << 5,
    /** Property is marked skip-serialization. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_SKIP_SERIALIZATION = 1U << 6,
    /** Property is marked editor-only. */
    LU_PROPERTY_DELTA_SAVE_PROPERTY_EDITOR_ONLY = 1U << 7
} lu_property_delta_save_property_flag;

/**
 * Caller-supplied raw PropertyFlags classification masks.
 *
 * Because the numeric CPF_* bit assignments are not specified in this
 * clean-room format specification, the caller supplies the mask for each
 * category it knows from its own schema data. Masks apply only to fields that
 * resolve their flags from a schema node; overlapping masks set multiple
 * classification bits. No mask is guessed by the library.
 */
typedef struct lu_property_delta_flag_policy {
    /** Must be sizeof(lu_property_delta_flag_policy). */
    uint32_t struct_size;
    /** Reserved; must be zero. */
    uint32_t reserved0;
    /** Raw PropertyFlags bits classifying transient properties. */
    uint64_t transient_mask;
    /** Raw PropertyFlags bits classifying duplicate-transient properties. */
    uint64_t duplicate_transient_mask;
    /** Raw PropertyFlags bits classifying non-PIE duplicate-transient properties. */
    uint64_t non_pie_duplicate_transient_mask;
    /** Raw PropertyFlags bits classifying deprecated properties. */
    uint64_t deprecated_mask;
    /** Raw PropertyFlags bits classifying non-transactional properties. */
    uint64_t non_transactional_mask;
    /** Raw PropertyFlags bits classifying development-asset properties. */
    uint64_t development_asset_mask;
    /** Raw PropertyFlags bits classifying skip-serialization properties. */
    uint64_t skip_serialization_mask;
    /** Raw PropertyFlags bits classifying editor-only properties. */
    uint64_t editor_only_mask;
} lu_property_delta_flag_policy;

/**
 * Structured save-context classification and filtering counters.
 *
 * Supplementary to lu_property_delta_summary so existing summary layout and
 * values stay unchanged. Each category count includes every field carrying
 * that classification bit; classified_count counts fields with any
 * classification bit, and filtered_count counts fields actually omitted by
 * the active save-context rules.
 */
typedef struct lu_property_delta_filter_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Save-context flags observed in the request. */
    uint32_t save_context_flags;
    /** Fields carrying at least one property classification bit. */
    uint32_t classified_count;
    /** Fields actually omitted by active save-context eligibility rules. */
    uint32_t filtered_count;
    /** Filtered fields that also had a matching serialized tag (tag not bound). */
    uint32_t filtered_tag_present_count;
    /** Fields classified transient. */
    uint32_t transient_count;
    /** Fields classified duplicate-transient. */
    uint32_t duplicate_transient_count;
    /** Fields classified non-PIE duplicate-transient. */
    uint32_t non_pie_duplicate_transient_count;
    /** Fields classified deprecated. */
    uint32_t deprecated_count;
    /** Fields classified non-transactional. */
    uint32_t non_transactional_count;
    /** Fields classified development-asset. */
    uint32_t development_asset_count;
    /** Fields classified skip-serialization. */
    uint32_t skip_serialization_count;
    /** Fields classified editor-only. */
    uint32_t editor_only_count;
} lu_property_delta_filter_summary;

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
    /** Optional property classification bits (lu_property_delta_save_property_flag). */
    uint32_t save_property_flags;
    /** Reserved; must be zero. */
    uint32_t reserved0;
} lu_property_delta_field;

/** Caller-supplied logical field set context (schema is passed separately). */
typedef struct lu_property_delta_context {
    /** Must be sizeof(lu_property_delta_context). */
    uint32_t struct_size;
    /** Number of field records. */
    uint32_t field_count;
    /** Contiguous field records; NULL only when field_count is zero. */
    const lu_property_delta_field* fields;
    /** Optional save-context flags (lu_property_delta_save_context_flag). */
    uint32_t save_context_flags;
    /** Reserved; must be zero. */
    uint32_t reserved0;
    /** Optional raw PropertyFlags classification policy; may be NULL. */
    const lu_property_delta_flag_policy* flag_policy;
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
 * A SkippedSerialize tag without a usable caller-supplied default is rejected
 * with LU_ERROR_SCHEMA_UNRESOLVED because its logical value cannot be
 * reconstructed from the stream alone. Optional save-context flags and
 * property classifications report filtered/classified fields through result
 * flags and lu_property_delta_result_get_filter_summary; filtered fields are
 * excluded from tag matching, matching tags are reported as filtered-tag
 * conflicts, and filtered fields without values do not count as unresolved.
 * A tag bound to a schema field must also carry 0 <= ArrayIndex < ArrayDim.
 * The export frame and tagged stream are validated as in property lookup. On
 * failure *out_result is unchanged. Release with
 * lu_property_delta_result_release. error may be NULL.
 */
LU_API lu_status lu_package_resolve_property_delta(const lu_package* package, uint32_t export_index,
                                                   const lu_schema_list* schema,
                                                   const lu_property_delta_context* context,
                                                   lu_property_delta_result** out_result,
                                                   lu_error* error);

/** Copies the result summary. */
LU_API lu_status lu_property_delta_result_get_summary(const lu_property_delta_result* result,
                                                      lu_property_delta_summary* out_summary,
                                                      lu_error* error);

/**
 * Copies save-context classification and filtering counters.
 *
 * Returns zeroed counters with struct_size set when the result was produced
 * without classification inputs. Outputs are unchanged on error; error may be
 * NULL.
 */
LU_API lu_status lu_property_delta_result_get_filter_summary(
    const lu_property_delta_result* result, lu_property_delta_filter_summary* out_summary,
    lu_error* error);

/** Returns the number of logical fields in the result. */
LU_API uint32_t lu_property_delta_result_field_count(const lu_property_delta_result* result);

/** Copies one logical field result by input field ordinal. */
LU_API lu_status lu_property_delta_result_get_field(const lu_property_delta_result* result,
                                                    uint32_t field_index,
                                                    lu_property_delta_field_result* out,
                                                    lu_error* error);

/**
 * Borrows the semantic value snapshot of one field. The borrowed pointer is
 * valid until the delta result is released; NULL means no value was available.
 * The caller must not release the borrowed snapshot.
 */
LU_API lu_status lu_property_delta_result_get_value(const lu_property_delta_result* result,
                                                    uint32_t field_index,
                                                    const lu_property_value** out_value,
                                                    lu_error* error);

/** Releases a delta result and all owned value snapshots. NULL is accepted. */
LU_API void lu_property_delta_result_release(lu_property_delta_result* result);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_PROPERTY_DELTA_H */
