#ifndef LIBUASSET_VALUE_CONVERT_H
#define LIBUASSET_VALUE_CONVERT_H

#include "libuasset_values.h"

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
 * sizeof(lu_value_type_desc). legacy may be nonzero to request legacy type-tree
 * conversion rules (no modern children are implied by the library).
 */
typedef struct lu_value_type_desc {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Non-null UTF-8 property type name. */
    const char* type_name;
    /** Number of child descriptors in children. */
    uint32_t child_count;
    /** Child descriptors in serialized type-tree order; may be NULL when zero. */
    const struct lu_value_type_desc* children;
    /** Nonzero for legacy type-tree conversion semantics. */
    uint8_t legacy;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_value_type_desc;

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
 * and are rejected with SCHEMA_UNRESOLVED rather than guessed.
 *
 * The snapshot preserves the exact original wire bytes (lu_property_value_get_wire)
 * while node kinds/values reflect the destination type; converted nodes carry
 * LU_VALUE_FLAG_CONVERTED. Non-fatal warnings are available through
 * lu_property_value_diagnostic_count/get_diagnostic. The output pointer is
 * unchanged on failure; release success with lu_property_value_release.
 * error may be NULL.
 */
LU_API lu_status
lu_package_decode_property_value_as(const lu_package* package,
                                    const lu_tagged_stream_range* range,
                                    uint32_t property_ordinal,
                                    const lu_value_type_desc* destination_type,
                                    lu_property_value** out_value, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_VALUE_CONVERT_H */
