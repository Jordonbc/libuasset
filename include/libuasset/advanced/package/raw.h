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
LU_API lu_status lu_package_get_original_bytes(const lu_package* package, const uint8_t** out_data,
                                               size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_RAW_H */
