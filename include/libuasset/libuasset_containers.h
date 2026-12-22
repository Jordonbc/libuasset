#ifndef LIBUASSET_LIBUASSET_CONTAINERS_H
#define LIBUASSET_LIBUASSET_CONTAINERS_H

#include <libuasset/libuasset_numeric.h>
#include <libuasset/libuasset_tagged.h>

#ifdef __cplusplus
extern "C" {
#endif

/** An immutable, package-independent snapshot of one parsed container value. */
typedef struct lu_numeric_container lu_numeric_container;

/** Index sentinel for a node with no parent, first child, or next sibling. */
#define LU_CONTAINER_NO_INDEX UINT32_MAX

/** Structural or scalar node kind. */
typedef enum lu_container_node_kind {
    LU_CONTAINER_NUMERIC = 1,
    LU_CONTAINER_ARRAY = 2,
    LU_CONTAINER_SET = 3,
    LU_CONTAINER_MAP = 4,
    LU_CONTAINER_OPTIONAL = 5,
    LU_CONTAINER_MAP_PAIR = 6
} lu_container_node_kind;

/** Serialized role of a node in its parent; delta records stay separate. */
typedef enum lu_container_node_role {
    LU_CONTAINER_ROOT = 0,
    LU_CONTAINER_ARRAY_ELEMENT = 1,
    LU_CONTAINER_SET_REMOVAL = 2,
    LU_CONTAINER_SET_ELEMENT = 3,
    LU_CONTAINER_MAP_REMOVAL = 4,
    LU_CONTAINER_MAP_ENTRY = 5,
    LU_CONTAINER_MAP_KEY = 6,
    LU_CONTAINER_MAP_VALUE = 7,
    LU_CONTAINER_OPTIONAL_VALUE = 8
} lu_container_node_role;

/** Node flags; zero means none. */
typedef enum lu_container_node_flag {
    /** Optional's serialized presence is true, even if its child is empty. */
    LU_CONTAINER_OPTIONAL_PRESENT = 1U,
    /** Map's serialized key-removal count is the -1 replacement sentinel. */
    LU_CONTAINER_MAP_REPLACES_DEFAULTS = 2U,
    /** A numeric leaf that is not part of a key, removal, or set element. */
    LU_CONTAINER_NUMERIC_EDITABLE = 4U
} lu_container_node_flag;

/**
 * One node, in depth-first wire order (index zero is the root).
 *
 * Offset/size are relative to the selected property's value region, excluding
 * its tag. Map pairs group adjacent key/value nodes; their extent spans both.
 * Numeric is zero-initialized for non-scalar nodes. The tree reports the stored
 * records and order; it does not apply class defaults or normalize sets/maps.
 */
typedef struct lu_container_node_info {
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
    lu_numeric_value numeric;
} lu_container_node_info;

/**
 * Reads one standard UE5 complete-type-name container (UE5 ≥1012) from an
 * explicitly framed tagged export. Supports nested array, set, map and optional
 * values with the same fixed-width numeric leaf types as libuasset_numeric.h.
 * Legacy inner tags, experimental overrides, native/external/unknown encoding,
 * and other leaves are unsupported even when their container is empty.
 *
 * Safety caps: 16 MiB tagged stream, 8 MiB selected value, depth 32 and 65,536
 * recorded nodes including map pairs. If a budget is reached, no partial
 * snapshot is returned. Invalid/truncated content is reported as an error.
 * The library does not guess the stream or inspect native bytes for candidates.
 *
 * On success the caller must release the returned snapshot with
 * lu_numeric_container_release. It can outlive the source package. The output
 * pointer is unchanged on failure. Error may be NULL.
 */
LU_API lu_status lu_package_read_numeric_container(const lu_package* package,
                                                   const lu_tagged_stream_range* range,
                                                   uint32_t property_ordinal,
                                                   lu_numeric_container** out_container,
                                                   lu_error* error);

/** Counts the snapshot nodes, including the root. Returns zero for NULL. */
LU_API uint32_t lu_numeric_container_count(const lu_numeric_container* container);

/** Copies the indexed node. Output is unchanged on error. Error may be NULL. */
LU_API lu_status lu_numeric_container_get(const lu_numeric_container* container,
                                          uint32_t node_index, lu_container_node_info* out,
                                          lu_error* error);

/** Releases a snapshot; NULL is accepted. */
LU_API void lu_numeric_container_release(lu_numeric_container* container);

/**
 * Replaces one editable numeric leaf, without changing its kind, encoded width
 * or the container shape. All bounds and the full selected container are
 * revalidated before editing. Use a node index from the current export/range
 * and discard saved indexes after layout changes. Root/tag bytes, neighboring
 * data, key identities, removals and set elements are never rewritten.
 *
 * Supports exports up to 64 MiB for an edit. Failure leaves package bytes
 * unchanged. A changed-size container or type conversion requires an API other
 * than this one; numeric union storage is not coerced.
 */
LU_API lu_status lu_package_set_numeric_container_leaf(lu_package* package,
                                                       const lu_tagged_stream_range* range,
                                                       uint32_t property_ordinal,
                                                       uint32_t node_index,
                                                       const lu_numeric_value* replacement,
                                                       lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_CONTAINERS_H */
