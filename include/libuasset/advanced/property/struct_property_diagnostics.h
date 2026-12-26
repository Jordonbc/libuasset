#ifndef LIBUASSET_ADVANCED_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS_H
#define LIBUASSET_ADVANCED_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS_H

#include <libuasset/advanced/property/struct_serialization.h>
#include <libuasset/advanced/schema/schema_match.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned read-side diagnostics for one property tag in a tagged stream. */
typedef struct uasset_struct_property_report uasset_struct_property_report;

/** Root-tag distinction for a property analyzed as a possible struct value. */
typedef enum uasset_struct_property_kind {
    /** Root type is neither StructProperty nor a class-property tag. */
    UASSET_STRUCT_PROPERTY_KIND_OTHER = 0,
    /** Root type is StructProperty; the value region is an instance value. */
    UASSET_STRUCT_PROPERTY_KIND_STRUCT = 1,
    /** Root type is ClassProperty or SoftClassProperty; this is not a struct value. */
    UASSET_STRUCT_PROPERTY_KIND_CLASS_PROPERTY = 2
} uasset_struct_property_kind;

/**
 * Read-side resolution or fallback selected for one property tag.
 *
 * These values describe the feasible documented behavior for the stored tag;
 * they do not imply that an arbitrary custom conversion layout is known.
 */
typedef enum uasset_struct_property_resolution {
    /** Stored struct identity directly matches the caller-supplied expected path. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_MATCHED = 0,
    /** Stored identity matched through one explicit caller path/GUID mapping. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_REDIRECTED = 1,
    /** Documented load-time conversion from the stored struct to the destination succeeded. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_SUPPORTED_CONVERSION = 2,
    /** Stored and destination core struct names are compatible without component changes. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_COMPATIBLE_ALIAS = 3,
    /** Custom mismatch requires a destination schema and conversion rules. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_CUSTOM_SCHEMA_REQUIRED = 4,
    /** A conversion attempt was refused, for example narrowing a wide core variant. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_CONVERSION_UNSUPPORTED = 5,
    /** Unknown ordinary tagged struct: skip the value region by tag Size and preserve bytes. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_TAGGED_SKIP_BY_SIZE = 6,
    /** Unknown binary/native struct: do not guess; preserve the exact raw bytes. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_BINARY_PRESERVE_RAW = 7,
    /** Recognized native stock struct serializer selected by the stored tag. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_KNOWN_NATIVE = 8,
    /** Recognized tagged-only stock struct selected by the stored tag. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_KNOWN_TAGGED = 9,
    /** Non-struct class-property tag was not treated as a struct value. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_NON_STRUCT_CLASS_PROPERTY = 10,
    /** Other non-struct property tag was not treated as a struct value. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_NON_STRUCT_PROPERTY = 11,
    /** Stored StructProperty region is malformed or lacks the required value bytes. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_MALFORMED = 12,
    /** Tag records skipped serialization and carries no value bytes. */
    UASSET_STRUCT_PROPERTY_RESOLUTION_SKIPPED_SERIALIZE = 13
} uasset_struct_property_resolution;

/** Diagnostic flags describing preservation, conversion and schema boundaries. */
typedef enum uasset_struct_property_flag {
    /** Exact raw value bytes were copied into the report when a region exists. */
    UASSET_STRUCT_PROPERTY_FLAG_RAW_VALUE_PRESERVED = 1U << 0,
    /** Stored type-tree/tag identity metadata remains available in the report. */
    UASSET_STRUCT_PROPERTY_FLAG_TAG_METADATA_PRESERVED = 1U << 1,
    /** Value bytes are skipped using the tag Size rather than field widths. */
    UASSET_STRUCT_PROPERTY_FLAG_SKIP_BY_TAG_SIZE = 1U << 2,
    /** A documented conversion attempt was performed by the read-side decoder. */
    UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_ATTEMPTED = 1U << 3,
    /** The documented read-side conversion succeeded. */
    UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_SUPPORTED = 1U << 4,
    /** The documented read-side conversion was refused. */
    UASSET_STRUCT_PROPERTY_FLAG_CONVERSION_REFUSED = 1U << 5,
    /** A resolved destination schema or conversion rule is required. */
    UASSET_STRUCT_PROPERTY_FLAG_SCHEMA_REQUIRED = 1U << 6,
    /** StructProperty value region is an instance value, not a UStruct export payload. */
    UASSET_STRUCT_PROPERTY_FLAG_INSTANCE_VALUE = 1U << 7,
    /** Class-property and struct-value frames were explicitly distinguished. */
    UASSET_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED = 1U << 8,
    /** Package core version predates the FProperties schema-list layout. */
    UASSET_STRUCT_PROPERTY_FLAG_LEGACY_PRE_FPROPERTIES_SCHEMA = 1U << 9,
    /** Stored modern tag carries the binary/native serializer flag. */
    UASSET_STRUCT_PROPERTY_FLAG_BINARY_OR_NATIVE = 1U << 10,
    /** Stored tag records skipped serialization. */
    UASSET_STRUCT_PROPERTY_FLAG_SKIPPED_SERIALIZE = 1U << 11,
    /** Stored tag uses modern complete type-name framing. */
    UASSET_STRUCT_PROPERTY_FLAG_MODERN_TAG = 1U << 12,
    /** Stored identity matched the expected path directly. */
    UASSET_STRUCT_PROPERTY_FLAG_DIRECT_IDENTITY_MATCH = 1U << 13,
    /** Stored identity was redirected through an explicit mapping. */
    UASSET_STRUCT_PROPERTY_FLAG_REDIRECTED_BY_MAP = 1U << 14,
    /** Original stored path/GUID identity is retained rather than rewritten. */
    UASSET_STRUCT_PROPERTY_FLAG_ORIGINAL_IDENTITY_PRESERVED = 1U << 15
} uasset_struct_property_flag;

/** Summary of one analyzed property tag and its selected read-side behavior. */
typedef struct uasset_struct_property_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_struct_property_kind value. */
    uint32_t kind;
    /** uasset_struct_property_resolution value. */
    uint32_t resolution;
    /** uasset_struct_serialization_mode value for StructProperty tags, otherwise UNKNOWN. */
    uint32_t serialization_mode;
    /** uasset_struct_property_flag bitmask. */
    uint32_t flags;
    /** Mapping flags from the explicit struct map (UASSET_SCHEMA_MATCH_STRUCT_PATH/GUID). */
    uint32_t mapping_flags;
    /** uasset_status observed from the conversion attempt, or UASSET_OK when not attempted. */
    uint32_t conversion_status;
    /** Export payload offset of the property tag. */
    uint64_t tag_offset;
    /** Serialized property tag byte count. */
    uint64_t tag_size;
    /** Export payload offset of the value region when has_value_bytes is nonzero. */
    uint64_t value_offset;
    /** Exact stored value-region byte count when has_value_bytes is nonzero. */
    uint64_t value_size;
    /** Stored Size field, even when the tag skipped serialization. */
    int32_t declared_size;
    /** Stored ArrayIndex, or zero when has_array_index is zero. */
    int32_t array_index;
    /** Stored property name reference. */
    uasset_name_ref property_name;
    /** Stored root property type reference. */
    uasset_name_ref root_type;
    /** Stored struct path leaf name reference when has_stored_struct_name is nonzero. */
    uasset_name_ref stored_struct_name;
    /** Stored modern struct type-tree GUID child reference when present. */
    uasset_name_ref stored_guid_name;
    /** Stored legacy StructGuid bytes in native A, B, C, D word order. */
    uint8_t stored_legacy_guid[16];
    /** Nonzero when stored_struct_name is meaningful. */
    uint8_t has_stored_struct_name;
    /** Nonzero when stored_guid_name is meaningful. */
    uint8_t has_stored_guid_name;
    /** Nonzero when stored_legacy_guid holds a legacy tag StructGuid. */
    uint8_t has_stored_legacy_guid;
    /** Nonzero when array_index is meaningful. */
    uint8_t has_array_index;
    /** Nonzero when the tag carries a value region. */
    uint8_t has_value_bytes;
    /** Nonzero when the stored tag uses modern complete type-name framing. */
    uint8_t modern;
    /** Nonzero when the modern binary/native serializer flag is set. */
    uint8_t binary_or_native_serialize;
    /** Nonzero when the stored tag records skipped serialization. */
    uint8_t skipped_serialize;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_struct_property_info;

/**
 * Analyzes one property tag for documented struct matching, redirect, conversion
 * and unknown-value fallback without modifying the package or payload.
 *
 * The tagged stream range is parsed with the package's stored version/endian
 * rules. For StructProperty tags the stored path/GUID identity is retained and
 * compared with expected_struct_path when non-NULL; explicit mappings are
 * honored with the same selector semantics as schema matching. A direct match
 * selects MATCHED, an explicit mapping selects REDIRECTED, and a mismatch is
 * probed only through the existing documented load-time converter. Arbitrary
 * custom layouts are never guessed: unsupported mismatches report schema or
 * conversion requirements. Unknown ordinary tagged structs report skip-by-Size
 * preservation; unknown binary/native structs preserve raw bytes.
 *
 * The report owns a copy of the exact stored value bytes when present. Offsets
 * in uasset_struct_property_info are relative to the export payload, matching
 * uasset_struct_serialization_info. Non-StructProperty tags, including ClassProperty
 * and SoftClassProperty, are reported as non-struct frames rather than being
 * reinterpreted as struct instances. Package core versions before FProperties
 * are surfaced as a schema-layout diagnostic flag without changing instance
 * value preservation.
 *
 * @param package Non-NULL package handle.
 * @param range Caller-verified tagged stream range in one export.
 * @param property_ordinal Zero-based property ordinal in the parsed stream.
 * @param expected_struct_path Optional expected structure object path or short name.
 * @param struct_map Optional explicit struct map entries; NULL when count is zero.
 * @param struct_map_count Number of explicit mapping entries.
 * @param caller_declares_immutable_schema Nonzero when a resolved immutable schema is available.
 * @param out_report Non-NULL report output; unchanged on failure.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument, parse or internal error.
 */
UASSET_API uasset_status uasset_package_analyze_struct_property(
    const uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    const char* expected_struct_path, const uasset_schema_match_struct_map_entry* struct_map,
    uint32_t struct_map_count, uint8_t caller_declares_immutable_schema,
    uasset_struct_property_report** out_report, uasset_error* error);

/** Copies the analyzed report summary. out is unchanged on error. */
UASSET_API uasset_status uasset_struct_property_report_get_info(const uasset_struct_property_report* report,
                                                    uasset_struct_property_info* out, uasset_error* error);

/**
 * Copies the original stored struct path text (modern rendered path or legacy
 * StructName). Returns UNSUPPORTED_OPERATION when the property has no stored
 * struct path. Output is unchanged on error; release with uasset_string_release.
 */
UASSET_API uasset_status uasset_struct_property_report_get_stored_path(const uasset_struct_property_report* report,
                                                           uasset_string* out, uasset_error* error);

/**
 * Copies the original stored modern struct GUID child FName text. Returns
 * UNSUPPORTED_OPERATION when absent. Release output with uasset_string_release.
 */
UASSET_API uasset_status uasset_struct_property_report_get_stored_guid_name(
    const uasset_struct_property_report* report, uasset_string* out, uasset_error* error);

/** Copies a brief technical explanation of the selected resolution. */
UASSET_API uasset_status uasset_struct_property_report_get_reason(const uasset_struct_property_report* report,
                                                      uasset_string* out, uasset_error* error);

/**
 * Borrows the exact stored value bytes copied into the report.
 *
 * The pointer is valid until the report is released. When the tag has no value
 * bytes, *out_size is zero and *out_data is NULL. Outputs are unchanged on
 * invalid arguments. error may be NULL.
 */
UASSET_API uasset_status uasset_struct_property_report_get_raw_value(const uasset_struct_property_report* report,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error);

/** Releases a report. NULL is accepted. */
UASSET_API void uasset_struct_property_report_release(uasset_struct_property_report* report);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS_H */
