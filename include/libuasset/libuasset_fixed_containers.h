#ifndef LIBUASSET_LIBUASSET_FIXED_CONTAINERS_H
#define LIBUASSET_LIBUASSET_FIXED_CONTAINERS_H

#include <libuasset/libuasset_containers.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned snapshot of one standard modern container, including fixed-width leaves. */
typedef struct lu_fixed_container lu_fixed_container;

/** Structural and leaf kinds; existing numeric container kind values are retained. */
typedef enum lu_fixed_container_node_kind {
    LU_FIXED_CONTAINER_NUMERIC = LU_CONTAINER_NUMERIC,
    LU_FIXED_CONTAINER_ARRAY = LU_CONTAINER_ARRAY,
    LU_FIXED_CONTAINER_SET = LU_CONTAINER_SET,
    LU_FIXED_CONTAINER_MAP = LU_CONTAINER_MAP,
    LU_FIXED_CONTAINER_OPTIONAL = LU_CONTAINER_OPTIONAL,
    LU_FIXED_CONTAINER_MAP_PAIR = LU_CONTAINER_MAP_PAIR,
    LU_FIXED_CONTAINER_BOOL = 7,
    LU_FIXED_CONTAINER_NAME = 8
} lu_fixed_container_node_kind;

/** A typed fixed-width leaf. kind is zero for a structural node. */
typedef struct lu_fixed_container_leaf {
    uint32_t kind; /**< Numeric, Bool, or Name (lu_fixed_container_node_kind). */
    union {
        lu_numeric_value numeric;
        uint8_t boolean;
        lu_name_ref name;
    } value;
} lu_fixed_container_leaf;

/** Presence/removal flags share the existing lu_container_node_flag values. */
typedef enum lu_fixed_container_node_flag {
    LU_FIXED_CONTAINER_OPTIONAL_PRESENT = LU_CONTAINER_OPTIONAL_PRESENT,
    LU_FIXED_CONTAINER_MAP_REPLACES_DEFAULTS = LU_CONTAINER_MAP_REPLACES_DEFAULTS,
    /** A fixed leaf outside key, removal or set element identity. */
    LU_FIXED_CONTAINER_LEAF_EDITABLE = LU_CONTAINER_NUMERIC_EDITABLE
} lu_fixed_container_node_flag;

/**
 * Depth-first node with property-relative offsets and existing container roles.
 * Tree links use LU_CONTAINER_NO_INDEX for absent parent/child/sibling.
 * FNames contain the stored name table index and signed number, not a string;
 * resolve them using the source package's name table.
 */
typedef struct lu_fixed_container_node_info {
    uint32_t struct_size;
    uint32_t kind;
    uint32_t role;
    uint32_t flags;
    uint32_t parent_index;
    uint32_t first_child;
    uint32_t next_sibling;
    uint32_t child_count;
    uint64_t value_offset;
    uint64_t value_size;
    lu_fixed_container_leaf leaf;
} lu_fixed_container_node_info;

/**
 * Reads a standard modern container using the validated tag type tree and
 * exact caller-framed range. Keeps the existing numeric container budgets,
 * wire order, removal and optional-presence semantics. Supports the existing
 * numeric kinds plus bare Bool (one byte) and bare FName (eight bytes).
 * Tagged Bool flags and an optional's four-byte archive presence flag are
 * distinct encodings. FName indexes are validated using the source package.
 * Legacy, experimental, opaque and other leaf types remain unsupported.
 *
 * The snapshot can outlive the package; name references require its name table.
 * Release the result with lu_fixed_container_release. On error out_container
 * is unchanged. error may be NULL.
 */
LU_API lu_status lu_package_read_fixed_container(const lu_package* package,
                                                 const lu_tagged_stream_range* range,
                                                 uint32_t property_ordinal,
                                                 lu_fixed_container** out_container,
                                                 lu_error* error);

/** Counts snapshot nodes, including the root. Returns zero for NULL. */
LU_API uint32_t lu_fixed_container_count(const lu_fixed_container* container);

/** Copies one node and leaves out unchanged on failure. error may be NULL. */
LU_API lu_status lu_fixed_container_get(const lu_fixed_container* container,
                                        uint32_t node_index, lu_fixed_container_node_info* out,
                                        lu_error* error);

/** Releases an owned snapshot; NULL is accepted. */
LU_API void lu_fixed_container_release(lu_fixed_container* container);

/**
 * Revalidates and replaces one editable fixed-width leaf using the current
 * tag/range/node index. The exact kind and width must match; numeric kinds
 * cannot be coerced. Bool accepts only 0 or 1 and Name references must use
 * existing table entries. Keys, removals and set element identities always
 * reject changes, as do structures and topology edits. On success only the
 * leaf bytes change; they are saved through the normal package writer. Bounds
 * and failure guarantees match the numeric container API.
 */
LU_API lu_status lu_package_set_fixed_container_leaf(lu_package* package,
                                                     const lu_tagged_stream_range* range,
                                                     uint32_t property_ordinal,
                                                     uint32_t node_index,
                                                     const lu_fixed_container_leaf* replacement,
                                                     lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_FIXED_CONTAINERS_H */
