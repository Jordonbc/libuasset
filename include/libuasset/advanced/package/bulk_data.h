// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_BULK_DATA_H
#define LIBUASSET_ADVANCED_PACKAGE_BULK_DATA_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * FBulkData / FBulkMetaResource flag values.
 * Unknown bits are preserved in flags and reported through has_unknown_flags.
 */
#define UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE 0x00000001U
#define UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB 0x00000002U
#define UASSET_BULK_FLAG_FORCE_SINGLE_ELEMENT_SERIALIZATION 0x00000004U
#define UASSET_BULK_FLAG_SINGLE_USE 0x00000008U
#define UASSET_BULK_FLAG_UNUSED 0x00000020U
#define UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD 0x00000040U
#define UASSET_BULK_FLAG_FORCE_STREAM_PAYLOAD 0x00000080U
#define UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE 0x00000100U
#define UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_BIT_WINDOW 0x00000200U
#define UASSET_BULK_FLAG_FORCE_NOT_INLINE_PAYLOAD 0x00000400U
#define UASSET_BULK_FLAG_OPTIONAL_PAYLOAD 0x00000800U
#define UASSET_BULK_FLAG_MEMORY_MAPPED_PAYLOAD 0x00001000U
#define UASSET_BULK_FLAG_SIZE_64BIT 0x00002000U
#define UASSET_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD 0x00004000U
#define UASSET_BULK_FLAG_BAD_DATA_VERSION 0x00008000U
#define UASSET_BULK_FLAG_NO_OFFSET_FIX_UP 0x00010000U
#define UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD 0x00020000U
#define UASSET_BULK_FLAG_LAZY_LOADABLE 0x00040000U

/*
 * FEditorBulkData persisted flag values.
 */
#define UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED 0x00000001U
#define UASSET_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE 0x00000002U
#define UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE 0x00000004U
#define UASSET_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED 0x00000008U
#define UASSET_EDITOR_BULK_FLAG_DISABLE_PAYLOAD_COMPRESSION 0x00000010U
#define UASSET_EDITOR_BULK_FLAG_LEGACY_KEY_WAS_GUID_DERIVED 0x00000020U
#define UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED 0x00000040U
#define UASSET_EDITOR_BULK_FLAG_IS_TORN_OFF 0x00000080U
#define UASSET_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN 0x00000100U
#define UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER 0x00000200U
#define UASSET_EDITOR_BULK_FLAG_IS_COOKED 0x00000400U
#define UASSET_EDITOR_BULK_FLAG_WAS_DETACHED 0x00000800U

/**
 * Derived payload placement classification for a generic bulk record.
 */
typedef enum uasset_bulk_placement {
    /** No flags are set, so no placement is indicated. */
    UASSET_BULK_PLACEMENT_NONE = 0,
    /** Payload immediately follows the record (ForceInlinePayload). */
    UASSET_BULK_PLACEMENT_INLINE = 1,
    /** Payload is stored in the package's end-of-package bulk region. */
    UASSET_BULK_PLACEMENT_END_OF_PACKAGE = 2,
    /** Payload is stored in a separate sidecar/cooked file. */
    UASSET_BULK_PLACEMENT_SEPARATE_FILE = 3,
    /** Payload belongs to a workspace-domain store. */
    UASSET_BULK_PLACEMENT_WORKSPACE_DOMAIN = 4,
    /** Flags are nonzero but do not select a known placement. */
    UASSET_BULK_PLACEMENT_UNKNOWN = 5
} uasset_bulk_placement;

/**
 * Decoded FBulkData / FBulkMetaResource metadata record.
 *
 * This is metadata only; no payload bytes are decoded or fabricated.
 */
typedef struct uasset_bulk_record_info {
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
    /** Derived placement classification (uasset_bulk_placement value). */
    uint32_t placement;
    /** Nonzero when SerializeCompressedZLIB is set in flags. */
    uint8_t is_compressed;
    /** Nonzero when flags contain bits outside the documented flag set. */
    uint8_t has_unknown_flags;
    /** Reserved padding; zero. */
    uint16_t reserved2;
} uasset_bulk_record_info;

/** Extended duplicate-size marker set when duplicate_size_on_disk_64 exceeds int32. */
#define UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY 0x00000001U

/**
 * Extended FBulkData/FBulkMetaResource record with 64-bit DuplicateSizeOnDisk.
 *
 * Starts with the exact uasset_bulk_record_info layout for ABI stability.
 * When decoding a Size64Bit record whose duplicate size exceeds int32,
 * duplicate_size_on_disk is zero, duplicate_size_on_disk_64 holds the full
 * value, and reserved3 carries UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY.
 */
typedef struct uasset_bulk_record_info_ext {
    /** Legacy prefix; its duplicate_size_on_disk mirrors int32-representable values. */
    uasset_bulk_record_info base;
    /** Full-width DuplicateSizeOnDisk (int64 on the wire when Size64Bit is set). */
    int64_t duplicate_size_on_disk_64;
    /** Nonzero marker bits; UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY when the value exceeds int32. */
    uint32_t reserved3;
} uasset_bulk_record_info_ext;

/**
 * Decoded persistent FEditorBulkData prefix metadata.
 *
 * The optional OffsetInFile field is exposed only when present according to
 * the stored flags. Documented flag bits are exposed both in raw flags and as
 * semantic booleans; unknown bits remain only in flags. Trailing payload bytes
 * are not decoded or fabricated.
 */
typedef struct uasset_editor_bulk_data_info {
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
} uasset_editor_bulk_data_info;

/**
 * Decodes one FBulkData/FBulkMetaResource record from raw bytes.
 *
 * Field widths follow the Size64Bit flag, including DuplicateSizeOnDisk
 * (int32 when clear, int64 when set); BadDataVersion and duplicate extensions
 * are read in wire order. Duplicate sizes exceeding int32 cannot be represented
 * in this stable ABI and are rejected with UASSET_ERROR_UNSUPPORTED_OPERATION;
 * use uasset_bulk_record_decode_ext for full 64-bit duplicate sizes.
 * Multi-byte fields honor swapped. The call succeeds for compressed records
 * and exposes the flag; it never decodes or fabricates payload bytes. On
 * failure neither out nor out_consumed is modified and a structured error is
 * written when error is non-NULL.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required destination receiving decoded metadata on success.
 * @param out_consumed Required destination receiving exact record byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for null/grossly invalid
 *         arguments, UASSET_ERROR_MALFORMED_STRUCTURE for truncation or
 *         negative ElementCount/SizeOnDisk, or
 *         UASSET_ERROR_UNSUPPORTED_OPERATION for a duplicate size exceeding int32.
 */
UASSET_API uasset_status uasset_bulk_record_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uasset_bulk_record_info* out,
                                                   size_t* out_consumed, uasset_error* error);

/**
 * Decodes one bulk record with full 64-bit DuplicateSizeOnDisk support.
 *
 * Struct_size must be zero or at least sizeof(uasset_bulk_record_info_ext).
 * When Size64Bit is set, duplicate_size_on_disk_64 holds the full signed
 * DuplicateSizeOnDisk; base.duplicate_size_on_disk mirrors it when it fits in
 * int32 and is zero otherwise. UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY is set in
 * reserved3 when the value cannot fit in int32. On failure neither out nor
 * out_consumed is modified.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required destination receiving extended decoded metadata on success.
 * @param out_consumed Required destination receiving exact record byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_bulk_record_decode_ext(uint8_t swapped, const uint8_t* data,
                                                       size_t size,
                                                       uasset_bulk_record_info_ext* out,
                                                       size_t* out_consumed, uasset_error* error);

/**
 * Checks whether payload decoding/validation is supported for a bulk record.
 *
 * Record decoding itself succeeds for compressed records. This helper lets a
 * caller ask whether the flagged payload could be passed through a raw payload
 * path. Compressed payload decoding is intentionally unimplemented.
 *
 * @param record Non-NULL decoded or caller-populated bulk record metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK for a record without the compression flag or runtime-only
 *         bits, UASSET_ERROR_INVALID_ARGUMENT for NULL record,
 *         UASSET_ERROR_UNSUPPORTED_COMPRESSION when SerializeCompressedZLIB is
 *         set, or UASSET_ERROR_MALFORMED_STRUCTURE when persisted flags contain
 *         documented runtime-only bits.
 */
UASSET_API uasset_status uasset_bulk_record_validate_payload_support(
    const uasset_bulk_record_info* record, uasset_error* error);

/** Legacy compressed bulk stream framing version. */
typedef enum uasset_bulk_compressed_format {
    /** Version 1 legacy framing: package-file tag header; Zlib chunks assumed. */
    UASSET_BULK_COMPRESSED_FORMAT_LEGACY_V1 = 1,
    /** Version 2 framing: compressor FName and summary FCompressedChunkInfo. */
    UASSET_BULK_COMPRESSED_FORMAT_V2 = 2
} uasset_bulk_compressed_format;

/**
 * Decoded legacy compressed bulk framing metadata.
 *
 * The whole v1/v2 stream is structurally validated (header, chunk size, v2
 * compressor name, summary, chunk table and end-of-stream); the stored v2
 * compressor name index is reported in compressor_name and the ABI-preserved
 * opaque_tail_offset is the consumed stream length with opaque_tail_size zero.
 */
typedef struct uasset_bulk_compressed_framing_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Framing version (uasset_bulk_compressed_format). */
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
    uasset_name_ref compressor_name;
    /** Consumed stream length (ABI-preserved; equals the whole stream). */
    uint64_t opaque_tail_offset;
    /** Unresolved tail length (ABI-preserved; zero after validation). */
    uint64_t opaque_tail_size;
} uasset_bulk_compressed_framing_info;

/**
 * Decodes legacy compressed bulk framing metadata with full structural validation.
 *
 * Recognizes the v1/v2 tag (both byte orders), validates chunk-size bounds,
 * the v2 compressor name index/string mapping, summary bounds, the chunk table
 * (count ceil(total/chunk_size), non-negative sizes, sums equal to the summary)
 * and end-of-stream with no trailing bytes. No decompression is performed. The
 * stored v2 compressor name index is reported in compressor_name.index with
 * compressor_name.number zero. Outputs are unchanged on failure.
 *
 * @param swapped Nonzero when framing fields use byte-swapped encoding.
 * @param data Input bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param out Required destination receiving decoded metadata on success.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT,
 *         UASSET_ERROR_UNSUPPORTED_COMPRESSION, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_bulk_compressed_framing_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_bulk_compressed_framing_info* out,
    uasset_error* error);

/** Compression format mapped from legacy deprecated flags or v2 compressor names. */
typedef enum uasset_bulk_compression_format {
    UASSET_BULK_COMPRESSION_FORMAT_NONE = 0,
    UASSET_BULK_COMPRESSION_FORMAT_ZLIB = 1,
    UASSET_BULK_COMPRESSION_FORMAT_GZIP = 2,
    UASSET_BULK_COMPRESSION_FORMAT_OODLE = 3,
    UASSET_BULK_COMPRESSION_FORMAT_LZ4 = 4,
    UASSET_BULK_COMPRESSION_FORMAT_CUSTOM = 5
} uasset_bulk_compression_format;

/**
 * One validated compressed chunk descriptor in a legacy stream.
 */
typedef struct uasset_bulk_compressed_chunk_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Compressed payload byte count. */
    int64_t compressed_size;
    /** Uncompressed byte count expected after decompression. */
    int64_t uncompressed_size;
    /** Absolute byte offset of compressed payload bytes within the stream. */
    uint64_t payload_offset;
} uasset_bulk_compressed_chunk_info;

/**
 * Fully framed and structurally validated legacy SerializeCompressed stream.
 *
 * The chunk array is written into caller storage; no decompression is performed.
 */
typedef struct uasset_bulk_compressed_stream_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Framing version (uasset_bulk_compressed_format value). */
    uint32_t format;
    /** Nonzero when multi-byte fields use byte-swapped wire encoding. */
    uint8_t field_swapped;
    /** Reserved padding; zero. */
    uint8_t reserved0;
    /** Stored v2 compressor name index; 0 for v1 (implicit Zlib). */
    uint8_t compressor_index;
    /** Nonzero when v2 stored a custom compressor string. */
    uint8_t has_custom_compressor_name;
    /** Mapped compression format (uasset_bulk_compression_format value). */
    uint32_t compression_format;
    /** Nonzero when the mapped compressor is valid for legacy decompression. */
    uint8_t compression_format_valid;
    /** Reserved padding; zero. */
    uint8_t reserved1[3];
    /** Effective chunk size used to derive the chunk count. */
    int64_t chunk_size;
    /** Summary total compressed payload byte count. */
    int64_t summary_compressed_size;
    /** Summary total uncompressed byte count. */
    int64_t summary_uncompressed_size;
    /** Total stream bytes consumed. */
    size_t consumed;
    /** Custom compressor string when has_custom_compressor_name is nonzero. */
    char custom_compressor_name[256];
    /** Number of chunks written to out_chunks. */
    size_t chunk_count;
    /** Caller-provided array receiving chunk descriptors. */
    uasset_bulk_compressed_chunk_info* out_chunks;
    /** Capacity of out_chunks in entries. */
    size_t out_chunks_capacity;
} uasset_bulk_compressed_stream_info;

/** Description of one pre-compressed chunk for legacy framing encode. */
typedef struct uasset_bulk_compressed_chunk_input {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** Pre-compressed chunk payload bytes (codec bitstream may be opaque). */
    const uint8_t* compressed_data;
    /** Compressed payload byte count. */
    size_t compressed_size;
    /** Uncompressed byte count of this chunk. */
    int64_t uncompressed_size;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_bulk_compressed_chunk_input;

/** Description of a legacy v1/v2 compressed stream to frame. */
typedef struct uasset_bulk_compressed_encode_desc {
    /** Size of this structure in bytes. */
    uint32_t struct_size;
    /** Framing version (uasset_bulk_compressed_format value). */
    uint32_t format;
    /** Effective chunk size in (0, INT32_MAX). */
    int64_t chunk_size;
    /** Nonzero when multi-byte fields use byte-swapped wire encoding. */
    uint8_t swapped;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Number of descriptors in chunks. */
    size_t chunk_count;
    /** Chunk descriptors in stream order. */
    const uasset_bulk_compressed_chunk_input* chunks;
} uasset_bulk_compressed_encode_desc;

/**
 * Decodes and structurally validates a complete legacy SerializeCompressed stream.
 *
 * Validates the header tag in both byte orders, chunk size bounds, v2 compressor
 * name index/string mapping, summary bounds, chunk count ceil(total/chunk_size),
 * per-chunk non-negative sizes, exact chunk sums matching the summary, and
 * end-of-stream with no trailing bytes. No decompression is performed.
 *
 * When expected_size >= 0, summary uncompressed must equal expected_size, or
 * lie in [0, expected_size] when allow_partial is nonzero. require_zlib nonzero
 * (recommended) rejects non-Zlib compressors as UASSET_ERROR_UNSUPPORTED_COMPRESSION.
 * out_chunks may be NULL when out_chunks_capacity is zero; the required count is
 * still reported in info.chunk_count. All outputs are unchanged on failure.
 *
 * @param swapped Nonzero when framing fields use byte-swapped encoding (v1/v2
 *                tag auto-detection still governs the wire field order).
 * @param data Input stream bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param expected_size Expected uncompressed size, or negative to disable.
 * @param allow_partial Nonzero to accept a partial prefix of expected_size.
 * @param require_zlib Nonzero to accept only Zlib-compressed streams.
 * @param info Required destination receiving decoded stream metadata.
 * @param out_chunks Optional caller-provided chunk descriptor array.
 * @param out_chunks_capacity Capacity of out_chunks in entries.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, UASSET_ERROR_UNSUPPORTED_COMPRESSION,
 *         or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_bulk_compressed_stream_decode(
    uint8_t swapped, const uint8_t* data, size_t size, int64_t expected_size, uint8_t allow_partial,
    uint8_t require_zlib, uasset_bulk_compressed_stream_info* info,
    uasset_bulk_compressed_chunk_info* out_chunks, size_t out_chunks_capacity, uasset_error* error);

/**
 * Frames pre-compressed chunks into a structurally valid legacy v1/v2 stream.
 *
 * Only Zlib is accepted (v2 emits compressor index 3; v1 implies Zlib). Chunk
 * uncompressed sizes must match the chunk-size split of their sum and exactly
 * cover the declared total. No codec compression is performed. When out is NULL,
 * only the required byte count is returned in out_size. Outputs are unchanged on
 * failure.
 *
 * @param desc Required framing description.
 * @param out Optional destination buffer; NULL queries the required size.
 * @param out_capacity Capacity of out in bytes.
 * @param out_size Required destination receiving encoded byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status
uasset_bulk_compressed_stream_encode(const uasset_bulk_compressed_encode_desc* desc, uint8_t* out,
                                     size_t out_capacity, size_t* out_size, uasset_error* error);

/**
 * Maps legacy deprecated ECompressionFlags low nibble to a compression format.
 *
 * @param flags Raw ECompressionFlags bit mask.
 * @return A uasset_bulk_compression_format value (NONE when no format bit is set).
 */
UASSET_API uint32_t uasset_bulk_compression_format_from_flags(uint32_t flags);

/**
 * Maps a v2 compressor name index (and optional custom string) to a format.
 *
 * Index 0 uses the custom string (matching built-in names case-insensitively);
 * 1=None, 2=Oodle, 3=Zlib, 4=Gzip, 5=LZ4. Unknown indices map to None.
 *
 * @param index Stored v2 compressor name index.
 * @param custom_name Optional custom compressor name (may be NULL).
 * @return A uasset_bulk_compression_format value.
 */
UASSET_API uint32_t uasset_bulk_v2_compressor_format(uint8_t index, const char* custom_name);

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
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_MALFORMED_STRUCTURE
 *         for truncation or negative PayloadSize.
 */
UASSET_API uasset_status uasset_editor_bulk_data_decode(uint8_t swapped, const uint8_t* data,
                                                        size_t size,
                                                        uasset_editor_bulk_data_info* out,
                                                        size_t* out_consumed, uasset_error* error);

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
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT,
 *         UASSET_ERROR_UNSUPPORTED_OPERATION, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_package_resolve_bulk_payload_offset(
    const uasset_package* package, const uasset_bulk_record_info* record, uint64_t* out_file_offset,
    uasset_error* error);

/**
 * Replaces the package's end-of-package bulk data region bytes on the next write.
 *
 * The supplied bytes must already be fully reconstructed raw/method-None bulk
 * payload data; callers are responsible for updating owning export bulk
 * records with uasset_bulk_record_encode and for not supplying unresolved
 * compressed/cooked codecs. The writer relocates the region after the final
 * export payloads, updates BulkDataStartOffset, offset-table bulk rows and
 * SavedHash, and still requires every moved export to satisfy the normal
 * offset-independence proof. An empty replacement emits no bulk bytes. On any
 * failure the package is unchanged and no output exists.
 *
 * @param package Non-NULL package handle.
 * @param data Replacement bulk bytes; may be NULL only when size is zero.
 * @param size Replacement byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for invalid arguments.
 */
UASSET_API uasset_status uasset_package_replace_bulk_region(uasset_package* package,
                                                            const uint8_t* data, size_t size,
                                                            uasset_error* error);

/**
 * Normalizes stored flags for ordinary uncooked record emission.
 *
 * Clears the documented writer-cleared flags (PayloadAtEndOfFile,
 * ForceSingleElementSerialization, PayloadInSeparateFile, NoOffsetFixUp,
 * WorkspaceDomainPayload) and explicit placement trigger bits, then sets
 * ForceInlinePayload for inline placement or PayloadAtEndOfFile for
 * end-of-package placement. SerializeCompressedZLIB is preserved (cleared only
 * when cooking). Unknown bits are preserved; runtime-only bits are rejected as
 * malformed. placement must be UASSET_BULK_PLACEMENT_INLINE or
 * UASSET_BULK_PLACEMENT_END_OF_PACKAGE. out_flags is unchanged on failure.
 */
UASSET_API uasset_status uasset_bulk_record_normalize_uncooked_flags(uint32_t stored_flags,
                                                                     uint32_t placement,
                                                                     uint32_t* out_flags,
                                                                     uasset_error* error);

/**
 * Encodes one ordinary uncooked FBulkData record with placement normalization.
 *
 * Inline placement appends payload bytes immediately after the record
 * (zero-size payload emits no bytes), requires payload_size == SizeOnDisk and
 * uses the caller-supplied current writer position through record->offset.
 * When SerializeCompressedZLIB is set, inline payload bytes must be a complete
 * legacy Zlib compressed stream (15 section 5.2) and are emitted verbatim; raw
 * payload bytes are rejected. End-of-package placement emits only the record
 * and requires payload NULL and payload_size zero; the caller places the
 * payload (a legacy compressed stream when flagged) at BulkDataStartOffset.
 * Writer-cleared flags are normalized; inline placement sets ForceInlinePayload
 * and end-of-package sets PayloadAtEndOfFile. Cooked memory-mapped, duplicate
 * and runtime-only forms are refused. Output bytes are written only on success;
 * outputs are unchanged on failure.
 */
UASSET_API uasset_status uasset_bulk_record_encode_uncooked(
    const uasset_bulk_record_info* record, uint8_t swapped, uint32_t placement,
    const uint8_t* payload, size_t payload_size, uint8_t* out, size_t out_capacity,
    size_t* out_consumed, uasset_error* error);

/**
 * Encodes one FBulkData/FBulkMetaResource metadata record.
 *
 * Writes 32-bit or Size64Bit base fields, optional BadDataVersion dummy and
 * duplicate extension fields in package byte order. Size64Bit is set
 * automatically when ElementCount or SizeOnDisk exceeds int32 range.
 * Runtime-only persisted flags, negative count/size/offset or inconsistent
 * extension fields are rejected; SerializeCompressedZLIB is preserved as
 * uncooked metadata. Zero size/count records are permitted. Output bytes are
 * written only on success; on failure out/out_consumed are unchanged.
 *
 * @param record Non-NULL decoded or caller-populated metadata.
 * @param swapped Nonzero for byte-swapped multi-byte fields.
 * @param out Required destination buffer.
 * @param out_capacity Destination byte capacity (at least 46).
 * @param out_consumed Required destination receiving encoded length.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT for invalid args/buffer/capacity,
 *         UASSET_ERROR_UNSUPPORTED_COMPRESSION, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_bulk_record_encode(const uasset_bulk_record_info* record,
                                                   uint8_t swapped, uint8_t* out,
                                                   size_t out_capacity, size_t* out_consumed,
                                                   uasset_error* error);

/**
 * Encodes one bulk record with full 64-bit DuplicateSizeOnDisk support.
 *
 * Struct_size must be zero or at least sizeof(uasset_bulk_record_info_ext).
 * duplicate_size_on_disk_64 takes precedence when nonzero; otherwise the
 * legacy int32 field is used. Size64Bit is set automatically when
 * ElementCount, SizeOnDisk or the duplicate size exceeds int32 range.
 * Output bytes are written only on success; outputs are unchanged on failure.
 *
 * @param record Non-NULL extended or caller-populated record metadata.
 * @param swapped Nonzero for byte-swapped multi-byte fields.
 * @param out Required destination buffer.
 * @param out_capacity Destination byte capacity (at least 46).
 * @param out_consumed Required destination receiving encoded length.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, UASSET_ERROR_UNSUPPORTED_COMPRESSION,
 *         or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_bulk_record_encode_ext(const uasset_bulk_record_info_ext* record,
                                                       uint8_t swapped, uint8_t* out,
                                                       size_t out_capacity, size_t* out_consumed,
                                                       uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_BULK_DATA_H */
