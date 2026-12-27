// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_RAW_H
#define LIBUASSET_ADVANCED_PACKAGE_RAW_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Borrows the immutable original package byte buffer.
 *
 * For packages loaded from file or memory, *out_data points to the complete
 * original bytes and *out_size is their length. The view is valid until the
 * package handle is released and is unaffected by in-memory mutations (which
 * stage replacements separately). For programmatically created packages the
 * view is empty (*out_size == 0 and *out_data may be NULL).
 *
 * Outputs are unchanged on error. error may be NULL.
 */
UASSET_API uasset_status uasset_package_get_original_bytes(const uasset_package* package,
                                                           const uint8_t** out_data,
                                                           size_t* out_size, uasset_error* error);

/**
 * Returns a borrowed view of an export's raw serialized payload.
 *
 * The pointer is owned by the package and remains valid until release or any
 * modification.
 */
UASSET_API uasset_status uasset_package_get_export_payload(uasset_package* package,
                                                           uint32_t export_index,
                                                           const uint8_t** out_data,
                                                           size_t* out_size, uasset_error* error);

/**
 * Replaces an export's payload and script range. Use exactly (0,0) for no
 * script; otherwise the package must store these fields and
 * 0 <= script_start < script_end <= size.
 */
UASSET_API uasset_status uasset_package_set_export_payload(uasset_package* package,
                                                           uint32_t export_index,
                                                           const uint8_t* data, size_t size,
                                                           int64_t script_start, int64_t script_end,
                                                           uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_RAW_H */
