#ifndef LIBUASSET_ADVANCED_PROPERTY_STRING_CONTAINERS_H
#define LIBUASSET_ADVANCED_PROPERTY_STRING_CONTAINERS_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/property/fixed_containers.h>
#include <libuasset/advanced/property/fstring.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Immutable snapshot for a standard container with optional FString leaves. */
typedef struct uasset_string_container uasset_string_container;

/** Additional node kind for a standard StrProperty; not emitted by the fixed ABI. */
#define UASSET_STRING_CONTAINER_FSTRING 9U

typedef struct uasset_string_container_node_info {
    uint32_t struct_size;
    /** Existing structural/fixed metadata; kind is UASSET_STRING_CONTAINER_FSTRING for a string.
     * For strings, layout.leaf remains zero and the raw units use the wire view API. */
    uasset_fixed_container_node_info layout;
    /** uasset_fstring_form; meaningful only for UASSET_STRING_CONTAINER_FSTRING. */
    uint32_t string_form;
    /** Raw byte or UTF-16 code-unit count, without the final terminator. */
    uint64_t string_units;
} uasset_string_container_node_info;

/** Borrowed exact serialized FString (signed count, raw units, final terminator if present).
 * Pass these fields to uasset_fstring_decode to obtain a standalone copy of the raw value. */
typedef struct uasset_container_fstring_wire_view {
    const uint8_t* data;
    size_t size;
    uint8_t swapped;
} uasset_container_fstring_wire_view;

/**
 * Reads a caller-framed standard modern container. Supports the fixed API's
 * leaves plus bare StrProperty (standard FString), without compact string,
 * text, legacy-tag or experimental/native decoding. The snapshot is independent
 * of the source package; stored FName indices still refer to its name table.
 *
 * The existing limits apply, with additional caps of 8,192 string leaves and
 * 4 MiB aggregate encoded FString bytes (including counts and terminators).
 * A malformed or over-budget value returns no partial snapshot; out_container
 * is unchanged on failure. Release success with uasset_string_container_release.
 */
UASSET_API uasset_status uasset_package_read_string_container(const uasset_package* package,
                                                  const uasset_tagged_stream_range* range,
                                                  uint32_t property_ordinal,
                                                  uasset_string_container** out_container,
                                                  uasset_error* error);

/** Counts nodes, including the root. NULL returns zero. */
UASSET_API uint32_t uasset_string_container_count(const uasset_string_container* container);

/** Copies one node. Out remains unchanged on failure. */
UASSET_API uasset_status uasset_string_container_get(const uasset_string_container* container, uint32_t node_index,
                                         uasset_string_container_node_info* out, uasset_error* error);

/** Borrows a string node's exact wire bytes until the snapshot is released.
 * Does not allocate, transcode, or resolve names. Out is unchanged on error. */
UASSET_API uasset_status uasset_string_container_get_fstring_wire(const uasset_string_container* container,
                                                      uint32_t node_index,
                                                      uasset_container_fstring_wire_view* out,
                                                      uasset_error* error);

/** Releases the snapshot and all borrowed wire views. NULL is accepted. */
UASSET_API void uasset_string_container_release(uasset_string_container* container);

/**
 * Revalidates and replaces one editable StrProperty leaf using the supplied
 * raw FString. The original form (including legacy-vs-canonical empty) and
 * encoded width must match. No implicit conversion, resize or key/removal/set
 * identity edit. Every other export byte is unchanged, including on failure.
 */
UASSET_API uasset_status uasset_package_set_string_container_fstring(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uint32_t node_index, const uasset_fstring_value* replacement, uasset_error* error);

/** Same-width numeric, Bool, or FName edits inside a mixed tree, with all
 * fixed container kind/identity rules and the string reader's validation. */
UASSET_API uasset_status uasset_package_set_string_container_fixed_leaf(
    uasset_package* package, const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uint32_t node_index, const uasset_fixed_container_leaf* replacement, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_STRING_CONTAINERS_H */
