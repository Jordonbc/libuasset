#include "package_sections.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "package_section_validation.h"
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
/** Fixed serialized size of the documented offset table header fields. */
constexpr std::uint64_t kOffsetTableFixedHeaderSize = 16U;
/** Minimum serialized size of one offset table entry. */
constexpr std::uint8_t kOffsetTableMinEntrySize = 16U;
/** Number of header-sized slots preceding offset table rows. */
constexpr std::uint64_t kOffsetTableHeaderSlots = 1U;

/** Builds a structured offset-table malformed error with path and limit. */
Error offset_table_error(std::string message, std::uint64_t offset, std::string path,
                         std::string limit, ErrorCategory category = ErrorCategory::malformed_structure) {
    return make_error(category, std::move(message), "offset-table", offset, std::move(path),
                      std::move(limit));
}

} // namespace

Status OffsetTable::read(BinaryReader& reader, std::uint64_t table_offset,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics) {
    OffsetTable parsed;
    parsed.offset = table_offset;
    if (table_offset == 0) {
        *this = std::move(parsed);
        return {};
    }
    if (reader.size() < kPackageEndTagSize) {
        return std::unexpected(offset_table_error(
            "Package buffer is too small for offset table bounds", table_offset,
            "offset-table", "file_size>=" + std::to_string(kPackageEndTagSize)));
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
            return std::unexpected(offset_table_error(
                "Offset table overflow chain is too long", current, "offset-table.overflowChain",
                "tables<=" + std::to_string(kMaxOffsetTableChain - 1U)));
        }
        if ((current & kOffsetTableAlignmentMask) != 0U) {
            return std::unexpected(offset_table_error(
                "Offset table is not 4-byte aligned", current, "offset-table.offset",
                "alignment=" + std::to_string(kOffsetTableAlignmentMask + 1U)));
        }
        for (std::uint64_t seen : visited) {
            if (seen == current) {
                return std::unexpected(offset_table_error(
                    "Offset table overflow chain cycles", current, "offset-table.overflowChain",
                    "acyclic-chain"));
            }
        }
        const std::uint64_t allowed_limit =
            primary ? header_limit : reader.size() - kPackageEndTagSize;
        const char* const offset_field = primary ? "OffsetTableOffset" : "OverflowOffset";
        const Status header_span = validate_section_range_bounds(
            current, kOffsetTableFixedHeaderSize, allowed_limit, "offset-table", offset_field);
        if (!header_span) {
            return header_span;
        }
        visited.push_back(current);
        BinaryReader table_reader;
        const Status status =
            make_reader_at(reader, current, allowed_limit - current, "offset-table", table_reader);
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
            return std::unexpected(offset_table_error(
                "Offset table header FourCC is not 'SPOT'", current, "offset-table.Header.FourCC",
                "required=SPOT"));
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
            return std::unexpected(offset_table_error(
                "Offset table format version " + std::to_string(version) + " is unsupported",
                current, "offset-table.Header.Version",
                "supported=" + std::to_string(kOffsetTableVersion),
                ErrorCategory::unsupported_version));
        }
        if (entry_size < kOffsetTableMinEntrySize) {
            return std::unexpected(offset_table_error(
                "Offset table entry size is below 16", current, "offset-table.Header.EntrySize",
                "minimum=" + std::to_string(kOffsetTableMinEntrySize)));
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
            return std::unexpected(offset_table_error(
                "Offset table header size is invalid", current, "offset-table.Header.SizeLow",
                "minimum=" + std::to_string(entry_size) +
                    "|multiple_of=" + std::to_string(entry_size)));
        }
        const std::uint64_t row_count =
            static_cast<std::uint64_t>(size_low / entry_size) - kOffsetTableHeaderSlots;
        if (row_count > limits.max_section_entries) {
            return std::unexpected(offset_table_error(
                "Offset table row count exceeds limit", current, "offset-table.RowCount",
                "maximum=" + std::to_string(limits.max_section_entries)));
        }
        const std::uint64_t table_bytes = static_cast<std::uint64_t>(size_low);
        const Status table_span = validate_section_range_bounds(
            current, table_bytes, allowed_limit, "offset-table", offset_field);
        if (!table_span) {
            return table_span;
        }
        if (entry_extension > table_reader.remaining()) {
            return std::unexpected(offset_table_error(
                "Offset table header extension exceeds table size", current,
                "offset-table.Header.Extension",
                "remaining=" + std::to_string(table_reader.remaining())));
        }
        read_status = table_reader.skip(entry_extension);
        if (!read_status) {
            return read_status;
        }
        parsed.table_offsets.push_back(current);
        parsed.table_ranges.push_back(OffsetTableRange{current, current + table_bytes});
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
                return std::unexpected(offset_table_error(
                    "Offset table row extension exceeds table size", wire_offset,
                    "offset-table.rows[" + std::to_string(parsed.rows.size()) + "].Extension",
                    "remaining=" + std::to_string(table_reader.remaining())));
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
                return std::unexpected(offset_table_error(
                    "Offset table row span exceeds file bounds", wire_offset,
                    "offset-table.rows[" + std::to_string(parsed.rows.size()) + "].Span",
                    "file_size=" + std::to_string(reader.size()) +
                        "|offset=" + std::to_string(row.offset) +
                        "|size=" + std::to_string(row.size)));
            }
            parsed.rows.push_back(row);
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
    parsed.present = true;
    parsed.version = table_version;
    parsed.entry_size = table_entry_size;
    parsed.overflow_offset = next_overflow;
    parsed.end_offset = primary_end;
    *this = std::move(parsed);
    (void)diagnostics;
    return {};
}

} // namespace libuasset
