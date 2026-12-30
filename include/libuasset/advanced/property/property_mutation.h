// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PROPERTY_PROPERTY_MUTATION_H
#define LIBUASSET_ADVANCED_PROPERTY_PROPERTY_MUTATION_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/property/values.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Semantic location kind of one property mutation path step. */
typedef enum uasset_property_path_segment_kind {
    /** Tagged property or tagged struct field selected by resolved name/identity. */
    UASSET_PROPERTY_PATH_SEGMENT_FIELD = 0,
    /** Array/Set element position or Map entry position. */
    UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT = 1,
    /** Key of the Map entry selected at the step's entry position. */
    UASSET_PROPERTY_PATH_SEGMENT_MAP_KEY = 2,
    /** Value of the Map entry selected at the step's entry position. */
    UASSET_PROPERTY_PATH_SEGMENT_MAP_VALUE = 3,
    /** Present value of an Optional property; index must be zero. */
    UASSET_PROPERTY_PATH_SEGMENT_OPTIONAL_VALUE = 4
} uasset_property_path_segment_kind;

/**
 * One semantic path step inside a property value tree.
 *
 * Field steps match the resolved UTF-8 semantic field name exactly against
 * field_name, the stored FName number against name_number, and the effective
 * static array index against array_index (an omitted tag ArrayIndex is treated
 * as zero). When has_property_guid is nonzero the target tag must also carry
 * exactly that PropertyGuid; when zero, tag GUID bytes are not restricted.
 * Multiple matching entries are rejected as ambiguous and a missing target is
 * rejected except for insertion of the final field step.
 *
 * Container steps use index as the zero-based container position; array and
 * set positions are logical present elements, map positions are active entry
 * pairs. field_name, name_number, array_index and property_guid are ignored
 * for non-field steps. All pointers are borrowed for the call duration only.
 */
typedef struct uasset_property_path_segment {
    /**
     * Size of this structure in bytes; zero or at least sizeof(uasset_property_path_segment).
     * In a path array, the first record's normalized struct_size (zero means
     * sizeof) defines the stride used to locate every subsequent element; each
     * later element must declare the same normalized struct_size.
     */
    uint32_t struct_size;
    /** uasset_property_path_segment_kind value. */
    uint32_t kind;
    /** NUL-terminated resolved UTF-8 field name for FIELD steps; NULL otherwise. */
    const char* field_name;
    /** Effective static array index matched for FIELD steps. */
    int32_t array_index;
    /** Container/map entry position or optional value index. */
    uint32_t index;
    /** Stored FName number matched for FIELD steps; zero for unsuffixed names. */
    int32_t name_number;
    /** Nonzero when property_guid selects an exact tag PropertyGuid. */
    uint8_t has_property_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** PropertyGuid bytes in native A, B, C, D uint32 word order. */
    uint8_t property_guid[16];
} uasset_property_path_segment;

/** Semantic value kinds accepted by property mutation. */
typedef enum uasset_property_mutation_value_kind {
    /** Boolean for BoolProperty, native booleans and boolean container leaves. */
    UASSET_PROPERTY_MUTATION_VALUE_BOOLEAN = 0,
    /** Signed integer value; the target property type bounds the exact width. */
    UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER = 1,
    /** Unsigned integer value; plain ByteProperty accepts 0..255 only. */
    UASSET_PROPERTY_MUTATION_VALUE_UNSIGNED_INTEGER = 2,
    /** Floating-point value for FloatProperty/DoubleProperty and container leaves. */
    UASSET_PROPERTY_MUTATION_VALUE_FLOATING_POINT = 3,
    /** Standard FString (StrProperty) from UTF-8 text. */
    UASSET_PROPERTY_MUTATION_VALUE_STRING = 4,
    /** UTF-8 compact string (Utf8StrProperty) from UTF-8 text. */
    UASSET_PROPERTY_MUTATION_VALUE_UTF8_STRING = 5,
    /** ANSI compact string (AnsiStrProperty) from text bytes. */
    UASSET_PROPERTY_MUTATION_VALUE_ANSI_STRING = 6,
    /** Existing package FName selected by resolved UTF-8 text (NameProperty). */
    UASSET_PROPERTY_MUTATION_VALUE_NAME = 7,
    /** Enum entry FName selected by text; requires the context enum resolver. */
    UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME = 8,
    /** Object/class/interface/weak reference by canonical path or explicit null. */
    UASSET_PROPERTY_MUTATION_VALUE_REFERENCE = 9,
    /** SoftObject/SoftClass path selected from table entries or explicit null. */
    UASSET_PROPERTY_MUTATION_VALUE_SOFT_REFERENCE = 10,
    /** TextProperty Base history source string; empty text selects None history. */
    UASSET_PROPERTY_MUTATION_VALUE_TEXT = 11,
    /** TextProperty None history. */
    UASSET_PROPERTY_MUTATION_VALUE_TEXT_NONE = 12,
    /** TextProperty StringTableEntry history with table name and key. */
    UASSET_PROPERTY_MUTATION_VALUE_TEXT_STRING_TABLE = 13,
    /** Payload-free bound delegate from "canonical-object-path:function-name". */
    UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_FUNCTION = 14,
    /** Payload-free unbound delegate. */
    UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_UNBOUND = 15,
    /** FieldPathProperty value with dot-separated segment names and optional owner. */
    UASSET_PROPERTY_MUTATION_VALUE_FIELD_PATH = 16,
    /** Exact validated bare value bytes for supported leaf or struct values. */
    UASSET_PROPERTY_MUTATION_VALUE_RAW_BYTES = 17
} uasset_property_mutation_value_kind;

/**
 * Self-contained recursive semantic mutation value.
 *
 * Zero-initialize the structure and set the selected kind and fields. The
 * structure may be nested only through map_key/map_value, which are required
 * independently for a map entry insertion; all other structured or container
 * edits are addressed through the path instead of an inline tree. Pointer and
 * string fields are borrowed for the duration of the mutation call only. The
 * library copies or encodes them before returning and never retains them.
 */
typedef struct uasset_property_mutation_value {
    /**
     * Size of this structure in bytes; zero or at least sizeof(uasset_property_mutation_value).
     * When values are supplied in an array, the first record's normalized
     * struct_size (zero means sizeof) defines the stride for every subsequent
     * element; each later element must declare the same normalized struct_size.
     */
    uint32_t struct_size;
    /** uasset_property_mutation_value_kind value. */
    uint32_t kind;
    /** Boolean payload for BOOLEAN values; must be 0 or 1. */
    uint8_t boolean;
    /** Nonzero when REFERENCE/SOFT_REFERENCE requests a null target. */
    uint8_t reference_is_null;
    /** Nonzero when field_path_owner must replace the stored FieldPath owner. */
    uint8_t field_path_has_owner;
    /** Reserved padding; zero. */
    uint8_t reserved0;
    /** Explicit FieldPath owner package index when field_path_has_owner is set. */
    int32_t field_path_owner;
    /** Signed value for SIGNED_INTEGER values. */
    int64_t signed_integer;
    /** Unsigned value for UNSIGNED_INTEGER values. */
    uint64_t unsigned_integer;
    /** Floating-point value for FLOATING_POINT values. */
    double floating_point;
    /**
     * NUL-terminated UTF-8 text. Used as the value for string, name, enum and
     * text kinds; as the canonical object path for references; as the rendered
     * path for soft references; as "object-path:function" for delegate
     * functions; and as dot-separated segment names for field paths. Required
     * for those kinds except an explicit null reference or null soft reference.
     */
    const char* text;
    /** NUL-terminated existing package FName for TEXT_STRING_TABLE table id. */
    const char* text_table_name;
    /** NUL-terminated UTF-8 FString key for TEXT_STRING_TABLE. */
    const char* text_table_key;
    /** Exact bare value bytes for RAW_BYTES; borrowed for the call only. */
    const uint8_t* bytes;
    /** Byte length of bytes; may be zero with bytes NULL. */
    size_t bytes_size;
    /** Independent map key value required for map insertion. */
    const struct uasset_property_mutation_value* map_key;
    /** Independent map value required for map insertion. */
    const struct uasset_property_mutation_value* map_value;
} uasset_property_mutation_value;

/** Mutation operation applied at the end of the property path. */
typedef enum uasset_property_mutation_operation {
    /** Replace an existing leaf, struct or supported value at the path. */
    UASSET_PROPERTY_MUTATION_REPLACE = 0,
    /** Insert a new tagged field or container element at the addressed location. */
    UASSET_PROPERTY_MUTATION_INSERT = 1,
    /** Remove an existing tagged field, container element or map entry. */
    UASSET_PROPERTY_MUTATION_REMOVE = 2,
    /** Make an OptionalProperty present with the supplied value. */
    UASSET_PROPERTY_MUTATION_OPTIONAL_SET = 3,
    /** Make an OptionalProperty absent. */
    UASSET_PROPERTY_MUTATION_OPTIONAL_UNSET = 4
} uasset_property_mutation_operation;

/**
 * One semantic path-addressed property mutation request.
 *
 * The path must start with a FIELD step selecting the root property by
 * resolved name, FName number, effective array index and optional exact GUID.
 * Nested tagged struct fields, native fixed-layout fields, immutable schema
 * fields, Array/Set/Map/Optional locations and nested containers are addressed
 * by subsequent steps. All pointers are borrowed for the call only.
 */
typedef struct uasset_property_mutation {
    /** Size of this structure in bytes; zero or sizeof(uasset_property_mutation). */
    uint32_t struct_size;
    /** uasset_property_mutation_operation value. */
    uint32_t operation;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /**
     * Contiguous path steps; required with path_count >= 1. Elements advance by
     * the first record's normalized struct_size stride; all steps must declare
     * the same normalized struct_size.
     */
    const uasset_property_path_segment* path;
    /** Number of path steps; must be at least one and within the depth limit. */
    size_t path_count;
    /** Replacement/inserted/optional value; NULL allowed for remove and unset. */
    const uasset_property_mutation_value* value;
    /**
     * Tag descriptor required when inserting an absent tagged property or
     * tagged struct field. Its identity, type generation, flags and optional
     * property GUID must match the target path and stored package versions.
     */
    const uasset_property_tag_desc* insert_tag;
} uasset_property_mutation;

/**
 * Optional caller schema context for one mutation call.
 *
 * The enum resolver receives the resolved enum type path and returns an
 * existing uasset_enum_schema whose member array must stay valid until the
 * mutation call returns. Enum entry mutation requires a matching schema with
 * an exact member, bitfield or None outcome; without a schema it fails with
 * UASSET_ERROR_SCHEMA_UNRESOLVED. The immutable struct schema is only used
 * when immutable_fields is non-NULL; immutable_struct_name must be non-empty
 * and exactly equal the resolved modern struct type-tree type name. Immutable
 * schema edits support ordered field replacement of supported leaf fields
 * (Bool, numeric, Name and FString/compact string) including explicit nested
 * immutable struct field lists, and refuse other operations or types. All
 * pointers are borrowed for the call only.
 */
typedef struct uasset_property_mutation_context {
    /** Size of this structure in bytes; zero or sizeof(uasset_property_mutation_context). */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved0;
    /** Opaque pointer passed unchanged to enum_resolver. */
    void* enum_user_data;
    /** Optional caller enum schema resolver callback. */
    uasset_value_enum_schema_resolver enum_resolver;
    /** Required non-empty struct identity when immutable_fields is non-NULL. */
    const char* immutable_struct_name;
    /**
     * Optional immutable struct field schema in property-link order. Field
     * records advance by the first record's normalized struct_size stride and
     * must all declare the same normalized struct_size.
     */
    const uasset_struct_field_desc* immutable_fields;
    /** Number of entries in immutable_fields; zero when immutable_fields is NULL. */
    uint32_t immutable_field_count;
    /** Reserved padding; zero. */
    uint32_t reserved1;
} uasset_property_mutation_context;

/**
 * Applies one atomic semantic path-addressed mutation to one live package
 * export.
 *
 * The export is resolved through the same authoritative object framing as
 * property snapshots; the current stream is compared with a retained snapshot
 * before publishing. On any failure the package remains byte-identical and no
 * file is written. Same-size edits keep script bounds; variable-length edits
 * require a proved offset-independent ordinary UObject and update the
 * authoritative script end, with the same pending-replacement restriction as
 * other export resizing. Unsupported or opaque tag/struct layouts, skipped or
 * external-object tags, override-mode structural container edits, unknown
 * native struct layouts, lazy reference retargets, unproved raw replacements
 * and ambiguous or absent targets fail closed. Tagged nested fields store
 * values in a tagged stream; native fixed-shape structs accept leaf replacement
 * only; containers reject override-mode structural edits; raw container
 * replacement is refused; raw structured insertion requires a proved tag
 * schema; raw bytes are validated for unknown/opaque nodes, enum membership and
 * lazy references. Optional SET/UNSET require a single root FIELD path to an
 * OptionalProperty. Map insertion requires independent map_key and map_value
 * values and rejects duplicate active keys.
 *
 * Multiple operations can be staged atomically by calling this function with
 * the borrowed package handle from uasset_package_transaction_package; the
 * transaction commit or rollback then publishes or discards all staged edits.
 * Closing or replacing the package handle invalidates no state retained here
 * because no handles are retained beyond the call.
 *
 * @param package Live package handle to mutate; must be non-NULL.
 * @param export_index Zero-based export table index selected for mutation.
 * @param mutation Mutation path, operation, value and optional insert tag.
 * @param context Optional enum resolver and immutable struct schema; NULL
 *        selects no caller schema context.
 * @param error Optional error output; NULL is accepted.
 * @return UASSET_OK on success or a classified failure status.
 */
UASSET_API uasset_status uasset_package_apply_property_mutation(
    uasset_package* package, uint32_t export_index, const uasset_property_mutation* mutation,
    const uasset_property_mutation_context* context, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_PROPERTY_MUTATION_H */
