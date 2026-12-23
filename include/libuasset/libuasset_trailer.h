#ifndef LIBUASSET_LIBUASSET_TRAILER_H
#define LIBUASSET_LIBUASSET_TRAILER_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Borrows the exact encoded FCompressedBuffer for a local UE5 trailer entry.
 *
 * Use lu_package_get_trailer_info and lu_package_get_trailer_entry to enumerate
 * the v1/v2 lookup entries. This returns the complete stored buffer, including
 * its header, not the decompressed payload. It does not resolve referenced or
 * virtualized payloads and performs no decoding or additional validation of
 * the encoded format beyond the package reader's structural checks.
 *
 * @param package Open package, which owns the returned bytes.
 * @param index Zero-based trailer lookup entry index.
 * @param out_data Required. Receives a read-only pointer on success. Do not free
 *                 it; it is valid until package mutation or release.
 * @param out_size Required. Receives the encoded size in bytes, which is
 *                 nonzero even when the uncompressed size is zero.
 * @param error Optional structured error output.
 * @return LU_OK for a local entry, LU_ERROR_INVALID_ARGUMENT for absent/empty
 *         trailer, invalid index or NULL required argument, or
 *         LU_ERROR_UNSUPPORTED_OPERATION for a nonlocal entry. A local range that
 *         fails a defensive bounds check returns LU_ERROR_MALFORMED_STRUCTURE.
 *         Every provided output is reset to NULL/zero on failure.
 */
LU_API lu_status lu_package_get_trailer_local_payload(const lu_package* package, uint32_t index,
                                                      const uint8_t** out_data, size_t* out_size,
                                                      lu_error* error);

/**
 * Checks the stored size envelope of one local method-None FCompressedBuffer.
 *
 * Opt-in check: package opening, opaque borrowing and serialization do not
 * call this function. It checks the fixed 64-byte header, exact stored size
 * and agreement of the raw size in the header, lookup row and remaining
 * bytes. This is not a CRC, raw hash, decompression or content check.
 *
 * @param package Open package containing a local trailer entry.
 * @param index Zero-based trailer lookup entry index.
 * @param error Optional structured error output.
 * @return LU_OK for a consistent method-None envelope;
 *         LU_ERROR_UNSUPPORTED_OPERATION for any compressed/unknown method
 *         or a nonlocal entry; LU_ERROR_MALFORMED_STRUCTURE for inconsistent
 *         sizes; LU_ERROR_INVALID_ARGUMENT for a missing package/trailer or
 *         invalid index. No data is changed or emitted.
 */
LU_API lu_status lu_package_validate_trailer_local_uncompressed_header(const lu_package* package,
                                                                       uint32_t index,
                                                                       lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_TRAILER_H */
