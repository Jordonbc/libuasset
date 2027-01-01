// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_ROUND_TRIP_H
#define LIBUASSET_ADVANCED_PACKAGE_ROUND_TRIP_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Preservation level explicitly guaranteed by a writer result (Specifications/24). */
typedef enum uasset_preservation_level {
    /** Verified byte-for-byte equality with the source package. */
    UASSET_PRESERVATION_BYTE_IDENTICAL = 0,
    /** Unmodified semantic content and unknown/opaque bytes preserved. */
    UASSET_PRESERVATION_STRUCTURALLY_PRESERVING = 1,
    /** Logical content preserved; representation details may normalize. */
    UASSET_PRESERVATION_SEMANTIC = 2
} uasset_preservation_level;

/**
 * Serializes a package like uasset_package_write_memory and reports the
 * preservation level explicitly guaranteed for the produced bytes.
 *
 * A byte-identical claim is only reported after the complete output has been
 * compared byte-for-byte against the loaded source buffer. Writes from source
 * otherwise report structurally preserving (unknown/opaque bytes are
 * preserved or the write fails closed); programmatic packages report semantic.
 *
 * @param package Package to serialize.
 * @param options Optional write options; NULL selects verification defaults.
 * @param out_level Receives the guaranteed preservation level.
 * @param out_data Receives a newly allocated buffer released with uasset_buffer_release.
 * @param out_size Receives the buffer size in bytes.
 * @param error Optional error output.
 * @return UASSET_OK on success or a structured failure status.
 * @note Output pointers are unchanged when the operation fails.
 */
UASSET_API uasset_status
uasset_package_write_memory_with_level(uasset_package* package, const uasset_write_options* options,
                                       uasset_preservation_level* out_level, uint8_t** out_data,
                                       size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_ROUND_TRIP_H */
