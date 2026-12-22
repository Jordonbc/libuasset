#ifndef LIBUASSET_LIBUASSET_BULK_EDITOR_H
#define LIBUASSET_LIBUASSET_BULK_EDITOR_H

#include "libuasset.h"
#include "libuasset_bulk_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Placement branch of a persisted FEditorBulkData record. */
typedef enum lu_editor_bulk_branch {
    /** StoredInPackageTrailer: payload resolved by PayloadContentId in trailer. */
    LU_EDITOR_BULK_BRANCH_TRAILER = 0,
    /** IsVirtualized or IsCooked without trailer bit: no local payload bytes. */
    LU_EDITOR_BULK_BRANCH_VIRTUALIZED_OR_COOKED = 1,
    /** Legacy file reference (bit 2): raw or Zlib bytes at OffsetInFile. */
    LU_EDITOR_BULK_BRANCH_LEGACY_REFERENCE = 2,
    /** Workspace-domain reference (bit 8): FCompressedBuffer at OffsetInFile. */
    LU_EDITOR_BULK_BRANCH_WORKSPACE_REFERENCE = 3,
    /** Payload sidecar record (bit 1): 48+8 byte legacy path record. */
    LU_EDITOR_BULK_BRANCH_SIDECAR_LEGACY = 4,
    /** Stream position after OffsetInFile equals OffsetInFile; payload follows. */
    LU_EDITOR_BULK_BRANCH_SELF_CONTAINED_INLINE = 5,
    /** OffsetInFile points into the end-of-package additional-data region. */
    LU_EDITOR_BULK_BRANCH_ADDITIONAL_DATA = 6,
    /** Flags select no documented branch (external/inconsistent placement). */
    LU_EDITOR_BULK_BRANCH_UNKNOWN = 7
} lu_editor_bulk_branch;

/**
 * Classified FEditorBulkData placement branch.
 *
 * The 48-byte fixed prefix and optional OffsetInFile are decoded with the same
 * rules as lu_editor_bulk_data_decode. No payload bytes are decoded or
 * fabricated. The payload offset for self-contained/additional-data/sidecar/
 * legacy/workspace branches is the stored OffsetInFile; trailer and
 * virtualized/cooked branches locate payloads through package metadata.
 */
typedef struct lu_editor_bulk_placement_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Placement branch (lu_editor_bulk_branch). */
    uint32_t branch;
    /** Raw FEditorBulkData flags including unknown bits. */
    uint32_t flags;
    /** Nonzero when OffsetInFile is present and exposed below. */
    uint8_t has_offset_in_file;
    /** Nonzero when both StoredInPackageTrailer and IsVirtualized are set. */
    uint8_t has_conflicting_trailer_virtualized_flags;
    /** Nonzero when legacy referenced payload uses a Zlib stream. */
    uint8_t legacy_file_is_compressed;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Stored OffsetInFile when has_offset_in_file is nonzero. */
    int64_t offset_in_file;
    /** Serialized raw payload size. */
    int64_t payload_size;
    /** Borrowed payload starts at offset_in_file (except record-adjacent case). */
    uint8_t payload_at_offset_in_file;
    /** Nonzero when payload lookup requires package trailer/PayloadContentId. */
    uint8_t requires_trailer_lookup;
    /** Nonzero when payload is stored externally/workspace/virtualized. */
    uint8_t requires_external_source;
    /** Reserved padding; zero. */
    uint8_t reserved2;
} lu_editor_bulk_placement_info;

/**
 * Decodes an FEditorBulkData prefix and classifies its placement branch.
 *
 * `stream_position_after_record` is the stream position immediately after the
 * 48/56-byte prefix was read; comparing it with OffsetInFile distinguishes the
 * self-contained inline layout from the additional-data layout. Trailing
 * payload bytes are never consumed here. On failure outputs are unchanged.
 */
LU_API lu_status lu_editor_bulk_classify(uint8_t swapped, const uint8_t* data, size_t size,
                                         uint64_t stream_position_after_record,
                                         lu_editor_bulk_placement_info* out,
                                         size_t* out_consumed, lu_error* error);

/**
 * Validates placement/form support for one generic FBulkData record.
 *
 * Rejects the documented unsupported cooked/split/workspace/compressed forms:
 * SerializeCompressedZLIB -> LU_ERROR_UNSUPPORTED_COMPRESSION;
 * PayloadInSeparateFile (.ubulk/.uptnl/.m.ubulk boundary) ->
 * LU_ERROR_UNSUPPORTED_SEGMENT; MemoryMappedPayload -> LU_ERROR_UNSUPPORTED_COOKED;
 * DuplicateNonOptionalPayload and WorkspaceDomainPayload ->
 * LU_ERROR_UNSUPPORTED_OPERATION. Unknown flags are preserved and accepted.
 * Inline and end-of-package forms are supported by this check; use
 * lu_package_validate_bulk_record for package-range resolution.
 */
LU_API lu_status lu_bulk_record_validate_placement_support(const lu_bulk_record_info* record,
                                                           lu_error* error);

/**
 * Derives converted FEditorBulkData flags from a legacy FBulkData record.
 *
 * Sets ReferencesLegacyFile (bit 2), sets LegacyFileIsCompressed (bit 3) when
 * the legacy record carried SerializeCompressedZLIB or otherwise sets
 * DisablePayloadCompression (bit 4), and sets LegacyKeyWasGuidDerived (bit 5)
 * when requested. BulkDataId and placeholder PayloadContentId derivation
 * algorithms are not specified by the format documents; callers preserve or
 * supply them separately.
 */
LU_API lu_status lu_editor_bulk_legacy_conversion_flags(uint32_t legacy_bulk_flags,
                                                        uint8_t legacy_key_was_guid_derived,
                                                        uint32_t* out_editor_flags,
                                                        lu_error* error);

/**
 * Validates a decoded FBulkData record and resolves its payload file span.
 *
 * `record_offset` is the record's byte offset relative to the export payload
 * whose index is export_index. Inline payloads must fit inside the export
 * payload immediately after the record; their file offset is derived from the
 * export payload file offset. End-of-package payloads use the package
 * BulkDataStartOffset/NoOffsetFixUp rules and must fit before the package end
 * tag. Compressed, duplicate-extension, memory-mapped, separate-file and
 * workspace-domain forms are rejected as unsupported rather than treated as
 * raw inline/file payloads. On failure outputs are unchanged.
 */
LU_API lu_status lu_package_validate_bulk_record(const lu_package* package, uint32_t export_index,
                                                 const lu_bulk_record_info* record,
                                                 uint64_t record_offset,
                                                 uint64_t* out_payload_file_offset,
                                                 uint64_t* out_payload_size, lu_error* error);

/**
 * Borrows the raw payload bytes of one validated local FBulkData record.
 *
 * Uses the same placement, bounds, end-tag and unsupported-form validation as
 * lu_package_validate_bulk_record. Only uncompressed inline and end-of-package
 * records whose payload lies inside the package/export bytes are exposed;
 * compressed, duplicate, memory-mapped, separate-file, workspace-domain and
 * unplaced records are rejected without returning bytes. The borrowed view is
 * owned by the package and is never freed by the caller; copy bytes before
 * mutating or releasing the package. Zero-size payloads succeed with out_data
 * NULL and size zero. Outputs are unchanged on failure. No payload decoding,
 * decompression or copying is performed.
 *
 * @param package Non-NULL live package handle.
 * @param export_index Export whose payload contains the record.
 * @param record Non-NULL decoded generic bulk record metadata.
 * @param record_offset Record byte offset relative to the export payload.
 * @param out_data Required destination receiving borrowed payload bytes.
 * @param out_size Required destination receiving payload byte count.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT, LU_ERROR_UNSUPPORTED_* or
 *         LU_ERROR_MALFORMED_STRUCTURE.
 */
LU_API lu_status lu_package_get_bulk_payload(const lu_package* package, uint32_t export_index,
                                             const lu_bulk_record_info* record,
                                             uint64_t record_offset, const uint8_t** out_data,
                                             size_t* out_size, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_BULK_EDITOR_H */
