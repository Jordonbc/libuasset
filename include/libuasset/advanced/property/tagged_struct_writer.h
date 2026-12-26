#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_STRUCT_WRITER_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_STRUCT_WRITER_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/container_write.h>
#include <libuasset/advanced/property/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum uasset_tagged_struct_field_kind {
    UASSET_TAGGED_STRUCT_FIELD_NUMERIC = 1,
    UASSET_TAGGED_STRUCT_FIELD_BOOL = 2,
    UASSET_TAGGED_STRUCT_FIELD_NAME = 3,
    UASSET_TAGGED_STRUCT_FIELD_STRUCT = 4,
    UASSET_TAGGED_STRUCT_FIELD_CONTAINER = 5,
    /** Plain ByteProperty uint8 value stored in value.boolean (0..255). */
    UASSET_TAGGED_STRUCT_FIELD_BYTE = 6,
    /** EnumProperty or enum-backed ByteProperty FName value. */
    UASSET_TAGGED_STRUCT_FIELD_ENUM_NAME = 7,
    /** Object/Class/Weak/Lazy/Interface package-index reference value. */
    UASSET_TAGGED_STRUCT_FIELD_OBJECT_REF = 8,
    /** Already serialized SoftObject/SoftClass value bytes. */
    UASSET_TAGGED_STRUCT_FIELD_SOFT_PATH = 9,
    /** StrProperty FString. */
    UASSET_TAGGED_STRUCT_FIELD_STRING = 10,
    /** Utf8StrProperty or AnsiStrProperty compact string. */
    UASSET_TAGGED_STRUCT_FIELD_COMPACT_STRING = 11,
    /** Already serialized TextProperty value bytes. */
    UASSET_TAGGED_STRUCT_FIELD_TEXT = 12,
    /** DelegateProperty or multicast delegate value bytes. */
    UASSET_TAGGED_STRUCT_FIELD_DELEGATE = 13,
    /** FieldPathProperty value bytes. */
    UASSET_TAGGED_STRUCT_FIELD_FIELD_PATH = 14,
    /** Fixed-size same-type array elements emitted as array_index occurrences. */
    UASSET_TAGGED_STRUCT_FIELD_STATIC_ARRAY = 15
} uasset_tagged_struct_field_kind;

typedef struct uasset_tagged_struct_field uasset_tagged_struct_field;

/** Exact typed Array/Optional field input. schema and type_names have the
 * same schema_count; type_names are existing FNames in prefix order, with
 * an exact index/number match to the enclosing field's type_name at [0].
 * nodes are pre-order typed value records, not raw tag or payload bytes.
 * All pointers are borrowed for the encode call only. */
typedef struct uasset_tagged_struct_container {
    const uasset_container_write_schema_step* schema;
    const uasset_name_ref* type_names;
    size_t schema_count;
    const uasset_container_write_node* nodes;
    size_t node_count;
} uasset_tagged_struct_container;

/** Caller-proved modern tagged struct identity and ordered selected fields.
 * outers are package-local FNames in outermost-to-innermost order and must
 * include the containing package name. type_guid, if provided, is an existing
 * unnumbered FName containing a nonzero 32-digit hexadecimal struct GUID.
 * This is distinct from an optional enclosing property tag GUID. */
typedef struct uasset_tagged_struct_children {
    uasset_name_ref struct_name;
    const uasset_name_ref* outers;
    size_t outer_count;
    const uasset_name_ref* type_guid;
    const uasset_tagged_struct_field* fields;
    size_t field_count;
} uasset_tagged_struct_children;

/** Caller-supplied value bytes for one variable-length or composite field.
 * data must be non-NULL when size is nonzero and is borrowed for the encode
 * call only. */
typedef struct uasset_tagged_struct_bytes {
    const uint8_t* data;
    size_t size;
    /** Nonzero selects UTF-16 FString encoding for UASSET_TAGGED_STRUCT_FIELD_STRING;
     * zero selects ANSI/UTF-8 payload bytes. Ignored for other kinds. */
    uint8_t wide;
    uint8_t reserved[7];
} uasset_tagged_struct_bytes;

/** EnumProperty or enum-backed ByteProperty descriptor. enum_path is the
 * serialized enum type-path FName child; underlying_type is required for
 * EnumProperty and must name an integral property type (for example
 * IntProperty or ByteProperty). */
typedef struct uasset_tagged_struct_enum {
    uasset_name_ref entry_value;
    uasset_name_ref enum_path;
    uasset_name_ref underlying_type;
} uasset_tagged_struct_enum;

/** One fixed-size property array occurrence. All elements share name,
 * type_name, kind and property metadata; each element is itself an ordinary
 * field record whose kind must not be STATIC_ARRAY. */
typedef struct uasset_tagged_struct_static_array {
    const uasset_tagged_struct_field* elements;
    size_t element_count;
    int32_t first_array_index;
} uasset_tagged_struct_static_array;

/** One deliberately emitted field. name and type_name belong to the supplied
 * package, and type_name must match kind and the selected numeric kind.
 * array_index=0 is emitted without HasArrayIndex. If property_guid_words is
 * provided it must point to four words A, B, C, D of a nonzero property GUID.
 * Only the union member selected by kind is used; Bool accepts 0 or 1.
 * All pointers are borrowed for the duration of the encode call. */
struct uasset_tagged_struct_field {
    uasset_name_ref name;
    uasset_name_ref type_name;
    uint32_t kind;
    int32_t array_index;
    const uint32_t* property_guid_words;
    union {
        uasset_numeric_value numeric;
        uint8_t boolean;
        uasset_name_ref name_value;
        uasset_tagged_struct_children children;
        /** Non-NULL typed descriptor for a CONTAINER field. */
        const uasset_tagged_struct_container* container;
        /** Non-NULL variable-length field descriptor for byte/string/text/etc. */
        const uasset_tagged_struct_bytes* bytes;
        /** Non-NULL fixed-size array descriptor for STATIC_ARRAY. */
        const uasset_tagged_struct_static_array* static_array;
        /** Non-NULL enum descriptor for ENUM_NAME. */
        const uasset_tagged_struct_enum* enum_value;
    } value;
};

/** Encode only an ordinary modern tagged struct value stream in a versioned editor
 * package with UE5 >= 1012.
 * It contains the caller's selected fields in order, exactly one terminating
 * None FName at each level, no outer tag or root class-control byte, and exact
 * recursively calculated nested tag Sizes. term_none must be an existing
 * number-zero None FName in this package. Empty streams are valid.
 *
 * The caller supplies a known compatible reflected schema and selects fields;
 * this routine does not discover a schema or infer defaults, skips, atomic
 * field eligibility, native/immutable or unversioned layouts, or conversions.
 * No name-table or package mutation occurs. Bounds are 64 nested levels,
 * 65,536 total field/value records and 16 MiB encoded data. Nested typed
 * Array/Optional fields additionally obey uasset_encode_container_value's limits
 * and accept only its supported leaves; Map/Set and native container forms
 * are not authored. Within one list, matching field spellings (with ASCII
 * case folding) and the same FName number and array index are rejected; the
 * caller supplies exact schema identities without additional Unicode casing
 * aliases. Recursive cycles are rejected.
 *
 * On success release *out_data with uasset_buffer_release. On failure both
 * outputs are untouched. error may be NULL. */
UASSET_API uasset_status uasset_package_encode_tagged_struct_value(const uasset_package* package,
                                                       uasset_name_ref term_none,
                                                       const uasset_tagged_struct_field* fields,
                                                       size_t field_count, uint8_t** out_data,
                                                       size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif
