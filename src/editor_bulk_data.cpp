#include "editor_bulk_data.h"

namespace libuasset {
namespace {

constexpr std::size_t GBaseRecordBytes = 20U;
constexpr std::size_t GSize64ExtraBytes = 8U;
constexpr std::size_t GBadVersionBytes = 2U;
constexpr std::size_t GDuplicateExtraBytes = 16U;

/** True when a flag bit is set. */
bool has_flag(std::uint32_t flags, std::uint32_t bit) noexcept {
    return (flags & bit) != 0U;
}

} // namespace

ValueResult<std::size_t> classify_editor_bulk(std::span<const std::uint8_t> data, bool swapped,
                                              std::uint64_t stream_position_after_record,
                                              EditorBulkPlacement& out) {
    EditorBulkDataInfo decoded;
    ValueResult<std::size_t> consumed = decode_editor_bulk_data(data, swapped, decoded);
    if (!consumed) {
        return std::unexpected(consumed.error());
    }
    EditorBulkPlacement placement;
    placement.flags = decoded.flags;
    placement.has_offset_in_file = decoded.has_offset_in_file;
    placement.offset_in_file = decoded.offset_in_file;
    placement.payload_size = decoded.payload_size;
    const bool trailer = has_flag(decoded.flags, editor_bulk_flags::kStoredInPackageTrailer);
    const bool virtualized = has_flag(decoded.flags, editor_bulk_flags::kIsVirtualized);
    const bool cooked = has_flag(decoded.flags, editor_bulk_flags::kIsCooked);
    const bool legacy = has_flag(decoded.flags, editor_bulk_flags::kReferencesLegacyFile);
    const bool workspace = has_flag(decoded.flags, editor_bulk_flags::kReferencesWorkspaceDomain);
    const bool sidecar = has_flag(decoded.flags, editor_bulk_flags::kHasPayloadSidecarFile);
    placement.conflicting_trailer_virtualized = trailer && virtualized;
    placement.legacy_file_is_compressed =
        legacy && has_flag(decoded.flags, editor_bulk_flags::kLegacyFileIsCompressed);
    if (trailer) {
        placement.branch = EditorBulkBranch::trailer;
        placement.requires_trailer_lookup = true;
        placement.requires_external_source = true;
    } else if (virtualized || cooked) {
        placement.branch = EditorBulkBranch::virtualized_or_cooked;
        placement.requires_external_source = true;
    } else if (legacy) {
        placement.branch = EditorBulkBranch::legacy_reference;
        placement.payload_at_offset_in_file = true;
    } else if (workspace) {
        placement.branch = EditorBulkBranch::workspace_reference;
        placement.payload_at_offset_in_file = true;
        placement.requires_external_source = true;
    } else if (!decoded.has_offset_in_file || decoded.offset_in_file < 0) {
        placement.branch = EditorBulkBranch::unknown;
    } else if (sidecar) {
        placement.branch = EditorBulkBranch::sidecar_legacy;
        placement.payload_at_offset_in_file = true;
    } else if (static_cast<std::uint64_t>(decoded.offset_in_file) ==
               stream_position_after_record) {
        placement.branch = EditorBulkBranch::self_contained_inline;
        placement.payload_at_offset_in_file = true;
    } else {
        placement.branch = EditorBulkBranch::additional_data;
        placement.payload_at_offset_in_file = true;
    }
    out = placement;
    return consumed;
}

std::uint32_t legacy_editor_bulk_flags(std::uint32_t legacy_flags,
                                       bool legacy_key_was_guid_derived) noexcept {
    std::uint32_t flags = editor_bulk_flags::kReferencesLegacyFile;
    if (has_flag(legacy_flags, bulk_flags::kSerializeCompressedZLIB)) {
        flags |= editor_bulk_flags::kLegacyFileIsCompressed;
    } else {
        flags |= editor_bulk_flags::kDisablePayloadCompression;
    }
    if (legacy_key_was_guid_derived) {
        flags |= editor_bulk_flags::kLegacyKeyWasGuidDerived;
    }
    return flags;
}

std::size_t bulk_record_wire_size(const BulkRecordInfo& record) noexcept {
    std::size_t size = GBaseRecordBytes;
    if (has_flag(record.flags, bulk_flags::kSize64Bit)) {
        size += GSize64ExtraBytes;
    }
    if (has_flag(record.flags, bulk_flags::kBadDataVersion)) {
        size += GBadVersionBytes;
    }
    if (has_flag(record.flags, bulk_flags::kDuplicateNonOptionalPayload)) {
        size += GDuplicateExtraBytes;
    }
    return size;
}

} // namespace libuasset
