// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {

/** One FFormatContainer entry: format FName followed by a bulk record. */
struct FormatContainerEntry {
    /** Serialized format name reference (resolved against the package name table). */
    NameRef format_name{};
    /** Decoded FByteBulkData metadata record. */
    BulkRecordInfo record{};
    /** Offset of any inline payload following the record, or zero when absent. */
    std::uint64_t inline_payload_offset = 0U;
    /** Byte size of any inline payload following the record. */
    std::uint64_t inline_payload_size = 0U;
};

/** Decoded FFormatContainer framing. */
struct FormatContainerInfo {
    /** Entries in stored order. */
    std::vector<FormatContainerEntry> entries;
    /** Total container bytes consumed. */
    std::size_t consumed = 0U;
};

/** Description of one FFormatContainer entry to encode. */
struct FormatContainerWriteEntry {
    /** Format name reference. */
    NameRef format_name{};
    /** Bulk metadata record; inline payload bytes follow when flagged. */
    BulkRecordInfo record{};
    /** Optional inline payload bytes supplied when the record is inline. */
    std::span<const std::uint8_t> inline_payload;
};

/**
 * Decodes an FFormatContainer: int32 NumFormats followed by per-entry FName
 * and FByteBulkData metadata record. Inline payload bytes adjacent to a record
 * are skipped and reported. No compression codec is run.
 */
ValueResult<FormatContainerInfo> decode_format_container(std::span<const std::uint8_t> data,
                                                         bool swapped,
                                                         const char* section = "audio-assets");

/**
 * Encodes an FFormatContainer with validated nonnegative counts and records.
 * Inline payloads are emitted verbatim immediately after their record.
 */
ValueResult<std::vector<std::uint8_t>>
encode_format_container(bool swapped, std::span<const FormatContainerWriteEntry> entries,
                        const char* section = "audio-assets");

} // namespace libuasset
