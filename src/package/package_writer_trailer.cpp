// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_trailer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <string>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/compressed_buffer.h"
#include "format/package_format_constants.h"

namespace libuasset {

namespace {

/** Algorithmic sentinel for virtualized trailer payload compressed size. */
constexpr std::uint64_t GVirtualizedSentinel = std::numeric_limits<std::uint64_t>::max();

/** Applies version-specific entry validation before assembly. */
Status validate_staged_entry(const TrailerPayloadStage& entry, std::int32_t version, bool& local) {
    if (entry.flags != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Only EPayloadFlags None=0 is defined for authored "
                                          "trailer payloads",
                                          "trailer"));
    }
    if ((entry.filter_flags & static_cast<std::uint16_t>(~kTrailerKnownFilterFlagsMask)) != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Authored trailer payload has unknown filter bits",
                                          "trailer"));
    }
    if (version == 1 && entry.filter_flags != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Trailer version 1 cannot store filter flags",
                                          "trailer"));
    }
    local = entry.access_mode == kTrailerAccessModeLocal;
    if (local) {
        if (entry.encoded_payload.size() < kCompressedBufferHeaderBytes ||
            entry.offset_in_file != -1 || entry.compressed_size != entry.encoded_payload.size()) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Local trailer payload encoding is incomplete",
                                              "trailer"));
        }
        return {};
    }
    if (entry.access_mode == kTrailerAccessModeReferenced) {
        if (entry.offset_in_file < 0 || entry.compressed_size == GVirtualizedSentinel ||
            entry.identifier == std::array<std::uint8_t, kTrailerIdentifierSize>{}) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Referenced trailer payload requires an offset, "
                                              "sizes and identifier",
                                              "trailer"));
        }
        return {};
    }
    if (entry.access_mode == kTrailerAccessModeVirtualized) {
        if (entry.offset_in_file != -1 || entry.compressed_size != GVirtualizedSentinel) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Virtualized trailer payload requires sentinel "
                                              "offset/size",
                                              "trailer"));
        }
        return {};
    }
    return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                      "Trailer payload access mode is invalid", "trailer"));
}

} // namespace

ValueResult<std::vector<std::uint8_t>> assemble_authored_trailer(const Package& package) {
    const std::int32_t version = package.authored_trailer_version;
    if (version == kTrailerVersionZero) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Trailer version 0 is read-only; refusing construction",
                                          "trailer"));
    }
    if (version != kTrailerVersionOne && version != kTrailerVersionTwo) {
        return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                          "Trailer version is unsupported for construction",
                                          "trailer"));
    }
    const std::uint64_t entry_width =
        version == kTrailerVersionTwo ? kTrailerEntrySizeV2 : kTrailerEntrySizeV1;
    const std::vector<TrailerPayloadStage>& entries = package.authored_trailer_payloads;
    if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        entries.size() > package.limits.max_section_entries) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Too many authored trailer payload entries", "trailer"));
    }
    std::uint64_t payloads_data_length = 0U;
    std::vector<std::uint64_t> local_offsets(entries.size(), 0U);
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const TrailerPayloadStage& entry = entries[index];
        bool local = false;
        const Status valid = validate_staged_entry(entry, version, local);
        if (!valid) {
            return std::unexpected(valid.error());
        }
        if (local) {
            if (entry.encoded_payload.size() >
                std::numeric_limits<std::uint64_t>::max() - payloads_data_length) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Trailer payload data length overflows",
                                                  "trailer"));
            }
            local_offsets[index] = payloads_data_length;
            payloads_data_length += entry.encoded_payload.size();
        }
    }
    if (entries.size() >
        (std::numeric_limits<std::uint64_t>::max() - kTrailerHeaderSize) / entry_width) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Trailer header length overflows", "trailer"));
    }
    const std::uint64_t header_length = kTrailerHeaderSize + entry_width * entries.size();
    if (header_length > std::numeric_limits<std::uint32_t>::max() ||
        header_length > std::numeric_limits<std::uint64_t>::max() - payloads_data_length ||
        header_length + payloads_data_length >
            std::numeric_limits<std::uint64_t>::max() - kTrailerFooterSize) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Trailer lengths exceed serializable bounds", "trailer"));
    }
    const std::uint64_t trailer_length = header_length + payloads_data_length + kTrailerFooterSize;
    BinaryWriter writer(package.byte_swapped);
    writer.write_u64(kTrailerHeaderMagic);
    writer.write_i32(version);
    writer.write_u32(static_cast<std::uint32_t>(header_length));
    writer.write_u64(payloads_data_length);
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (std::size_t index = 0U; index < entries.size(); ++index) {
        const TrailerPayloadStage& entry = entries[index];
        writer.write_bytes(entry.identifier);
        const bool local = entry.access_mode == kTrailerAccessModeLocal;
        writer.write_i64(local ? static_cast<std::int64_t>(local_offsets[index])
                               : entry.offset_in_file);
        writer.write_u64(local ? static_cast<std::uint64_t>(entry.encoded_payload.size())
                               : entry.compressed_size);
        writer.write_u64(entry.raw_size);
        if (version == kTrailerVersionTwo) {
            writer.write_u16(entry.flags);
            writer.write_u16(entry.filter_flags);
        }
        writer.write_u8(entry.access_mode);
    }
    for (const TrailerPayloadStage& entry : entries) {
        if (entry.access_mode == kTrailerAccessModeLocal) {
            writer.write_bytes(entry.encoded_payload);
        }
    }
    writer.write_u64(kTrailerFooterMagic);
    writer.write_u64(trailer_length);
    writer.write_u32(kPackageFileTag);
    return writer.take_bytes();
}

} // namespace libuasset
