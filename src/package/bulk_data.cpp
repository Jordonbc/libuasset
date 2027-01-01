// SPDX-License-Identifier: MPL-2.0

#include "package/bulk_data.h"

#include <bit>
#include <cctype>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"

namespace libuasset {

namespace {

/** Byte widths for wire fields. */
constexpr std::size_t GUint8Size = 1U;
constexpr std::size_t GUint16Size = 2U;
constexpr std::size_t GUint32Size = 4U;
constexpr std::size_t GUint64Size = 8U;
constexpr std::size_t GGuidWordCount = 4U;
constexpr std::size_t GIoHashSize = 20U;

/** Bits per byte for little-endian assembly. */
constexpr unsigned GBitsPerByte = 8U;

/** Checks a field range and provides a deterministic truncation error. */
class ByteCursor {
  public:
    ByteCursor(std::span<const std::uint8_t> data, bool swapped) noexcept
        : data_(data), swapped_(swapped) {}

    std::size_t position() const noexcept {
        return position_;
    }
    std::size_t remaining() const noexcept {
        return data_.size() - position_;
    }

    bool read_u8(std::uint8_t& out) noexcept {
        if (!require(GUint8Size)) {
            return false;
        }
        out = data_[position_];
        position_ += GUint8Size;
        return true;
    }

    bool read_u16(std::uint16_t& out) noexcept {
        if (!require(GUint16Size)) {
            return false;
        }
        const std::uint16_t raw =
            static_cast<std::uint16_t>(data_[position_]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(data_[position_ + 1U])
                                       << GBitsPerByte);
        out = swapped_ ? std::byteswap(raw) : raw;
        position_ += GUint16Size;
        return true;
    }

    bool read_u32(std::uint32_t& out) noexcept {
        if (!require(GUint32Size)) {
            return false;
        }
        std::uint32_t raw = 0U;
        for (std::size_t index = 0U; index < GUint32Size; ++index) {
            raw |= static_cast<std::uint32_t>(data_[position_ + index])
                   << static_cast<unsigned>(index * GBitsPerByte);
        }
        out = swapped_ ? std::byteswap(raw) : raw;
        position_ += GUint32Size;
        return true;
    }

    bool read_u64(std::uint64_t& out) noexcept {
        if (!require(GUint64Size)) {
            return false;
        }
        std::uint64_t raw = 0U;
        for (std::size_t index = 0U; index < GUint64Size; ++index) {
            raw |= static_cast<std::uint64_t>(data_[position_ + index])
                   << static_cast<unsigned>(index * GBitsPerByte);
        }
        out = swapped_ ? std::byteswap(raw) : raw;
        position_ += GUint64Size;
        return true;
    }

    bool read_i32(std::int32_t& out) noexcept {
        std::uint32_t raw = 0U;
        if (!read_u32(raw)) {
            return false;
        }
        out = std::bit_cast<std::int32_t>(raw);
        return true;
    }

    bool read_i64(std::int64_t& out) noexcept {
        std::uint64_t raw = 0U;
        if (!read_u64(raw)) {
            return false;
        }
        out = std::bit_cast<std::int64_t>(raw);
        return true;
    }

    bool read_bytes(std::size_t count, std::uint8_t* out) noexcept {
        if (!require(count)) {
            return false;
        }
        if (count != 0U && out != nullptr) {
            std::memcpy(out, data_.data() + position_, count);
        }
        position_ += count;
        return true;
    }

  private:
    bool require(std::size_t count) const noexcept {
        return count <= data_.size() - position_;
    }

    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0U;
    bool swapped_ = false;
};

/** Builds a bulk diagnostic with structured path/limit and optional offset. */
Error bulk_error(ErrorCategory category, std::string message, std::string path, std::string limit,
                 bool has_offset = false, std::size_t offset = 0U) {
    Error error = make_error(category, std::move(message), "bulk-data");
    error.path = std::move(path);
    error.limit = std::move(limit);
    error.offset = static_cast<std::uint64_t>(offset);
    error.has_offset = has_offset;
    return error;
}

/** Builds a truncation error at a record-relative offset. */
Error truncated_error(std::string_view field, std::size_t offset) {
    return bulk_error(ErrorCategory::malformed_structure,
                      std::string("Truncated bulk record while reading ") + std::string(field),
                      "BulkRecord." + std::string(field), "truncated", true, offset);
}

/** Derives placement from raw flag bits with fixed precedence. */
BulkPlacement derive_placement(std::uint32_t flags) noexcept {
    if (flags == 0U) {
        return BulkPlacement::none;
    }
    if ((flags & bulk_flags::kForceInlinePayload) != 0U) {
        return BulkPlacement::inline_payload;
    }
    if ((flags & bulk_flags::kPayloadInSeparateFile) != 0U) {
        return BulkPlacement::separate_file;
    }
    if ((flags & bulk_flags::kWorkspaceDomainPayload) != 0U) {
        return BulkPlacement::workspace_domain;
    }
    if ((flags & bulk_flags::kPayloadAtEndOfFile) != 0U) {
        return BulkPlacement::end_of_package;
    }
    return BulkPlacement::unknown;
}

/** Returns comma-separated names of documented runtime-only flags in a mask. */
std::string describe_runtime_only_flags(std::uint32_t runtime_only) {
    struct NamedFlag {
        std::uint32_t bit;
        const char* name;
    };
    constexpr NamedFlag kFlags[] = {
        {bulk_flags::kUsesIoDispatcher, "UsesIoDispatcher"},
        {bulk_flags::kDataIsMemoryMapped, "DataIsMemoryMapped"},
        {bulk_flags::kHasAsyncReadPending, "HasAsyncReadPending"},
        {bulk_flags::kAlwaysAllowDiscard, "AlwaysAllowDiscard"},
    };
    std::string names;
    for (const NamedFlag& flag : kFlags) {
        if ((runtime_only & flag.bit) == 0U) {
            continue;
        }
        if (!names.empty()) {
            names += ", ";
        }
        names += flag.name;
    }
    return names;
}

} // namespace

ValueResult<BulkCompressedStreamInfo>
decode_bulk_compressed_stream(std::span<const std::uint8_t> data, bool archive_swapped,
                              std::int64_t expected_size, bool allow_partial, bool require_zlib,
                              const char* section);

ValueResult<std::size_t> decode_bulk_record(std::span<const std::uint8_t> data, bool swapped,
                                            BulkRecordInfo& out) {
    ByteCursor cursor(data, swapped);
    BulkRecordInfo decoded{};

    std::uint32_t flags = 0U;
    if (!cursor.read_u32(flags)) {
        return std::unexpected(truncated_error("Flags", cursor.position()));
    }
    decoded.flags = flags;

    const bool size64 = (flags & bulk_flags::kSize64Bit) != 0U;
    std::int64_t element_count = 0;
    std::int64_t size_on_disk = 0;
    if (size64) {
        if (!cursor.read_i64(element_count)) {
            return std::unexpected(truncated_error("ElementCount", cursor.position()));
        }
        if (!cursor.read_i64(size_on_disk)) {
            return std::unexpected(truncated_error("SizeOnDisk", cursor.position()));
        }
    } else {
        std::int32_t element_count32 = 0;
        std::int32_t size_on_disk32 = 0;
        if (!cursor.read_i32(element_count32)) {
            return std::unexpected(truncated_error("ElementCount", cursor.position()));
        }
        if (!cursor.read_i32(size_on_disk32)) {
            return std::unexpected(truncated_error("SizeOnDisk", cursor.position()));
        }
        element_count = element_count32;
        size_on_disk = size_on_disk32;
    }
    std::int64_t offset = 0;
    if (!cursor.read_i64(offset)) {
        return std::unexpected(truncated_error("Offset", cursor.position()));
    }
    decoded.element_count = element_count;
    decoded.size_on_disk = size_on_disk;
    decoded.offset = offset;

    if ((flags & bulk_flags::kBadDataVersion) != 0U) {
        std::uint16_t bad_version = 0U;
        if (!cursor.read_u16(bad_version)) {
            return std::unexpected(truncated_error("BadDataVersionDummy", cursor.position()));
        }
        decoded.has_bad_data_version = true;
        decoded.bad_data_version = bad_version;
    }
    if ((flags & bulk_flags::kDuplicateNonOptionalPayload) != 0U) {
        std::uint32_t duplicate_flags = 0U;
        std::int64_t duplicate_size = 0;
        std::int64_t duplicate_offset = 0;
        if (!cursor.read_u32(duplicate_flags)) {
            return std::unexpected(truncated_error("DuplicateFlags", cursor.position()));
        }
        if (size64) {
            if (!cursor.read_i64(duplicate_size)) {
                return std::unexpected(truncated_error("DuplicateSizeOnDisk", cursor.position()));
            }
        } else {
            std::int32_t duplicate_size32 = 0;
            if (!cursor.read_i32(duplicate_size32)) {
                return std::unexpected(truncated_error("DuplicateSizeOnDisk", cursor.position()));
            }
            duplicate_size = duplicate_size32;
        }
        if (!cursor.read_i64(duplicate_offset)) {
            return std::unexpected(truncated_error("DuplicateOffset", cursor.position()));
        }
        decoded.has_duplicate = true;
        decoded.duplicate_flags = duplicate_flags;
        decoded.duplicate_size_on_disk = duplicate_size;
        decoded.duplicate_offset = duplicate_offset;
    }

    if (decoded.element_count < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk record ElementCount is negative",
                                          "BulkRecord.ElementCount", "minimum=0"));
    }
    if (decoded.size_on_disk < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk record SizeOnDisk is negative",
                                          "BulkRecord.SizeOnDisk", "minimum=0"));
    }
    if (decoded.has_duplicate && decoded.duplicate_size_on_disk < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk record DuplicateSizeOnDisk is negative",
                                          "BulkRecord.DuplicateSizeOnDisk", "minimum=0"));
    }
    if (decoded.has_duplicate && decoded.duplicate_offset < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk record DuplicateOffset is negative",
                                          "BulkRecord.DuplicateOffset", "minimum=0"));
    }

    decoded.placement = derive_placement(flags);
    decoded.is_compressed = (flags & bulk_flags::kSerializeCompressedZLIB) != 0U;
    decoded.has_unknown_flags = (flags & ~bulk_flags::kKnownMask) != 0U;
    out = decoded;
    return cursor.position();
}

ValueResult<std::size_t> decode_editor_bulk_data(std::span<const std::uint8_t> data, bool swapped,
                                                 EditorBulkDataInfo& out) {
    ByteCursor cursor(data, swapped);
    EditorBulkDataInfo decoded{};

    std::uint32_t flags = 0U;
    if (!cursor.read_u32(flags)) {
        return std::unexpected(truncated_error("EditorFlags", cursor.position()));
    }
    decoded.flags = flags;

    std::array<std::uint32_t, GGuidWordCount> words{};
    for (std::size_t index = 0U; index < words.size(); ++index) {
        if (!cursor.read_u32(words[index])) {
            return std::unexpected(truncated_error("BulkDataId", cursor.position()));
        }
    }
    decoded.bulk_data_id_words = words;

    std::array<std::uint8_t, GIoHashSize> content_id{};
    if (!cursor.read_bytes(content_id.size(), content_id.data())) {
        return std::unexpected(truncated_error("PayloadContentId", cursor.position()));
    }
    decoded.payload_content_id = content_id;

    std::int64_t payload_size = 0;
    if (!cursor.read_i64(payload_size)) {
        return std::unexpected(truncated_error("PayloadSize", cursor.position()));
    }
    decoded.payload_size = payload_size;

    const bool has_offset = (flags & editor_bulk_flags::kStoredInPackageTrailer) == 0U &&
                            (flags & editor_bulk_flags::kIsVirtualized) == 0U &&
                            (flags & editor_bulk_flags::kIsCooked) == 0U;
    if (has_offset) {
        std::int64_t offset_in_file = 0;
        if (!cursor.read_i64(offset_in_file)) {
            return std::unexpected(truncated_error("OffsetInFile", cursor.position()));
        }
        decoded.has_offset_in_file = true;
        decoded.offset_in_file = offset_in_file;
    }

    if (decoded.payload_size < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Editor bulk data PayloadSize is negative",
                                          "EditorBulkData.PayloadSize", "minimum=0"));
    }
    decoded.has_unknown_flags = (flags & ~editor_bulk_flags::kKnownMask) != 0U;
    decoded.is_transient_flags_present = (flags & editor_bulk_flags::kTransientMask) != 0U;
    out = decoded;
    return cursor.position();
}

Status validate_bulk_payload_support(const BulkRecordInfo& record) {
    if ((record.flags & bulk_flags::kSerializeCompressedZLIB) != 0U || record.is_compressed) {
        return std::unexpected(bulk_error(
            ErrorCategory::unsupported_compression,
            "Compressed bulk payload flag SerializeCompressedZLIB (0x00000002) is unsupported; "
            "compressed payload bytes are not decoded",
            "BulkRecord.Flags", "SerializeCompressedZLIB=0"));
    }
    const std::uint32_t runtime_only = record.flags & bulk_flags::kRuntimeOnlyMask;
    if (runtime_only != 0U) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk record Flags contain runtime-only bits (" +
                                              describe_runtime_only_flags(runtime_only) +
                                              ") that must not be persisted on disk",
                                          "BulkRecord.Flags", "runtime-only=0"));
    }
    return {};
}

Status validate_bulk_placement_support(const BulkRecordInfo& record) {
    if ((record.flags & bulk_flags::kSerializeCompressedZLIB) != 0U || record.is_compressed) {
        return std::unexpected(bulk_error(
            ErrorCategory::unsupported_compression,
            "Compressed bulk payload form SerializeCompressedZLIB (0x00000002) is unsupported",
            "BulkRecord.Flags", "SerializeCompressedZLIB=0"));
    }
    const std::uint32_t runtime_only = record.flags & bulk_flags::kRuntimeOnlyMask;
    if (runtime_only != 0U) {
        return std::unexpected(bulk_error(
            ErrorCategory::malformed_structure,
            "Bulk record Flags contain documented runtime-only bits (" +
                describe_runtime_only_flags(runtime_only) + ") that must not be persisted",
            "BulkRecord.Flags", "runtime-only=0"));
    }
    if ((record.flags & bulk_flags::kPayloadInSeparateFile) != 0U) {
        return std::unexpected(bulk_error(ErrorCategory::unsupported_segment,
                                          "Separate-file/split bulk payload form is unsupported",
                                          "BulkRecord.Flags", "PayloadInSeparateFile=0"));
    }
    if ((record.flags & bulk_flags::kMemoryMappedPayload) != 0U) {
        return std::unexpected(bulk_error(ErrorCategory::unsupported_cooked,
                                          "Memory-mapped cooked bulk payload form is unsupported",
                                          "BulkRecord.Flags", "MemoryMappedPayload=0"));
    }
    if ((record.flags & bulk_flags::kDuplicateNonOptionalPayload) != 0U) {
        return std::unexpected(bulk_error(ErrorCategory::unsupported_operation,
                                          "Duplicate payload extension is not decoded",
                                          "BulkRecord.Flags", "DuplicateNonOptionalPayload=0"));
    }
    if ((record.flags & bulk_flags::kWorkspaceDomainPayload) != 0U) {
        return std::unexpected(bulk_error(ErrorCategory::unsupported_operation,
                                          "Workspace-domain sidecar payload form is unsupported",
                                          "BulkRecord.Flags", "WorkspaceDomainPayload=0"));
    }
    return {};
}

ValueResult<std::uint64_t> resolve_bulk_payload_offset(const BulkRecordInfo& record,
                                                       std::int64_t bulk_data_start_offset,
                                                       std::int32_t file_version_ue5) {
    const std::uint32_t flags = record.flags;
    if ((flags & bulk_flags::kForceInlinePayload) != 0U) {
        return std::unexpected(
            bulk_error(ErrorCategory::unsupported_operation,
                       "Inline bulk payload has no package-file bulk-region offset",
                       "BulkRecord.Flags", "ForceInlinePayload=0"));
    }
    if ((flags & bulk_flags::kPayloadInSeparateFile) != 0U) {
        return std::unexpected(bulk_error(
            ErrorCategory::unsupported_operation,
            "Separate-file bulk payload offsets are not resolved from the package bulk region",
            "BulkRecord.Flags", "PayloadInSeparateFile=0"));
    }
    if ((flags & bulk_flags::kWorkspaceDomainPayload) != 0U) {
        return std::unexpected(bulk_error(
            ErrorCategory::unsupported_operation,
            "Workspace-domain bulk payload offsets are not resolved from the package bulk region",
            "BulkRecord.Flags", "WorkspaceDomainPayload=0"));
    }
    if ((flags & bulk_flags::kPayloadAtEndOfFile) == 0U) {
        return std::unexpected(bulk_error(ErrorCategory::unsupported_operation,
                                          "Bulk record is not marked as an end-of-package payload",
                                          "BulkRecord.Flags", "PayloadAtEndOfFile=1"));
    }
    if (record.offset < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk payload offset is negative", "BulkRecord.Offset",
                                          "minimum=0"));
    }
    if (record.size_on_disk < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk payload size on disk is negative",
                                          "BulkRecord.SizeOnDisk", "minimum=0"));
    }

    if (bulk_data_start_offset <= 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Package has no bulk data start offset",
                                          "Package.BulkDataStartOffset", "positive-required"));
    }
    const bool no_fix_up = (flags & bulk_flags::kNoOffsetFixUp) != 0U;
    const bool absolute_offset = no_fix_up && file_version_ue5 < ue5_version::kDataResources;
    if (absolute_offset) {
        return static_cast<std::uint64_t>(record.offset);
    }
    if (record.offset > std::numeric_limits<std::int64_t>::max() - bulk_data_start_offset) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk payload offset exceeds int64 range",
                                          "BulkRecord.Offset", "int64-range"));
    }
    return static_cast<std::uint64_t>(bulk_data_start_offset + record.offset);
}

BulkPayloadBounds bulk_payload_bounds_for_package(const Package& package) {
    BulkPayloadBounds bounds;
    bounds.file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    bounds.end_tag_offset = package.end_tag_offset;
    const std::int64_t bulk_start = package.summary.bulk_data_start_offset;
    bounds.region_start = bulk_start > 0 ? static_cast<std::uint64_t>(bulk_start) : 0U;
    const std::uint64_t header_end =
        package.summary.total_header_size > 0
            ? static_cast<std::uint64_t>(package.summary.total_header_size)
            : 0U;
    const std::uint64_t minimum_offset =
        bounds.region_start > 0U ? bounds.region_start : header_end;
    std::uint64_t region_end = package_payload_region_end(package, minimum_offset);
    const std::array<char, 4> bulk_fourcc = {'b', 'u', 'l', 'k'};
    for (const OffsetTableRow& row : package.offset_table.rows) {
        if (row.fourcc != bulk_fourcc || row.offset > bounds.file_size ||
            row.size > bounds.file_size - row.offset) {
            continue;
        }
        const std::uint64_t row_end = row.offset + row.size;
        if (row.offset > bounds.region_start && row.offset < region_end) {
            bounds.region_start = row.offset;
        }
        if (row_end >= bounds.region_start && row_end < region_end) {
            region_end = row_end;
        }
    }
    bounds.region_end = region_end;
    return bounds;
}

ValueResult<BulkPayloadRange> validate_bulk_payload_range(const BulkRecordInfo& record,
                                                          std::uint64_t file_offset,
                                                          const BulkPayloadBounds& bounds) {
    if (record.size_on_disk < 0) {
        return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                          "Bulk payload size on disk is negative",
                                          "BulkRecord.SizeOnDisk", "minimum=0"));
    }
    const std::uint64_t payload_size = static_cast<std::uint64_t>(record.size_on_disk);
    const std::uint64_t region_end =
        bounds.region_end != 0U ? bounds.region_end
                                : payload_region_end(bounds.file_size, bounds.end_tag_offset);
    if (file_offset < bounds.region_start) {
        return std::unexpected(
            bulk_error(ErrorCategory::malformed_structure,
                       "Bulk payload offset precedes the package bulk data region",
                       "BulkRecord.Offset", "Offset>=BulkDataStartOffset"));
    }
    if (file_offset > region_end) {
        return std::unexpected(
            bulk_error(ErrorCategory::malformed_structure,
                       "Bulk payload offset lies outside the package payload region",
                       "BulkRecord.Offset", "Offset<=region-end"));
    }
    if (payload_size > std::numeric_limits<std::uint64_t>::max() - file_offset) {
        return std::unexpected(bulk_error(
            ErrorCategory::malformed_structure, "Bulk payload offset+size exceeds uint64 range",
            "BulkRecord.SizeOnDisk", "Offset+SizeOnDisk<=uint64-max"));
    }
    if (payload_size > region_end - file_offset) {
        return std::unexpected(
            bulk_error(ErrorCategory::malformed_structure,
                       "Bulk payload offset+size exceeds the package payload region",
                       "BulkRecord.SizeOnDisk", "Offset+SizeOnDisk<=region-end"));
    }
    return BulkPayloadRange{file_offset, payload_size};
}

ValueResult<BulkCompressedFraming>
decode_bulk_compressed_framing(std::span<const std::uint8_t> data, bool swapped) {
    // Framing metadata is a view over the fully validated legacy chunk stream;
    // no codec decompression is performed.
    ValueResult<BulkCompressedStreamInfo> stream =
        decode_bulk_compressed_stream(data, swapped, -1, false, false);
    if (!stream) {
        return std::unexpected(stream.error());
    }
    BulkCompressedFraming result;
    result.format = stream->format;
    result.chunk_size = stream->chunk_size;
    result.has_compressor_name = stream->format == BulkCompressedFormat::v2;
    result.compressor_name = NameRef{static_cast<std::int32_t>(stream->compressor_index), 0};
    result.summary_compressed_size = stream->summary_compressed_size;
    result.summary_uncompressed_size = stream->summary_uncompressed_size;
    // ABI-preserved fields: consumed length in opaque_tail_offset, no tail.
    result.opaque_tail_offset = static_cast<std::uint64_t>(data.size());
    result.opaque_tail_size = 0U;
    return result;
}

Status normalize_uncooked_bulk_flags(std::uint32_t stored_flags, BulkPlacement placement,
                                     std::uint32_t& out_flags) {
    if (placement != BulkPlacement::inline_payload && placement != BulkPlacement::end_of_package) {
        return std::unexpected(
            bulk_error(ErrorCategory::unsupported_operation,
                       "Uncooked bulk record emission requires inline or end-of-package placement",
                       "BulkRecord.Placement", "inline|end-of-package"));
    }
    if ((stored_flags & bulk_flags::kRuntimeOnlyMask) != 0U) {
        return std::unexpected(
            bulk_error(ErrorCategory::malformed_structure,
                       "Bulk record Flags contain runtime-only bits that must not be persisted",
                       "BulkRecord.Flags", "runtime-only=0"));
    }
    /* Uncooked saves preserve per-bulk SerializeCompressedZLIB; cooking clears it. */
    constexpr std::uint32_t GWriterCleared =
        bulk_flags::kPayloadAtEndOfFile | bulk_flags::kForceSingleElementSerialization |
        bulk_flags::kPayloadInSeparateFile | bulk_flags::kNoOffsetFixUp |
        bulk_flags::kWorkspaceDomainPayload | bulk_flags::kForceInlinePayload |
        bulk_flags::kForceNotInlinePayload;
    std::uint32_t flags = stored_flags & ~GWriterCleared;
    if (placement == BulkPlacement::inline_payload) {
        flags |= bulk_flags::kForceInlinePayload;
    } else {
        flags |= bulk_flags::kPayloadAtEndOfFile;
    }
    out_flags = flags;
    return {};
}

ValueResult<std::vector<std::uint8_t>>
encode_uncooked_bulk_record(const BulkRecordInfo& record, BulkPlacement placement,
                            std::span<const std::uint8_t> payload, bool swapped) {
    std::uint32_t normalized = 0U;
    const Status flags_status = normalize_uncooked_bulk_flags(record.flags, placement, normalized);
    if (!flags_status) {
        return std::unexpected(flags_status.error());
    }
    if (placement == BulkPlacement::end_of_package) {
        if (!payload.empty()) {
            return std::unexpected(
                bulk_error(ErrorCategory::invalid_argument,
                           "End-of-package record-only emission accepts no inline payload bytes",
                           "BulkRecord.Payload", "payload-size=0"));
        }
    } else if (payload.size() != static_cast<std::size_t>(record.size_on_disk)) {
        return std::unexpected(bulk_error(ErrorCategory::invalid_argument,
                                          "Inline payload length disagrees with SizeOnDisk",
                                          "BulkRecord.SizeOnDisk", "SizeOnDisk==payload-size"));
    }
    if (placement == BulkPlacement::inline_payload &&
        (normalized & bulk_flags::kSerializeCompressedZLIB) != 0U) {
        ValueResult<BulkCompressedStreamInfo> stream =
            decode_bulk_compressed_stream(payload, swapped, -1, false, true);
        if (!stream) {
            return std::unexpected(stream.error());
        }
    }
    BulkRecordInfo copy = record;
    copy.flags = normalized;
    copy.is_compressed = (normalized & bulk_flags::kSerializeCompressedZLIB) != 0U;
    copy.placement = placement;
    if ((normalized &
         (bulk_flags::kMemoryMappedPayload | bulk_flags::kDuplicateNonOptionalPayload)) != 0U) {
        return std::unexpected(bulk_error(
            ErrorCategory::unsupported_operation,
            "Uncooked bulk record emission refuses cooked memory-mapped or duplicate forms",
            "BulkRecord.Flags", "MemoryMappedPayload=0|DuplicateNonOptionalPayload=0"));
    }
    ValueResult<std::vector<std::uint8_t>> encoded = encode_bulk_record(copy, swapped);
    if (!encoded) {
        return encoded;
    }
    if (placement == BulkPlacement::inline_payload && !payload.empty()) {
        encoded->insert(encoded->end(), payload.begin(), payload.end());
    }
    return encoded;
}

ValueResult<std::vector<std::uint8_t>> encode_bulk_record(const BulkRecordInfo& record,
                                                          bool swapped) {
    std::uint32_t flags = record.flags;
    if ((flags & bulk_flags::kRuntimeOnlyMask) != 0U) {
        return std::unexpected(
            bulk_error(ErrorCategory::malformed_structure,
                       "Bulk record Flags contain runtime-only bits that must not be persisted",
                       "BulkRecord.Flags", "runtime-only=0"));
    }
    if (record.element_count < 0 || record.size_on_disk < 0 || record.offset < 0) {
        return std::unexpected(bulk_error(ErrorCategory::invalid_argument,
                                          "Bulk record count, size and offset must be nonnegative",
                                          "BulkRecord.Fields", "minimum=0"));
    }
    const bool has_bad_version = (flags & bulk_flags::kBadDataVersion) != 0U;
    if (has_bad_version != record.has_bad_data_version) {
        return std::unexpected(bulk_error(ErrorCategory::invalid_argument,
                                          "BadDataVersion flag and field presence disagree",
                                          "BulkRecord.Flags", "BadDataVersion-consistent"));
    }
    const bool has_duplicate = (flags & bulk_flags::kDuplicateNonOptionalPayload) != 0U;
    if (has_duplicate != record.has_duplicate) {
        return std::unexpected(bulk_error(
            ErrorCategory::invalid_argument, "Duplicate flag and extension presence disagree",
            "BulkRecord.Flags", "DuplicateNonOptionalPayload-consistent"));
    }
    if (has_duplicate && (record.duplicate_size_on_disk < 0 || record.duplicate_offset < 0)) {
        return std::unexpected(bulk_error(ErrorCategory::invalid_argument,
                                          "Duplicate payload sizes/offsets must be nonnegative",
                                          "BulkRecord.Duplicate", "minimum=0"));
    }
    if (!has_bad_version && record.bad_data_version != 0U) {
        return std::unexpected(bulk_error(ErrorCategory::invalid_argument,
                                          "BadDataVersion dummy is nonzero without its flag",
                                          "BulkRecord.BadDataVersion", "consistent"));
    }
    if (record.element_count > std::numeric_limits<std::int32_t>::max() ||
        record.size_on_disk > std::numeric_limits<std::int32_t>::max() ||
        (has_duplicate &&
         record.duplicate_size_on_disk > std::numeric_limits<std::int32_t>::max())) {
        flags |= bulk_flags::kSize64Bit;
    }
    const bool size64 = (flags & bulk_flags::kSize64Bit) != 0U;
    BinaryWriter writer(swapped);
    writer.write_u32(flags);
    if (size64) {
        writer.write_i64(record.element_count);
        writer.write_i64(record.size_on_disk);
    } else {
        writer.write_i32(static_cast<std::int32_t>(record.element_count));
        writer.write_i32(static_cast<std::int32_t>(record.size_on_disk));
    }
    writer.write_i64(record.offset);
    if (has_bad_version) {
        writer.write_u16(record.bad_data_version);
    }
    if (has_duplicate) {
        writer.write_u32(record.duplicate_flags);
        if (size64) {
            writer.write_i64(record.duplicate_size_on_disk);
        } else {
            writer.write_i32(static_cast<std::int32_t>(record.duplicate_size_on_disk));
        }
        writer.write_i64(record.duplicate_offset);
    }
    return writer.take_bytes();
}

bool compression_flags_valid(std::uint32_t flags) noexcept {
    return (flags & ~compression_flags::kValidMask) == 0U;
}

CompressionFormat compression_format_from_deprecated_flags(std::uint32_t flags) noexcept {
    if ((flags & compression_flags::kZlibDeprecated) != 0U) {
        return CompressionFormat::zlib;
    }
    if ((flags & compression_flags::kGzipDeprecated) != 0U) {
        return CompressionFormat::gzip;
    }
    if ((flags & compression_flags::kCustomDeprecated) != 0U) {
        return CompressionFormat::oodle;
    }
    return CompressionFormat::none;
}

CompressionLevelBias compression_level_bias(std::uint32_t flags) noexcept {
    if ((flags & compression_flags::kBiasSpeed) != 0U) {
        return CompressionLevelBias::fastest;
    }
    if ((flags & compression_flags::kBiasMemory) != 0U) {
        return CompressionLevelBias::best;
    }
    return CompressionLevelBias::default_level;
}

void oodle_compression_selection(std::uint32_t flags, OodleCompressor& compressor,
                                 OodleUsage& usage) noexcept {
    compressor = OodleCompressor::kraken;
    if ((flags & compression_flags::kForPackaging) != 0U) {
        usage = OodleUsage::optimal2;
    } else if ((flags & compression_flags::kBiasSpeed) != 0U) {
        compressor = OodleCompressor::mermaid;
        usage = OodleUsage::hyper_fast2;
    } else if ((flags & compression_flags::kBiasMemory) != 0U) {
        usage = OodleUsage::normal;
    } else {
        usage = OodleUsage::fast;
    }
}

namespace {

/** Lowercases ASCII bytes for compressor-name comparison. */
std::string ascii_lower(std::string_view text) {
    std::string result(text);
    for (char& character : result) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return result;
}

/** Builds one compressed-stream error with section, path and limit. */
Error compressed_error(ErrorCategory category, std::string message, std::string path,
                       std::string limit, bool has_offset, std::size_t offset,
                       const char* section) {
    Error error = make_error(category, std::move(message), section);
    error.path = std::move(path);
    error.limit = std::move(limit);
    error.offset = static_cast<std::uint64_t>(offset);
    error.has_offset = has_offset;
    return error;
}

} // namespace

CompressionFormat compression_format_from_v2_name(std::uint8_t index,
                                                  std::string_view custom_name) noexcept {
    switch (index) {
    case 0U: {
        const std::string lowered = ascii_lower(custom_name);
        if (lowered == "zlib") {
            return CompressionFormat::zlib;
        }
        if (lowered == "gzip") {
            return CompressionFormat::gzip;
        }
        if (lowered == "oodle") {
            return CompressionFormat::oodle;
        }
        if (lowered == "lz4" || lowered == "lz4hc") {
            return CompressionFormat::lz4;
        }
        if (lowered == "none" || lowered.empty()) {
            return CompressionFormat::none;
        }
        return CompressionFormat::custom;
    }
    case 1U:
        return CompressionFormat::none;
    case 2U:
        return CompressionFormat::oodle;
    case 3U:
        return CompressionFormat::zlib;
    case 4U:
        return CompressionFormat::gzip;
    case 5U:
        return CompressionFormat::lz4;
    default:
        return CompressionFormat::none;
    }
}

std::uint8_t compression_v2_name_index(CompressionFormat format) noexcept {
    switch (format) {
    case CompressionFormat::none:
        return 1U;
    case CompressionFormat::oodle:
        return 2U;
    case CompressionFormat::zlib:
        return 3U;
    case CompressionFormat::gzip:
        return 4U;
    case CompressionFormat::lz4:
        return 5U;
    case CompressionFormat::custom:
        return 0U;
    }
    return 1U;
}

ValueResult<BulkCompressedStreamInfo>
decode_bulk_compressed_stream(std::span<const std::uint8_t> data, bool archive_swapped,
                              std::int64_t expected_size, bool allow_partial, bool require_zlib,
                              const char* section) {
    (void)archive_swapped;
    constexpr std::uint64_t GPackageFileTag = 0x9E2A83C1ULL;
    constexpr std::uint64_t GArchiveV2Tag = 0x222222229E2A83C1ULL;
    constexpr std::int64_t GDefaultChunkSize = 131072;
    constexpr std::int64_t GMaxSummarySize = std::numeric_limits<std::int64_t>::max() / 2;
    constexpr std::int64_t GMaxChunkSize = std::numeric_limits<std::int32_t>::max();

    if (data.size() < 16U) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Truncated legacy compressed bulk header",
            "BulkCompressed.Header", "minimum=16", true, data.size(), section));
    }
    std::uint64_t raw_little_tag = 0U;
    for (std::size_t index = 0U; index < 8U; ++index) {
        raw_little_tag |= static_cast<std::uint64_t>(data[index])
                          << static_cast<unsigned>(index * 8U);
    }
    const std::uint64_t v1_swapped = std::byteswap(GPackageFileTag);
    const std::uint64_t v2_swapped = std::byteswap(GArchiveV2Tag);
    bool field_swapped = false;
    bool is_v2 = false;
    if (raw_little_tag == GArchiveV2Tag) {
        is_v2 = true;
    } else if (raw_little_tag == v2_swapped) {
        is_v2 = true;
        field_swapped = true;
    } else if (raw_little_tag == GPackageFileTag) {
        is_v2 = false;
    } else if (raw_little_tag == v1_swapped) {
        is_v2 = false;
        field_swapped = true;
    } else {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Legacy compressed bulk header tag is not recognized", "BulkCompressed.Header.Tag",
            "PACKAGE_FILE_TAG|ARCHIVE_V2_HEADER_TAG", true, 0U, section));
    }

    BinaryReader reader(data, field_swapped);
    std::uint64_t tag = 0U;
    if (!reader.read_u64(tag)) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Truncated legacy compressed bulk header",
            "BulkCompressed.Header", "minimum=16", true, reader.position(), section));
    }
    std::int64_t raw_chunk_size = 0;
    if (!reader.read_i64(raw_chunk_size)) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Truncated legacy compressed bulk header",
            "BulkCompressed.Header", "minimum=16", true, reader.position(), section));
    }
    BulkCompressedStreamInfo result;
    result.format = is_v2 ? BulkCompressedFormat::v2 : BulkCompressedFormat::legacy_v1;
    result.field_swapped = field_swapped;
    std::int64_t chunk_size = raw_chunk_size;
    if (!is_v2 && raw_chunk_size == static_cast<std::int64_t>(GPackageFileTag)) {
        chunk_size = GDefaultChunkSize;
    }
    if (chunk_size <= 0 || chunk_size >= GMaxChunkSize) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Legacy compressed bulk chunk size is invalid",
            "BulkCompressed.ChunkSize", "0<chunk_size<INT32_MAX", true, 8U, section));
    }
    result.chunk_size = chunk_size;

    if (is_v2) {
        std::uint8_t index = 0U;
        if (!reader.read_u8(index)) {
            return std::unexpected(compressed_error(
                ErrorCategory::malformed_structure,
                "Truncated legacy compressed bulk compressor name", "BulkCompressed.CompressorName",
                "index", true, reader.position(), section));
        }
        result.compressor_index = index;
        if (index == 0U) {
            const ValueResult<FString> custom = reader.read_fstring(ParseLimits{}, 1024U);
            if (!custom) {
                return std::unexpected(compressed_error(
                    ErrorCategory::malformed_structure,
                    "Truncated legacy compressed bulk compressor custom name",
                    "BulkCompressed.CompressorName", "FString", true, reader.position(), section));
            }
            result.has_custom_compressor_name = true;
            result.custom_compressor_name = custom->to_utf8();
        }
        result.compression_format =
            compression_format_from_v2_name(index, result.custom_compressor_name);
    } else {
        result.compressor_index = 0U;
        result.compression_format = CompressionFormat::zlib;
    }
    result.compression_format_valid = result.compression_format == CompressionFormat::zlib ||
                                      result.compression_format == CompressionFormat::gzip ||
                                      result.compression_format == CompressionFormat::oodle ||
                                      result.compression_format == CompressionFormat::lz4;
    if (require_zlib && result.compression_format != CompressionFormat::zlib) {
        return std::unexpected(compressed_error(
            ErrorCategory::unsupported_compression,
            "Legacy compressed bulk stream is not Zlib-compressed", "BulkCompressed.CompressorName",
            "Zlib", true, reader.position(), section));
    }
    if (!result.compression_format_valid) {
        return std::unexpected(
            compressed_error(ErrorCategory::unsupported_compression,
                             "Legacy compressed bulk compressor format is not valid",
                             "BulkCompressed.CompressorName", "built-in-or-registered", true,
                             reader.position(), section));
    }

    std::int64_t summary_compressed = 0;
    std::int64_t summary_uncompressed = 0;
    if (!reader.read_i64(summary_compressed) || !reader.read_i64(summary_uncompressed)) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Truncated legacy compressed bulk summary",
            "BulkCompressed.Summary", "16-bytes", true, reader.position(), section));
    }
    if (summary_compressed < 0 || summary_compressed > GMaxSummarySize ||
        summary_uncompressed < 0 || summary_uncompressed > GMaxSummarySize) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure, "Legacy compressed bulk summary size is invalid",
            "BulkCompressed.Summary", "0<=size<=INT64_MAX/2", true, reader.position(), section));
    }
    if (expected_size >= 0) {
        if (allow_partial) {
            if (summary_uncompressed > expected_size) {
                return std::unexpected(
                    compressed_error(ErrorCategory::malformed_structure,
                                     "Legacy compressed summary exceeds requested partial output",
                                     "BulkCompressed.Summary", "uncompressed<=requested", true,
                                     reader.position(), section));
            }
        } else if (summary_uncompressed != expected_size) {
            return std::unexpected(
                compressed_error(ErrorCategory::malformed_structure,
                                 "Legacy compressed summary disagrees with requested read length",
                                 "BulkCompressed.Summary", "uncompressed==requested", true,
                                 reader.position(), section));
        }
    }
    result.summary_compressed_size = summary_compressed;
    result.summary_uncompressed_size = summary_uncompressed;

    const std::uint64_t count = static_cast<std::uint64_t>(summary_uncompressed / chunk_size) +
                                (summary_uncompressed % chunk_size != 0 ? 1U : 0U);
    if (count > (data.size() - reader.position()) / 16U) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Legacy compressed chunk table exceeds available bytes", "BulkCompressed.ChunkTable",
            "count*16<=remaining", true, reader.position(), section));
    }
    result.chunks.reserve(static_cast<std::size_t>(count));
    std::int64_t sum_compressed = 0;
    std::int64_t sum_uncompressed = 0;
    for (std::uint64_t ordinal = 0U; ordinal < count; ++ordinal) {
        BulkCompressedChunkInfo chunk;
        if (!reader.read_i64(chunk.compressed_size) || !reader.read_i64(chunk.uncompressed_size)) {
            return std::unexpected(compressed_error(
                ErrorCategory::malformed_structure, "Truncated legacy compressed chunk table",
                "BulkCompressed.ChunkTable", "16-bytes-entry", true, reader.position(), section));
        }
        if (chunk.compressed_size < 0 || chunk.compressed_size > GMaxSummarySize ||
            chunk.uncompressed_size < 0 || chunk.uncompressed_size > GMaxSummarySize) {
            return std::unexpected(compressed_error(
                ErrorCategory::malformed_structure, "Legacy compressed chunk size is invalid",
                "BulkCompressed.ChunkEntry", "0<=size<=INT64_MAX/2", true, reader.position() - 16U,
                section));
        }
        if (sum_compressed > GMaxSummarySize - chunk.compressed_size ||
            sum_uncompressed > GMaxSummarySize - chunk.uncompressed_size) {
            return std::unexpected(compressed_error(ErrorCategory::malformed_structure,
                                                    "Legacy compressed chunk size sum overflows",
                                                    "BulkCompressed.ChunkTable", "sum<=INT64_MAX/2",
                                                    true, reader.position() - 16U, section));
        }
        sum_compressed += chunk.compressed_size;
        sum_uncompressed += chunk.uncompressed_size;
        result.chunks.push_back(chunk);
    }
    if (sum_compressed != summary_compressed || sum_uncompressed != summary_uncompressed) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Legacy compressed chunk table sums disagree with summary", "BulkCompressed.ChunkTable",
            "sum==summary", true, reader.position(), section));
    }
    const std::uint64_t payload_start = reader.position();
    if (static_cast<std::uint64_t>(summary_compressed) != reader.remaining()) {
        return std::unexpected(compressed_error(
            ErrorCategory::malformed_structure,
            "Legacy compressed chunk payloads disagree with summary or have trailing bytes",
            "BulkCompressed.ChunkPayloads", "payload-bytes==summary.compressed", true,
            payload_start, section));
    }
    std::uint64_t cursor = payload_start;
    for (BulkCompressedChunkInfo& chunk : result.chunks) {
        chunk.payload_offset = cursor;
        cursor += static_cast<std::uint64_t>(chunk.compressed_size);
    }
    result.consumed = data.size();
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_bulk_compressed_stream(const BulkCompressedEncodeDesc& desc, const char* section) {
    constexpr std::uint64_t GPackageFileTag = 0x9E2A83C1ULL;
    constexpr std::uint64_t GArchiveV2Tag = 0x222222229E2A83C1ULL;
    constexpr std::int64_t GMaxSummarySize = std::numeric_limits<std::int64_t>::max() / 2;
    constexpr std::int64_t GMaxChunkSize = std::numeric_limits<std::int32_t>::max();
    if (desc.format != BulkCompressedFormat::v2 && desc.format != BulkCompressedFormat::legacy_v1) {
        return std::unexpected(compressed_error(
            ErrorCategory::invalid_argument, "Unsupported legacy compressed framing version",
            "BulkCompressed.Format", "v1|v2", false, 0U, section));
    }
    if (desc.chunk_size <= 0 || desc.chunk_size >= GMaxChunkSize) {
        return std::unexpected(compressed_error(
            ErrorCategory::invalid_argument, "Legacy compressed chunk size is out of range",
            "BulkCompressed.ChunkSize", "0<chunk_size<INT32_MAX", false, 0U, section));
    }
    if (desc.chunks.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(compressed_error(
            ErrorCategory::invalid_argument, "Legacy compressed chunk count is too large",
            "BulkCompressed.Chunks", "count<=INT32_MAX", false, 0U, section));
    }
    if (desc.chunks.empty()) {
        return std::unexpected(compressed_error(
            ErrorCategory::invalid_argument, "Legacy compressed stream requires at least one chunk",
            "BulkCompressed.Chunks", "count>0", false, 0U, section));
    }
    std::int64_t total_uncompressed = 0;
    std::int64_t total_compressed = 0;
    for (std::size_t index = 0U; index < desc.chunks.size(); ++index) {
        const BulkCompressedChunkInput& chunk = desc.chunks[index];
        if (chunk.uncompressed_size <= 0 || chunk.uncompressed_size > desc.chunk_size) {
            return std::unexpected(compressed_error(
                ErrorCategory::invalid_argument,
                "Legacy compressed chunk uncompressed size exceeds chunk size",
                "BulkCompressed.ChunkInput", "0<uncompressed<=chunk_size", false, index, section));
        }
        if (index + 1U < desc.chunks.size() && chunk.uncompressed_size != desc.chunk_size) {
            return std::unexpected(compressed_error(
                ErrorCategory::invalid_argument,
                "Legacy compressed non-final chunk must equal chunk size",
                "BulkCompressed.ChunkInput", "uncompressed==chunk_size", false, index, section));
        }
        if (chunk.compressed.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::unexpected(compressed_error(
                ErrorCategory::invalid_argument, "Legacy compressed chunk payload is too large",
                "BulkCompressed.ChunkInput", "compressed<=INT64_MAX", false, index, section));
        }
        const std::int64_t compressed_size = static_cast<std::int64_t>(chunk.compressed.size());
        if (total_uncompressed > GMaxSummarySize - chunk.uncompressed_size ||
            total_compressed > GMaxSummarySize - compressed_size) {
            return std::unexpected(compressed_error(
                ErrorCategory::invalid_argument, "Legacy compressed stream sizes overflow",
                "BulkCompressed.ChunkInput", "sum<=INT64_MAX/2", false, index, section));
        }
        total_uncompressed += chunk.uncompressed_size;
        total_compressed += compressed_size;
    }
    const std::uint64_t expected_count =
        static_cast<std::uint64_t>(total_uncompressed / desc.chunk_size) +
        (total_uncompressed % desc.chunk_size != 0 ? 1U : 0U);
    if (expected_count != desc.chunks.size()) {
        return std::unexpected(compressed_error(
            ErrorCategory::invalid_argument,
            "Legacy compressed chunk list does not match ceil(total/chunk_size)",
            "BulkCompressed.Chunks", "count==ceil(total/chunk_size)", false, 0U, section));
    }
    BinaryWriter writer(desc.swapped);
    if (desc.format == BulkCompressedFormat::v2) {
        writer.write_u64(GArchiveV2Tag);
        writer.write_i64(desc.chunk_size);
        writer.write_u8(compression_v2_name_index(CompressionFormat::zlib));
    } else {
        writer.write_u64(GPackageFileTag);
        writer.write_i64(desc.chunk_size);
    }
    writer.write_i64(total_compressed);
    writer.write_i64(total_uncompressed);
    for (const BulkCompressedChunkInput& chunk : desc.chunks) {
        writer.write_i64(static_cast<std::int64_t>(chunk.compressed.size()));
        writer.write_i64(chunk.uncompressed_size);
    }
    for (const BulkCompressedChunkInput& chunk : desc.chunks) {
        writer.write_bytes(chunk.compressed);
    }
    return writer.take_bytes();
}

} // namespace libuasset
