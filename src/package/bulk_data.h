// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"

namespace libuasset {

struct Package;

/** FBulkData / FBulkMetaResource flag bit values. */
namespace bulk_flags {
inline constexpr std::uint32_t kNone = 0x00000000U;
inline constexpr std::uint32_t kPayloadAtEndOfFile = 0x00000001U;
inline constexpr std::uint32_t kSerializeCompressedZLIB = 0x00000002U;
inline constexpr std::uint32_t kForceSingleElementSerialization = 0x00000004U;
inline constexpr std::uint32_t kSingleUse = 0x00000008U;
inline constexpr std::uint32_t kUnused = 0x00000020U;
inline constexpr std::uint32_t kForceInlinePayload = 0x00000040U;
inline constexpr std::uint32_t kForceStreamPayload = 0x00000080U;
inline constexpr std::uint32_t kPayloadInSeparateFile = 0x00000100U;
inline constexpr std::uint32_t kSerializeCompressedBitWindow = 0x00000200U;
inline constexpr std::uint32_t kForceNotInlinePayload = 0x00000400U;
inline constexpr std::uint32_t kOptionalPayload = 0x00000800U;
inline constexpr std::uint32_t kMemoryMappedPayload = 0x00001000U;
inline constexpr std::uint32_t kSize64Bit = 0x00002000U;
inline constexpr std::uint32_t kDuplicateNonOptionalPayload = 0x00004000U;
inline constexpr std::uint32_t kBadDataVersion = 0x00008000U;
inline constexpr std::uint32_t kNoOffsetFixUp = 0x00010000U;
inline constexpr std::uint32_t kWorkspaceDomainPayload = 0x00020000U;
inline constexpr std::uint32_t kLazyLoadable = 0x00040000U;

/** Documented runtime-only FBulkData flag bits that must not be persisted. */
inline constexpr std::uint32_t kUsesIoDispatcher = 0x80000000U;
inline constexpr std::uint32_t kDataIsMemoryMapped = 0x40000000U;
inline constexpr std::uint32_t kHasAsyncReadPending = 0x20000000U;
inline constexpr std::uint32_t kAlwaysAllowDiscard = 0x10000000U;

/** Union of all documented on-disk FBulkData flag bits. */
inline constexpr std::uint32_t kKnownMask =
    kPayloadAtEndOfFile | kSerializeCompressedZLIB | kForceSingleElementSerialization | kSingleUse |
    kUnused | kForceInlinePayload | kForceStreamPayload | kPayloadInSeparateFile |
    kSerializeCompressedBitWindow | kForceNotInlinePayload | kOptionalPayload |
    kMemoryMappedPayload | kSize64Bit | kDuplicateNonOptionalPayload | kBadDataVersion |
    kNoOffsetFixUp | kWorkspaceDomainPayload | kLazyLoadable;

/** Union of documented runtime-only FBulkData flag bits invalid on disk. */
inline constexpr std::uint32_t kRuntimeOnlyMask =
    kUsesIoDispatcher | kDataIsMemoryMapped | kHasAsyncReadPending | kAlwaysAllowDiscard;
} // namespace bulk_flags

/** FEditorBulkData persisted flag bit values. */
namespace editor_bulk_flags {
inline constexpr std::uint32_t kIsVirtualized = 0x00000001U;
inline constexpr std::uint32_t kHasPayloadSidecarFile = 0x00000002U;
inline constexpr std::uint32_t kReferencesLegacyFile = 0x00000004U;
inline constexpr std::uint32_t kLegacyFileIsCompressed = 0x00000008U;
inline constexpr std::uint32_t kDisablePayloadCompression = 0x00000010U;
inline constexpr std::uint32_t kLegacyKeyWasGuidDerived = 0x00000020U;
inline constexpr std::uint32_t kHasRegistered = 0x00000040U;
inline constexpr std::uint32_t kIsTornOff = 0x00000080U;
inline constexpr std::uint32_t kReferencesWorkspaceDomain = 0x00000100U;
inline constexpr std::uint32_t kStoredInPackageTrailer = 0x00000200U;
inline constexpr std::uint32_t kIsCooked = 0x00000400U;
inline constexpr std::uint32_t kWasDetached = 0x00000800U;

/** Union of all documented FEditorBulkData flag bits. */
inline constexpr std::uint32_t kKnownMask =
    kIsVirtualized | kHasPayloadSidecarFile | kReferencesLegacyFile | kLegacyFileIsCompressed |
    kDisablePayloadCompression | kLegacyKeyWasGuidDerived | kHasRegistered | kIsTornOff |
    kReferencesWorkspaceDomain | kStoredInPackageTrailer | kIsCooked | kWasDetached;

/** Transient flags that must never affect package semantics. */
inline constexpr std::uint32_t kTransientMask = kHasRegistered | kIsTornOff | kWasDetached;
} // namespace editor_bulk_flags

/** Derived placement classification for a generic bulk record. */
enum class BulkPlacement {
    none,
    inline_payload,
    end_of_package,
    separate_file,
    workspace_domain,
    unknown,
};

/** Decoded generic FBulkData / FBulkMetaResource metadata record. */
struct BulkRecordInfo {
    std::uint32_t flags = 0;
    std::int64_t element_count = 0;
    std::int64_t size_on_disk = 0;
    std::int64_t offset = 0;
    bool has_bad_data_version = false;
    std::uint16_t bad_data_version = 0;
    bool has_duplicate = false;
    std::uint32_t duplicate_flags = 0;
    /** Duplicate payload size; int32 on the wire when Size64Bit is clear, int64 when set. */
    std::int64_t duplicate_size_on_disk = 0;
    std::int64_t duplicate_offset = 0;
    BulkPlacement placement = BulkPlacement::none;
    bool is_compressed = false;
    /** True when flags contain bits outside kKnownMask, including runtime-only bits. */
    bool has_unknown_flags = false;
};

/** Decoded persistent FEditorBulkData prefix metadata. */
struct EditorBulkDataInfo {
    std::uint32_t flags = 0;
    std::array<std::uint32_t, 4> bulk_data_id_words{};
    std::array<std::uint8_t, 20> payload_content_id{};
    std::int64_t payload_size = 0;
    bool has_offset_in_file = false;
    std::int64_t offset_in_file = 0;
    bool has_unknown_flags = false;
    bool is_transient_flags_present = false;
};

/**
 * Decodes a generic bulk record from data.
 *
 * The returned byte count is the exact record length; trailing payload bytes
 * are not consumed. The out parameter is modified only on success.
 *
 * @param data Raw record bytes.
 * @param swapped True for byte-swapped multi-byte fields.
 * @param out Receives decoded metadata on success.
 * @return Consumed record length or a malformed_structure Error.
 */
ValueResult<std::size_t> decode_bulk_record(std::span<const std::uint8_t> data, bool swapped,
                                            BulkRecordInfo& out);

/**
 * Encodes one FBulkData/FBulkMetaResource record to package byte order.
 *
 * Writes both 32-bit and Size64Bit base forms, the BadDataVersion dummy and
 * Optional duplicate extension. Runtime-only persisted flags, negative
 * sizes/counts and inconsistent extension fields are refused. The
 * SerializeCompressedZLIB flag is preserved as uncooked metadata.
 * Zero-size and zero-element records are encodable.
 *
 * @param record Validated metadata fields to serialize.
 * @param swapped True for byte-swapped multi-byte fields.
 * @return Encoded bytes or a structured validation error.
 */
ValueResult<std::vector<std::uint8_t>> encode_bulk_record(const BulkRecordInfo& record,
                                                          bool swapped);

/**
 * Normalizes caller-supplied flags for ordinary uncooked record emission.
 *
 * Clears the documented writer-cleared flags (PayloadAtEndOfFile,
 * ForceSingleElementSerialization, PayloadInSeparateFile, NoOffsetFixUp,
 * WorkspaceDomainPayload) and explicit placement trigger bits, then sets
 * ForceInlinePayload for inline placement or PayloadAtEndOfFile for
 * end-of-package placement. SerializeCompressedZLIB is preserved on uncooked
 * saves (cleared only when cooking). Unknown non-runtime bits
 * are preserved. Runtime-only bits are rejected as malformed.
 *
 * @param stored_flags Input record flags.
 * @param placement Selected inline or end-of-package placement.
 * @param out_flags Normalized flags on success.
 * @return Empty Status or an unsupported/malformed error.
 */
Status normalize_uncooked_bulk_flags(std::uint32_t stored_flags, BulkPlacement placement,
                                     std::uint32_t& out_flags);

/**
 * Encodes one ordinary uncooked bulk record with placement normalization.
 *
 * Inline placement appends the supplied payload bytes immediately after
 * the encoded record (zero-size payloads emit no byte), requiring
 * payload_size == record.size_on_disk and the caller-provided current offset.
 * When SerializeCompressedZLIB is set, inline payload bytes must be a complete
 * legacy Zlib compressed stream (15 section 5.2) and are emitted verbatim; raw
 * payload bytes are rejected. End-of-package placement emits the record only;
 * the caller places the payload (a legacy compressed stream when flagged) in
 * the bulk region at BulkDataStartOffset. Documented writer-cleared flags are
 * normalized. Cooked/duplicate/runtime-only forms are refused.
 *
 * @param record Record metadata; offset is the caller's current writer position.
 * @param placement Inline or end-of-package placement.
 * @param payload Inline payload bytes (raw, or validated legacy compressed
 *        stream when SerializeCompressedZLIB is set), or empty for end-of-package.
 * @param payload_size Inline payload byte count.
 * @param swapped True for byte-swapped multi-byte fields.
 * @return Encoded record (plus inline payload) or an error.
 */
ValueResult<std::vector<std::uint8_t>>
encode_uncooked_bulk_record(const BulkRecordInfo& record, BulkPlacement placement,
                            std::span<const std::uint8_t> payload, bool swapped);

/**
 * Decodes an FEditorBulkData persistent prefix from data.
 *
 * The returned byte count is the 48-byte prefix or 56 bytes with OffsetInFile.
 * The out parameter is modified only on success.
 *
 * @param data Raw record bytes.
 * @param swapped True for byte-swapped multi-byte fields.
 * @param out Receives decoded metadata on success.
 * @return Consumed prefix length or a malformed_structure Error.
 */
ValueResult<std::size_t> decode_editor_bulk_data(std::span<const std::uint8_t> data, bool swapped,
                                                 EditorBulkDataInfo& out);

/**
 * Checks whether raw payload decoding/validation is supported for a record.
 *
 * Compressed records are rejected as unsupported_compression. Persisted
 * records carrying documented runtime-only flag bits (kRuntimeOnlyMask) are
 * rejected as malformed_structure because those bits must not appear on disk.
 *
 * @param record Decoded bulk record metadata.
 * @return Empty Status when supported, unsupported_compression for compressed
 *         payloads, or malformed_structure for runtime-only persisted flags.
 */
Status validate_bulk_payload_support(const BulkRecordInfo& record);

/**
 * Validates documented placement/form support for one generic bulk record.
 *
 * Rejects compressed payloads as unsupported_compression, runtime-only
 * persisted bits as malformed_structure, separate-file/split payloads as
 * unsupported_segment, memory-mapped cooked payloads as unsupported_cooked,
 * and duplicate or workspace-domain extensions as unsupported_operation.
 * Unknown non-runtime flag bits remain accepted.
 *
 * @param record Decoded bulk record metadata.
 * @return Empty Status when supported or a structured rejection Error.
 */
Status validate_bulk_placement_support(const BulkRecordInfo& record);

/**
 * Resolves an end-of-package bulk payload offset.
 *
 * @param record Decoded bulk record metadata; SizeOnDisk must be nonnegative.
 * @param bulk_data_start_offset Package summary BulkDataStartOffset; nonpositive
 *        means the bulk region is absent.
 * @param file_version_ue5 Package FileVersionUE5 controlling NoOffsetFixUp.
 * @return Resolved file offset or an unsupported_operation/malformed_structure
 *         Error.
 */
ValueResult<std::uint64_t> resolve_bulk_payload_offset(const BulkRecordInfo& record,
                                                       std::int64_t bulk_data_start_offset,
                                                       std::int32_t file_version_ue5);

/** Validated absolute byte span of one same-package bulk payload. */
struct BulkPayloadRange {
    /** Resolved payload start offset in the package file. */
    std::uint64_t file_offset = 0U;
    /** Validated payload byte size on disk. */
    std::uint64_t size_on_disk = 0U;
};

/** Package-file bounds used to validate a resolved bulk payload span. */
struct BulkPayloadBounds {
    /** Total package buffer byte count. */
    std::uint64_t file_size = 0U;
    /** Trailing package end-tag offset, or zero when absent. */
    std::uint64_t end_tag_offset = 0U;
    /** First byte of the same-file bulk payload region. */
    std::uint64_t region_start = 0U;
    /** Tightened payload-region end; zero derives from file_size/end-tag. */
    std::uint64_t region_end = 0U;
};

/**
 * Derives same-file bulk payload bounds from a loaded package layout.
 *
 * @param package Package supplying original byte count, end-tag offset and
 *        summary BulkDataStartOffset.
 * @return Bounds for validate_bulk_payload_range.
 */
BulkPayloadBounds bulk_payload_bounds_for_package(const Package& package);

/**
 * Validates a resolved same-package bulk payload span against package bounds.
 *
 * The resolved offset must lie in [region_start, region_end], and
 * offset + SizeOnDisk must not overflow or exceed region_end. region_end uses
 * bounds.region_end when nonzero, otherwise the end-tag offset when it
 * precedes file_size, otherwise file_size. Zero-size payloads are accepted at
 * region_end. Negative SizeOnDisk, starts outside the region and overflowing
 * or out-of-range end offsets are rejected as malformed_structure with
 * structured path and limit fields.
 *
 * @param record Decoded bulk record metadata; SizeOnDisk must be nonnegative.
 * @param file_offset Resolved absolute payload offset.
 * @param bounds Package-file and bulk-region bounds.
 * @return Validated payload span or a malformed_structure Error.
 */
ValueResult<BulkPayloadRange> validate_bulk_payload_range(const BulkRecordInfo& record,
                                                          std::uint64_t file_offset,
                                                          const BulkPayloadBounds& bounds);

/** Framing version of a legacy compressed bulk stream. */
enum class BulkCompressedFormat : std::uint32_t {
    /** Legacy version 1: package-file tag header and implicit Zlib chunks. */
    legacy_v1 = 1U,
    /** Version 2: compressor FName plus summary chunk-info header. */
    v2 = 2U,
};

/** Decoded framing metadata for a structurally validated legacy compressed stream. */
struct BulkCompressedFraming {
    /** Detected framing version. */
    BulkCompressedFormat format = BulkCompressedFormat::legacy_v1;
    /** Detected chunk size (131072 fallback for the legacy tag sentinel). */
    std::int64_t chunk_size = 0;
    /** True when the v2 compressor FName was present. */
    bool has_compressor_name = false;
    /** Stored v2 compressor FName reference. */
    NameRef compressor_name{};
    /** Summary total compressed bytes field (v2 only). */
    std::int64_t summary_compressed_size = 0;
    /** Summary total uncompressed bytes field (v2 only). */
    std::int64_t summary_uncompressed_size = 0;
    /** Consumed stream length (ABI-preserved field; equals the whole stream). */
    std::uint64_t opaque_tail_offset = 0;
    /** Unresolved tail length (ABI-preserved field; zero after validation). */
    std::uint64_t opaque_tail_size = 0;
};

/**
 * Decodes legacy `SerializeCompressedZLIB` framing metadata.
 *
 * Performs the full structural v1/v2 validation of
 * decode_bulk_compressed_stream (header tag/byte order, chunk size, v2
 * compressor name, summary, chunk table and end-of-stream) and reports the
 * header/summary fields. The stored v2 compressor name index is exposed in
 * compressor_name; codec decompression is not performed. The out parameter is
 * modified only on success.
 *
 * @param data Compressed stream bytes.
 * @param swapped True for byte-swapped multi-byte fields.
 * @return Decoded framing metadata or a malformed_structure/
 *         unsupported_compression Error.
 */
ValueResult<BulkCompressedFraming>
decode_bulk_compressed_framing(std::span<const std::uint8_t> data, bool swapped);

/** ECompressionFlags bit values from specification 15 section 5.2. */
namespace compression_flags {
inline constexpr std::uint32_t kNone = 0x00U;
inline constexpr std::uint32_t kZlibDeprecated = 0x01U;
inline constexpr std::uint32_t kGzipDeprecated = 0x02U;
inline constexpr std::uint32_t kCustomDeprecated = 0x04U;
inline constexpr std::uint32_t kDeprecatedFormatMask = 0x0FU;
inline constexpr std::uint32_t kBiasMemory = 0x10U;
inline constexpr std::uint32_t kBiasSpeed = 0x20U;
inline constexpr std::uint32_t kSourceIsPadded = 0x80U;
inline constexpr std::uint32_t kOptionsMask = 0xF0U;
inline constexpr std::uint32_t kForPackaging = 0x100U;
inline constexpr std::uint32_t kForPurposeMask = 0xF00U;
inline constexpr std::uint32_t kValidMask = kDeprecatedFormatMask | kOptionsMask | kForPurposeMask;
} // namespace compression_flags

/** Built-in compression format identifiers mapped from flags and v2 names. */
enum class CompressionFormat : std::uint8_t {
    none = 0,
    zlib = 1,
    gzip = 2,
    oodle = 3,
    lz4 = 4,
    custom = 5,
};

/** Codec level bias selected from ECompressionFlags. */
enum class CompressionLevelBias : std::uint8_t {
    default_level = 0,
    fastest = 1,
    best = 2,
};

/** Oodle usage selection derived from ECompressionFlags. */
enum class OodleUsage : std::uint8_t {
    fast = 0,
    hyper_fast2 = 1,
    normal = 2,
    optimal2 = 3,
};

/** Oodle compressor ids verified in specification 15. */
enum class OodleCompressor : std::uint8_t {
    not_set = 0,
    selkie = 1,
    mermaid = 2,
    kraken = 3,
    leviathan = 4,
};

/** Returns true when compression flags contain only documented bits. */
bool compression_flags_valid(std::uint32_t flags) noexcept;

/** Maps deprecated low-nibble compression flags to a format (None otherwise). */
CompressionFormat compression_format_from_deprecated_flags(std::uint32_t flags) noexcept;

/** Selects Zlib/LZ4HC level bias from ECompressionFlags. */
CompressionLevelBias compression_level_bias(std::uint32_t flags) noexcept;

/** Selects the Oodle compressor/usage pair from ECompressionFlags. */
void oodle_compression_selection(std::uint32_t flags, OodleCompressor& compressor,
                                 OodleUsage& usage) noexcept;

/**
 * Maps a v2 compressor name index and optional custom string to a format.
 *
 * Index 0 uses the custom string (matching built-in names case-insensitively);
 * 1=None, 2=Oodle, 3=Zlib, 4=Gzip, 5=LZ4. Unknown indices map to None.
 */
CompressionFormat compression_format_from_v2_name(std::uint8_t index,
                                                  std::string_view custom_name) noexcept;

/** Encoded compressor name index for a built-in format. */
std::uint8_t compression_v2_name_index(CompressionFormat format) noexcept;

/** One validated compressed chunk descriptor inside a legacy stream. */
struct BulkCompressedChunkInfo {
    /** Compressed payload byte count. */
    std::int64_t compressed_size = 0;
    /** Uncompressed byte count expected after decompression. */
    std::int64_t uncompressed_size = 0;
    /** Absolute byte offset of compressed payload bytes within the stream. */
    std::uint64_t payload_offset = 0;
};

/** Fully framed and structurally validated legacy SerializeCompressed stream. */
struct BulkCompressedStreamInfo {
    /** Detected v1/v2 framing version. */
    BulkCompressedFormat format = BulkCompressedFormat::legacy_v1;
    /** True when multi-byte fields use byte-swapped wire encoding. */
    bool field_swapped = false;
    /** Effective chunk size used to derive the chunk count. */
    std::int64_t chunk_size = 0;
    /** Stored v2 compressor index; 0 for v1 (implicit Zlib). */
    std::uint8_t compressor_index = 0;
    /** True when v2 stored a custom compressor string. */
    bool has_custom_compressor_name = false;
    /** Custom compressor string (empty unless has_custom_compressor_name). */
    std::string custom_compressor_name;
    /** Mapped compression format for the stream. */
    CompressionFormat compression_format = CompressionFormat::zlib;
    /** True when the selected format is valid for legacy decompression. */
    bool compression_format_valid = false;
    /** Summary total compressed payload byte count. */
    std::int64_t summary_compressed_size = 0;
    /** Summary total uncompressed byte count. */
    std::int64_t summary_uncompressed_size = 0;
    /** Validated chunk table entries in stream order. */
    std::vector<BulkCompressedChunkInfo> chunks;
    /** Total stream bytes consumed (must equal input size for exact streams). */
    std::size_t consumed = 0;
};

/**
 * Decodes and structurally validates a complete legacy SerializeCompressed
 * v1/v2 chunk stream.
 *
 * Validates the header tag (both byte orders), chunk-size bounds, v2
 * compressor-name index/string mapping, summary bounds, chunk count formula
 * ceil(UncompressedSize/chunkSize), per-chunk non-negative sizes, exact chunk
 * sums matching the summary, and end-of-stream with no trailing bytes. No
 * decompression is performed. When require_zlib is true (default), any
 * non-Zlib compressor is rejected as unsupported_compression. expected_size < 0
 * disables the read-length check; otherwise summary uncompressed must equal
 * expected_size, or when allow_partial is true must be in [0, expected_size].
 */
ValueResult<BulkCompressedStreamInfo>
decode_bulk_compressed_stream(std::span<const std::uint8_t> data, bool archive_swapped,
                              std::int64_t expected_size = -1, bool allow_partial = false,
                              bool require_zlib = true, const char* section = "bulk-data");

/** One prepared compressed chunk supplied to the framing encoder. */
struct BulkCompressedChunkInput {
    /** Pre-compressed chunk payload bytes (codec bitstream permitted opaque). */
    std::span<const std::uint8_t> compressed;
    /** Uncompressed byte count of this chunk. */
    std::int64_t uncompressed_size = 0;
};

/** Description of a legacy v1/v2 compressed stream to frame. */
struct BulkCompressedEncodeDesc {
    /** Framing version to emit. */
    BulkCompressedFormat format = BulkCompressedFormat::v2;
    /** Chunk size in (0, INT32_MAX). */
    std::int64_t chunk_size = 131072;
    /** Chunk descriptors in stream order. */
    std::span<const BulkCompressedChunkInput> chunks;
    /** Byte order of emitted fields. */
    bool swapped = false;
};

/**
 * Frames pre-compressed chunks into a structurally valid legacy stream.
 *
 * Only Zlib is accepted as the compressor (v2 emits index 3, v1 is implicit
 * Zlib). Chunk uncompressed sizes must match the chunk-size split of their sum
 * and exactly cover the declared total. No codec compression is performed.
 */
ValueResult<std::vector<std::uint8_t>>
encode_bulk_compressed_stream(const BulkCompressedEncodeDesc& desc,
                              const char* section = "bulk-data");

} // namespace libuasset
