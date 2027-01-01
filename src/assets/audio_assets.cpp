// SPDX-License-Identifier: MPL-2.0

#include "assets/audio_assets.h"

#include <expected>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {
namespace {

constexpr std::uint32_t GMaxFormatEntries = 1U << 20;

std::unexpected<Error> container_error(ErrorCategory category, const char* message,
                                       const char* path, const char* limit, const char* section) {
    Error error = make_error(category, message, section);
    error.path = path;
    error.limit = limit;
    return std::unexpected(std::move(error));
}

} // namespace

ValueResult<FormatContainerInfo> decode_format_container(std::span<const std::uint8_t> data,
                                                         bool swapped, const char* section) {
    BinaryReader reader(data, swapped);
    std::int32_t count = 0;
    if (!reader.read_i32(count) || count < 0 ||
        static_cast<std::uint32_t>(count) > GMaxFormatEntries) {
        return container_error(ErrorCategory::malformed_structure,
                               "FFormatContainer NumFormats is invalid",
                               "FormatContainer.NumFormats", "0<=count<=max-entries", section);
    }
    FormatContainerInfo result;
    result.entries.reserve(static_cast<std::size_t>(count));
    for (std::int32_t ordinal = 0; ordinal < count; ++ordinal) {
        FormatContainerEntry entry;
        if (!reader.read_name_ref(entry.format_name)) {
            return container_error(ErrorCategory::malformed_structure,
                                   "FFormatContainer format FName is truncated",
                                   "FormatContainer.FormatName", "8-bytes", section);
        }
        const std::span<const std::uint8_t> remaining =
            data.subspan(static_cast<std::size_t>(reader.position()));
        const ValueResult<std::size_t> consumed =
            decode_bulk_record(remaining, swapped, entry.record);
        if (!consumed) {
            return std::unexpected(consumed.error());
        }
        const Status skipped = reader.skip(*consumed);
        if (!skipped) {
            return std::unexpected(skipped.error());
        }
        const bool inline_payload = (entry.record.flags & bulk_flags::kForceInlinePayload) != 0U &&
                                    entry.record.size_on_disk > 0;
        if (inline_payload) {
            if (static_cast<std::uint64_t>(entry.record.size_on_disk) > reader.remaining()) {
                return container_error(ErrorCategory::malformed_structure,
                                       "FFormatContainer inline bulk payload is truncated",
                                       "FormatContainer.InlinePayload", "payload-fits", section);
            }
            entry.inline_payload_offset = reader.position();
            entry.inline_payload_size = static_cast<std::uint64_t>(entry.record.size_on_disk);
            const Status payload_skip = reader.skip(entry.inline_payload_size);
            if (!payload_skip) {
                return std::unexpected(payload_skip.error());
            }
        }
        result.entries.push_back(entry);
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_format_container(bool swapped, std::span<const FormatContainerWriteEntry> entries,
                        const char* section) {
    if (entries.size() > GMaxFormatEntries) {
        return container_error(ErrorCategory::invalid_argument,
                               "FFormatContainer entry count exceeds supported limits",
                               "FormatContainer.NumFormats", "count<=max-entries", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const FormatContainerWriteEntry& entry : entries) {
        writer.write_name_ref(entry.format_name);
        const bool inline_payload = (entry.record.flags & bulk_flags::kForceInlinePayload) != 0U &&
                                    entry.record.size_on_disk > 0;
        if (!inline_payload && !entry.inline_payload.empty()) {
            return container_error(ErrorCategory::invalid_argument,
                                   "FFormatContainer non-inline record forbids inline payload",
                                   "FormatContainer.InlinePayload", "empty", section);
        }
        if (inline_payload &&
            entry.inline_payload.size() != static_cast<std::size_t>(entry.record.size_on_disk)) {
            return container_error(ErrorCategory::invalid_argument,
                                   "FFormatContainer inline payload size disagrees with record",
                                   "FormatContainer.InlinePayload", "size==SizeOnDisk", section);
        }
        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_bulk_record(entry.record, swapped);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
        if (inline_payload) {
            writer.write_bytes(entry.inline_payload);
        }
    }
    return writer.take_bytes();
}

} // namespace libuasset
