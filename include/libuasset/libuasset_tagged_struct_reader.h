#ifndef LIBUASSET_TAGGED_STRUCT_READER_H
#define LIBUASSET_TAGGED_STRUCT_READER_H

#include "libuasset_numeric.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum lu_tagged_struct_node_kind {
    LU_TAGGED_STRUCT_NODE_NUMERIC = 1,
    LU_TAGGED_STRUCT_NODE_BOOL = 2,
    LU_TAGGED_STRUCT_NODE_NAME = 3,
    LU_TAGGED_STRUCT_NODE_STRUCT = 4,
    LU_TAGGED_STRUCT_NODE_SKIPPED = 5,
    LU_TAGGED_STRUCT_NODE_OPAQUE = 6
} lu_tagged_struct_node_kind;

typedef struct lu_tagged_struct_snapshot lu_tagged_struct_snapshot;

typedef struct lu_tagged_struct_type_node {
    lu_name_ref name;
    int32_t child_count;
} lu_tagged_struct_type_node;

/** One exact preorder field; subtree_nodes includes this field. Offsets are
 * relative to the analyzed struct value's first byte, not the export. An
 * opaque field's raw tag/value ranges are available, but its value isn't
 * interpreted and its body is never recursed into. A skipped field supplies
 * no value. No entry is synthesized for an omitted field. */
typedef struct lu_tagged_struct_snapshot_node {
    lu_name_ref name;
    lu_name_ref root_type;
    uint32_t kind;
    uint32_t depth;
    uint32_t immediate_children;
    uint32_t subtree_nodes;
    uint32_t type_node_count;
    int32_t array_index;
    int32_t declared_size; /**< Original tag Size including opaque/skipped metadata. */
    uint8_t flags;
    uint8_t has_value_bytes;
    uint64_t tag_offset;
    uint64_t tag_size;
    uint64_t value_offset;
    uint64_t value_size;
    uint32_t property_guid_words[4];
    union {
        lu_numeric_value numeric;
        uint8_t boolean;
        lu_name_ref name_value;
    } value;
} lu_tagged_struct_snapshot_node;

/** Inspect one explicit detached modern tagged struct value, not a complete
 * property or class stream. The caller supplies the exact value span and its
 * source package context. Known ordinary nested StructProperty fields, fixed
 * numeric, Bool and Name values are validated recursively. Known-framed
 * native, extended, or otherwise unsupported fields remain opaque.
 * Unknown tag framing flags are rejected rather than interpreting their layout.
 *
 * The snapshot owns metadata and scalar results, not the input bytes. Retain
 * source bytes to use raw offsets and the original package to resolve names.
 * Requires UE5 >= 1012 in a versioned editor package. Exact nested terminators,
 * occurrence uniqueness by stored spelling with ASCII case folding, FName
 * number and array index, and resource limits are enforced. This does not
 * apply Unreal Unicode collation. Failure leaves out unchanged. Release
 * success with lu_tagged_struct_snapshot_release. */
LU_API lu_status lu_package_decode_tagged_struct_value(const lu_package* package,
                                                       const uint8_t* data, size_t size,
                                                       lu_tagged_struct_snapshot** out,
                                                       lu_error* error);

/** Read the same snapshot for one confirmed ordinary tagged StructProperty
 * inside a caller-verified range. The ordinal must carry a complete supported
 * non-native struct type path, with no unknown outer framing flags.
 * The range and detached values are capped at 16 MiB. No generic export
 * discovery or mutation. */
LU_API lu_status lu_package_read_tagged_struct_property(const lu_package* package,
                                                        const lu_tagged_stream_range* range,
                                                        uint32_t ordinal,
                                                        lu_tagged_struct_snapshot** out,
                                                        lu_error* error);

LU_API uint32_t lu_tagged_struct_snapshot_count(const lu_tagged_struct_snapshot* snapshot);

/** Copy the indexed preorder field, leaving out untouched on failure. */
LU_API lu_status lu_tagged_struct_snapshot_get(const lu_tagged_struct_snapshot* snapshot,
                                               uint32_t index, lu_tagged_struct_snapshot_node* out,
                                               lu_error* error);

/** Fetch one complete prefix type node for the specified field. Inner
 * child counts preserve the original serialized type expression exactly. */
LU_API lu_status lu_tagged_struct_snapshot_get_type_node(const lu_tagged_struct_snapshot* snapshot,
                                                         uint32_t field_index, uint32_t type_index,
                                                         lu_tagged_struct_type_node* out,
                                                         lu_error* error);

LU_API void lu_tagged_struct_snapshot_release(lu_tagged_struct_snapshot* snapshot);

#ifdef __cplusplus
}
#endif
#endif
