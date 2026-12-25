#ifndef LIBUASSET_ADVANCED_PROPERTY_CONTAINER_WRITE_H
#define LIBUASSET_ADVANCED_PROPERTY_CONTAINER_WRITE_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/string_containers.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One step in a unary type schema, outermost first. Use
 * LU_FIXED_CONTAINER_ARRAY or LU_FIXED_CONTAINER_OPTIONAL for each container.
 * The final step is LU_FIXED_CONTAINER_NUMERIC, LU_FIXED_CONTAINER_BOOL,
 * LU_FIXED_CONTAINER_NAME or LU_STRING_CONTAINER_FSTRING. For numeric only,
 * numeric_kind is the exact lu_numeric_kind; otherwise it must be zero.
 */
typedef struct lu_container_write_schema_step {
    uint32_t kind;
    uint32_t numeric_kind;
} lu_container_write_schema_step;

/**
 * One depth-first, pre-order value matching the corresponding schema step.
 * For an array, child_count is its number of elements. For an optional, zero
 * means unset and one means present, followed by its inner value. For a leaf
 * child_count is zero and only the matching union member is read. Nested bool
 * uses exactly 0 or 1; a name uses the existing index and signed number.
 */
typedef struct lu_container_write_node {
    uint32_t kind;
    uint32_t child_count;
    union {
        lu_numeric_value numeric;
        uint8_t boolean;
        lu_name_ref name;
        const lu_fstring_value* fstring;
    } value;
} lu_container_write_node;

/**
 * Encodes one bare standard modern ArrayProperty or OptionalProperty value.
 * The caller supplies both the exact type schema and complete node sequence;
 * no implicit conversions, type inference, Map/Set/override/legacy encoding,
 * or tag, export, offset or package modifications are performed. Empty arrays,
 * unset optionals, and present optionals containing empty arrays are distinct.
 * The caller must place these bytes under a matching standard modern tag.
 *
 * swapped is 0 for little endian and 1 for big endian. A NameProperty schema
 * requires name_package with matching byte order (even if no name is present).
 * It is only borrowed for existing name index validation; no names are added.
 * Non-name schemas do not use name_package. All inputs need only live for the
 * duration of the call; the output is an independent copy.
 *
 * Limits: 32 nesting levels below the root, 65,536 total value nodes, 8 MiB
 * wire size, 8,192 FString leaves and 4 MiB aggregate encoded FString bytes.
 * Malformed inputs return INVALID_ARGUMENT; the limits return
 * UNSUPPORTED_OPERATION. No output is changed on failure. Release a successful
 * out_data with lu_buffer_release. error may be NULL.
 */
LU_API lu_status lu_encode_container_value(const lu_container_write_schema_step* schema,
                                           size_t schema_count,
                                           const lu_container_write_node* nodes, size_t node_count,
                                           uint8_t swapped, const lu_package* name_package,
                                           uint8_t** out_data, size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
