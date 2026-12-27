// SPDX-License-Identifier: MPL-2.0

#include "package/bulk_data.h"

#include <bit>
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
constexpr std::size_t kUint8Size = 1U;
constexpr std::size_t kUint16Size = 2U;
constexpr std::size_t kUint32Size = 4U;
constexpr std::size_t kUint64Size = 8U;
constexpr std::size_t kGuidWordCount = 4U;
constexpr std::size_t kIoHashSize = 20U;

/** Bits per byte for little-endian assembly. */
constexpr unsigned kBitsPerByte = 8U;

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
        if (!require(kUint8Size)) {
            return false;
        }
        out = data_[position_];
        position_ += kUint8Size;
        return true;
    }

    bool read_u16(std::uint16_t& out) noexcept {
        if (!require(kUint16Size)) {
            return false;
        }
        const std::uint16_t raw =
            static_cast<std::uint16_t>(data_[position_]) |
            static_cast<std::uint16_t>(static_cast<std::uint16_t>(data_[position_ + 1U])
                                       << kBitsPerByte);
        out = swapped_ ? std::byteswap(raw) : raw;
        position_ += kUint16Size;
        return true;
    }

    bool read_u32(std::uint32_t& out) noexcept {
        if (!require(kUint32Size)) {
            return false;
        }
        std::uint32_t raw = 0U;
        for (std::size_t index = 0U; index < kUint32Size; ++index) {
            raw |= static_cast<std::uint32_t>(data_[position_ + index])
                   << static_cast<unsigned>(index * kBitsPerByte);
        }
        out = swapped_ ? std::byteswap(raw) : raw;
        position_ += kUint32Size;
        return true;
    }

    bool read_u64(std::uint64_t& out) noexcept {
        if (!require(kUint64Size)) {
            return false;
        }
        std::uint64_t raw = 0U;
        for (std::size_t index = 0U; index < kUint64Size; ++index) {
            raw |= static_cast<std::uint64_t>(data_[position_ + index])
                   << static_cast<unsigned>(index * kBitsPerByte);
        }
        out = swapped_ ? std::byteswap(raw) : raw;
        position_ += kUint64Size;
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
        std::int32_t duplicate_size = 0;
        std::int64_t duplicate_offset = 0;
        if (!cursor.read_u32(duplicate_flags)) {
            return std::unexpected(truncated_error("DuplicateFlags", cursor.position()));
        }
        if (!cursor.read_i32(duplicate_size)) {
            return std::unexpected(truncated_error("DuplicateSizeOnDisk", cursor.position()));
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

    std::array<std::uint32_t, kGuidWordCount> words{};
    for (std::size_t index = 0U; index < words.size(); ++index) {
        if (!cursor.read_u32(words[index])) {
            return std::unexpected(truncated_error("BulkDataId", cursor.position()));
        }
    }
    decoded.bulk_data_id_words = words;

    std::array<std::uint8_t, kIoHashSize> content_id{};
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
    // Field offsets documented in 15 section 5.2. Values themselves are not
    // package-gated, so no custom-version gates apply here.
    constexpr std::uint64_t GPackageFileTagValue = 0x9E2A83C1ULL;
    constexpr std::uint64_t GPackageFileTagSwapped = 0xC1832A9EULL;
    constexpr std::uint64_t GArchiveV2HeaderTag = 0x222222229E2A83C1ULL;
    constexpr std::uint64_t GArchiveV2HeaderTagSwapped = 0xC1832A9E22222222ULL;
    constexpr std::uint64_t GLegacyDefaultChunkSize = 131072ULL;
    constexpr std::size_t GHeaderPairOffset = 0U;
    constexpr std::size_t GHeaderChunkSizeOffset = 8U;

    ByteCursor cursor(data, swapped);
    std::int64_t first_compressed = 0;
    std::int64_t first_uncompressed = 0;
    if (!cursor.read_i64(first_compressed) || !cursor.read_i64(first_uncompressed)) {
        return std::unexpected(bulk_error(
            ErrorCategory::malformed_structure, "Truncated legacy compressed bulk header",
            "BulkCompressed.Header", "minimum=16", true, cursor.position()));
    }
    const std::uint64_t tag = static_cast<std::uint64_t>(first_compressed);
    BulkCompressedFraming result;
    const bool is_v2 = tag == GArchiveV2HeaderTag || tag == GArchiveV2HeaderTagSwapped;
    const bool is_v1 = tag == GPackageFileTagValue || tag == GPackageFileTagSwapped;
    if (!is_v2 && !is_v1) {
        return std::unexpected(bulk_error(
            ErrorCategory::malformed_structure,
            "Legacy compressed bulk header tag is not recognized", "BulkCompressed.Header.Tag",
            "PACKAGE_FILE_TAG|ARCHIVE_V2_HEADER_TAG", true, GHeaderPairOffset));
    }
    if (is_v2) {
        result.format = BulkCompressedFormat::v2;
        if (first_uncompressed <= 0) {
            return std::unexpected(bulk_error(
                ErrorCategory::malformed_structure, "Legacy compressed bulk chunk size is invalid",
                "BulkCompressed.ChunkSize", "positive-required", true, GHeaderChunkSizeOffset));
        }
        result.chunk_size = first_uncompressed;
        NameRef compressor;
        if (!cursor.read_i32(compressor.index) || !cursor.read_i32(compressor.number)) {
            return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                              "Truncated legacy compressed bulk compressor name",
                                              "BulkCompressed.CompressorName", "8-bytes", true,
                                              cursor.position()));
        }
        result.has_compressor_name = true;
        result.compressor_name = compressor;
        std::int64_t summary_compressed = 0;
        std::int64_t summary_uncompressed = 0;
        if (!cursor.read_i64(summary_compressed) || !cursor.read_i64(summary_uncompressed)) {
            return std::unexpected(bulk_error(
                ErrorCategory::malformed_structure, "Truncated legacy compressed bulk summary",
                "BulkCompressed.Summary", "16-bytes", true, cursor.position()));
        }
        if (summary_compressed < 0 || summary_uncompressed < 0) {
            return std::unexpected(bulk_error(ErrorCategory::malformed_structure,
                                              "Legacy compressed bulk summary size is negative",
                                              "BulkCompressed.Summary", "minimum=0", true,
                                              cursor.position()));
        }
        result.summary_compressed_size = summary_compressed;
        result.summary_uncompressed_size = summary_uncompressed;
    } else {
        result.format = BulkCompressedFormat::legacy_v1;
        const std::uint64_t raw_chunk_size = static_cast<std::uint64_t>(first_uncompressed);
        const std::uint64_t chunk_size =
            (raw_chunk_size == GPackageFileTagValue || raw_chunk_size == GPackageFileTagSwapped)
                ? GLegacyDefaultChunkSize
                : raw_chunk_size;
        if (chunk_size == 0U ||
            chunk_size > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::unexpected(bulk_error(
                ErrorCategory::malformed_structure, "Legacy compressed bulk chunk size is invalid",
                "BulkCompressed.ChunkSize", "positive-required", true, GHeaderChunkSizeOffset));
        }
        result.chunk_size = static_cast<std::int64_t>(chunk_size);
    }
    // Version 1 stops after its first header pair; version 2 stops after the
    // compressor FName and summary. Per-chunk info entries and chunk bytes
    // remain opaque because exact v2 chunk validation is unresolved (31 U-003).
    result.opaque_tail_offset = static_cast<std::uint64_t>(cursor.position());
    result.opaque_tail_size = static_cast<std::uint64_t>(data.size() - cursor.position());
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
    constexpr std::uint32_t GWriterCleared =
        bulk_flags::kPayloadAtEndOfFile | bulk_flags::kSerializeCompressedZLIB |
        bulk_flags::kForceSingleElementSerialization | bulk_flags::kPayloadInSeparateFile |
        bulk_flags::kNoOffsetFixUp | bulk_flags::kWorkspaceDomainPayload |
        bulk_flags::kForceInlinePayload | bulk_flags::kForceNotInlinePayload;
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
    BulkRecordInfo copy = record;
    copy.flags = normalized;
    copy.is_compressed = false;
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
    if ((flags & bulk_flags::kSerializeCompressedZLIB) != 0U || record.is_compressed) {
        return std::unexpected(bulk_error(
            ErrorCategory::unsupported_compression,
            "Compressed bulk payload encoding is unresolved; only raw metadata may be emitted",
            "BulkRecord.Flags", "SerializeCompressedZLIB=0"));
    }
    if (record.element_count < 0 || record.size_on_disk < 0 || record.offset < 0) {
        return std::unexpected(bulk_error(ErrorCategory::invalid_argument,
                                          "Bulk record count, size and offset must be nonnegative",
                                          "BulkRecord.Fields", "minimum=0"));
    }
    if (record.element_count > std::numeric_limits<std::int32_t>::max() ||
        record.size_on_disk > std::numeric_limits<std::int32_t>::max()) {
        flags |= bulk_flags::kSize64Bit;
    }
    const bool size64 = (flags & bulk_flags::kSize64Bit) != 0U;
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
        writer.write_i32(record.duplicate_size_on_disk);
        writer.write_i64(record.duplicate_offset);
    }
    return writer.take_bytes();
}

} // namespace libuasset
