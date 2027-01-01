// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_TRAILER_H
#define LIBUASSET_ADVANCED_PACKAGE_TRAILER_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Input description for one authored package trailer lookup entry. */
typedef struct uasset_trailer_payload_input {
    /** Size of this structure in bytes; caller sets to sizeof(uasset_trailer_payload_input). */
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
} uasset_trailer_payload_input;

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
 * Readers accept trailer versions 0, 1 and 2; version 0 is read-only here.
 *
 * @param package Non-NULL package handle.
 * @param version Trailer version to write (1 or 2).
 * @param payloads Optional array of entries; may be NULL when count is zero.
 * @param count Number of entries.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, UASSET_ERROR_UNSUPPORTED_VERSION or
 * UASSET_ERROR_UNSUPPORTED_OPERATION for version 0.
 */
UASSET_API uasset_status uasset_package_set_trailer_payloads(
    uasset_package* package, int32_t version, const uasset_trailer_payload_input* payloads,
    uint32_t count, uasset_error* error);

/**
 * Removes any existing package trailer on the next write.
 *
 * @param package Non-NULL package handle.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for a NULL package.
 */
UASSET_API uasset_status uasset_package_clear_trailer(uasset_package* package, uasset_error* error);

/**
 * Borrows the exact encoded FCompressedBuffer for a local UE5 trailer entry.
 *
 * Use uasset_package_get_trailer_info and uasset_package_get_trailer_entry to enumerate
 * the v0/v1/v2 lookup entries. This returns the complete stored buffer, including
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
 * @return UASSET_OK for a local entry, UASSET_ERROR_INVALID_ARGUMENT for absent/empty
 *         trailer, invalid index or NULL required argument, or
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a nonlocal entry. A local range that
 *         fails a defensive bounds check returns UASSET_ERROR_MALFORMED_STRUCTURE.
 *         Every provided output is reset to NULL/zero on failure.
 */
UASSET_API uasset_status uasset_package_get_trailer_local_payload(const uasset_package* package,
                                                                  uint32_t index,
                                                                  const uint8_t** out_data,
                                                                  size_t* out_size,
                                                                  uasset_error* error);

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
 * @return UASSET_OK for a consistent method-None envelope;
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for any compressed/unknown method
 *         or a nonlocal entry; UASSET_ERROR_MALFORMED_STRUCTURE for inconsistent
 *         sizes; UASSET_ERROR_INVALID_ARGUMENT for a missing package/trailer or
 *         invalid index. No data is changed or emitted.
 */
UASSET_API uasset_status uasset_package_validate_trailer_local_uncompressed_header(
    const uasset_package* package, uint32_t index, uasset_error* error);

/** Classification and validation result of one trailer lookup entry. */
typedef struct uasset_trailer_payload_entry_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored access mode byte (0 Local, 1 Referenced, 2 Virtualized). */
    uint32_t access_mode;
    /** Stored 20-byte payload identifier FIoHash. */
    uint8_t identifier[20];
    /** Payload-data-relative for local, external absolute for referenced, -1 virtualized. */
    int64_t offset_in_file;
    /** Stored compressed payload size. */
    uint64_t compressed_size;
    /** Stored raw payload size. */
    uint64_t raw_size;
    /** Stored EPayloadFlags value. */
    uint16_t flags;
    /** Stored filter flags bitmask. */
    uint16_t filter_flags;
    /** Nonzero when access mode is Local. */
    uint8_t is_local;
    /** Nonzero when access mode is Referenced. */
    uint8_t is_referenced;
    /** Nonzero when access mode is Virtualized. */
    uint8_t is_virtualized;
    /** Nonzero when payload bytes are not stored locally. */
    uint8_t requires_external_source;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_trailer_payload_entry_info;

/**
 * Copies classification metadata for one trailer lookup entry.
 */
UASSET_API uasset_status uasset_package_get_trailer_payload_entry(
    const uasset_package* package, uint32_t entry_index, uasset_trailer_payload_entry_info* out,
    uasset_error* error);

/**
 * Finds a trailer lookup entry by its 20-byte content identifier.
 *
 * On success out_found is 1 when exactly one entry matched and out_index
 * receives the first matching index; duplicate identifiers yield the first
 * index and out_found still 1. Missing identifier yields out_found 0 and
 * leaves out_index unchanged. Outputs are unchanged on failure.
 */
UASSET_API uasset_status uasset_package_find_trailer_payload_by_id(const uasset_package* package,
                                                                   const uint8_t* identifier,
                                                                   uint8_t* out_found,
                                                                   uint32_t* out_index,
                                                                   uasset_error* error);

/**
 * Validates all trailer lookup entries and local FCompressedBuffer payloads.
 *
 * Counts local, referenced and virtualized entries. For local entries validates
 * the payload-data bounds, non-overlap of local ranges, FCompressedBuffer
 * header/magic/CRC/block table and agreement of stored CompressedSize/RawSize
 * with the encoded buffer. Referenced entries require nonnegative offsets and
 * are reported as external; virtualized entries require the INDEX_NONE offset
 * and all-ones compressed-size sentinels and carry no local payload. Invalid
 * access modes and structural failures return UASSET_ERROR_MALFORMED_STRUCTURE
 * without fabricating payloads. No decompression is performed.
 */
UASSET_API uasset_status uasset_package_validate_trailer_payloads(
    const uasset_package* package, uint32_t* out_entry_count, uint32_t* out_local_count,
    uint32_t* out_referenced_count, uint32_t* out_virtualized_count, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_TRAILER_H */
