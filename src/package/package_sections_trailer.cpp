// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/compressed_buffer.h"
#include "format/package_format_constants.h"
#include "format/section_parse_util.h"
#include "format/section_util.h"

namespace libuasset {

namespace {

/** Version 0 header includes a trailing legacy access-mode byte; entries are 44 bytes. */
constexpr std::uint64_t GTrailerHeaderSizeV0 = 29U;
constexpr std::uint64_t GTrailerEntrySizeV0 = 44U;
/** Minimum total trailer size: smallest fixed header plus footer. */
constexpr std::uint64_t GTrailerMinSize = kTrailerHeaderSize + kTrailerFooterSize;
/** Footer field offsets relative to the start of the trailer footer. */
constexpr std::uint64_t GTrailerFooterPackageTagOffset = 16U;
constexpr std::uint64_t GTrailerFooterTrailerLengthOffset = 8U;
/** Trailer header field offsets relative to the start of the trailer. */
constexpr std::uint64_t GTrailerHeaderLengthOffset = 12U;
constexpr std::uint64_t GTrailerNumPayloadsOffset = 24U;
constexpr std::uint64_t GTrailerNumPayloadsOffsetV0 = 25U;
/** Highest valid trailer payload access mode value. */
constexpr std::uint8_t GTrailerAccessModeMax = kTrailerAccessModeVirtualized;
/** Sentinel offset used for virtualized trailer entries. */
constexpr std::int64_t GTrailerVirtualizedOffsetSentinel = -1;
/** Offset of TotalCompressedSize in an FCompressedBuffer header. */
constexpr std::size_t GCompressedBufferTotalCompressedOffset = 24U;
/** Shift defining the maximum plausible FCompressedBuffer payload size (2^48). */
constexpr unsigned GCompressedBufferMaxSizeShift = 48U;
/** Maximum plausible TotalCompressedSize value. */
constexpr std::uint64_t GCompressedBufferMaxSize = 1ULL << GCompressedBufferMaxSizeShift;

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
    if (!present || !entry.is_local() || entry.compressed_size < kCompressedBufferHeaderBytes ||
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
    if (trailer_offset >= file_size || file_size - trailer_offset < GTrailerMinSize) {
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
            "trailer-footer", footer_start + GTrailerFooterPackageTagOffset));
    }
    if (footer_trailer_length != file_size - trailer_offset) {
        return std::unexpected(make_error(
            ErrorCategory::malformed_structure,
            "Package trailer footer TrailerLength " + std::to_string(footer_trailer_length) +
                " does not match file size minus PayloadTocOffset " +
                std::to_string(file_size - trailer_offset),
            "trailer-footer", footer_start + GTrailerFooterTrailerLengthOffset));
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
    std::uint64_t header_base_size = kTrailerHeaderSize;
    std::uint64_t entry_width = 0U;
    std::uint64_t num_payloads_offset = GTrailerNumPayloadsOffset;
    std::uint8_t legacy_access_mode = 0U;
    if (parsed.version == kTrailerVersionZero) {
        status = header_reader.read_u8(legacy_access_mode);
        if (!status) {
            return status;
        }
        if (legacy_access_mode > GTrailerAccessModeMax) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Package trailer version 0 LegacyAccessMode " +
                               std::to_string(legacy_access_mode) + " is invalid",
                           "trailer-header", trailer_offset + GTrailerNumPayloadsOffset));
        }
        header_base_size = GTrailerHeaderSizeV0;
        entry_width = GTrailerEntrySizeV0;
        num_payloads_offset = GTrailerNumPayloadsOffsetV0;
    } else if (parsed.version == kTrailerVersionOne) {
        entry_width = kTrailerEntrySizeV1;
    } else if (parsed.version == kTrailerVersionTwo) {
        entry_width = kTrailerEntrySizeV2;
    } else {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Package trailer version " +
                                              std::to_string(parsed.version) + " is unsupported",
                                          "trailer-header", trailer_offset));
    }
    status = header_reader.read_i32(parsed.num_payloads);
    if (!status) {
        return status;
    }
    if (parsed.num_payloads < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer NumPayloads is negative",
                                          "trailer-header", trailer_offset + num_payloads_offset));
    }
    if (static_cast<std::uint64_t>(parsed.num_payloads) > limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer NumPayloads exceeds limit",
                                          "trailer-header", trailer_offset + num_payloads_offset));
    }
    // Version-specific entry width; older entries are narrower, so HeaderLength
    // must still hold this version's full entry set.
    if (parsed.header_length < header_base_size ||
        static_cast<std::uint64_t>(parsed.num_payloads) >
            (static_cast<std::uint64_t>(parsed.header_length) - header_base_size) / entry_width) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Package trailer HeaderLength cannot contain entries",
                                          "trailer-header",
                                          trailer_offset + GTrailerHeaderLengthOffset));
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
                       "trailer-header", trailer_offset + GTrailerHeaderLengthOffset));
    }
    parsed.entries.resize(static_cast<std::size_t>(parsed.num_payloads));
    Diagnostics parsed_diagnostics;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> local_ranges;
    for (std::size_t entry_index = 0; entry_index < parsed.entries.size(); ++entry_index) {
        TrailerLookupEntry& entry = parsed.entries[entry_index];
        const std::uint64_t entry_wire_offset = trailer_offset + header_reader.position();
        const std::string entry_path = "trailer.entries[" + std::to_string(entry_index) + "]";
        const Status identifier_status = header_reader.read_into(entry.identifier);
        if (!identifier_status) {
            return identifier_status;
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
        if (parsed.version == kTrailerVersionZero) {
            // Legacy entries carry no AccessMode; the header byte applies unless the
            // entry is virtualized by its INDEX_NONE offset sentinel.
            entry.access_mode = entry.offset_in_file != GTrailerVirtualizedOffsetSentinel
                                    ? legacy_access_mode
                                    : kTrailerAccessModeVirtualized;
        } else {
            status = header_reader.read_u8(entry.access_mode);
            if (!status) {
                return status;
            }
        }
        if (entry.access_mode > GTrailerAccessModeMax) {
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
        if (entry.access_mode == kTrailerAccessModeVirtualized &&
            entry.offset_in_file != GTrailerVirtualizedOffsetSentinel) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Package trailer virtualized entry has non-sentinel OffsetInFile",
                           "trailer-entry", trailer_offset));
        }
        if (entry.access_mode == kTrailerAccessModeVirtualized &&
            entry.compressed_size != std::numeric_limits<std::uint64_t>::max()) {
            return std::unexpected(
                make_error(ErrorCategory::malformed_structure,
                           "Package trailer virtualized entry has non-sentinel CompressedSize",
                           "trailer-entry", trailer_offset));
        }
        if (entry.is_local()) {
            if (!local_payload_fits(entry, parsed.payloads_data_length)) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Package trailer local payload range exceeds PayloadsDataLength",
                               "trailer-entry", trailer_offset));
            }
            if (entry.compressed_size < kCompressedBufferHeaderBytes) {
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
                make_reader_at(reader, payload_file_offset, kCompressedBufferHeaderBytes,
                               "compressed-buffer", buffer_reader);
            if (!buffer_status) {
                return buffer_status;
            }
            std::uint8_t header_bytes[kCompressedBufferHeaderBytes];
            const Status header_bytes_status = buffer_reader.read_into(header_bytes);
            if (!header_bytes_status) {
                return header_bytes_status;
            }
            const std::uint32_t magic = read_big_u32(header_bytes, 0U);
            if (magic != kCompressedBufferMagic) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Trailer local payload FCompressedBuffer magic mismatch",
                               "trailer-payload", payload_file_offset));
            }
            const std::uint64_t total_compressed =
                read_big_u64(header_bytes, GCompressedBufferTotalCompressedOffset);
            if (total_compressed != entry.compressed_size ||
                total_compressed < kCompressedBufferHeaderBytes ||
                total_compressed > GCompressedBufferMaxSize) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Trailer local payload TotalCompressedSize inconsistent with lookup entry",
                    "trailer-payload", payload_file_offset));
            }
            ValueResult<std::vector<std::uint8_t>> payload_bytes =
                reader.copy_at(payload_file_offset, entry.compressed_size);
            if (!payload_bytes) {
                return std::unexpected(payload_bytes.error());
            }
            std::size_t consumed = 0U;
            ValueResult<CompressedBufferHeader> decoded =
                decode_compressed_buffer(*payload_bytes, consumed);
            if (!decoded) {
                const Error& cause = decoded.error();
                Error mapped = make_error(cause.category, cause.message, "trailer-payload",
                                          payload_file_offset);
                mapped.path = cause.path;
                mapped.limit = cause.limit;
                return std::unexpected(std::move(mapped));
            }
            if (decoded->total_raw_size != entry.raw_size) {
                return std::unexpected(
                    make_error(ErrorCategory::malformed_structure,
                               "Trailer local payload TotalRawSize inconsistent with lookup entry",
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
