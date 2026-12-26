#ifndef LIBUASSET_ADVANCED_PROPERTY_STRUCT_DECODE_H
#define LIBUASSET_ADVANCED_PROPERTY_STRUCT_DECODE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/value_convert.h>
#include <libuasset/advanced/schema/schema.h>

typedef struct uasset_native_object uasset_native_object;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Caller-supplied schema field for untagged binary (STRUCT_Immutable) decoding.
 *
 * Fields are listed in property-link order. array_dim is the static array
 * dimension (>= 1); dimensions greater than one expand into consecutive
 * decoded field nodes in schema order with has_array_index/array_index set.
 * Field names must be non-empty UTF-8 strings within the library's type-name
 * bound. struct_size may be zero or at least sizeof(uasset_struct_field_desc).
 *
 * When type describes a StructProperty and nested_field_count is nonzero,
 * nested_fields supplies that nested immutable struct's own field list (also
 * untagged, in property-link order); it is decoded recursively instead of
 * guessing a tagged/native representation. nested_fields must be NULL when
 * nested_field_count is zero and is rejected for non-StructProperty types.
 */
typedef struct uasset_struct_field_desc {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Static array dimension; must be at least one. */
    uint32_t array_dim;
    /** Non-null UTF-8 field name. */
    const char* field_name;
    /** Non-null field type descriptor, including recursive type children. */
    const uasset_value_type_desc* type;
    /** Nested immutable struct field list, or NULL when nested_field_count is zero. */
    const struct uasset_struct_field_desc* nested_fields;
    /** Number of entries in nested_fields. */
    uint32_t nested_field_count;
    /** Reserved padding; zero. */
    uint32_t reserved;
} uasset_struct_field_desc;

/**
 * One direct field value for untagged binary (STRUCT_Immutable) encoding.
 *
 * Values are listed in property-link order, matching the expanded schema
 * fields (static array dimensions repeat the next value per element, and
 * nested immutable structs consume their direct values in property-link order).
 * data is borrowed for the duration of the encode call only and must be
 * non-NULL when size is nonzero.
 *
 * Byte-order convention: data holds raw package-order bytes, exactly as they
 * appear inside a serialized package property value, and the encoder copies
 * them verbatim. No host-order interpretation is applied. Numeric leaves are
 * multi-byte integers/floats in the package byte order, and NameProperty is an
 * eight-byte (int32 index, int32 number) FName in the package byte order.
 * BoolProperty is a single 0/1 byte; string leaves are text bytes independent
 * of byte order.
 */
typedef struct uasset_struct_field_value {
    /** Size of this structure in bytes, or zero. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Direct value bytes. */
    const uint8_t* data;
    /** Byte length of data. */
    size_t size;
} uasset_struct_field_value;

/**
 * Encode an untagged binary (STRUCT_Immutable) StructProperty value region
 * from caller-supplied schema fields and ordered direct field values.
 *
 * The output is the exact concatenation of direct field encodings in
 * property-link order with static array dimensions expanded; no tags, field
 * names or terminator are written. Byte order follows the package, and each
 * uasset_struct_field_value carries raw package-order bytes copied verbatim.
 * Supported direct leaf encoders are bare BoolProperty (one 0/1 byte),
 * NameProperty (eight-byte FName in package byte order, index checked against
 * the package name table), StrProperty (UTF-8/ANSI FString), Utf8/AnsiStrProperty
 * (compact strings), numeric leaves whose descriptor matches the type tree,
 * and recursively nested immutable StructProperty fields supplied via
 * nested_fields. Other types (native structs, containers, Text, references)
 * return SCHEMA_UNRESOLVED without guessing. Value counts must match the
 * expanded schema count; expansion is computed bottom-up and rejected against
 * the node budget before any value is emitted, so deeply nested array_dim
 * values fail immediately; string and depth limits are enforced.
 *
 * On success out_data/out_size receive an allocated byte buffer and length
 * (release with uasset_buffer_release). On failure both outputs are unchanged.
 * error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_immutable_struct_value(const uasset_package* package,
                                                          const uasset_struct_field_desc* fields,
                                                          uint32_t field_count,
                                                          const uasset_struct_field_value* values,
                                                          uint32_t value_count, uint8_t** out_data,
                                                          size_t* out_size, uasset_error* error);

/**
 * Encode an untagged binary (STRUCT_Immutable) value region from a decoded
 * schema-list property tree, using the same value ordering and encoder rules
 * as uasset_package_encode_immutable_struct_value.
 */
UASSET_API uasset_status uasset_package_encode_immutable_struct_value_from_schema(
    const uasset_package* package, const uasset_schema_list* schema, uint32_t struct_node_index,
    const uasset_struct_field_value* values, uint32_t value_count, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Decode an untagged binary (STRUCT_Immutable) StructProperty value using a
 * caller-supplied field schema in property-link order.
 *
 * The stored tag must be a StructProperty. Its value region is interpreted as
 * the exact concatenation of direct field value encodings in schema order (no
 * nested property tags, field names or None terminator); static array
 * dimensions expand in order. Every known value must consume its exact bytes:
 * trailing bytes after the schema fields are rejected as MALFORMED_PROPERTY.
 * Nested values reuse the same property-value codecs, including bare 1-byte
 * Bool, containers with recursive type children, and native core structs.
 * Unknown/unsupported field types return SCHEMA_UNRESOLVED without guessing.
 *
 * The snapshot owns the decoded tree and exact original wire bytes; the root
 * is UASSET_VALUE_STRUCT with flag UASSET_VALUE_FLAG_BINARY_OR_NATIVE and preserves tag
 * metadata. Conversion is not applied. On failure out_value is unchanged.
 * Release success with uasset_property_value_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_decode_immutable_struct_value(
    const uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    const uasset_struct_field_desc* fields, uint32_t field_count, uasset_property_value** out_value,
    uasset_error* error);

/**
 * Decode an untagged binary (STRUCT_Immutable) StructProperty value using a
 * decoded schema-list field tree from `uasset_package_decode_schema_list` /
 * schema-registry output.
 *
 * struct_node_index must identify the schema list's ROOT node (typically 0).
 * Top-level PROPERTY fields are converted to ordered immutable field
 * descriptors: leaf types map by uasset_schema_property_kind, container children by
 * INNER/KEY/VALUE roles, Byte/Enum/Struct references by their package object
 * reference path, and static array dimensions by ArrayDim. Metadata siblings
 * are ignored. Custom nested struct field lists are not embedded in a single
 * schema list; fields that resolve to a native core struct use the normal
 * native layout, while tagged custom structs use the tagged-stream decoder.
 * Unresolvable type kinds or reference paths return SCHEMA_UNRESOLVED rather
 * than guessing. All other ownership, exact-consumption and error invariants
 * match uasset_package_decode_immutable_struct_value.
 */
UASSET_API uasset_status uasset_package_decode_immutable_struct_value_from_schema(
    const uasset_package* package, const uasset_schema_list* schema, uint32_t struct_node_index,
    const uasset_tagged_stream_range* range, uint32_t property_ordinal, uasset_property_value** out_value,
    uasset_error* error);

/**
 * Decode an untagged binary (STRUCT_Immutable) StructProperty value using the
 * schema property list exposed by a decoded native UScriptStruct snapshot.
 *
 * schema_object must be a native object snapshot with kind
 * UASSET_NATIVE_OBJECT_STRUCT and a decoded schema list; its ROOT node is used as
 * the schema descriptor. The instance value is decoded from range at
 * property_ordinal with the same exact-consumption and ownership rules as
 * uasset_package_decode_immutable_struct_value_from_schema. This API keeps a
 * UStruct schema descriptor distinct from a struct instance value and does
 * not reinterpret legacy pre-FProperties UStruct layouts.
 */
UASSET_API uasset_status uasset_package_decode_immutable_struct_value_from_native_schema(
    const uasset_package* package, const uasset_native_object* schema_object,
    const uasset_tagged_stream_range* range, uint32_t property_ordinal, uasset_property_value** out_value,
    uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_STRUCT_DECODE_H */
