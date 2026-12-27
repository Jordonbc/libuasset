// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_VALUE_CONVERT_H
#define LIBUASSET_ADVANCED_PROPERTY_VALUE_CONVERT_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/values.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Caller-supplied destination property type descriptor for load-time conversion.
 *
 * Initialize with zeroes and fill type_name with a UTF-8 property type name
 * (for example "Int64Property", "StrProperty" or "StructProperty"). For
 * container, enum and struct types, children is a contiguous array of
 * child_count descriptors in serialized type-tree order (for example
 * ArrayProperty -> IntProperty, or StructProperty -> Vector -> /Script/CoreUObject).
 * The pointer graph must remain valid for the duration of the call; the library
 * copies it and bounds depth/node counts. struct_size may be zero or at least
 * sizeof(uasset_value_type_desc). legacy may be nonzero to request legacy type-tree
 * conversion rules (no modern children are implied by the library).
 */
typedef struct uasset_value_type_desc {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Non-null UTF-8 property type name. */
    const char* type_name;
    /** Number of child descriptors in children. */
    uint32_t child_count;
    /** Child descriptors in serialized type-tree order; may be NULL when zero. */
    const struct uasset_value_type_desc* children;
    /** Nonzero for legacy type-tree conversion semantics. */
    uint8_t legacy;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_value_type_desc;

/**
 * Structured details for one non-fatal property-value decode or conversion
 * diagnostic. Mirrors the package diagnostic taxonomy: category, severity,
 * section, offset/presence, path, limit, no-output flag and message.
 */
typedef struct uasset_conversion_diagnostic_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Diagnostic severity. */
    uasset_severity severity;
    /** Nonzero when offset is meaningful. */
    uint8_t has_offset;
    /** Nonzero when the finding guarantees no output/partial modification. */
    uint8_t no_output;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Byte offset within the export/stream when has_offset is nonzero. */
    uint64_t offset;
    /** Machine-readable category name. */
    char category[64];
    /** Logical section name when known. */
    char section[64];
    /** Object/property/section path when known. */
    char path[256];
    /** Offending value or limit description when known. */
    char limit[128];
} uasset_conversion_diagnostic_info;

/**
 * Copies structured metadata and message for one diagnostic recorded on a
 * decoded/converted property value snapshot.
 *
 * Indexes the same diagnostic list as uasset_property_value_diagnostic_count and
 * uasset_property_value_get_diagnostic. Numeric lossy/non-round-tripping warnings
 * are exposed with their category, "property-convert" section and node offset;
 * struct/string conversions only report diagnostics actually recorded by the
 * selected conversion path (no warning policy is synthesized). out_info and
 * out_message remain unchanged on failure; release out_message with
 * uasset_string_release. error may be NULL.
 */
UASSET_API uasset_status uasset_property_value_get_conversion_diagnostic(
    const uasset_property_value* value, uint32_t index, uasset_conversion_diagnostic_info* out_info,
    uasset_string* out_message, uasset_error* error);

/**
 * Decode one tagged property value and convert it to a caller-supplied
 * destination property type using documented load-time compatibility rules.
 *
 * Supported read-side conversions cover arithmetic scalar width/sign/precision
 * changes (with warning diagnostics for lossy or non-round-tripping values),
 * string/name forms across StrProperty, Utf8StrProperty, AnsiStrProperty,
 * NameProperty and FText sources, recursive same-shape container element
 * conversion, and explicit core struct float-variant widening (for example
 * Vector3f -> Vector; NaN is refused). Enum/byte-backed membership mapping and
 * untagged schema-driven struct fields require a resolved enum/struct schema
 * and are rejected with SCHEMA_UNRESOLVED rather than guessed. Callers may
 * supply uasset_value_decode_options with an enum_resolver to enable enum-backed
 * byte or EnumProperty to numeric conversion and numeric to enum conversion
 * with schema width/signedness validation and fallback diagnostics. Legacy
 * EnumProperty descriptors resolve underlying storage only from the supplied
 * enum schema (the legacy tag carries no underlying type); without a matching
 * schema legacy conversion fails closed with SCHEMA_UNRESOLVED. Numeric-to-enum
 * conversion attaches the resolved numeric value and UASSET_VALUE_FLAG_ENUM_RESOLVED
 * but leaves name_ref and name_text empty because no stored FName exists.
 *
 * The snapshot preserves the exact original wire bytes (uasset_property_value_get_wire)
 * while node kinds/values reflect the destination type; converted nodes carry
 * UASSET_VALUE_FLAG_CONVERTED. Non-fatal warnings are available through
 * uasset_property_value_diagnostic_count/get_diagnostic. The output pointer is
 * unchanged on failure; release success with uasset_property_value_release.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_property_value_as(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, const uasset_value_type_desc* destination_type,
    uasset_property_value** out_value, uasset_error* error);

/**
 * Decode and convert one tagged property value with optional enum schemas.
 *
 * Behaves like uasset_package_decode_property_value_as and forwards options to
 * enum name resolution during decoding and enum-backed numeric conversions.
 * options may be NULL, matching the base function behavior. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_property_value_as_with_options(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, const uasset_value_type_desc* destination_type,
    const uasset_value_decode_options* options, uasset_property_value** out_value,
    uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_VALUE_CONVERT_H */
