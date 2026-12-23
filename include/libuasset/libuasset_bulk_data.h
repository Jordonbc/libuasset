#ifndef LIBUASSET_LIBUASSET_BULK_DATA_H
#define LIBUASSET_LIBUASSET_BULK_DATA_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * FBulkData / FBulkMetaResource flag values.
 * Unknown bits are preserved in flags and reported through has_unknown_flags.
 */
#define LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE 0x00000001U
#define LU_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB 0x00000002U
#define LU_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION 0x00000004U
#define LU_BULK_FLAG_SINGLE_USE 0x00000008U
#define LU_BULK_FLAG_UNUSED 0x00000020U
#define LU_BULK_FLAG_FORCE_INLINE_PAYLOAD 0x00000040U
#define LU_BULK_FLAG_FORCE_STREAM_PAYLOAD 0x00000080U
#define LU_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE 0x00000100U
#define LU_BULK_FLAG_SERIALIZE_COMPRESSED_BIT_WINDOW 0x00000200U
#define LU_BULK_FLAG_FORCE_NOT_INLINE_PAYLOAD 0x00000400U
#define LU_BULK_FLAG_OPTIONAL_PAYLOAD 0x00000800U
#define LU_BULK_FLAG_MEMORY_MAPPED_PAYLOAD 0x00001000U
#define LU_BULK_FLAG_SIZE_64BIT 0x00002000U
#define LU_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD 0x00004000U
#define LU_BULK_FLAG_BAD_DATA_VERSION 0x00008000U
#define LU_BULK_FLAG_NO_OFFSET_FIX_UP 0x00010000U
#define LU_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD 0x00020000U
#define LU_BULK_FLAG_LAZY_LOADABLE 0x00040000U

/*
 * FEditorBulkData persisted flag values.
 */
#define LU_EDITOR_BULK_FLAG_IS_VIRTUALIZED 0x00000001U
#define LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE 0x00000002U
#define LU_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE 0x00000004U
#define LU_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED 0x00000008U
#define LU_EDITOR_BULK_FLAG_DISABLE_PAYLOAD_COMPRESSION 0x00000010U
#define LU_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED 0x00000020U
#define LU_EDITOR_BULK_FLAG_HAS_REGISTERED 0x00000040U
#define LU_EDITOR_BULK_FLAG_IS_TORN_OFF 0x00000080U
#define LU_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN 0x00000100U
#define LU_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER 0x00000200U
#define LU_EDITOR_BULK_FLAG_IS_COOKED 0x00000400U
#define LU_EDITOR_BULK_FLAG_WAS_DETACHED 0x00000800U

/**
 * Derived payload placement classification for a generic bulk record.
 */
typedef enum lu_bulk_placement {
    /** No flags are set, so no placement is indicated. */
    LU_BULK_PLACEMENT_NONE = 0,
    /** Payload immediately follows the record (ForceInlinePayload). */
    LU_BULK_PLACEMENT_INLINE = 1,
    /** Payload is stored in the package's end-of-package bulk region. */
    LU_BULK_PLACEMENT_END_OF_PACKAGE = 2,
    /** Payload is stored in a separate sidecar/cooked file. */
    LU_BULK_PLACEMENT_SEPARATE_FILE = 3,
    /** Payload belongs to a workspace-domain store. */
    LU_BULK_PLACEMENT_WORKSPACE_DOMAIN = 4,
    /** Flags are nonzero but do not select a known placement. */
    LU_BULK_PLACEMENT_UNKNOWN = 5
} lu_bulk_placement;

/**
 * Decoded FBulkData / FBulkMetaResource metadata record.
 *
 * This is metadata only; no payload bytes are decoded or fabricated.
 */
typedef struct lu_bulk_record_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Raw bulk data flags, including any unknown bits. */
    uint32_t flags;
    /** Element count; validated to be nonnegative. */
    int64_t element_count;
    /** Serialized payload byte size on disk; validated to be nonnegative. */
    int64_t size_on_disk;
    /** Signed payload offset field as stored on the wire. */
    int64_t offset;
    /** Nonzero when the BadDataVersion extension is present. */
    uint8_t has_bad_data_version;
    /** Reserved padding; zero. */
    uint8_t reserved0;
    /** Deprecated BadDataVersionDummy value when has_bad_data_version is set. */
    uint16_t bad_data_version;
    /** Nonzero when the DuplicateNonOptionalPayload extension is present. */
    uint8_t has_duplicate;
    /** Reserved padding; zero. */
    uint8_t reserved1;
    /** Duplicate payload flags when has_duplicate is nonzero. */
    uint32_t duplicate_flags;
    /** Always-32-bit duplicate payload size when has_duplicate is nonzero. */
    int32_t duplicate_size_on_disk;
    /** Always-64-bit duplicate payload offset when has_duplicate is nonzero. */
    int64_t duplicate_offset;
    /** Derived placement classification (lu_bulk_placement value). */
    uint32_t placement;
    /** Nonzero when SerializeCompressedZLIB is set in flags. */
    uint8_t is_compressed;
    /** Nonzero when flags contain bits outside the documented flag set. */
    uint8_t has_unknown_flags;
    /** Reserved padding; zero. */
    uint16_t reserved2;
} lu_bulk_record_info;

/**
 * Decoded persistent FEditorBulkData prefix metadata.
 *
 * The optional OffsetInFile field is exposed only when present according to
 * the stored flags. Documented flag bits are exposed both in raw flags and as
 * semantic booleans; unknown bits remain only in flags. Trailing payload bytes
 * are not decoded or fabricated.
 */
typedef struct lu_editor_bulk_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Raw FEditorBulkData flags, including any unknown bits. */
    uint32_t flags;
    /** BulkDataId FGuid words in logical A, B, C, D order. */
    uint32_t bulk_data_id_words[4];
    /** Raw 20-byte PayloadContentId FIoHash bytes (not byte-swapped). */
    uint8_t payload_content_id[20];
    /** Serialized payload byte size; validated to be nonnegative. */
    int64_t payload_size;
    /** Nonzero when OffsetInFile is present in the record. */
    uint8_t has_offset_in_file;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
    /** Stored OffsetInFile value when has_offset_in_file is nonzero. */
    int64_t offset_in_file;
    /** Nonzero when flags contain bits outside the documented flag set. */
    uint8_t has_unknown_flags;
    /** Nonzero when any transient flag bit is present in flags. */
    uint8_t is_transient_flags_present;
    /** Nonzero when IsVirtualized (0x0001) is set. */
    uint8_t is_virtualized;
    /** Nonzero when HasPayloadSidecarFile (0x0002) is set. */
    uint8_t has_payload_sidecar_file;
    /** Nonzero when ReferencesLegacyFile (0x0004) is set. */
    uint8_t references_legacy_file;
    /** Nonzero when LegacyFileIsCompressed (0x0008) is set. */
    uint8_t legacy_file_is_compressed;
    /** Nonzero when DisablePayloadCompression (0x0010) is set. */
    uint8_t disable_payload_compression;
    /** Nonzero when LegacyKeyWasGuidDerived (0x0020) is set. */
    uint8_t legacy_key_was_guid_derived;
    /** Nonzero when HasRegistered (0x0040) is set. */
    uint8_t has_registered;
    /** Nonzero when IsTornOff (0x0080) is set. */
    uint8_t is_torn_off;
    /** Nonzero when ReferencesWorkspaceDomain (0x0100) is set. */
    uint8_t references_workspace_domain;
    /** Nonzero when StoredInPackageTrailer (0x0200) is set. */
    uint8_t stored_in_package_trailer;
    /** Nonzero when IsCooked (0x0400) is set. */
    uint8_t is_cooked;
    /** Nonzero when WasDetached (0x0800) is set. */
    uint8_t was_detached;
    /** Reserved padding; zero. */
    uint8_t reserved2[2];
} lu_editor_bulk_data_info;

/**
 * Decodes one FBulkData/FBulkMetaResource record from raw bytes.
 *
 * Field widths follow the Size64Bit flag; BadDataVersion and duplicate
 * extensions are read in wire order. Multi-byte fields honor swapped. The
 * call succeeds for compressed records and exposes the flag; it never decodes
 * or fabricates payload bytes. On failure neither out nor out_consumed is
 * modified and a structured error is written when error is non-NULL.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required destination receiving decoded metadata on success.
 * @param out_consumed Required destination receiving exact record byte count.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT for null/grossly invalid
 *         arguments, or LU_ERROR_MALFORMED_STRUCTURE for truncation or
 *         negative ElementCount/SizeOnDisk.
 */
LU_API lu_status lu_bulk_record_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                       lu_bulk_record_info* out, size_t* out_consumed,
                                       lu_error* error);

/**
 * Checks whether payload decoding/validation is supported for a bulk record.
 *
 * Record decoding itself succeeds for compressed records. This helper lets a
 * caller ask whether the flagged payload could be passed through a raw payload
 * path. Compressed payload decoding is intentionally unimplemented.
 *
 * @param record Non-NULL decoded or caller-populated bulk record metadata.
 * @param error Optional structured error output.
 * @return LU_OK for a record without the compression flag or runtime-only
 *         bits, LU_ERROR_INVALID_ARGUMENT for NULL record,
 *         LU_ERROR_UNSUPPORTED_COMPRESSION when SerializeCompressedZLIB is
 *         set, or LU_ERROR_MALFORMED_STRUCTURE when persisted flags contain
 *         documented runtime-only bits.
 */
LU_API lu_status lu_bulk_record_validate_payload_support(const lu_bulk_record_info* record,
                                                         lu_error* error);

/** Legacy compressed bulk stream framing version. */
typedef enum lu_bulk_compressed_format {
    /** Version 1 legacy framing: package-file tag header; Zlib chunks assumed. */
    LU_BULK_COMPRESSED_FORMAT_LEGACY_V1 = 1,
    /** Version 2 framing: compressor FName and summary FCompressedChunkInfo. */
    LU_BULK_COMPRESSED_FORMAT_V2 = 2
} lu_bulk_compressed_format;

/**
 * Decoded legacy compressed bulk framing metadata up to unresolved framing.
 *
 * Only the first FCompressedChunkInfo header, the v2 compressor FName and the
 * v2 summary FCompressedChunkInfo are decoded. Per-chunk info entries and
 * compressed chunk bytes remain opaque because exact v2 chunk framing
 * validation is unresolved in the reference documents.
 */
typedef struct lu_bulk_compressed_framing_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Framing version (lu_bulk_compressed_format). */
    uint32_t format;
    /** Detected chunk size, including the legacy 131072 fallback. */
    int64_t chunk_size;
    /** Summary total compressed bytes field (v2 only). */
    int64_t summary_compressed_size;
    /** Summary total uncompressed bytes field (v2 only). */
    int64_t summary_uncompressed_size;
    /** Nonzero when the v2 compressor FName was present. */
    uint8_t has_compressor_name;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Stored v2 compressor FName reference (raw, not resolved). */
    lu_name_ref compressor_name;
    /** Byte offset where the unresolved opaque tail begins. */
    uint64_t opaque_tail_offset;
    /** Byte length of the unresolved opaque tail. */
    uint64_t opaque_tail_size;
} lu_bulk_compressed_framing_info;

/**
 * Decodes legacy compressed bulk header/summary framing metadata.
 *
 * Recognizes the documented v1/v2 first FCompressedChunkInfo tag/chunk size
 * and, for v2, reads the compressor FName and summary FCompressedChunkInfo.
 * Version 1 stops after its first header pair with no compressor name (Zlib
 * assumed). Per-chunk info entries and compressed chunk data remain opaque
 * because exact v2 chunk framing validation is unresolved; no decompression,
 * codec work or unverified chunk-table assumptions are performed. Outputs are
 * unchanged on failure.
 *
 * @param swapped Nonzero when multi-byte framing fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required destination receiving decoded metadata on success.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT, or LU_ERROR_MALFORMED_STRUCTURE.
 */
LU_API lu_status lu_bulk_compressed_framing_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size,
                                                   lu_bulk_compressed_framing_info* out,
                                                   lu_error* error);

/**
 * Decodes one persistent FEditorBulkData prefix from raw bytes.
 *
 * The fixed prefix is 48 bytes; OffsetInFile follows only when none of
 * StoredInPackageTrailer, IsVirtualized or IsCooked is set. The compressed
 * payload bytes and any payload body are never decoded by this function. On
 * failure neither out nor out_consumed is modified.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required destination receiving decoded metadata on success.
 * @param out_consumed Required destination receiving prefix/offset byte count.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT, or LU_ERROR_MALFORMED_STRUCTURE
 *         for truncation or negative PayloadSize.
 */
LU_API lu_status lu_editor_bulk_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            lu_editor_bulk_data_info* out, size_t* out_consumed,
                                            lu_error* error);

/**
 * Resolves and range-validates a record's payload file offset.
 *
 * Inline, separate-file and workspace-domain records are rejected as
 * unsupported. End-of-package records add the package's BulkDataStartOffset
 * unless NoOffsetFixUp is set for a pre-UE5-1009 package, where the stored
 * offset is already absolute. Negative offsets or sizes, arithmetic overflow,
 * offsets before the bulk data region, a missing bulk region and a payload span
 * extending past the package payload region (bounded by the trailing end tag
 * when present and otherwise by the file size) are rejected as malformed. The
 * payload may end exactly at the region end, and a zero-size payload is valid
 * at the region end. On failure out_file_offset is unchanged.
 *
 * @param package Non-NULL package handle; range checks use loaded source bytes.
 * @param record Non-NULL decoded bulk record metadata.
 * @param out_file_offset Required destination receiving the resolved offset.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT,
 *         LU_ERROR_UNSUPPORTED_OPERATION, or LU_ERROR_MALFORMED_STRUCTURE.
 */
LU_API lu_status lu_package_resolve_bulk_payload_offset(const lu_package* package,
                                                        const lu_bulk_record_info* record,
                                                        uint64_t* out_file_offset, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_BULK_DATA_H */
