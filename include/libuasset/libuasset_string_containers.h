#ifndef LIBUASSET_LIBUASSET_STRING_CONTAINERS_H
#define LIBUASSET_LIBUASSET_STRING_CONTAINERS_H

#include <libuasset/libuasset_fixed_containers.h>
#include <libuasset/libuasset_fstring.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable snapshot for a standard container with optional FString leaves. */
typedef struct lu_string_container lu_string_container;

/** Additional node kind for a standard StrProperty; not emitted by the fixed ABI. */
#define LU_STRING_CONTAINER_FSTRING 9U

typedef struct lu_string_container_node_info {
    uint32_t struct_size;
    /** Existing structural/fixed metadata; kind is LU_STRING_CONTAINER_FSTRING for a string.
     * For strings, layout.leaf remains zero and the raw units use the wire view API. */
    lu_fixed_container_node_info layout;
    /** lu_fstring_form; meaningful only for LU_STRING_CONTAINER_FSTRING. */
    uint32_t string_form;
    /** Raw byte or UTF-16 code-unit count, without the final terminator. */
    uint64_t string_units;
} lu_string_container_node_info;

/** Borrowed exact serialized FString (signed count, raw units, final terminator if present).
 * Pass these fields to lu_fstring_decode to obtain a standalone copy of the raw value. */
typedef struct lu_container_fstring_wire_view {
    const uint8_t* data;
    size_t size;
    uint8_t swapped;
} lu_container_fstring_wire_view;

/**
 * Reads a caller-framed standard modern container. Supports the fixed API's
 * leaves plus bare StrProperty (standard FString), without compact string,
 * text, legacy-tag or experimental/native decoding. The snapshot is independent
 * of the source package; stored FName indices still refer to its name table.
 *
 * The existing limits apply, with additional caps of 8,192 string leaves and
 * 4 MiB aggregate encoded FString bytes (including counts and terminators).
 * A malformed or over-budget value returns no partial snapshot; out_container
 * is unchanged on failure. Release success with lu_string_container_release.
 */
LU_API lu_status lu_package_read_string_container(const lu_package* package,
                                                   const lu_tagged_stream_range* range,
                                                   uint32_t property_ordinal,
                                                   lu_string_container** out_container,
                                                   lu_error* error);

/** Counts nodes, including the root. NULL returns zero. */
LU_API uint32_t lu_string_container_count(const lu_string_container* container);

/** Copies one node. Out remains unchanged on failure. */
LU_API lu_status lu_string_container_get(const lu_string_container* container,
                                          uint32_t node_index, lu_string_container_node_info* out,
                                          lu_error* error);

/** Borrows a string node's exact wire bytes until the snapshot is released.
 * Does not allocate, transcode, or resolve names. Out is unchanged on error. */
LU_API lu_status lu_string_container_get_fstring_wire(const lu_string_container* container,
                                                     uint32_t node_index,
                                                     lu_container_fstring_wire_view* out,
                                                     lu_error* error);

/** Releases the snapshot and all borrowed wire views. NULL is accepted. */
LU_API void lu_string_container_release(lu_string_container* container);

/**
 * Revalidates and replaces one editable StrProperty leaf using the supplied
 * raw FString. The original form (including legacy-vs-canonical empty) and
 * encoded width must match. No implicit conversion, resize or key/removal/set
 * identity edit. Every other export byte is unchanged, including on failure.
 */
LU_API lu_status lu_package_set_string_container_fstring(lu_package* package,
                                                        const lu_tagged_stream_range* range,
                                                        uint32_t property_ordinal,
                                                        uint32_t node_index,
                                                        const lu_fstring_value* replacement,
                                                        lu_error* error);

/** Same-width numeric, Bool, or FName edits inside a mixed tree, with all
 * fixed container kind/identity rules and the string reader's validation. */
LU_API lu_status lu_package_set_string_container_fixed_leaf(lu_package* package,
                                                           const lu_tagged_stream_range* range,
                                                           uint32_t property_ordinal,
                                                           uint32_t node_index,
                                                           const lu_fixed_container_leaf* replacement,
                                                           lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_STRING_CONTAINERS_H */
