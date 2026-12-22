#ifndef LIBUASSET_TAGGED_STRUCT_WRITER_H
#define LIBUASSET_TAGGED_STRUCT_WRITER_H

#include "libuasset_container_write.h"
#include "libuasset_numeric.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum lu_tagged_struct_field_kind {
    LU_TAGGED_STRUCT_FIELD_NUMERIC = 1,
    LU_TAGGED_STRUCT_FIELD_BOOL = 2,
    LU_TAGGED_STRUCT_FIELD_NAME = 3,
    LU_TAGGED_STRUCT_FIELD_STRUCT = 4,
    LU_TAGGED_STRUCT_FIELD_CONTAINER = 5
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
