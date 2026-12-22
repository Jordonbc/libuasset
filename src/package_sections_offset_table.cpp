#include "package_sections.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Maximum number of tables allowed in an offset table overflow chain. */
constexpr std::size_t kMaxOffsetTableChain = 64U;
/** Mask used to verify 4-byte alignment of offset table offsets. */
constexpr std::uint64_t kOffsetTableAlignmentMask = 3U;
/** Serialized size of a FourCC field. */
constexpr std::uint64_t kFourCCSize = 4U;
/** Serialized size of the trailing package file tag. */
constexpr std::uint64_t kPackageEndTagSize = 4U;
/** Supported offset table format version. */
constexpr std::uint8_t kOffsetTableVersion = 1U;
/** Minimum serialized size of one offset table entry. */
constexpr std::uint8_t kOffsetTableMinEntrySize = 16U;
/** Number of header-sized slots preceding offset table rows. */
constexpr std::uint64_t kOffsetTableHeaderSlots = 1U;

} // namespace

Status OffsetTable::read(BinaryReader& reader, std::uint64_t table_offset,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics) {
    rows.clear();
    table_offsets.clear();
    table_ranges.clear();
    present = false;
    offset = table_offset;
    if (table_offset == 0) {
        return {};
    }
    if (table_offset >= reader.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Offset table offset is outside file", "offset-table",
                                          table_offset));
    }
    std::vector<std::uint64_t> visited;
    std::uint64_t current = table_offset;
    bool primary = true;
    std::uint8_t table_version = 0;
    std::uint8_t table_entry_size = 0;
    std::uint64_t next_overflow = 0;
    std::uint64_t primary_end = table_offset;
    while (current != 0) {
        if (visited.size() >= kMaxOffsetTableChain) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table overflow chain is too long",
                                              "offset-table", current));
        }
        if ((current & kOffsetTableAlignmentMask) != 0U) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table is not 4-byte aligned", "offset-table",
                                              current));
        }
        for (std::uint64_t seen : visited) {
            if (seen == current) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Offset table overflow chain cycles",
                                                  "offset-table", current));
            }
        }
        if (current >= reader.size()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table offset is outside file", "offset-table",
                                              current));
        }
        visited.push_back(current);
        BinaryReader table_reader;
        const Status status =
            make_reader_at(reader, current, reader.size() - current, "offset-table", table_reader);
        if (!status) {
            return status;
        }
        std::span<const std::uint8_t> fourcc;
        const ValueResult<std::span<const std::uint8_t>> fourcc_result =
            table_reader.read_span(kFourCCSize);
        if (!fourcc_result) {
            return std::unexpected(fourcc_result.error());
        }
        fourcc = *fourcc_result;
        if (fourcc[0] != 'S' || fourcc[1] != 'P' || fourcc[2] != 'O' || fourcc[3] != 'T') {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header FourCC is not 'SPOT'",
                                              "offset-table", current));
        }
        std::uint8_t version = 0;
        std::uint8_t entry_size = 0;
        std::uint8_t offset_high = 0;
        std::uint8_t size_high = 0;
        std::uint32_t offset_low = 0;
        std::uint32_t size_low = 0;
        Status read_status = table_reader.read_u8(version);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(entry_size);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(offset_high);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u8(size_high);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u32(offset_low);
        if (!read_status) {
            return read_status;
        }
        read_status = table_reader.read_u32(size_low);
        if (!read_status) {
            return read_status;
        }
        if (version != kOffsetTableVersion) {
            return std::unexpected(make_error(ErrorCategory::unsupported_version,
                                              "Offset table format version " +
                                                  std::to_string(version) + " is unsupported",
                                              "offset-table", current));
        }
        if (entry_size < kOffsetTableMinEntrySize) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table entry size is below 16", "offset-table",
                                              current));
        }
        // Specifications/02-Package-Layout.md section 5.2 requires a reader to
        // validate entry size >= 16. Newer layouts may widen entries; the first
        // 16 bytes keep the documented fields and trailing bytes are skipped.
        const std::uint64_t entry_extension =
            static_cast<std::uint64_t>(entry_size) - kOffsetTableMinEntrySize;
        if (primary) {
            table_version = version;
            table_entry_size = entry_size;
            next_overflow = combine_40(offset_high, offset_low);
        }
        if (size_low < entry_size || (size_low % entry_size) != 0) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header size is invalid", "offset-table",
                                              current));
        }
        const std::uint64_t row_count =
            static_cast<std::uint64_t>(size_low / entry_size) - kOffsetTableHeaderSlots;
        if (row_count > limits.max_section_entries) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table row count exceeds limit",
                                              "offset-table", current));
        }
        const std::uint64_t table_bytes = static_cast<std::uint64_t>(size_low);
        const std::uint64_t tail_limit = reader.size() - kPackageEndTagSize;
        if (primary) {
            if (current > header_limit || table_bytes > header_limit - current) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Primary offset table exceeds TotalHeaderSize", "offset-table", current));
            }
        } else if (current > tail_limit || table_bytes > tail_limit - current) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Overflow offset table extends into package end tag",
                                              "offset-table", current));
        }
        if (entry_extension > table_reader.remaining()) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "Offset table header extension exceeds table size",
                                              "offset-table", current));
        }
        read_status = table_reader.skip(entry_extension);
        if (!read_status) {
            return read_status;
        }
        table_offsets.push_back(current);
        table_ranges.push_back(OffsetTableRange{current, current + table_bytes});
        for (std::uint64_t row_index = 0; row_index < row_count; ++row_index) {
            const std::uint64_t wire_offset = current + table_reader.position();
            std::span<const std::uint8_t> row_fourcc;
            const ValueResult<std::span<const std::uint8_t>> row_fourcc_result =
                table_reader.read_span(kFourCCSize);
            if (!row_fourcc_result) {
                return std::unexpected(row_fourcc_result.error());
            }
            row_fourcc = *row_fourcc_result;
            std::uint16_t reserved = 0;
            std::uint8_t row_offset_high = 0;
            std::uint8_t row_size_high = 0;
            std::uint32_t row_offset_low = 0;
            std::uint32_t row_size_low = 0;
            read_status = table_reader.read_u16(reserved);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u8(row_offset_high);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u8(row_size_high);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u32(row_offset_low);
            if (!read_status) {
                return read_status;
            }
            read_status = table_reader.read_u32(row_size_low);
            if (!read_status) {
                return read_status;
            }
            if (entry_extension > table_reader.remaining()) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_structure,
                    "Offset table row extension exceeds table size", "offset-table", current));
            }
            read_status = table_reader.skip(entry_extension);
            if (!read_status) {
                return read_status;
            }
            const bool empty_fourcc = row_fourcc[0] == 0 && row_fourcc[1] == 0 &&
                                      row_fourcc[2] == 0 && row_fourcc[3] == 0;
            if (empty_fourcc) {
                continue;
            }
            OffsetTableRow row;
            row.fourcc = {static_cast<char>(row_fourcc[0]), static_cast<char>(row_fourcc[1]),
                          static_cast<char>(row_fourcc[2]), static_cast<char>(row_fourcc[3])};
            row.wire_offset = wire_offset;
            row.reserved = reserved;
            row.offset = combine_40(row_offset_high, row_offset_low);
            row.size = combine_40(row_size_high, row_size_low);
            if (row.offset > reader.size() ||
                row.size > reader.size() - std::min(row.offset, reader.size())) {
                return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                                  "Offset table row span exceeds file bounds",
                                                  "offset-table", current));
            }
            rows.push_back(row);
        }
        if (primary) {
            primary_end = current + table_bytes;
        }
        if (!primary) {
            current = combine_40(offset_high, offset_low);
        } else {
            primary = false;
            current = next_overflow;
        }
    }
    present = true;
    version = table_version;
    entry_size = table_entry_size;
    overflow_offset = next_overflow;
    end_offset = primary_end;
    (void)diagnostics;
    return {};
}

} // namespace libuasset
