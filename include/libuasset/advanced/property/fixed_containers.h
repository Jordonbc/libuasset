#ifndef LIBUASSET_ADVANCED_PROPERTY_FIXED_CONTAINERS_H
#define LIBUASSET_ADVANCED_PROPERTY_FIXED_CONTAINERS_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owned snapshot of one standard modern container, including fixed-width leaves. */
typedef struct uasset_fixed_container uasset_fixed_container;

/** Index sentinel for a node with no parent, first child, or next sibling. */
#define UASSET_CONTAINER_NO_INDEX UINT32_MAX

/** Structural or scalar node kind. */
typedef enum uasset_container_node_kind {
UASSET_CONTAINER_NUMERIC = 1,
UASSET_CONTAINER_ARRAY = 2,
UASSET_CONTAINER_SET = 3,
UASSET_CONTAINER_MAP = 4,
UASSET_CONTAINER_OPTIONAL = 5,
UASSET_CONTAINER_MAP_PAIR = 6
} uasset_container_node_kind;

/** Serialized role of a node in its parent; delta records stay separate. */
typedef enum uasset_container_node_role {
UASSET_CONTAINER_ROOT = 0,
UASSET_CONTAINER_ARRAY_ELEMENT = 1,
UASSET_CONTAINER_SET_REMOVAL = 2,
UASSET_CONTAINER_SET_ELEMENT = 3,
UASSET_CONTAINER_MAP_REMOVAL = 4,
UASSET_CONTAINER_MAP_ENTRY = 5,
UASSET_CONTAINER_MAP_KEY = 6,
UASSET_CONTAINER_MAP_VALUE = 7,
UASSET_CONTAINER_OPTIONAL_VALUE = 8
} uasset_container_node_role;

/** Node flags; zero means none. */
typedef enum uasset_container_node_flag {
/** Optional's serialized presence is true, even if its child is empty. */
UASSET_CONTAINER_OPTIONAL_PRESENT = 1U,
/** Map's serialized key-removal count is the -1 replacement sentinel. */
UASSET_CONTAINER_MAP_REPLACES_DEFAULTS = 2U,
/** A numeric leaf that is not part of a key, removal, or set element. */
UASSET_CONTAINER_NUMERIC_EDITABLE = 4U
} uasset_container_node_flag;

/** Structural and leaf kinds; existing numeric container kind values are retained. */
typedef enum uasset_fixed_container_node_kind {
    UASSET_FIXED_CONTAINER_NUMERIC = UASSET_CONTAINER_NUMERIC,
    UASSET_FIXED_CONTAINER_ARRAY = UASSET_CONTAINER_ARRAY,
    UASSET_FIXED_CONTAINER_SET = UASSET_CONTAINER_SET,
    UASSET_FIXED_CONTAINER_MAP = UASSET_CONTAINER_MAP,
    UASSET_FIXED_CONTAINER_OPTIONAL = UASSET_CONTAINER_OPTIONAL,
    UASSET_FIXED_CONTAINER_MAP_PAIR = UASSET_CONTAINER_MAP_PAIR,
    UASSET_FIXED_CONTAINER_BOOL = 7,
    UASSET_FIXED_CONTAINER_NAME = 8
} uasset_fixed_container_node_kind;

/** A typed fixed-width leaf. kind is zero for a structural node. */
typedef struct uasset_fixed_container_leaf {
    uint32_t kind; /**< Numeric, Bool, or Name (uasset_fixed_container_node_kind). */
    union {
        uasset_numeric_value numeric;
        uint8_t boolean;
        uasset_name_ref name;
    } value;
} uasset_fixed_container_leaf;

/** Presence/removal flags share the existing uasset_container_node_flag values. */
typedef enum uasset_fixed_container_node_flag {
    UASSET_FIXED_CONTAINER_OPTIONAL_PRESENT = UASSET_CONTAINER_OPTIONAL_PRESENT,
    UASSET_FIXED_CONTAINER_MAP_REPLACES_DEFAULTS = UASSET_CONTAINER_MAP_REPLACES_DEFAULTS,
    /** A fixed leaf outside key, removal or set element identity. */
    UASSET_FIXED_CONTAINER_LEAF_EDITABLE = UASSET_CONTAINER_NUMERIC_EDITABLE
} uasset_fixed_container_node_flag;

/**
 * Depth-first node with property-relative offsets and existing container roles.
 * Tree links use UASSET_CONTAINER_NO_INDEX for absent parent/child/sibling.
 * FNames contain the stored name table index and signed number, not a string;
 * resolve them using the source package's name table.
 */
typedef struct uasset_fixed_container_node_info {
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
    uasset_fixed_container_leaf leaf;
} uasset_fixed_container_node_info;

/**
 * Reads a standard modern container using the validated tag type tree and
 * exact caller-framed range. Replaces the retired numeric-only container snapshot API with the same budgets,
 * wire order, removal and optional-presence semantics. Accepts numeric leaves plus bare Bool and FName,
 * so bool and name leaves are wider than the retired API.
 * Tagged Bool flags and an optional's four-byte archive presence flag are
 * distinct encodings. FName indexes are validated using the source package.
 * Legacy, experimental, opaque and other leaf types remain unsupported.
 *
 * The snapshot can outlive the package; name references require its name table.
 * Release the result with uasset_fixed_container_release. On error out_container
 * is unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_read_fixed_container(const uasset_package* package,
                                                 const uasset_tagged_stream_range* range,
                                                 uint32_t property_ordinal,
                                                 uasset_fixed_container** out_container,
                                                 uasset_error* error);

/** Counts snapshot nodes, including the root. Returns zero for NULL. */
UASSET_API uint32_t uasset_fixed_container_count(const uasset_fixed_container* container);

/** Copies one node and leaves out unchanged on failure. error may be NULL. */
UASSET_API uasset_status uasset_fixed_container_get(const uasset_fixed_container* container, uint32_t node_index,
                                        uasset_fixed_container_node_info* out, uasset_error* error);

/** Releases an owned snapshot; NULL is accepted. */
UASSET_API void uasset_fixed_container_release(uasset_fixed_container* container);

/**
 * Revalidates and replaces one editable fixed-width leaf using the current
 * tag/range/node index. The exact kind and width must match; numeric kinds
 * cannot be coerced. Bool accepts only 0 or 1 and Name references must use
 * existing table entries. Keys, removals and set element identities always
 * reject changes, as do structures and topology edits. On success only the
 * leaf bytes change; they are saved through the normal package writer. Bounds
 * and failure guarantees match the numeric container API.
 */
UASSET_API uasset_status uasset_package_set_fixed_container_leaf(uasset_package* package,
                                                     const uasset_tagged_stream_range* range,
                                                     uint32_t property_ordinal, uint32_t node_index,
                                                     const uasset_fixed_container_leaf* replacement,
                                                     uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_FIXED_CONTAINERS_H */
