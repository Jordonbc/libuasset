#include "package_sections.h"

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Size of the trailer footer: two uint64 tags and one uint32 package tag. */
constexpr std::uint64_t kTrailerFooterSize = 20U;
/** Fixed trailer header size through the NumPayloads field. */
constexpr std::uint64_t kTrailerHeaderSize = 28U;
/** Minimum total trailer size: fixed header plus footer. */
constexpr std::uint64_t kTrailerMinSize = kTrailerHeaderSize + kTrailerFooterSize;
/** Magic value at the start of the package trailer footer. */
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
/** Magic value at the start of the package trailer header. */
constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
/** Trailer layout version identifying the unverified legacy layout. */
constexpr std::int32_t kTrailerVersionZero = 0;
/** Supported trailer layout versions. */
constexpr std::int32_t kTrailerVersionOne = 1;
constexpr std::int32_t kTrailerVersionTwo = 2;
/** Footer field offsets relative to the start of the trailer footer. */
constexpr std::uint64_t kTrailerFooterPackageTagOffset = 16U;
constexpr std::uint64_t kTrailerFooterTrailerLengthOffset = 8U;
/** Trailer header field offsets relative to the start of the trailer. */
constexpr std::uint64_t kTrailerHeaderLengthOffset = 12U;
constexpr std::uint64_t kTrailerNumPayloadsOffset = 24U;
/** Serialized size of one trailer lookup entry for version 1 and version 2. */
constexpr std::uint64_t kTrailerEntrySizeV1 = 45U;
constexpr std::uint64_t kTrailerEntrySizeV2 = 49U;
/** Serialized size of the trailer payload identifier. */
constexpr std::uint64_t kTrailerIdentifierSize = 20U;
/** Access mode value for a referenced payload stored in an external file. */
constexpr std::uint8_t kTrailerAccessModeReferenced = 1U;
/** Access mode value for a virtualized payload. */
constexpr std::uint8_t kTrailerAccessModeVirtualized = 2U;
/** Highest valid trailer payload access mode value. */
constexpr std::uint8_t kTrailerAccessModeMax = 2U;
/** Known EPayloadFilterReason bits from Specifications/16-Package-Trailers.md. */
constexpr std::uint16_t kTrailerKnownFilterFlagsMask = 0x001FU;
/** Sentinel offset used for virtualized trailer entries. */
constexpr std::int64_t kTrailerVirtualizedOffsetSentinel = -1;
/** Fixed header size of a serialized FCompressedBuffer. */
constexpr std::uint64_t kCompressedBufferHeaderSize = 64U;
/** Big-endian magic value at the start of an FCompressedBuffer header. */
constexpr std::uint32_t kCompressedBufferMagic = 0xB7756362U;
/** Offset of the magic field in an FCompressedBuffer header. */
constexpr std::size_t kCompressedBufferMagicOffset = 0U;
/** Offset of TotalCompressedSize in an FCompressedBuffer header. */
constexpr std::size_t kCompressedBufferTotalCompressedOffset = 24U;
/** Shift defining the maximum plausible FCompressedBuffer payload size (2^48). */
constexpr unsigned kCompressedBufferMaxSizeShift = 48U;
/** Maximum plausible TotalCompressedSize value. */
constexpr std::uint64_t kCompressedBufferMaxSize = 1ULL << kCompressedBufferMaxSizeShift;

/** A local payload must fit in the declared payload-data region. */
bool local_payload_fits(const TrailerLookupEntry& entry, std::uint64_t region_size) noexcept {
    if (entry.offset_in_file < 0) {
        return false;
    }
    const std::uint64_t start = static_cast<std::uint64_t>(entry.offset_in_file);
    return start <= region_size && entry.compressed_size <= region_size - start;
}

} // namespace

std::span<const std::uint8_t>
PackageTrailerInfo::local_payload_view(std::span<const std::uint8_t> original,
                                       const TrailerLookupEntry& entry) const noexcept {
    if (!present || !entry.is_local() || entry.compressed_size < kCompressedBufferHeaderSize ||
        !local_payload_fits(entry, payloads_data_length) || offset > original.size() ||
        header_length > original.size() - offset) {
        return {};
    }
    const std::size_t data_start = static_cast<std::size_t>(offset) + header_length;
    if (payloads_data_length > original.size() - data_start) {
        return {};
    }
    const std::size_t start = data_start + static_cast<std::size_t>(entry.offset_in_file);
    return original.subspan(start, static_cast<std::size_t>(entry.compressed_size));
}

Status PackageTrailerInfo::read(BinaryReader& reader, std::uint64_t trailer_offset,
                                std::uint64_t file_size, const ParseLimits& limits,
                                Diagnostics& diagnostics) {
    PackageTrailerInfo parsed;
    parsed.present = true;
    parsed.offset = trailer_offset;
    if (trailer_offset >= file_size || file_size - trailer_offset < kTrailerMinSize) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer is too short or outside file bounds",
                                          "trailer", trailer_offset));
    }
    const std::uint64_t footer_start = file_size - kTrailerFooterSize;
    BinaryReader footer_reader;
    const Status footer_status =
        make_reader_at(reader, footer_start, kTrailerFooterSize, "trailer-footer", footer_reader);
    if (!footer_status) {
        return footer_status;
    }
    std::uint64_t footer_tag = 0;
    std::uint64_t footer_trailer_length = 0;
    std::uint32_t footer_package_tag = 0;
    Status status = footer_reader.read_u64(footer_tag);
    if (!status) {
        return status;
    }
    status = footer_reader.read_u64(footer_trailer_length);
    if (!status) {
        return status;
    }
    status = footer_reader.read_u32(footer_package_tag);
    if (!status) {
        return status;
    }
    if (footer_tag != kTrailerFooterMagic) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer footer magic mismatch", "trailer-footer",
                                          footer_start));
    }
    if (footer_package_tag != kPackageFileTag) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Package trailer footer package tag mismatch",
            "trailer-footer", footer_start + kTrailerFooterPackageTagOffset));
    }
    if (footer_trailer_length != file_size - trailer_offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Package trailer footer TrailerLength " + std::to_string(footer_trailer_length) +
                " does not match file size minus PayloadTocOffset " +
                std::to_string(file_size - trailer_offset),
            "trailer-footer", footer_start + kTrailerFooterTrailerLengthOffset));
    }
    parsed.trailer_length = footer_trailer_length;

    BinaryReader header_reader;
    const Status header_status =
        make_reader_at(reader, trailer_offset, file_size - trailer_offset - kTrailerFooterSize,
                       "trailer-header", header_reader);
    if (!header_status) {
        return header_status;
    }
    std::uint64_t header_tag = 0;
    status = header_reader.read_u64(header_tag);
    if (!status) {
        return status;
    }
    if (header_tag != kTrailerHeaderMagic) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer header magic mismatch", "trailer-header",
                                          trailer_offset));
    }
    status = header_reader.read_i32(parsed.version);
    if (!status) {
        return status;
    }
    status = header_reader.read_u32(parsed.header_length);
    if (!status) {
        return status;
    }
    status = header_reader.read_u64(parsed.payloads_data_length);
    if (!status) {
        return status;
    }
    status = header_reader.read_i32(parsed.num_payloads);
    if (!status) {
        return status;
    }
    if (parsed.version == kTrailerVersionZero) {
        Error error = make_error(
            ErrorCategory::unsupported_operation,
            "Package trailer version 0 layout is not fully verified in the specification; "
            "declining to parse rather than applying version 2 layout",
            "trailer-header", trailer_offset);
        error.path = "trailer-header.version";
        error.limit = "supported=1|2";
        return std::unexpected(std::move(error));
    }
    if (parsed.version != kTrailerVersionOne && parsed.version != kTrailerVersionTwo) {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Package trailer version " +
                                              std::to_string(parsed.version) + " is unsupported",
                                          "trailer-header", trailer_offset));
    }
    if (parsed.num_payloads < 0) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Package trailer NumPayloads is negative",
            "trailer-header", trailer_offset + kTrailerNumPayloadsOffset));
    }
    if (static_cast<std::uint64_t>(parsed.num_payloads) > limits.max_section_entries) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure, "Package trailer NumPayloads exceeds limit",
            "trailer-header", trailer_offset + kTrailerNumPayloadsOffset));
    }
    const std::uint64_t entry_width =
        parsed.version == kTrailerVersionTwo ? kTrailerEntrySizeV2 : kTrailerEntrySizeV1;
    // The stored version selects the serialized entry width. Version 1 is
    // tightly packed as 28 + 45 * NumPayloads, even when that is smaller than
    // the loose 49 * NumPayloads allowance for older formats; version 2 uses
    // 49-byte entries, for which the loose bound is implied by this check.
    if (parsed.header_length < kTrailerHeaderSize ||
        static_cast<std::uint64_t>(parsed.num_payloads) >
            (parsed.header_length - kTrailerHeaderSize) / entry_width) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer HeaderLength cannot contain entries",
                                          "trailer-header",
                                          trailer_offset + kTrailerHeaderLengthOffset));
    }
    if (parsed.trailer_length < kTrailerFooterSize ||
        static_cast<std::uint64_t>(parsed.header_length) >
            parsed.trailer_length - kTrailerFooterSize ||
        parsed.payloads_data_length != parsed.trailer_length - kTrailerFooterSize -
                                           static_cast<std::uint64_t>(parsed.header_length)) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Package trailer HeaderLength + PayloadsDataLength + footer does not equal "
                       "TrailerLength",
                       "trailer-header", trailer_offset + kTrailerHeaderLengthOffset));
    }
    parsed.entries.resize(static_cast<std::size_t>(parsed.num_payloads));
    Diagnostics parsed_diagnostics;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> local_ranges;
    for (std::size_t entry_index = 0; entry_index < parsed.entries.size(); ++entry_index) {
        TrailerLookupEntry& entry = parsed.entries[entry_index];
        const std::uint64_t entry_wire_offset = trailer_offset + header_reader.position();
        const std::string entry_path = "trailer.entries[" + std::to_string(entry_index) + "]";
        const ValueResult<std::span<const std::uint8_t>> identifier =
            header_reader.read_span(kTrailerIdentifierSize);
        if (!identifier) {
            return std::unexpected(identifier.error());
        }
        for (std::size_t index = 0; index < kTrailerIdentifierSize; ++index) {
            entry.identifier[index] = (*identifier)[index];
        }
        status = header_reader.read_i64(entry.offset_in_file);
        if (!status) {
            return status;
        }
        status = header_reader.read_u64(entry.compressed_size);
        if (!status) {
            return status;
        }
        status = header_reader.read_u64(entry.raw_size);
        if (!status) {
            return status;
        }
        if (parsed.version == kTrailerVersionTwo) {
            status = header_reader.read_u16(entry.flags);
            if (!status) {
                return status;
            }
            status = header_reader.read_u16(entry.filter_flags);
            if (!status) {
                return status;
            }
        }
        status = header_reader.read_u8(entry.access_mode);
        if (!status) {
            return status;
        }
        if (entry.access_mode > kTrailerAccessModeMax) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Package trailer entry has invalid AccessMode " +
                                                  std::to_string(entry.access_mode),
                                              "trailer-entry", trailer_offset));
        }
        if (entry.access_mode != kTrailerAccessModeVirtualized && entry.offset_in_file < 0) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Package trailer non-virtualized entry has negative OffsetInFile",
                           "trailer-entry", trailer_offset));
        }
        if (entry.is_local()) {
            if (!local_payload_fits(entry, parsed.payloads_data_length)) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Package trailer local payload range exceeds PayloadsDataLength",
                               "trailer-entry", trailer_offset));
            }
            if (entry.compressed_size < kCompressedBufferHeaderSize) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Package trailer local CompressedSize is below the FCompressedBuffer header",
                    "trailer-entry", trailer_offset));
            }
            const std::uint64_t local_start = static_cast<std::uint64_t>(entry.offset_in_file);
            const std::uint64_t local_end = local_start + entry.compressed_size;
            for (const std::pair<std::uint64_t, std::uint64_t>& range : local_ranges) {
                if (local_start < range.second && range.first < local_end) {
                    return std::unexpected(
                        make_error(ErrorCategory::malformed_structure,
                                   "Package trailer local payload ranges overlap", "trailer-entry",
                                   trailer_offset));
                }
            }
            local_ranges.emplace_back(local_start, local_end);
            const std::uint64_t header_length_u64 =
                static_cast<std::uint64_t>(parsed.header_length);
            const std::uint64_t payload_file_offset =
                trailer_offset + header_length_u64 + local_start;
            BinaryReader buffer_reader;
            const Status buffer_status =
                make_reader_at(reader, payload_file_offset, kCompressedBufferHeaderSize,
                               "compressed-buffer", buffer_reader);
            if (!buffer_status) {
                return buffer_status;
            }
            const ValueResult<std::span<const std::uint8_t>> header_bytes =
                buffer_reader.read_span(kCompressedBufferHeaderSize);
            if (!header_bytes) {
                return std::unexpected(header_bytes.error());
            }
            const std::uint32_t magic = read_big_u32(*header_bytes, kCompressedBufferMagicOffset);
            if (magic != kCompressedBufferMagic) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Trailer local payload FCompressedBuffer magic mismatch",
                               "trailer-payload", payload_file_offset));
            }
            const std::uint64_t total_compressed =
                read_big_u64(*header_bytes, kCompressedBufferTotalCompressedOffset);
            if (total_compressed != entry.compressed_size ||
                total_compressed < kCompressedBufferHeaderSize ||
                total_compressed > kCompressedBufferMaxSize) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Trailer local payload TotalCompressedSize inconsistent with lookup entry",
                    "trailer-payload", payload_file_offset));
            }
        }
        if (entry.access_mode == kTrailerAccessModeReferenced) {
            parsed_diagnostics.add(Severity::warning, ErrorCategory::none,
                                   "Referenced trailer payload requires an external source; "
                                   "unresolvable from this package (not a structural error)",
                                   "trailer-entry", true, entry_wire_offset, entry_path);
        }
        if (entry.access_mode == kTrailerAccessModeVirtualized) {
            parsed_diagnostics.add(Severity::info, ErrorCategory::none,
                                   "Virtualized trailer payload has no local bytes; unresolvable "
                                   "without external storage (not a structural error)",
                                   "trailer-entry", false, 0U, entry_path);
            if (entry.offset_in_file != kTrailerVirtualizedOffsetSentinel ||
                entry.compressed_size != std::numeric_limits<std::uint64_t>::max()) {
                parsed_diagnostics.warning(
                    ErrorCategory::none,
                    "Virtualized trailer entry does not use INDEX_NONE sentinels", "trailer-entry",
                    true, entry_wire_offset);
            }
        }
        if (entry.flags != 0U) {
            parsed_diagnostics.add(Severity::warning, ErrorCategory::none,
                                   "Trailer entry has nonzero EPayloadFlags 0x" +
                                       std::to_string(entry.flags) + " (preserved raw)",
                                   "trailer-entry", true, entry_wire_offset, entry_path);
        }
        if ((entry.filter_flags & static_cast<std::uint16_t>(~kTrailerKnownFilterFlagsMask)) !=
            0U) {
            parsed_diagnostics.add(Severity::warning, ErrorCategory::none,
                                   "Trailer entry has unknown filter flag bits (preserved raw)",
                                   "trailer-entry", true, entry_wire_offset, entry_path);
        }
    }
    if (header_reader.position() > parsed.header_length) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer entries exceed HeaderLength",
                                          "trailer-header", trailer_offset));
    }
    *this = std::move(parsed);
    diagnostics.merge(parsed_diagnostics);
    return {};
}

} // namespace libuasset
