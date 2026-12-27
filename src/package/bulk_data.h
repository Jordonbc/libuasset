// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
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
    std::int32_t duplicate_size_on_disk = 0;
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
 * Optional duplicate extension. Compressed payloads, runtime-only persisted
 * flags, negative sizes/counts and inconsistent extension fields are refused.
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
 * SerializeCompressedZLIB, ForceSingleElementSerialization,
 * PayloadInSeparateFile, NoOffsetFixUp, WorkspaceDomainPayload) and explicit
 * placement trigger bits, then sets ForceInlinePayload for inline placement or
 * PayloadAtEndOfFile for end-of-package placement. Unknown non-runtime bits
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
 * Inline placement appends the supplied raw payload bytes immediately after
 * the encoded record (zero-size payloads emit no byte), requiring
 * payload_size == record.size_on_disk and the caller-provided current offset.
 * End-of-package placement emits the record only and requires no payload bytes
 * here; the package writer places payloads at BulkDataStartOffset. Documented
 * writer-cleared flags are normalized. Compressed/cooked/duplicate/runtime-only
 * forms are refused.
 *
 * @param record Record metadata; offset is the caller's current writer position.
 * @param placement Inline or end-of-package placement.
 * @param payload Raw inline payload bytes, or empty for end-of-package.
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

/**
 * Decoded legacy compressed bulk framing metadata up to unresolved framing.
 *
 * Chunk-table entries and compressed chunk bytes remain opaque because the
 * exact v2 per-chunk validation framing is unresolved in the reference set.
 */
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
    /** Offset where the unresolved opaque tail begins. */
    std::uint64_t opaque_tail_offset = 0;
    /** Length of the unresolved opaque tail bytes. */
    std::uint64_t opaque_tail_size = 0;
};

/**
 * Decodes legacy `SerializeCompressedZLIB` header/summary framing metadata.
 *
 * Reads only the documented first FCompressedChunkInfo tag/chunk size and, for
 * version 2, the compressor FName and summary FCompressedChunkInfo. Per-chunk
 * info entries and compressed chunk bytes remain opaque because exact v2
 * chunk framing validation is not specified in the reference documents. No
 * decompression or codec work is performed. The out parameter is modified only
 * on success.
 *
 * @param data Compressed stream bytes.
 * @param swapped True for byte-swapped multi-byte fields.
 * @return Decoded framing metadata or a malformed_structure Error.
 */
ValueResult<BulkCompressedFraming>
decode_bulk_compressed_framing(std::span<const std::uint8_t> data, bool swapped);

} // namespace libuasset
