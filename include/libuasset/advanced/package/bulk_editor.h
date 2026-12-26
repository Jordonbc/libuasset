#ifndef LIBUASSET_ADVANCED_PACKAGE_BULK_EDITOR_H
#define LIBUASSET_ADVANCED_PACKAGE_BULK_EDITOR_H

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Placement branch of a persisted FEditorBulkData record. */
typedef enum uasset_editor_bulk_branch {
    /** StoredInPackageTrailer: payload resolved by PayloadContentId in trailer. */
    UASSET_EDITOR_BULK_BRANCH_TRAILER = 0,
    /** IsVirtualized or IsCooked without trailer bit: no local payload bytes. */
    UASSET_EDITOR_BULK_BRANCH_VIRTUALIZED_OR_COOKED = 1,
    /** Legacy file reference (bit 2): raw or Zlib bytes at OffsetInFile. */
    UASSET_EDITOR_BULK_BRANCH_LEGACY_REFERENCE = 2,
    /** Workspace-domain reference (bit 8): FCompressedBuffer at OffsetInFile. */
    UASSET_EDITOR_BULK_BRANCH_WORKSPACE_REFERENCE = 3,
    /** Payload sidecar record (bit 1): 48+8 byte legacy path record with a
     * package-local OffsetInFile copy also duplicated in the sidecar. */
    UASSET_EDITOR_BULK_BRANCH_SIDECAR_LEGACY = 4,
    /** Stream position after OffsetInFile equals OffsetInFile; payload follows. */
    UASSET_EDITOR_BULK_BRANCH_SELF_CONTAINED_INLINE = 5,
    /** OffsetInFile points into the end-of-package additional-data region. */
    UASSET_EDITOR_BULK_BRANCH_ADDITIONAL_DATA = 6,
    /** Flags select no documented branch (external/inconsistent placement). */
    UASSET_EDITOR_BULK_BRANCH_UNKNOWN = 7
} uasset_editor_bulk_branch;

/**
 * Classified FEditorBulkData placement branch.
 *
 * The 48-byte fixed prefix and optional OffsetInFile are decoded with the same
 * rules as uasset_editor_bulk_data_decode. No payload bytes are decoded or
 * fabricated. The payload offset for self-contained/additional-data/sidecar/
 * legacy/workspace branches is the stored OffsetInFile; trailer and
 * virtualized/cooked branches locate payloads through package metadata.
 */
typedef struct uasset_editor_bulk_placement_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Placement branch (uasset_editor_bulk_branch). */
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
} uasset_editor_bulk_placement_info;

/**
 * Decodes an FEditorBulkData prefix and classifies its placement branch.
 *
 * `stream_position_after_record` is the stream position immediately after the
 * 48/56-byte prefix was read; comparing it with OffsetInFile distinguishes the
 * self-contained inline layout from the additional-data layout. Trailing
 * payload bytes are never consumed here. On failure outputs are unchanged.
 */
UASSET_API uasset_status uasset_editor_bulk_classify(uint8_t swapped, const uint8_t* data, size_t size,
                                         uint64_t stream_position_after_record,
                                         uasset_editor_bulk_placement_info* out, size_t* out_consumed,
                                         uasset_error* error);

/** Resolution outcome for a persisted FEditorBulkData record. */
typedef enum uasset_editor_bulk_resolution {
    /** Payload bytes were located in the package and validated. */
    UASSET_EDITOR_BULK_RESOLUTION_RESOLVED = 0,
    /** Trailer-backed record but the package has no trailer. */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_TRAILER_ABSENT = 1,
    /** Trailer-backed record but no lookup entry has its PayloadContentId. */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_TRAILER_ENTRY_ABSENT = 2,
    /** Trailer entry is Referenced: payload lives in an external file. */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_REFERENCED = 3,
    /** Trailer entry or record is Virtualized. */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_VIRTUALIZED = 4,
    /** Cooked or otherwise external record has no local payload bytes. */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_EXTERNAL = 5,
    /** Workspace-domain payload lives in an external workspace file. */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_WORKSPACE = 6,
    /**
     * Payload-sidecar record whose package-local copy cannot be read (for
     * example an unloaded package); the external .upayload companion remains
     * unresolved. Loaded packages validate the local OffsetInFile copy.
     */
    UASSET_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_SIDECAR = 7
} uasset_editor_bulk_resolution;

/**
 * Package-aware validation result for one persisted FEditorBulkData record.
 *
 * Structural flag-combination, prefix, stream-position, payload-size and
 * bounds diagnostics are reported as errors. Documented non-local payload
 * forms return UASSET_OK with an explicit unresolvable resolution value rather
 * than a structural error. For resolved payloads the raw payload offset and
 * stored payload length are reported; method-None raw payloads are verified
 * against PayloadContentId.
 */
typedef struct uasset_editor_bulk_validation_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Placement branch (uasset_editor_bulk_branch). */
    uint32_t branch;
    /** Resolution outcome (uasset_editor_bulk_resolution). */
    uint32_t resolution;
    /** Raw FEditorBulkData flags including unknown bits. */
    uint32_t flags;
    /** Nonzero when OffsetInFile is present and exposed below. */
    uint8_t has_offset_in_file;
    /** Nonzero when the raw payload was hashed and matched PayloadContentId. */
    uint8_t payload_content_id_verified;
    /** Nonzero when a matching package trailer lookup entry was found. */
    uint8_t has_trailer_entry;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Stored OffsetInFile when has_offset_in_file is nonzero. */
    int64_t offset_in_file;
    /** Stored payload raw byte size from the prefix. */
    int64_t payload_size;
    /** Matching trailer lookup entry index, or -1 when none matched. */
    int64_t trailer_entry_index;
    /** Absolute package-file offset of resolved raw payload bytes. */
    uint64_t payload_file_offset;
    /** Absolute package-file offset of the stored encoded payload span. */
    uint64_t stored_payload_offset;
    /** Stored encoded payload byte length starting at stored_payload_offset. */
    uint64_t stored_payload_size;
} uasset_editor_bulk_validation_info;

/**
 * Validates a persisted FEditorBulkData record in the context of a package.
 *
 * Decodes the 48-byte prefix and flag-derived optional OffsetInFile with the
 * same rules as uasset_editor_bulk_classify, then validates documented flag
 * combinations and bounds. `stream_position_after_record` is the absolute
 * package-file position immediately after the prefix was read; it must not
 * precede the prefix end and is compared with OffsetInFile to classify the
 * self-contained inline versus additional-data layouts.
 *
 * For StoredInPackageTrailer records the matching trailer lookup entry is
 * found by raw 20-byte PayloadContentId. Record PayloadSize is checked against
 * the entry RawSize before non-local outcomes. Local method-None payloads have
 * their stored bounds, RawSize/CompressedSize and BLAKE3 content identifier
 * verified against the raw bytes. Compressed methods are reported as
 * UASSET_ERROR_UNSUPPORTED_COMPRESSION rather than decompressed. Missing trailers,
 * missing lookup entries, and documented Referenced/Virtualized/external/
 * workspace forms succeed with an explicit unresolvable resolution outcome
 * instead of a structural error. Payload-sidecar records validate their
 * package-local OffsetInFile copy when the package is loaded and report the
 * unresolvable sidecar outcome only when local bytes are unavailable.
 * File-offset branches validate OffsetInFile and payload bounds against the
 * tightened package payload region; self-contained inline records are bounded
 * by their owning export SerialSize. Unknown flag bits are preserved and
 * accepted. Transient flag bits are reported by decode and ignored as
 * load-cleared. No payload bytes are fabricated or returned; on failure
 * outputs are unchanged. For resolved FCompressedBuffer payloads,
 * stored_payload_offset/stored_payload_size span the stored buffer and
 * payload_file_offset points at the raw payload after the 64-byte header;
 * legacy raw payloads report both offsets at the raw bytes.
 *
 * @param package Non-NULL live package handle.
 * @param swapped Nonzero when multi-byte prefix fields use byte-swapped encoding.
 * @param data Input bytes starting at the record prefix; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param stream_position_after_record Absolute package-file position after the prefix.
 * @param out Required destination receiving validation metadata on success.
 * @param out_consumed Required destination receiving the prefix byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK for structurally valid/resolvable or explicitly unresolvable
 *         records, UASSET_ERROR_INVALID_ARGUMENT, UASSET_ERROR_UNSUPPORTED_COMPRESSION,
 *         UASSET_ERROR_HASH_MISMATCH, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_package_validate_editor_bulk_data(const uasset_package* package, uint8_t swapped,
                                                      const uint8_t* data, size_t size,
                                                      uint64_t stream_position_after_record,
                                                      uasset_editor_bulk_validation_info* out,
                                                      size_t* out_consumed, uasset_error* error);

/**
 * Validates placement/form support for one generic FBulkData record.
 *
 * Rejects the documented unsupported cooked/split/workspace/compressed forms:
 * SerializeCompressedZLIB -> UASSET_ERROR_UNSUPPORTED_COMPRESSION;
 * PayloadInSeparateFile (.ubulk/.uptnl/.m.ubulk boundary) ->
 * UASSET_ERROR_UNSUPPORTED_SEGMENT; MemoryMappedPayload -> UASSET_ERROR_UNSUPPORTED_COOKED;
 * DuplicateNonOptionalPayload and WorkspaceDomainPayload ->
 * UASSET_ERROR_UNSUPPORTED_OPERATION; persisted runtime-only flag bits
 * (UsesIoDispatcher 0x80000000, DataIsMemoryMapped 0x40000000,
 * HasAsyncReadPending 0x20000000, AlwaysAllowDiscard 0x10000000) ->
 * UASSET_ERROR_MALFORMED_STRUCTURE. Unknown non-runtime flags are preserved and
 * accepted.
 * Inline and end-of-package forms are supported by this check; use
 * uasset_package_validate_bulk_record for package-range resolution.
 */
UASSET_API uasset_status uasset_bulk_record_validate_placement_support(const uasset_bulk_record_info* record,
                                                           uasset_error* error);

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
UASSET_API uasset_status uasset_editor_bulk_legacy_conversion_flags(uint32_t legacy_bulk_flags,
                                                        uint8_t legacy_key_was_guid_derived,
                                                        uint32_t* out_editor_flags,
                                                        uasset_error* error);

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
UASSET_API uasset_status uasset_package_validate_bulk_record(const uasset_package* package, uint32_t export_index,
                                                 const uasset_bulk_record_info* record,
                                                 uint64_t record_offset,
                                                 uint64_t* out_payload_file_offset,
                                                 uint64_t* out_payload_size, uasset_error* error);

/**
 * Borrows the raw payload bytes of one validated local FBulkData record.
 *
 * Uses the same placement, bounds, end-tag and unsupported-form validation as
 * uasset_package_validate_bulk_record. Only uncompressed inline and end-of-package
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
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, UASSET_ERROR_UNSUPPORTED_* or
 *         UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_package_get_bulk_payload(const uasset_package* package, uint32_t export_index,
                                             const uasset_bulk_record_info* record,
                                             uint64_t record_offset, const uint8_t** out_data,
                                             size_t* out_size, uasset_error* error);

/**
 * Computes the persisted PayloadContentId FIoHash for caller-provided bytes.
 *
 * The 20-byte output is the BLAKE3 20-byte digest prefix of the raw payload
 * bytes, matching package-aware content-id verification. data may be NULL only
 * when size is zero. out_content_id is unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_editor_bulk_payload_content_id(const uint8_t* data, size_t size,
                                                   uint8_t out_content_id[20], uasset_error* error);

/**
 * Encodes one persistent FEditorBulkData fixed prefix.
 *
 * Transient flags (HasRegistered, IsTornOff, WasDetached) and
 * LegacyKeyWasGuidDerived are cleared. Conflicting persisted flags, negative
 * PayloadSize/OffsetInFile and inconsistent OffsetInFile presence are rejected.
 * No payload bytes are emitted. Output bytes are written only on success.
 *
 * @param info Non-NULL metadata to encode.
 * @param swapped Nonzero for byte-swapped multi-byte fields.
 * @param out Required destination buffer.
 * @param out_capacity Destination byte capacity (at least 56).
 * @param out_consumed Required destination receiving 48 or 56.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_editor_bulk_data_encode(const uasset_editor_bulk_data_info* info, uint8_t swapped,
                                            uint8_t* out, size_t out_capacity, size_t* out_consumed,
                                            uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_BULK_EDITOR_H */
