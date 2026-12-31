// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/package_format_constants.h"
#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "package/package.h"
#include "package/package_section_validation.h"

namespace libuasset {

namespace {

/** Maximum number of tables allowed in an offset table overflow chain. */
constexpr std::size_t GMaxOffsetTableChain = 64U;
/** Serialized size of the trailing package file tag. */
constexpr std::uint64_t GPackageEndTagSize = 4U;
/** Minimum serialized size of one offset table entry. */
constexpr std::uint8_t GOffsetTableMinEntrySize = kOffsetTableEntrySize;
/** Number of header-sized slots preceding offset table rows. */
constexpr std::uint64_t GOffsetTableHeaderSlots = 1U;

/** Builds a structured offset-table malformed error with path and limit. */
Error offset_table_error(std::string message, std::uint64_t offset, std::string path,
                         std::string limit,
                         ErrorCategory category = ErrorCategory::malformed_structure) {
    return make_error(category, std::move(message), "offset-table", offset, std::move(path),
                      std::move(limit));
}

} // namespace

Status OffsetTable::read(BinaryReader& reader, std::uint64_t table_offset,
                         std::uint64_t header_limit, const ParseLimits& limits,
                         Diagnostics& diagnostics, std::uint64_t overflow_limit,
                         std::uint64_t overflow_lower_limit) {
    OffsetTable parsed;
    parsed.offset = table_offset;
    if (table_offset == 0) {
        *this = std::move(parsed);
        return {};
    }
    if (reader.size() < GPackageEndTagSize) {
        return std::unexpected(
            offset_table_error("Package buffer is too small for offset table bounds", table_offset,
                               "offset-table", "file_size>=" + std::to_string(GPackageEndTagSize)));
    }
    const std::uint64_t effective_overflow_limit =
        overflow_limit == 0U ? reader.size() - GPackageEndTagSize : overflow_limit;
    std::vector<std::uint64_t> visited;
    std::uint64_t current = table_offset;
    bool primary = true;
    std::uint8_t table_version = 0;
    std::uint8_t table_entry_size = 0;
    std::uint64_t next_overflow = 0;
    std::uint64_t primary_end = table_offset;
    while (current != 0) {
        if (visited.size() >= GMaxOffsetTableChain) {
            return std::unexpected(offset_table_error(
                "Offset table overflow chain is too long", current, "offset-table.overflowChain",
                "tables<=" + std::to_string(GMaxOffsetTableChain - 1U)));
        }
        if ((current & kOffsetTableAlignmentMask) != 0U) {
            return std::unexpected(offset_table_error(
                "Offset table is not 4-byte aligned", current, "offset-table.offset",
                "alignment=" + std::to_string(kOffsetTableAlignmentMask + 1U)));
        }
        for (std::uint64_t seen : visited) {
            if (seen == current) {
                return std::unexpected(offset_table_error("Offset table overflow chain cycles",
                                                          current, "offset-table.overflowChain",
                                                          "acyclic-chain"));
            }
        }
        const std::uint64_t allowed_limit = primary ? header_limit : effective_overflow_limit;
        if (!primary && overflow_lower_limit != 0U && current < overflow_lower_limit) {
            return std::unexpected(offset_table_error(
                "Overflow table offset points inside a known earlier region", current,
                "offset-table.OverflowOffset",
                "minimum=" + std::to_string(overflow_lower_limit)));
        }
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
        std::uint8_t fourcc[kOffsetTableFourCcBytes];
        const Status fourcc_status = table_reader.read_into(fourcc);
        if (!fourcc_status) {
            return fourcc_status;
        }
        if (fourcc[0] != 'S' || fourcc[1] != 'P' || fourcc[2] != 'O' || fourcc[3] != 'T') {
            return std::unexpected(offset_table_error("Offset table header FourCC is not 'SPOT'",
                                                      current, "offset-table.Header.FourCC",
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
        if (entry_size < GOffsetTableMinEntrySize) {
            return std::unexpected(offset_table_error(
                "Offset table entry size is below 16", current, "offset-table.Header.EntrySize",
                "minimum=" + std::to_string(GOffsetTableMinEntrySize)));
        }
        // Specifications/02-Package-Layout.md section 5.2 requires a reader to
        // validate entry size >= 16. Newer layouts may widen entries; the first
        // 16 bytes keep the documented fields and trailing bytes are skipped.
        const std::uint64_t entry_extension =
            static_cast<std::uint64_t>(entry_size) - GOffsetTableMinEntrySize;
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
            static_cast<std::uint64_t>(size_low / entry_size) - GOffsetTableHeaderSlots;
        if (row_count > limits.max_section_entries) {
            return std::unexpected(offset_table_error(
                "Offset table row count exceeds limit", current, "offset-table.RowCount",
                "maximum=" + std::to_string(limits.max_section_entries)));
        }
        const std::uint64_t table_bytes = static_cast<std::uint64_t>(size_low);
        const Status table_span = validate_section_range_bounds(current, table_bytes, allowed_limit,
                                                                "offset-table", offset_field);
        if (!table_span) {
            return table_span;
        }
        if (entry_extension > table_reader.remaining()) {
            return std::unexpected(
                offset_table_error("Offset table header extension exceeds table size", current,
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
            std::uint8_t row_fourcc[kOffsetTableFourCcBytes];
            const Status row_fourcc_status = table_reader.read_into(row_fourcc);
            if (!row_fourcc_status) {
                return row_fourcc_status;
            }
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
                    "file_size=" + std::to_string(reader.size()) + "|offset=" +
                        std::to_string(row.offset) + "|size=" + std::to_string(row.size)));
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

namespace {

/** One physical offset-table block span considered during range validation. */
struct PhysicalTableSpan {
    /** Block start offset in the package file. */
    std::uint64_t offset = 0;
    /** Block end offset (exclusive). */
    std::uint64_t end = 0;
    /** Range index used for structured diagnostics. */
    std::size_t range_index = 0;
    /** True when this span is the primary table. */
    bool primary = false;
};

/** One decoded package region that table blocks must not overlap. */
struct PhysicalPackageRegion {
    /** Human-readable region name used in diagnostics. */
    std::string name;
    /** Region start offset. */
    std::uint64_t offset = 0;
    /** Region end offset (exclusive). */
    std::uint64_t end = 0;
};

/** Header section range base list for physical overlap checks. */
struct PhysicalSectionSource {
    /** Human-readable section name. */
    const char* name;
    /** Decoded range pointer. */
    const SectionRange* range;
};

/** Builds the structured path for one offset-table physical range. */
std::string physical_range_path(std::size_t range_index) {
    return "offset-table.ranges[" + std::to_string(range_index) + "].Span";
}

/** Formats a physical span for limit diagnostics. */
std::string format_physical_range(std::uint64_t offset, std::uint64_t end) {
    return "[" + std::to_string(offset) + ", " + std::to_string(end) + ")";
}

/** Appends one decoded nonempty region if it is well-formed. */
void append_physical_region(std::vector<PhysicalPackageRegion>& regions, const char* name,
                            const SectionRange& range) {
    if (range.end > range.offset) {
        regions.push_back(PhysicalPackageRegion{std::string(name), range.offset, range.end});
    }
}

/** Appends one decoded export payload span if valid and nonempty. */
void append_export_physical_region(std::vector<PhysicalPackageRegion>& regions,
                                   const std::string& name, std::int64_t offset,
                                   std::int64_t size) {
    if (offset < 0 || size <= 0) {
        return;
    }
    const std::uint64_t start = static_cast<std::uint64_t>(offset);
    const std::uint64_t length = static_cast<std::uint64_t>(size);
    if (start > std::numeric_limits<std::uint64_t>::max() - length) {
        return;
    }
    regions.push_back(PhysicalPackageRegion{name, start, start + length});
}

} // namespace

Status validate_offset_table_physical_ranges(const Package& package) {
    if (!package.offset_table.present) {
        return {};
    }
    const OffsetTable& table = package.offset_table;
    if (table.end_offset < table.offset) {
        return std::unexpected(offset_table_error(
            "Primary offset table range is inverted", table.offset, "offset-table.Primary.Span",
            "end>=offset|offset=" + std::to_string(table.offset) +
                "|end=" + std::to_string(table.end_offset)));
    }
    std::vector<PhysicalTableSpan> spans;
    spans.reserve(table.table_ranges.size() + 1U);
    for (std::size_t index = 0U; index < table.table_ranges.size(); ++index) {
        const OffsetTableRange& range = table.table_ranges[index];
        if (range.end < range.offset) {
            return std::unexpected(offset_table_error(
                "Offset table range is inverted", range.offset, physical_range_path(index),
                "end>=offset|offset=" + std::to_string(range.offset) +
                    "|end=" + std::to_string(range.end)));
        }
        if (range.end == range.offset) {
            continue;
        }
        spans.push_back(PhysicalTableSpan{range.offset, range.end, index, index == 0U});
    }
    bool has_primary = false;
    for (PhysicalTableSpan& span : spans) {
        if (span.offset == table.offset && span.end == table.end_offset) {
            span.primary = true;
            has_primary = true;
        }
    }
    if (!has_primary && table.end_offset > table.offset) {
        spans.push_back(
            PhysicalTableSpan{table.offset, table.end_offset, table.table_ranges.size(), true});
    }
    if (spans.empty()) {
        return {};
    }

    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    std::uint64_t tag_extent = 0U;
    if (package.end_tag_offset != 0U &&
        package.end_tag_offset <= std::numeric_limits<std::uint64_t>::max() - GPackageEndTagSize) {
        tag_extent = package.end_tag_offset + GPackageEndTagSize;
    }
    const std::uint64_t extent = std::max(file_size, tag_extent);
    for (const PhysicalTableSpan& span : spans) {
        if (extent != 0U && span.end > extent) {
            return std::unexpected(
                offset_table_error("Offset table range exceeds package bounds", span.offset,
                                   physical_range_path(span.range_index),
                                   "file_extent=" + std::to_string(extent) +
                                       "|range=" + format_physical_range(span.offset, span.end)));
        }
    }
    std::uint64_t trailer_start = 0U;
    if (package.summary.payload_toc_offset > 0) {
        trailer_start = static_cast<std::uint64_t>(package.summary.payload_toc_offset);
    }
    if (package.has_trailer && package.trailer.offset != 0U &&
        (trailer_start == 0U || package.trailer.offset < trailer_start)) {
        trailer_start = package.trailer.offset;
    }
    if (trailer_start != 0U) {
        for (const PhysicalTableSpan& span : spans) {
            if (span.end > trailer_start) {
                return std::unexpected(offset_table_error(
                    "Offset table range overlaps the package trailer", span.offset,
                    physical_range_path(span.range_index),
                    "trailer_start=" + std::to_string(trailer_start) +
                        "|range=" + format_physical_range(span.offset, span.end)));
            }
        }
    }
    if (package.end_tag_offset != 0U) {
        const std::uint64_t end_tag_end =
            package.end_tag_offset <= std::numeric_limits<std::uint64_t>::max() - GPackageEndTagSize
                ? package.end_tag_offset + GPackageEndTagSize
                : std::numeric_limits<std::uint64_t>::max();
        for (const PhysicalTableSpan& span : spans) {
            if (span.end > package.end_tag_offset) {
                return std::unexpected(offset_table_error(
                    "Offset table range overlaps or follows the package end tag", span.offset,
                    physical_range_path(span.range_index),
                    "end_tag_offset=" + std::to_string(package.end_tag_offset) +
                        "|end_tag=" + format_physical_range(package.end_tag_offset, end_tag_end) +
                        "|range=" + format_physical_range(span.offset, span.end)));
            }
        }
    }

    std::vector<PhysicalPackageRegion> regions;
    const std::uint64_t summary_end =
        std::max(package.summary.summary_end_offset, package.summary_range.end);
    if (summary_end > 0U) {
        regions.push_back(PhysicalPackageRegion{"package summary", 0U, summary_end});
    }
    const PhysicalSectionSource section_sources[] = {
        {"name table", &package.name_range},
        {"soft object paths", &package.soft_path_range},
        {"gatherable text", &package.gatherable_range},
        {"metadata", &package.metadata_range},
        {"import table", &package.import_range},
        {"export table", &package.export_range},
        {"depends map", &package.depends_range},
        {"soft package references", &package.soft_ref_range},
        {"searchable names", &package.searchable_range},
        {"import type hierarchies", &package.ith_range},
        {"thumbnail table", &package.thumbnail_table_range},
        {"asset registry", &package.registry_main_range},
        {"asset registry dependencies", &package.registry_dep_range},
        {"world tile info", &package.world_tile_range},
        {"preload dependencies", &package.preload_range},
    };
    for (const PhysicalSectionSource& source : section_sources) {
        append_physical_region(regions, source.name, *source.range);
    }
    for (const SectionRange& range : package.thumbnail_payload_ranges) {
        append_physical_region(regions, "thumbnail payload", range);
    }
    for (std::size_t index = 0U; index < package.exports.size(); ++index) {
        const ExportEntry& entry = package.exports[index];
        append_export_physical_region(regions, "export[" + std::to_string(index) + "] payload",
                                      entry.serial_offset, entry.serial_size);
    }
    if (package.original_export_offsets.size() == package.original_export_sizes.size()) {
        for (std::size_t index = 0U; index < package.original_export_offsets.size(); ++index) {
            append_export_physical_region(
                regions, "original export[" + std::to_string(index) + "] payload",
                package.original_export_offsets[index], package.original_export_sizes[index]);
        }
    }

    for (const PhysicalTableSpan& span : spans) {
        for (const PhysicalPackageRegion& region : regions) {
            if (span.offset < region.end && region.offset < span.end) {
                return std::unexpected(offset_table_error(
                    "Offset table range " + format_physical_range(span.offset, span.end) +
                        " overlaps " + region.name + " range " +
                        format_physical_range(region.offset, region.end),
                    span.offset, physical_range_path(span.range_index),
                    "offset-table=" + format_physical_range(span.offset, span.end) + "|conflict=" +
                        region.name + "=" + format_physical_range(region.offset, region.end)));
            }
        }
    }
    for (std::size_t left = 0U; left < spans.size(); ++left) {
        for (std::size_t right = left + 1U; right < spans.size(); ++right) {
            const PhysicalTableSpan& first = spans[left];
            const PhysicalTableSpan& second = spans[right];
            if (first.offset < second.end && second.offset < first.end) {
                return std::unexpected(offset_table_error(
                    "Offset table ranges " + format_physical_range(first.offset, first.end) +
                        " and " + format_physical_range(second.offset, second.end) + " overlap",
                    second.offset, physical_range_path(second.range_index),
                    "nonoverlapping|first=" + format_physical_range(first.offset, first.end) +
                        "|second=" + format_physical_range(second.offset, second.end)));
            }
        }
    }
    return {};
}

} // namespace libuasset
