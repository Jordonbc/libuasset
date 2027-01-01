// SPDX-License-Identifier: MPL-2.0

#include "package/editor_bulk_data.h"

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <utility>

#include "core/blake3.h"
#include "format/binary_io.h"
#include "format/compressed_buffer.h"
#include "package/package.h"

namespace libuasset {
namespace {

constexpr std::size_t GBaseRecordBytes = 20U;
constexpr std::size_t GSize64ExtraBytes = 8U;
constexpr std::size_t GBadVersionBytes = 2U;
constexpr std::size_t GDuplicateExtraBytes = 16U;
constexpr std::size_t GDuplicateSize64ExtraBytes = 4U;
constexpr std::uint8_t GAccessModeLocal = 0U;
constexpr std::uint8_t GAccessModeReferenced = 1U;
constexpr std::uint8_t GAccessModeVirtualized = 2U;
constexpr std::uint8_t GMethodNone = 0U;

/** True when a flag bit is set. */
bool has_flag(std::uint32_t flags, std::uint32_t bit) noexcept {
    return (flags & bit) != 0U;
}

/** Builds a structured editor-bulk validation error. */
Error editor_error(ErrorCategory category, std::string message, std::string path,
                   std::string limit) {
    Error error = make_error(category, std::move(message), "bulk-editor");
    error.path = std::move(path);
    error.limit = std::move(limit);
    return error;
}

/** Classifies an already decoded editor bulk prefix. */
EditorBulkPlacement classify_decoded_editor_bulk(const EditorBulkDataInfo& decoded,
                                                 std::uint64_t stream_position_after_record) {
    EditorBulkPlacement placement;
    placement.flags = decoded.flags;
    placement.has_offset_in_file = decoded.has_offset_in_file;
    placement.offset_in_file = decoded.offset_in_file;
    placement.payload_size = decoded.payload_size;
    placement.payload_content_id = decoded.payload_content_id;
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
    } else if (static_cast<std::uint64_t>(decoded.offset_in_file) == stream_position_after_record) {
        placement.branch = EditorBulkBranch::self_contained_inline;
        placement.payload_at_offset_in_file = true;
    } else {
        placement.branch = EditorBulkBranch::additional_data;
        placement.payload_at_offset_in_file = true;
    }
    return placement;
}

/** Resolves the owning export span for an inline editor-bulk record. */
ValueResult<std::pair<std::uint64_t, std::uint64_t>>
inline_export_span(const Package& package, std::uint64_t record_start,
                   std::uint64_t stream_position) {
    for (const ExportEntry& entry : package.exports) {
        if (entry.serial_offset < 0 || entry.serial_size < 0) {
            continue;
        }
        const std::uint64_t start = static_cast<std::uint64_t>(entry.serial_offset);
        const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
        if (size > std::numeric_limits<std::uint64_t>::max() - start) {
            continue;
        }
        const std::uint64_t end = start + size;
        if (record_start >= start && stream_position <= end) {
            return std::pair<std::uint64_t, std::uint64_t>{start, end};
        }
    }
    return std::unexpected(
        editor_error(ErrorCategory::malformed_structure,
                     "Inline editor bulk record lies outside its owning export payload",
                     "EditorBulkData.StreamPosition", "inside-export-SerialSize"));
}

/** Loads a 64-byte FCompressedBuffer at an absolute package offset. */
ValueResult<CompressedBufferHeader>
decode_package_compressed_buffer(std::span<const std::uint8_t> original, std::uint64_t offset,
                                 std::uint64_t region_end, std::uint64_t expected_raw_size) {
    if (offset > region_end) {
        return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                            "Editor bulk data payload offset lies outside the "
                                            "package payload region",
                                            "EditorBulkData.OffsetInFile",
                                            "OffsetInFile<=region-end"));
    }
    const std::span<const std::uint8_t> available = original.subspan(
        static_cast<std::size_t>(offset), static_cast<std::size_t>(region_end - offset));
    std::size_t consumed = 0U;
    ValueResult<CompressedBufferHeader> header = decode_compressed_buffer(available, consumed);
    if (!header) {
        return std::unexpected(header.error());
    }
    if (header->total_raw_size != expected_raw_size) {
        return std::unexpected(editor_error(
            ErrorCategory::malformed_structure,
            "Editor bulk data PayloadSize disagrees with FCompressedBuffer TotalRawSize",
            "EditorBulkData.PayloadSize", "FCompressedBuffer.TotalRawSize"));
    }
    if (header->method != GMethodNone) {
        return std::unexpected(editor_error(
            ErrorCategory::unsupported_compression,
            "Compressed FEditorBulkData payload content-id verification requires decompression "
            "(unsupported)",
            "EditorBulkData.PayloadContentId", "method=None"));
    }
    if (header->total_raw_size > available.size() - kCompressedBufferHeaderBytes) {
        return std::unexpected(editor_error(
            ErrorCategory::malformed_structure,
            "Editor bulk data raw payload exceeds the available compressed-buffer bytes",
            "CompressedBuffer.TotalRawSize", "TotalRawSize<=available-bytes"));
    }
    return header;
}

/** Compares a raw payload digest with the stored 20-byte content identifier. */
bool content_id_matches(const std::array<std::uint8_t, 20>& expected,
                        std::span<const std::uint8_t> raw) {
    const std::array<std::uint8_t, 20> digest = blake3_20(raw);
    return digest == expected;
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
    out = classify_decoded_editor_bulk(decoded, stream_position_after_record);
    return consumed;
}

ValueResult<std::size_t> validate_editor_bulk_in_package(const Package& package,
                                                         std::span<const std::uint8_t> data,
                                                         bool swapped,
                                                         std::uint64_t stream_position_after_record,
                                                         EditorBulkValidation& out) {
    EditorBulkDataInfo decoded;
    ValueResult<std::size_t> consumed = decode_editor_bulk_data(data, swapped, decoded);
    if (!consumed) {
        return std::unexpected(consumed.error());
    }
    const std::size_t prefix_bytes = *consumed;
    const EditorBulkPlacement placement =
        classify_decoded_editor_bulk(decoded, stream_position_after_record);
    const std::uint32_t flags = decoded.flags;
    const bool trailer = has_flag(flags, editor_bulk_flags::kStoredInPackageTrailer);
    const bool virtualized = has_flag(flags, editor_bulk_flags::kIsVirtualized);
    const bool cooked = has_flag(flags, editor_bulk_flags::kIsCooked);
    const bool legacy = has_flag(flags, editor_bulk_flags::kReferencesLegacyFile);
    const bool legacy_compressed = has_flag(flags, editor_bulk_flags::kLegacyFileIsCompressed);
    const bool workspace = has_flag(flags, editor_bulk_flags::kReferencesWorkspaceDomain);
    const bool sidecar = has_flag(flags, editor_bulk_flags::kHasPayloadSidecarFile);

    if (trailer && virtualized) {
        return std::unexpected(editor_error(
            ErrorCategory::malformed_structure,
            "Persisted editor bulk record sets both StoredInPackageTrailer and IsVirtualized",
            "EditorBulkData.Flags", "StoredInPackageTrailer|IsVirtualized=0"));
    }
    if (legacy_compressed && !legacy) {
        return std::unexpected(editor_error(
            ErrorCategory::malformed_structure,
            "LegacyFileIsCompressed requires ReferencesLegacyFile in persisted editor bulk flags",
            "EditorBulkData.Flags", "LegacyFileIsCompressed=>ReferencesLegacyFile"));
    }
    if (sidecar && (trailer || virtualized || cooked)) {
        return std::unexpected(
            editor_error(ErrorCategory::malformed_structure,
                         "HasPayloadSidecarFile requires the 56-byte legacy-offset record form",
                         "EditorBulkData.Flags",
                         "HasPayloadSidecarFile requires no trailer/virtualized/cooked bit"));
    }
    if (decoded.has_offset_in_file && decoded.offset_in_file < 0) {
        return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                            "Editor bulk data OffsetInFile is negative",
                                            "EditorBulkData.OffsetInFile", "minimum=0"));
    }
    if (stream_position_after_record < prefix_bytes) {
        return std::unexpected(
            editor_error(ErrorCategory::malformed_structure,
                         "Editor bulk data stream position precedes the end of its prefix",
                         "EditorBulkData.StreamPosition", ">=prefix-size"));
    }

    EditorBulkValidation result;
    result.placement = placement;

    if (trailer) {
        const PackageTrailerInfo& trailer_info = package.trailer;
        if (!trailer_info.present) {
            result.resolution = EditorBulkResolution::unresolvable_trailer_absent;
            out = result;
            return consumed;
        }
        std::size_t entry_index = trailer_info.entries.size();
        for (std::size_t index = 0U; index < trailer_info.entries.size(); ++index) {
            const TrailerLookupEntry& candidate = trailer_info.entries[index];
            if (std::equal(candidate.identifier.begin(), candidate.identifier.end(),
                           decoded.payload_content_id.begin())) {
                entry_index = index;
                break;
            }
        }
        if (entry_index == trailer_info.entries.size()) {
            result.resolution = EditorBulkResolution::unresolvable_trailer_entry_absent;
            out = result;
            return consumed;
        }
        result.has_trailer_entry = true;
        result.trailer_entry_index = static_cast<std::int64_t>(entry_index);
        const TrailerLookupEntry& entry = trailer_info.entries[entry_index];
        if (static_cast<std::uint64_t>(decoded.payload_size) != entry.raw_size) {
            return std::unexpected(
                editor_error(ErrorCategory::malformed_structure,
                             "Editor bulk data PayloadSize disagrees with trailer entry RawSize",
                             "EditorBulkData.PayloadSize", "entry.RawSize"));
        }
        if (entry.access_mode == GAccessModeReferenced) {
            result.resolution = EditorBulkResolution::unresolvable_referenced;
            out = result;
            return consumed;
        }
        if (entry.access_mode == GAccessModeVirtualized) {
            result.resolution = EditorBulkResolution::unresolvable_virtualized;
            out = result;
            return consumed;
        }
        if (entry.access_mode != GAccessModeLocal) {
            return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                                "Trailer payload entry access mode is invalid",
                                                "Trailer.Entry.AccessMode", "0|1|2"));
        }
        if (!package.loaded_from_source) {
            return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                                "Local trailer payload bytes are unavailable",
                                                "Trailer.PayloadData", "loaded-package"));
        }
        const std::span<const std::uint8_t> original(package.original_bytes.data(),
                                                     package.original_bytes.size());
        const std::span<const std::uint8_t> buffer =
            trailer_info.local_payload_view(original, entry);
        if (buffer.empty()) {
            return std::unexpected(editor_error(
                ErrorCategory::malformed_structure,
                "Local trailer payload range is invalid or exceeds PayloadsDataLength",
                "Trailer.PayloadData", "OffsetInFile+CompressedSize<=PayloadsDataLength"));
        }
        std::size_t buffer_consumed = 0U;
        ValueResult<CompressedBufferHeader> header =
            decode_compressed_buffer(buffer, buffer_consumed);
        if (!header) {
            return std::unexpected(header.error());
        }
        if (header->total_compressed_size != entry.compressed_size ||
            header->total_raw_size != entry.raw_size) {
            return std::unexpected(editor_error(
                ErrorCategory::malformed_structure,
                "Trailer entry CompressedSize/RawSize disagree with its FCompressedBuffer header",
                "Trailer.PayloadData", "entry-sizes==header-sizes"));
        }
        if (header->method != GMethodNone) {
            return std::unexpected(editor_error(
                ErrorCategory::unsupported_compression,
                "Compressed trailer payload method requires decompression for content-id "
                "verification (unsupported)",
                "EditorBulkData.PayloadContentId", "method=None"));
        }
        if (header->total_raw_size > buffer.size() - kCompressedBufferHeaderBytes) {
            return std::unexpected(
                editor_error(ErrorCategory::malformed_structure,
                             "Trailer raw payload exceeds the stored compressed-buffer bytes",
                             "CompressedBuffer.TotalRawSize", "TotalRawSize<=available-bytes"));
        }
        const std::span<const std::uint8_t> raw = buffer.subspan(
            kCompressedBufferHeaderBytes, static_cast<std::size_t>(header->total_raw_size));
        if (!content_id_matches(decoded.payload_content_id, raw)) {
            return std::unexpected(editor_error(
                ErrorCategory::hash_mismatch,
                "Editor bulk data PayloadContentId does not match the raw payload BLAKE3 digest",
                "EditorBulkData.PayloadContentId", "blake3_20(raw-payload)"));
        }
        const std::uint64_t buffer_offset =
            static_cast<std::uint64_t>(buffer.data() - original.data());
        result.resolution = EditorBulkResolution::resolved;
        result.payload_content_id_verified = true;
        result.payload_file_offset = buffer_offset + kCompressedBufferHeaderBytes;
        result.stored_payload_offset = buffer_offset;
        result.stored_payload_size = header->total_compressed_size;
        out = result;
        return consumed;
    }

    if (virtualized || cooked) {
        result.resolution = virtualized ? EditorBulkResolution::unresolvable_virtualized
                                        : EditorBulkResolution::unresolvable_external;
        out = result;
        return consumed;
    }
    if (workspace) {
        result.resolution = EditorBulkResolution::unresolvable_workspace;
        out = result;
        return consumed;
    }

    const std::span<const std::uint8_t> original(package.original_bytes.data(),
                                                 package.original_bytes.size());
    if (legacy) {
        if (legacy_compressed) {
            return std::unexpected(editor_error(
                ErrorCategory::unsupported_compression,
                "Legacy compressed FEditorBulkData payload (Zlib stream) is unsupported",
                "EditorBulkData.Flags", "LegacyFileIsCompressed=0"));
        }
        if (!package.loaded_from_source) {
            return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                                "Editor bulk payload bytes are unavailable",
                                                "EditorBulkData.OffsetInFile", "loaded-package"));
        }
        const std::uint64_t offset = static_cast<std::uint64_t>(decoded.offset_in_file);
        const std::uint64_t payload_size = static_cast<std::uint64_t>(decoded.payload_size);
        const BulkPayloadBounds bounds = bulk_payload_bounds_for_package(package);
        const std::uint64_t region_end = bounds.region_end;
        if (offset < bounds.region_start || offset > region_end ||
            payload_size > region_end - offset) {
            return std::unexpected(editor_error(
                ErrorCategory::malformed_structure,
                "Legacy editor bulk payload lies outside the package payload region",
                "EditorBulkData.OffsetInFile", "OffsetInFile+PayloadSize<=region-end"));
        }
        const std::span<const std::uint8_t> raw = original.subspan(
            static_cast<std::size_t>(offset), static_cast<std::size_t>(payload_size));
        if (!has_flag(flags, editor_bulk_flags::kLegacyKeyWasGuidDerived)) {
            if (!content_id_matches(decoded.payload_content_id, raw)) {
                return std::unexpected(editor_error(
                    ErrorCategory::hash_mismatch,
                    "Editor bulk data PayloadContentId does not match the raw payload BLAKE3 "
                    "digest",
                    "EditorBulkData.PayloadContentId", "blake3_20(raw-payload)"));
            }
            result.payload_content_id_verified = true;
        }
        result.resolution = EditorBulkResolution::resolved;
        result.payload_file_offset = offset;
        result.stored_payload_offset = offset;
        result.stored_payload_size = payload_size;
        out = result;
        return consumed;
    }

    if (placement.branch == EditorBulkBranch::sidecar_legacy && !package.loaded_from_source) {
        result.resolution = EditorBulkResolution::unresolvable_sidecar;
        out = result;
        return consumed;
    }
    if (placement.branch != EditorBulkBranch::self_contained_inline &&
        placement.branch != EditorBulkBranch::additional_data &&
        placement.branch != EditorBulkBranch::sidecar_legacy) {
        return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                            "Editor bulk data placement branch is unclassified",
                                            "EditorBulkData.Flags", "documented-branch"));
    }
    if (!package.loaded_from_source) {
        return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                            "Editor bulk payload bytes are unavailable",
                                            "EditorBulkData.OffsetInFile", "loaded-package"));
    }
    const std::uint64_t offset = static_cast<std::uint64_t>(decoded.offset_in_file);
    std::uint64_t region_end = 0U;
    if (placement.branch == EditorBulkBranch::self_contained_inline) {
        const std::uint64_t record_start = stream_position_after_record - prefix_bytes;
        ValueResult<std::pair<std::uint64_t, std::uint64_t>> span =
            inline_export_span(package, record_start, stream_position_after_record);
        if (!span) {
            return std::unexpected(span.error());
        }
        if (offset < span->first || offset > span->second) {
            return std::unexpected(editor_error(
                ErrorCategory::malformed_structure,
                "Inline editor bulk payload offset lies outside its owning export payload",
                "EditorBulkData.OffsetInFile", "export-start<=OffsetInFile<=export-end"));
        }
        region_end = span->second;
    } else {
        const BulkPayloadBounds bounds = bulk_payload_bounds_for_package(package);
        if (offset < bounds.region_start || offset > bounds.region_end) {
            return std::unexpected(
                editor_error(ErrorCategory::malformed_structure,
                             "Editor bulk payload offset lies outside the package payload region",
                             "EditorBulkData.OffsetInFile", "OffsetInFile<=region-end"));
        }
        region_end = bounds.region_end;
    }
    ValueResult<CompressedBufferHeader> header = decode_package_compressed_buffer(
        original, offset, region_end, static_cast<std::uint64_t>(decoded.payload_size));
    if (!header) {
        return std::unexpected(header.error());
    }
    const std::span<const std::uint8_t> raw =
        original.subspan(static_cast<std::size_t>(offset) + kCompressedBufferHeaderBytes,
                         static_cast<std::size_t>(header->total_raw_size));
    if (!content_id_matches(decoded.payload_content_id, raw)) {
        return std::unexpected(editor_error(
            ErrorCategory::hash_mismatch,
            "Editor bulk data PayloadContentId does not match the raw payload BLAKE3 digest",
            "EditorBulkData.PayloadContentId", "blake3_20(raw-payload)"));
    }
    result.resolution = EditorBulkResolution::resolved;
    result.payload_content_id_verified = true;
    result.payload_file_offset = offset + kCompressedBufferHeaderBytes;
    result.stored_payload_offset = offset;
    result.stored_payload_size = header->total_compressed_size;
    out = result;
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
        if (has_flag(record.flags, bulk_flags::kSize64Bit)) {
            size += GDuplicateSize64ExtraBytes;
        }
    }
    return size;
}

std::array<std::uint8_t, 20> editor_bulk_payload_content_id(std::span<const std::uint8_t> payload) {
    return blake3_20(payload);
}

ValueResult<std::vector<std::uint8_t>> encode_editor_bulk_data(const EditorBulkDataInfo& info,
                                                               bool swapped) {
    const std::uint32_t flags = info.flags & ~(editor_bulk_flags::kTransientMask |
                                               editor_bulk_flags::kLegacyKeyWasGuidDerived);
    const bool trailer = has_flag(flags, editor_bulk_flags::kStoredInPackageTrailer);
    const bool virtualized = has_flag(flags, editor_bulk_flags::kIsVirtualized);
    const bool cooked = has_flag(flags, editor_bulk_flags::kIsCooked);
    const bool legacy = has_flag(flags, editor_bulk_flags::kReferencesLegacyFile);
    const bool legacy_compressed = has_flag(flags, editor_bulk_flags::kLegacyFileIsCompressed);
    const bool sidecar = has_flag(flags, editor_bulk_flags::kHasPayloadSidecarFile);
    if (trailer && virtualized) {
        return std::unexpected(editor_error(
            ErrorCategory::malformed_structure,
            "Persisted editor bulk record sets both StoredInPackageTrailer and IsVirtualized",
            "EditorBulkData.Flags", "StoredInPackageTrailer|IsVirtualized=0"));
    }
    if (legacy_compressed && !legacy) {
        return std::unexpected(editor_error(ErrorCategory::malformed_structure,
                                            "LegacyFileIsCompressed requires ReferencesLegacyFile",
                                            "EditorBulkData.Flags",
                                            "LegacyFileIsCompressed=>ReferencesLegacyFile"));
    }
    if (sidecar && (trailer || virtualized || cooked)) {
        return std::unexpected(
            editor_error(ErrorCategory::malformed_structure,
                         "HasPayloadSidecarFile requires the 56-byte legacy-offset record form",
                         "EditorBulkData.Flags",
                         "HasPayloadSidecarFile requires no trailer/virtualized/cooked bit"));
    }
    if (info.payload_size < 0) {
        return std::unexpected(editor_error(ErrorCategory::invalid_argument,
                                            "Editor bulk data PayloadSize must be nonnegative",
                                            "EditorBulkData.PayloadSize", "minimum=0"));
    }
    const bool derived_offset = !trailer && !virtualized && !cooked;
    if (info.has_offset_in_file != derived_offset) {
        return std::unexpected(
            editor_error(ErrorCategory::invalid_argument,
                         "Editor bulk data OffsetInFile presence disagrees with stored flags",
                         "EditorBulkData.OffsetInFile", "presence-derived-from-flags"));
    }
    if (derived_offset && info.offset_in_file < 0) {
        return std::unexpected(editor_error(ErrorCategory::invalid_argument,
                                            "Editor bulk data OffsetInFile must be nonnegative",
                                            "EditorBulkData.OffsetInFile", "minimum=0"));
    }
    BinaryWriter writer(swapped);
    writer.write_u32(flags);
    for (std::uint32_t word : info.bulk_data_id_words) {
        writer.write_u32(word);
    }
    writer.write_bytes(info.payload_content_id);
    writer.write_i64(info.payload_size);
    if (derived_offset) {
        writer.write_i64(info.offset_in_file);
    }
    return writer.take_bytes();
}

} // namespace libuasset
