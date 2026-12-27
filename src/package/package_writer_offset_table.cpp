// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_offset_table.h"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/package_format_constants.h"

namespace libuasset {

namespace {

/** Returns a preservation error anchored to the offset table section. */
Error table_refused(std::string message, std::uint64_t offset, std::string path = {}) {
    Error error =
        make_error(ErrorCategory::preservation, std::move(message), "offset-table", offset);
    error.path = std::move(path);
    error.limit = "canonical-primary-v1";
    return error;
}

/** Converts a FourCC char array into a string key. */
std::string fourcc_key(const std::array<char, 4>& fourcc) {
    return std::string(fourcc.data(), fourcc.size());
}

/** Aligns a byte offset upward to four bytes using checked arithmetic. */
ValueResult<std::uint64_t> align_four(std::uint64_t value) {
    if (value > std::numeric_limits<std::uint64_t>::max() - kOffsetTableAlignmentMask) {
        return std::unexpected(table_refused("Offset-table placement overflows", value));
    }
    return (value + kOffsetTableAlignmentMask) & ~kOffsetTableAlignmentMask;
}

/** Original primary table row capacity derived from its serialized size. */
ValueResult<std::uint64_t> original_row_slots(const Package& package) {
    const OffsetTable& table = package.offset_table;
    if (!table.present || table.version != kOffsetTableVersion ||
        table.entry_size != kOffsetTableEntrySize || table.overflow_offset != 0U ||
        table.table_offsets.size() != 1U || table.table_offsets.front() != table.offset ||
        table.table_ranges.size() != 1U || table.table_ranges.front().offset != table.offset ||
        table.table_ranges.front().end != table.end_offset || table.end_offset <= table.offset ||
        (table.offset & kOffsetTableAlignmentMask) != 0U ||
        (table.end_offset - table.offset) % kOffsetTableEntrySize != 0U) {
        return std::unexpected(table_refused(
            "Only a single aligned primary version-1 16-byte offset table can be rebuilt",
            table.offset));
    }
    const std::uint64_t bytes = table.end_offset - table.offset;
    if (bytes < kOffsetTableFixedHeaderSize) {
        return std::unexpected(
            table_refused("Primary offset table is shorter than its header", table.offset));
    }
    return bytes / kOffsetTableEntrySize - 1U;
}

/** Expected original span for one documented row. */
struct ExpectedSpan {
    std::uint64_t offset = 0U;
    std::uint64_t size = 0U;
    bool valid = false;
};

/** Computes original contiguous export payload span. */
ExpectedSpan original_export_span(const Package& package) {
    ExpectedSpan span;
    if (package.exports.entries().empty() ||
        package.original_export_offsets.size() != package.exports.entries().size() ||
        package.original_export_sizes.size() != package.exports.entries().size() ||
        package.summary.total_header_size < 0) {
        return span;
    }
    const std::uint64_t start = static_cast<std::uint64_t>(package.summary.total_header_size);
    std::uint64_t end = start;
    for (std::size_t index = 0U; index < package.original_export_offsets.size(); ++index) {
        const std::int64_t offset = package.original_export_offsets[index];
        const std::int64_t size = package.original_export_sizes[index];
        if (offset < 0 || size <= 0) {
            return ExpectedSpan{};
        }
        const std::uint64_t uoffset = static_cast<std::uint64_t>(offset);
        const std::uint64_t usize = static_cast<std::uint64_t>(size);
        if (uoffset > std::numeric_limits<std::uint64_t>::max() - usize || uoffset + usize < end) {
            return ExpectedSpan{};
        }
        end = uoffset + usize;
    }
    if (end <= start) {
        return ExpectedSpan{};
    }
    span.offset = start;
    span.size = end - start;
    span.valid = true;
    return span;
}

/** Expected original bulk region span. */
ExpectedSpan original_bulk_span(const Package& package) {
    ExpectedSpan span;
    const std::int64_t bulk = package.summary.bulk_data_start_offset;
    const std::uint64_t end = package.end_tag_offset;
    if (bulk <= 0 || static_cast<std::uint64_t>(bulk) >= end) {
        return span;
    }
    span.offset = static_cast<std::uint64_t>(bulk);
    span.size = end - span.offset;
    span.valid = true;
    return span;
}

/** Builds expected original row spans keyed by FourCC. */
std::map<std::string, ExpectedSpan> expected_original_rows(const Package& package) {
    std::map<std::string, ExpectedSpan> expected;
    const auto add_range = [&](const char* key, const SectionRange& range) {
        if (range.present && range.end > range.offset) {
            expected.emplace(key, ExpectedSpan{range.offset, range.end - range.offset, true});
        }
    };
    add_range("nmap", package.name_range);
    add_range("sobj", package.soft_path_range);
    add_range("text", package.gatherable_range);
    add_range("imap", package.import_range);
    add_range("emap", package.export_range);
    add_range("dmap", package.depends_range);
    add_range("sref", package.soft_ref_range);
    const ExpectedSpan export_span = original_export_span(package);
    if (export_span.valid) {
        expected.emplace("uexp", export_span);
    }
    const ExpectedSpan bulk_span = original_bulk_span(package);
    if (bulk_span.valid) {
        expected.emplace("bulk", bulk_span);
    }
    return expected;
}

/** True when the package currently has bytes in its bulk region. */
bool has_original_bulk_bytes(const Package& package) {
    return package.summary.bulk_data_start_offset > 0 &&
           static_cast<std::uint64_t>(package.summary.bulk_data_start_offset) <
               package.end_tag_offset;
}

/** Validates primary table rows and overflow structure against source package. */
Status validate_original_table(const Package& package, std::uint64_t slot_count) {
    const OffsetTable& table = package.offset_table;
    if (table.offset < package.summary.summary_end_offset ||
        table.end_offset > static_cast<std::uint64_t>(package.summary.total_header_size)) {
        return std::unexpected(
            table_refused("Primary offset table lies outside the header", table.offset));
    }
    const std::map<std::string, ExpectedSpan> expected = expected_original_rows(package);
    std::set<std::string> seen_fourcc;
    std::set<std::uint64_t> seen_slots;
    for (const OffsetTableRow& row : table.rows) {
        if (table.rows.size() > slot_count || row.reserved != 0U ||
            row.wire_offset < table.offset + kOffsetTableFixedHeaderSize ||
            row.wire_offset >= table.end_offset ||
            (row.wire_offset - (table.offset + kOffsetTableFixedHeaderSize)) %
                    kOffsetTableEntrySize !=
                0U ||
            !seen_slots.insert(row.wire_offset).second) {
            return std::unexpected(table_refused(
                "An offset table row has invalid placement, reserved data or capacity overflow",
                row.wire_offset));
        }
        const std::string key = fourcc_key(row.fourcc);
        const std::map<std::string, ExpectedSpan>::const_iterator found = expected.find(key);
        if (found == expected.end() || !seen_fourcc.insert(key).second || row.size == 0U ||
            row.offset != found->second.offset || row.size != found->second.size ||
            row.offset > kOffsetTableValueLimit || row.size > kOffsetTableValueLimit) {
            return std::unexpected(table_refused(
                "An offset-table row is unknown, duplicated or does not match its original span",
                row.wire_offset));
        }
    }
    return {};
}

/** Appends one rows' 16-byte serialized form. */
void write_row(BinaryWriter& writer, const std::array<char, 4>& fourcc, std::uint64_t offset,
               std::uint64_t size) {
    for (char byte : fourcc) {
        writer.write_u8(static_cast<std::uint8_t>(byte));
    }
    writer.write_u16(0U);
    writer.write_u8(static_cast<std::uint8_t>(offset >> kOffsetTableBitsPerWord));
    writer.write_u8(static_cast<std::uint8_t>(size >> kOffsetTableBitsPerWord));
    writer.write_u32(static_cast<std::uint32_t>(offset));
    writer.write_u32(static_cast<std::uint32_t>(size));
}

/** One final documented row ready for serialization. */
struct FinalRow {
    std::array<char, 4> fourcc{};
    std::uint64_t offset = 0U;
    std::uint64_t size = 0U;
};

/** Adds a nonempty final row after validating its 40-bit bounds. */
Status add_final_row(std::vector<FinalRow>& rows, const char* fourcc, std::uint64_t offset,
                     std::uint64_t size, std::uint64_t limit) {
    if (size == 0U) {
        return {};
    }
    if (offset > limit || size > limit - offset || offset > kOffsetTableValueLimit ||
        size > kOffsetTableValueLimit) {
        return std::unexpected(
            table_refused("Final offset-table row span is out of bounds", offset, fourcc));
    }
    FinalRow row;
    row.fourcc = {fourcc[0], fourcc[1], fourcc[2], fourcc[3]};
    row.offset = offset;
    row.size = size;
    rows.push_back(row);
    return {};
}

} // namespace

std::uint64_t required_offset_table_rows(const Package& package, const HeaderBlobs& blobs) {
    std::uint64_t rows = 0U;
    if (!blobs.names.empty()) {
        ++rows;
    }
    if (blobs.has_soft_paths_field && !blobs.soft_paths.empty()) {
        ++rows;
    }
    if (blobs.has_gatherable_field && !blobs.gatherable.empty()) {
        ++rows;
    }
    if (!blobs.imports.empty()) {
        ++rows;
    }
    if (!blobs.exports_placeholder.empty()) {
        ++rows;
    }
    if (blobs.depends_present && !blobs.depends.empty()) {
        ++rows;
    }
    if (blobs.has_soft_refs_field && !blobs.soft_refs.empty()) {
        ++rows;
    }
    if (!package.exports.entries().empty()) {
        ++rows;
    }
    if (has_original_bulk_bytes(package) ||
        (package.bulk_region_override && !package.staged_bulk_region.empty())) {
        ++rows;
    }
    return rows;
}

bool offset_table_requires_growth(const Package& package, const HeaderBlobs& blobs) {
    const ValueResult<std::uint64_t> slots = original_row_slots(package);
    if (!slots) {
        return false;
    }
    return required_offset_table_rows(package, blobs) > *slots;
}

ValueResult<OffsetTableRebuildPlan> plan_offset_table_rebuild(const Package& package,
                                                              const HeaderBlobs& blobs,
                                                              bool original_layout,
                                                              std::uint64_t canonical_summary_end) {
    const OffsetTable& table = package.offset_table;
    const ValueResult<std::uint64_t> slots = original_row_slots(package);
    if (!slots) {
        return std::unexpected(slots.error());
    }
    const Status rows = validate_original_table(package, *slots);
    if (!rows) {
        return std::unexpected(rows.error());
    }
    const std::uint64_t required = required_offset_table_rows(package, blobs);
    const std::uint64_t chosen_slots = std::max(*slots, required);
    const std::uint64_t table_size = (chosen_slots + 1U) * kOffsetTableEntrySize;
    OffsetTableRebuildPlan plan;
    plan.table_size = table_size;
    if (original_layout) {
        if (table_size != table.end_offset - table.offset ||
            package.summary.legacy_unpacked.offset_table_offset < 0 ||
            table.offset !=
                static_cast<std::uint64_t>(package.summary.legacy_unpacked.offset_table_offset)) {
            return std::unexpected(table_refused(
                "Original layout cannot hold the rebuilt offset-table rows", table.offset));
        }
        plan.table_offset = table.offset;
        return plan;
    }
    const ValueResult<std::uint64_t> aligned = align_four(canonical_summary_end);
    if (!aligned) {
        return std::unexpected(aligned.error());
    }
    if (*aligned < package.summary.summary_end_offset || *aligned >= 0x7FFFFFU) {
        return std::unexpected(
            table_refused("Rebuilt offset-table offset is outside packed header bounds", *aligned));
    }
    const ValueResult<std::int32_t> packed = pack_legacy_file_version(
        package.summary.versions.legacy_file_version, static_cast<std::int64_t>(*aligned));
    if (!packed) {
        return std::unexpected(
            table_refused("Rebuilt offset-table location cannot be packed", *aligned));
    }
    plan.table_offset = *aligned;
    return plan;
}

Status build_offset_table_blob(const Package& package, const HeaderBlobs& blobs,
                               const HeaderOffsets& offsets, std::uint64_t exports_end,
                               std::uint64_t bulk_start, std::uint64_t end_tag,
                               std::vector<std::uint8_t>& out) {
    if (!package.offset_table.present || offsets.offset_table_size < kOffsetTableFixedHeaderSize ||
        (offsets.offset_table_size - kOffsetTableFixedHeaderSize) % kOffsetTableEntrySize != 0U ||
        offsets.total_header_size < offsets.offset_table_offset ||
        offsets.offset_table_size > offsets.total_header_size - offsets.offset_table_offset) {
        return std::unexpected(table_refused("Offset-table placement does not fit the final header",
                                             offsets.offset_table_offset));
    }
    const std::uint64_t slots =
        (offsets.offset_table_size - kOffsetTableFixedHeaderSize) / kOffsetTableEntrySize;
    const std::uint64_t header_limit = offsets.total_header_size;
    std::vector<FinalRow> rows;
    Status status =
        add_final_row(rows, "nmap", offsets.name_offset, blobs.names.size(), header_limit);
    if (!status) {
        return status;
    }
    if (blobs.has_soft_paths_field) {
        status = add_final_row(rows, "sobj", offsets.soft_path_offset, blobs.soft_paths.size(),
                               header_limit);
        if (!status) {
            return status;
        }
    }
    if (blobs.has_gatherable_field) {
        status = add_final_row(rows, "text", offsets.gatherable_offset, blobs.gatherable.size(),
                               header_limit);
        if (!status) {
            return status;
        }
    }
    status = add_final_row(rows, "imap", offsets.import_offset, blobs.imports.size(), header_limit);
    if (!status) {
        return status;
    }
    status = add_final_row(rows, "emap", offsets.export_offset, blobs.exports_placeholder.size(),
                           header_limit);
    if (!status) {
        return status;
    }
    if (blobs.depends_present) {
        status =
            add_final_row(rows, "dmap", offsets.depends_offset, blobs.depends.size(), header_limit);
        if (!status) {
            return status;
        }
    }
    if (blobs.has_soft_refs_field) {
        status = add_final_row(rows, "sref", offsets.soft_ref_offset, blobs.soft_refs.size(),
                               header_limit);
        if (!status) {
            return status;
        }
    }
    if (exports_end < header_limit) {
        return std::unexpected(
            table_refused("Final export payload end precedes the header", header_limit));
    }
    status =
        add_final_row(rows, "uexp", offsets.total_header_size, exports_end - header_limit, end_tag);
    if (!status) {
        return status;
    }
    if (bulk_start < exports_end || bulk_start > end_tag) {
        return std::unexpected(
            table_refused("Final bulk region does not follow the export region", bulk_start));
    }
    status = add_final_row(rows, "bulk", bulk_start, end_tag - bulk_start, end_tag);
    if (!status) {
        return status;
    }
    if (rows.size() > slots) {
        return std::unexpected(
            table_refused("Final offset-table rows exceed the rebuilt table capacity",
                          offsets.offset_table_offset));
    }
    BinaryWriter writer(package.byte_swapped);
    for (std::uint8_t byte : kOffsetTableMagic) {
        writer.write_u8(byte);
    }
    writer.write_u8(kOffsetTableVersion);
    writer.write_u8(kOffsetTableEntrySize);
    writer.write_u8(0U);
    writer.write_u8(
        static_cast<std::uint8_t>(offsets.offset_table_size >> kOffsetTableBitsPerWord));
    writer.write_u32(0U);
    writer.write_u32(static_cast<std::uint32_t>(offsets.offset_table_size));
    for (const FinalRow& row : rows) {
        write_row(writer, row.fourcc, row.offset, row.size);
    }
    const std::vector<std::uint8_t> zero_row(kOffsetTableEntrySize, 0U);
    for (std::uint64_t index = rows.size(); index < slots; ++index) {
        writer.write_bytes(zero_row);
    }
    if (writer.size() != offsets.offset_table_size) {
        return std::unexpected(table_refused("Rebuilt offset-table serialization size mismatch",
                                             offsets.offset_table_offset));
    }
    out = writer.take_bytes();
    return {};
}

} // namespace libuasset
