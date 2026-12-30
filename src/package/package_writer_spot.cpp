// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_spot.h"

#include <algorithm>
#include <array>
#include <string>

#include "format/binary_io.h"

namespace libuasset {

namespace {

/** Named rows qualified by the exact ranges read independently of the SPOT table. */
constexpr std::array<char, 4> GSpotNameMap = {'n', 'm', 'a', 'p'};
constexpr std::array<char, 4> GSpotImportMap = {'i', 'm', 'a', 'p'};
constexpr std::array<char, 4> GSpotExportPayload = {'u', 'e', 'x', 'p'};

/** SPOT v1 physical row width and start of the packed offset/size fields. */
constexpr std::size_t GSpotRowSize = 16U;
constexpr std::size_t GSpotSpanFields = 6U;
constexpr unsigned GSpotLowPartBits = 32U;
constexpr std::uint64_t GSpotComponentLimit = 1ULL << 40U;
constexpr std::uint64_t GEndTagSize = sizeof(std::uint32_t);

/** Tests a previously validated offset-table span against the actual emitted header. */
bool same_header_bytes(std::span<const std::uint8_t> original, std::span<const std::uint8_t> header,
                       std::uint64_t offset, std::uint64_t size) {
    if (offset > original.size() || size > original.size() - offset || offset > header.size() ||
        size > header.size() - offset) {
        return false;
    }
    const std::size_t start = static_cast<std::size_t>(offset);
    const std::size_t length = static_cast<std::size_t>(size);
    return std::ranges::equal(original.subspan(start, length), header.subspan(start, length));
}

/** Verifies that one whole original export exactly owns the payload span. */
bool is_proved_single_export(const Package& package, const HeaderOffsets& offsets,
                             const OffsetTableRow& row) {
    const std::uint64_t end = package.end_tag_offset;
    const std::int64_t bulk = package.summary.bulk_data_start_offset;
    return !package.has_trailer && package.summary.payload_toc_offset <= 0 &&
           (bulk <= 0 || static_cast<std::uint64_t>(bulk) == end) &&
           end <= package.original_bytes.size() &&
           package.original_bytes.size() - end == GEndTagSize &&
           !package.export_payload_overrides.empty() && package.export_payload_overrides.front() &&
           package.exports.size() == 1U && package.original_export_offsets.size() == 1U &&
           package.original_export_sizes.size() == 1U &&
           package.original_export_offsets.front() >= 0 &&
           package.original_export_sizes.front() > 0 && row.offset == offsets.total_header_size &&
           row.offset == static_cast<std::uint64_t>(package.original_export_offsets.front()) &&
           row.size == static_cast<std::uint64_t>(package.original_export_sizes.front()) &&
           row.offset < end && row.size == end - row.offset;
}

} // namespace

ValueResult<SpotResizePlan> plan_spot_resize(const Package& package, const HeaderOffsets& offsets,
                                             bool original_layout) {
    const OffsetTable& table = package.offset_table;
    const auto fail = [&](const char* reason) {
        return std::unexpected(
            make_error(ErrorCategory::preservation,
                       std::string("Cannot resize with this offset table: ") + reason,
                       "offset-table", table.offset));
    };
    if (!original_layout || !package.loaded_from_source || package.reconstruction.present ||
        package.summary.total_header_size <= 0 ||
        offsets.total_header_size !=
            static_cast<std::uint64_t>(package.summary.total_header_size) ||
        offsets.total_header_size > package.original_bytes.size() ||
        table.offset < package.summary.summary_end_offset || table.offset >= table.end_offset ||
        table.end_offset > offsets.total_header_size) {
        return fail("the original header layout is not preserved");
    }
    if (table.overflow_offset != 0 || table.table_offsets.size() != 1U ||
        table.table_offsets.front() != table.offset || table.rows.empty()) {
        return fail("only a single primary table with known rows can be preserved");
    }
    SpotResizePlan plan;
    const SectionRange* checked_name = nullptr;
    const SectionRange* checked_import = nullptr;
    for (const OffsetTableRow& row : table.rows) {
        if (row.reserved != 0U) {
            return fail("a row has nonzero reserved data");
        }
        if (row.fourcc == GSpotExportPayload) {
            if (plan.payload_row != nullptr || !is_proved_single_export(package, offsets, row)) {
                return fail("the payload row does not uniquely cover one replaced whole export");
            }
            plan.payload_row = &row;
            continue;
        }
        const SectionRange* range = nullptr;
        if (row.fourcc == GSpotNameMap && checked_name == nullptr &&
            offsets.name_offset == package.name_range.offset) {
            checked_name = &package.name_range;
            range = checked_name;
        } else if (row.fourcc == GSpotImportMap && checked_import == nullptr &&
                   offsets.import_offset == package.import_range.offset) {
            checked_import = &package.import_range;
            range = checked_import;
        } else {
            return fail("a row is unknown, duplicated, or references changed header bytes");
        }
        if (!range->present || range->offset >= range->end || row.offset != range->offset ||
            row.size != range->size() || range->end > offsets.total_header_size ||
            (range->offset < table.end_offset && table.offset < range->end)) {
            return fail("a row does not match a complete non-overlapping header section");
        }
    }
    if (checked_name != nullptr && checked_import != nullptr &&
        checked_name->offset < checked_import->end && checked_import->offset < checked_name->end) {
        return fail("the referenced header sections overlap");
    }
    return plan;
}

Status patch_spot_payload_span(std::span<std::uint8_t> row, bool swapped, std::uint64_t offset,
                               std::uint64_t size) {
    if (offset >= GSpotComponentLimit || size == 0 || size >= GSpotComponentLimit) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Payload span cannot be stored in a nonempty 40-bit row",
                                          "offset-table"));
    }
    if (row.size() != GSpotRowSize ||
        !std::ranges::equal(row.first(GSpotExportPayload.size()), GSpotExportPayload) ||
        row[GSpotExportPayload.size()] != 0 || row[GSpotExportPayload.size() + 1U] != 0) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Expected the original v1 payload span row",
                                          "offset-table"));
    }
    BinaryWriter writer(swapped);
    writer.write_u8(static_cast<std::uint8_t>(offset >> GSpotLowPartBits));
    writer.write_u8(static_cast<std::uint8_t>(size >> GSpotLowPartBits));
    writer.write_u32(static_cast<std::uint32_t>(offset));
    writer.write_u32(static_cast<std::uint32_t>(size));
    std::ranges::copy(writer.view(), row.subspan(GSpotSpanFields).begin());
    return {};
}

Status finish_spot_resize(const Package& package, const SpotResizePlan& plan,
                          const ExportTable& final_exports, std::uint64_t end_tag_offset,
                          std::span<std::uint8_t> header) {
    const OffsetTable& table = package.offset_table;
    const std::span<const std::uint8_t> original(package.original_bytes);
    if (!same_header_bytes(original, header, table.offset, table.end_offset - table.offset)) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "The preserved offset table was changed", "offset-table",
                                          table.offset));
    }
    for (const OffsetTableRow& row : table.rows) {
        if (&row != plan.payload_row &&
            !same_header_bytes(original, header, row.offset, row.size)) {
            return std::unexpected(make_error(ErrorCategory::preservation,
                                              "An offset table row references changed bytes",
                                              "offset-table", row.offset));
        }
    }
    if (plan.payload_row == nullptr) {
        return {};
    }
    const OffsetTableRow& row = *plan.payload_row;
    if (row.wire_offset < table.offset || row.wire_offset - table.offset < GSpotRowSize ||
        (row.wire_offset - table.offset) % GSpotRowSize != 0 ||
        row.wire_offset > table.end_offset || GSpotRowSize > table.end_offset - row.wire_offset ||
        final_exports.size() != 1U) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Cannot prove the payload row position", "offset-table",
                                          table.offset));
    }
    const ExportEntry& final_export = final_exports[0U];
    if (final_export.serial_offset < 0 || final_export.serial_size <= 0) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Retargeted export requires a nonempty payload span",
                                          "offset-table", row.wire_offset));
    }
    const std::uint64_t offset = static_cast<std::uint64_t>(final_export.serial_offset);
    const std::uint64_t size = static_cast<std::uint64_t>(final_export.serial_size);
    if (offset != header.size() || offset >= end_tag_offset || size != end_tag_offset - offset) {
        return std::unexpected(make_error(ErrorCategory::preservation,
                                          "Retargeted row would not cover precisely the new export",
                                          "offset-table", row.wire_offset));
    }
    return patch_spot_payload_span(
        header.subspan(static_cast<std::size_t>(row.wire_offset), GSpotRowSize),
        package.byte_swapped, offset, size);
}

} // namespace libuasset
