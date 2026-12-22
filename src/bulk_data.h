#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "error.h"

namespace libuasset {

/** FBulkData / FBulkMetaResource flag bit values. */
namespace bulk_flags {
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

/** Union of all documented on-disk FBulkData flag bits. */
inline constexpr std::uint32_t kKnownMask =
    kPayloadAtEndOfFile | kSerializeCompressedZLIB | kForceSingleElementSerialization |
    kSingleUse | kUnused | kForceInlinePayload | kForceStreamPayload |
    kPayloadInSeparateFile | kSerializeCompressedBitWindow | kForceNotInlinePayload |
    kOptionalPayload | kMemoryMappedPayload | kSize64Bit | kDuplicateNonOptionalPayload |
    kBadDataVersion | kNoOffsetFixUp | kWorkspaceDomainPayload | kLazyLoadable;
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
    kIsVirtualized | kHasPayloadSidecarFile | kReferencesLegacyFile |
    kLegacyFileIsCompressed | kDisablePayloadCompression | kLegacyKeyWasGuidDerived |
    kHasRegistered | kIsTornOff | kReferencesWorkspaceDomain | kStoredInPackageTrailer |
    kIsCooked | kWasDetached;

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
 * @param record Decoded bulk record metadata.
 * @return Empty Status when supported or unsupported_compression Error.
 */
Status validate_bulk_payload_support(const BulkRecordInfo& record);

/**
 * Resolves an end-of-package bulk payload offset.
 *
 * @param record Decoded bulk record metadata.
 * @param bulk_data_start_offset Package summary BulkDataStartOffset; nonpositive
 *        means the bulk region is absent.
 * @param file_version_ue5 Package FileVersionUE5 controlling NoOffsetFixUp.
 * @return Resolved file offset or an unsupported_operation/malformed_structure
 *         Error.
 */
ValueResult<std::uint64_t> resolve_bulk_payload_offset(const BulkRecordInfo& record,
                                                       std::int64_t bulk_data_start_offset,
                                                       std::int32_t file_version_ue5);

} // namespace libuasset
