// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_THUMBNAIL_H
#define LIBUASSET_ADVANCED_PACKAGE_THUMBNAIL_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Borrows the stored image bytes of one thumbnail, excluding its serialized
 * width, signed height and byte-count fields. No decoding, media validation or
 * allocation is performed. Use uasset_package_thumbnail_count to enumerate entries
 * and uasset_package_get_thumbnail to obtain their object identity and encoding.
 *
 * @param package Live package containing the parsed thumbnail table.
 * @param index Zero-based thumbnail table index.
 * @param out_data Receives read-only storage owned by the package. Do not free
 *        it. Copy the bytes before mutating or releasing the package if they
 *        must outlive it.
 * @param out_size Receives the number of image bytes.
 * @param error Optional diagnostic.
 * @return UASSET_OK for a valid index, including an empty thumbnail (NULL, 0).
 *         UASSET_ERROR_INVALID_ARGUMENT for an absent index (including a package
 *         with no thumbnails), a NULL package, or a missing required output.
 *         On failure every non-NULL output is reset to NULL or zero.
 */
UASSET_API uasset_status uasset_package_get_thumbnail_payload(const uasset_package* package,
                                                              uint32_t index,
                                                              const uint8_t** out_data,
                                                              size_t* out_size,
                                                              uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_THUMBNAIL_H */
