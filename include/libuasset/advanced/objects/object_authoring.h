// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_OBJECTS_OBJECT_AUTHORING_H
#define LIBUASSET_ADVANCED_OBJECTS_OBJECT_AUTHORING_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Request to build one complete ordinary UObject export payload from a
 * validated tagged script-property stream.
 */
typedef struct uasset_object_payload_authoring_desc {
    /** Size of this structure; must equal sizeof(this). */
    uint32_t struct_size;
    /** Nonzero for a CDO payload (no lazy GUID marker is emitted). */
    uint8_t class_default_object;
    /**
     * Nonzero when the lazy marker carries a GUID. Must be zero for a CDO
     * payload; lazy_guid_words must not be all four words zero when this is set.
     */
    uint8_t has_lazy_guid;
    /** Reserved padding; must be zero. */
    uint8_t reserved[2];
    /** Lazy GUID words in native word order; must not be all four words zero when used. */
    uint32_t lazy_guid_words[4];
    /** Complete tagged script-property stream bytes; may be NULL only when size is zero. */
    const uint8_t* script;
    /** Byte length of script; must fit supported size bounds. */
    size_t script_size;
} uasset_object_payload_authoring_desc;

/**
 * Authors a complete ordinary UObject export payload from a tagged script.
 *
 * The script must parse as an exact class-stream tagged property stream,
 * include its None terminator and be completely reconstructable. Opaque,
 * native-prefix/tail, unknown tag/flag and blocked blueprint/kismet layouts are
 * refused with UASSET_ERROR_UNSUPPORTED_OPERATION or
 * UASSET_ERROR_MALFORMED_PROPERTY. No arbitrary raw payload bytes are accepted.
 * The package byte order is honored for both little-endian and byte-swapped
 * packages.
 *
 * Invalid arguments are refused with UASSET_ERROR_INVALID_ARGUMENT when:
 * package, desc or an output pointer is NULL; struct_size does not equal
 * sizeof(uasset_object_payload_authoring_desc); any reserved byte is nonzero;
 * script is NULL with nonzero script_size; script_size exceeds supported span
 * bounds; the script stream is empty; a CDO request also sets has_lazy_guid;
 * has_lazy_guid is set with all four lazy_guid_words zero.
 *
 * On success out_data/out_size receive an allocated payload released with
 * uasset_buffer_release; outputs remain unchanged on every error. error may be
 * NULL.
 *
 * @param package Package supplying versions, names, limits and byte order.
 * @param desc Script and marker request description; non-NULL.
 * @param out_data Receives malloc-owned payload bytes on success.
 * @param out_size Receives payload byte count on success.
 * @param error Optional error output; NULL is accepted.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid arguments,
 *         UASSET_ERROR_MALFORMED_PROPERTY for a malformed script stream,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for an unsupported layout, or a
 *         classified internal/allocation failure status.
 */
UASSET_API uasset_status uasset_package_author_object_payload(
    const uasset_package* package, const uasset_object_payload_authoring_desc* desc,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_OBJECTS_OBJECT_AUTHORING_H */
