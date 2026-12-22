#ifndef LIBUASSET_LIBUASSET_TRAILER_PAYLOADS_H
#define LIBUASSET_LIBUASSET_TRAILER_PAYLOADS_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Classification and validation result of one trailer lookup entry. */
typedef struct lu_trailer_payload_entry_info {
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
} lu_trailer_payload_entry_info;

/**
 * Copies classification metadata for one trailer lookup entry.
 */
LU_API lu_status lu_package_get_trailer_payload_entry(const lu_package* package,
                                                      uint32_t entry_index,
                                                      lu_trailer_payload_entry_info* out,
                                                      lu_error* error);

/**
 * Finds a trailer lookup entry by its 20-byte content identifier.
 *
 * On success out_found is 1 when exactly one entry matched and out_index
 * receives the first matching index; duplicate identifiers yield the first
 * index and out_found still 1. Missing identifier yields out_found 0 and
 * leaves out_index unchanged. Outputs are unchanged on failure.
 */
LU_API lu_status lu_package_find_trailer_payload_by_id(const lu_package* package,
                                                       const uint8_t* identifier,
                                                       uint8_t* out_found, uint32_t* out_index,
                                                       lu_error* error);

/**
 * Validates all trailer lookup entries and local FCompressedBuffer payloads.
 *
 * Counts local, referenced and virtualized entries. For local entries validates
 * the payload-data bounds, non-overlap of local ranges, FCompressedBuffer
 * header/magic/CRC/block table and agreement of stored CompressedSize/RawSize
 * with the encoded buffer. Referenced entries require nonnegative offsets and
 * are reported as external; virtualized entries require the INDEX_NONE offset
 * and all-ones compressed-size sentinels. Invalid access modes and structural
 * failures return LU_ERROR_MALFORMED_STRUCTURE without fabricating payloads.
 * No decompression is performed.
 */
LU_API lu_status lu_package_validate_trailer_payloads(const lu_package* package,
                                                      uint32_t* out_entry_count,
                                                      uint32_t* out_local_count,
                                                      uint32_t* out_referenced_count,
                                                      uint32_t* out_virtualized_count,
                                                      lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_TRAILER_PAYLOADS_H */
