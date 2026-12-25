#ifndef LIBUASSET_ADVANCED_PACKAGE_TRAILER_H
#define LIBUASSET_ADVANCED_PACKAGE_TRAILER_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Input description for one authored package trailer lookup entry. */
typedef struct lu_trailer_payload_input {
    /** Size of this structure in bytes; caller sets to sizeof(lu_trailer_payload_input). */
    uint32_t struct_size;
    /** Access mode: 0 local, 1 referenced, 2 virtualized. */
    uint8_t access_mode;
    /** Nonzero when identifier holds a caller-supplied 20-byte FIoHash. */
    uint8_t has_identifier;
    /** EPayloadFlags; only None (0) is currently defined. */
    uint16_t flags;
    /** EPayloadFilterReason bitmask; version 2 only. */
    uint16_t filter_flags;
    /** Reserved padding; must be zero. */
    uint16_t reserved;
    /** Referenced external-file absolute offset (access_mode 1 only). */
    int64_t offset_in_file;
    /** Stored raw size for referenced/virtualized entries. */
    uint64_t raw_size;
    /** Stored compressed size for referenced/virtualized entries. */
    uint64_t compressed_size;
    /** Stored 20-byte FIoHash for referenced/virtualized entries. */
    uint8_t identifier[20];
    /** Raw payload bytes for local entries (encoded method None by the library). */
    const uint8_t* payload;
    /** Byte length of payload; may be zero for an empty local payload. */
    size_t payload_size;
} lu_trailer_payload_input;

/**
 * Replaces or creates the package trailer from explicit payload entries.
 *
 * Local entries carry raw bytes and are encoded as method-None
 * FCompressedBuffer values with computed sizes, CRC-32, BLAKE3 raw hash and
 * 20-byte identifier. Referenced and virtualized entries require identifiers
 * and stored metadata. Version 1 and version 2 are constructed; version 0 is
 * explicitly refused because its header layout is unresolved. Payload offsets
 * are assigned by the writer at final serialization after relocation, and
 * SavedHash/PayloadTocOffset are recomputed. On any failure the package is
 * unchanged and no output exists.
 *
 * @param package Non-NULL package handle.
 * @param version Trailer version (1 or 2).
 * @param payloads Optional array of entries; may be NULL when count is zero.
 * @param count Number of entries.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT, LU_ERROR_UNSUPPORTED_VERSION or
 * LU_ERROR_UNSUPPORTED_OPERATION for version 0.
 */
LU_API lu_status lu_package_set_trailer_payloads(lu_package* package, int32_t version,
                                                 const lu_trailer_payload_input* payloads,
                                                 uint32_t count, lu_error* error);

/**
 * Removes any existing package trailer on the next write.
 *
 * @param package Non-NULL package handle.
 * @param error Optional structured error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT for a NULL package.
 */
LU_API lu_status lu_package_clear_trailer(lu_package* package, lu_error* error);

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

#endif /* LIBUASSET_ADVANCED_PACKAGE_TRAILER_H */
