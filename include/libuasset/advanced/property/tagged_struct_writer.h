#ifndef LIBUASSET_ADVANCED_PROPERTY_TAGGED_STRUCT_WRITER_H
#define LIBUASSET_ADVANCED_PROPERTY_TAGGED_STRUCT_WRITER_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/container_write.h>
#include <libuasset/advanced/property/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum lu_tagged_struct_field_kind {
    LU_TAGGED_STRUCT_FIELD_NUMERIC = 1,
    LU_TAGGED_STRUCT_FIELD_BOOL = 2,
    LU_TAGGED_STRUCT_FIELD_NAME = 3,
    LU_TAGGED_STRUCT_FIELD_STRUCT = 4,
    LU_TAGGED_STRUCT_FIELD_CONTAINER = 5,
    /** Plain ByteProperty uint8 value stored in value.boolean (0..255). */
    LU_TAGGED_STRUCT_FIELD_BYTE = 6,
    /** EnumProperty or enum-backed ByteProperty FName value. */
    LU_TAGGED_STRUCT_FIELD_ENUM_NAME = 7,
    /** Object/Class/Weak/Lazy/Interface package-index reference value. */
    LU_TAGGED_STRUCT_FIELD_OBJECT_REF = 8,
    /** Already serialized SoftObject/SoftClass value bytes. */
    LU_TAGGED_STRUCT_FIELD_SOFT_PATH = 9,
    /** StrProperty FString. */
    LU_TAGGED_STRUCT_FIELD_STRING = 10,
    /** Utf8StrProperty or AnsiStrProperty compact string. */
    LU_TAGGED_STRUCT_FIELD_COMPACT_STRING = 11,
    /** Already serialized TextProperty value bytes. */
    LU_TAGGED_STRUCT_FIELD_TEXT = 12,
    /** DelegateProperty or multicast delegate value bytes. */
    LU_TAGGED_STRUCT_FIELD_DELEGATE = 13,
    /** FieldPathProperty value bytes. */
    LU_TAGGED_STRUCT_FIELD_FIELD_PATH = 14,
    /** Fixed-size same-type array elements emitted as array_index occurrences. */
    LU_TAGGED_STRUCT_FIELD_STATIC_ARRAY = 15
} lu_tagged_struct_field_kind;

typedef struct lu_tagged_struct_field lu_tagged_struct_field;

/** Exact typed Array/Optional field input. schema and type_names have the
 * same schema_count; type_names are existing FNames in prefix order, with
 * an exact index/number match to the enclosing field's type_name at [0].
 * nodes are pre-order typed value records, not raw tag or payload bytes.
 * All pointers are borrowed for the encode call only. */
typedef struct lu_tagged_struct_container {
    const lu_container_write_schema_step* schema;
    const lu_name_ref* type_names;
    size_t schema_count;
    const lu_container_write_node* nodes;
    size_t node_count;
} lu_tagged_struct_container;

/** Caller-proved modern tagged struct identity and ordered selected fields.
 * outers are package-local FNames in outermost-to-innermost order and must
 * include the containing package name. type_guid, if provided, is an existing
 * unnumbered FName containing a nonzero 32-digit hexadecimal struct GUID.
 * This is distinct from an optional enclosing property tag GUID. */
typedef struct lu_tagged_struct_children {
    lu_name_ref struct_name;
    const lu_name_ref* outers;
    size_t outer_count;
    const lu_name_ref* type_guid;
    const lu_tagged_struct_field* fields;
    size_t field_count;
} lu_tagged_struct_children;

/** Caller-supplied value bytes for one variable-length or composite field.
 * data must be non-NULL when size is nonzero and is borrowed for the encode
 * call only. */
typedef struct lu_tagged_struct_bytes {
    const uint8_t* data;
    size_t size;
    /** Nonzero selects UTF-16 FString encoding for LU_TAGGED_STRUCT_FIELD_STRING;
     * zero selects ANSI/UTF-8 payload bytes. Ignored for other kinds. */
    uint8_t wide;
    uint8_t reserved[7];
} lu_tagged_struct_bytes;

/** EnumProperty or enum-backed ByteProperty descriptor. enum_path is the
 * serialized enum type-path FName child; underlying_type is required for
 * EnumProperty and must name an integral property type (for example
 * IntProperty or ByteProperty). */
typedef struct lu_tagged_struct_enum {
    lu_name_ref entry_value;
    lu_name_ref enum_path;
    lu_name_ref underlying_type;
} lu_tagged_struct_enum;

/** One fixed-size property array occurrence. All elements share name,
 * type_name, kind and property metadata; each element is itself an ordinary
 * field record whose kind must not be STATIC_ARRAY. */
typedef struct lu_tagged_struct_static_array {
    const lu_tagged_struct_field* elements;
    size_t element_count;
    int32_t first_array_index;
} lu_tagged_struct_static_array;

/** One deliberately emitted field. name and type_name belong to the supplied
 * package, and type_name must match kind and the selected numeric kind.
 * array_index=0 is emitted without HasArrayIndex. If property_guid_words is
 * provided it must point to four words A, B, C, D of a nonzero property GUID.
 * Only the union member selected by kind is used; Bool accepts 0 or 1.
 * All pointers are borrowed for the duration of the encode call. */
struct lu_tagged_struct_field {
    lu_name_ref name;
    lu_name_ref type_name;
    uint32_t kind;
    int32_t array_index;
    const uint32_t* property_guid_words;
    union {
        lu_numeric_value numeric;
        uint8_t boolean;
        lu_name_ref name_value;
        lu_tagged_struct_children children;
        /** Non-NULL typed descriptor for a CONTAINER field. */
        const lu_tagged_struct_container* container;
        /** Non-NULL variable-length field descriptor for byte/string/text/etc. */
        const lu_tagged_struct_bytes* bytes;
        /** Non-NULL fixed-size array descriptor for STATIC_ARRAY. */
        const lu_tagged_struct_static_array* static_array;
        /** Non-NULL enum descriptor for ENUM_NAME. */
        const lu_tagged_struct_enum* enum_value;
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
 * Array/Optional fields additionally obey lu_encode_container_value's limits
 * and accept only its supported leaves; Map/Set and native container forms
 * are not authored. Within one list, matching field spellings (with ASCII
 * case folding) and the same FName number and array index are rejected; the
 * caller supplies exact schema identities without additional Unicode casing
 * aliases. Recursive cycles are rejected.
 *
 * On success release *out_data with lu_buffer_release. On failure both
 * outputs are untouched. error may be NULL. */
LU_API lu_status lu_package_encode_tagged_struct_value(const lu_package* package,
                                                       lu_name_ref term_none,
                                                       const lu_tagged_struct_field* fields,
                                                       size_t field_count, uint8_t** out_data,
                                                       size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
