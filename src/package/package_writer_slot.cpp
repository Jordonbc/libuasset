// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_slot.h"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "format/binary_io.h"

namespace libuasset {

namespace {

/** Size of the ordinary package end tag. */
constexpr std::uint64_t GEndTagSize = sizeof(std::uint32_t);

/** Rejects a package before returning any partially rewritten output. */
Status refuse_slot_shrink(const char* reason) {
    return std::unexpected(make_error(ErrorCategory::preservation, reason, "package-writer"));
}

} // namespace

std::optional<std::size_t>
find_pinned_export_shrink(const Package& package,
                          std::span<const std::span<const std::uint8_t>> payloads) {
    const PackageSummary& summary = package.summary;
    const std::uint64_t end = package.end_tag_offset;
    if (!package.loaded_from_source || package.reconstruction.present ||
        package.offset_table.present || package.has_trailer || summary.payload_toc_offset > 0 ||
        summary.total_header_size <= 0 ||
        (summary.bulk_data_start_offset > 0 &&
         static_cast<std::uint64_t>(summary.bulk_data_start_offset) != end) ||
        end > package.original_bytes.size() || package.original_bytes.size() - end != GEndTagSize ||
        payloads.size() != package.original_export_offsets.size() ||
        payloads.size() != package.original_export_sizes.size()) {
        return std::nullopt;
    }
    std::optional<std::size_t> shrink;
    bool later_nonempty_export = false;
    std::uint64_t cursor = static_cast<std::uint64_t>(summary.total_header_size);
    const std::span<const std::uint8_t> original(package.original_bytes);
    for (std::size_t index = 0; index < payloads.size(); ++index) {
        const std::int64_t original_offset = package.original_export_offsets[index];
        const std::int64_t original_size = package.original_export_sizes[index];
        if (original_offset < 0 || original_size < 0) {
            return std::nullopt;
        }
        const std::uint64_t offset = static_cast<std::uint64_t>(original_offset);
        const std::uint64_t size = static_cast<std::uint64_t>(original_size);
        if (offset < cursor || offset > end || size > end - offset) {
            return std::nullopt;
        }
        const std::span<const std::uint8_t> gap = original.subspan(
            static_cast<std::size_t>(cursor), static_cast<std::size_t>(offset - cursor));
        if (!std::ranges::all_of(gap, [](std::uint8_t byte) { return byte == 0U; })) {
            return std::nullopt;
        }
        const bool replaced = index < package.export_payload_overrides.size() &&
                              package.export_payload_overrides[index].has_value();
        if (replaced) {
            if (shrink || payloads[index].empty() || payloads[index].size() >= size) {
                return std::nullopt;
            }
            shrink = index;
        } else {
            if (payloads[index].size() != size) {
                return std::nullopt;
            }
            later_nonempty_export = later_nonempty_export || (shrink.has_value() && size > 0);
        }
        cursor = offset + size;
    }
    // Last-export shrink can use the existing canonical writer. Here a positive later
    // export needs its original offset, and there must be no opaque region after it.
    return later_nonempty_export && cursor == end ? shrink : std::nullopt;
}

Status verify_pinned_shrink_header(const Package& package, const ExportTable& final_exports,
                                   std::size_t index, std::span<const std::uint8_t> header) {
    const SectionRange& range = package.export_range;
    if (!range.present || range.offset >= range.end || range.end > header.size() ||
        header.size() > package.original_bytes.size()) {
        return refuse_slot_shrink("Cannot shrink in place with an invalid original export table");
    }
    const std::span<const std::uint8_t> original(package.original_bytes.data(), header.size());
    const std::size_t start = static_cast<std::size_t>(range.offset);
    const std::size_t end = static_cast<std::size_t>(range.end);
    if (!std::ranges::equal(original.first(start), header.first(start)) ||
        !std::ranges::equal(original.subspan(end), header.subspan(end))) {
        return refuse_slot_shrink("In-place export shrink would change other header bytes");
    }

    // Use the same version-aware record codec for the proof, not fixed byte offsets.
    BinaryReader source_reader(package.original_bytes, package.byte_swapped);
    ExportTable expected;
    Diagnostics diagnostics;
    std::uint64_t parsed_end = 0;
    const PackageSummary& summary = package.summary;
    Status status = expected.read(source_reader, summary.export_count, summary.export_offset,
                                  summary.versions, package.names, header.size(), package.limits,
                                  diagnostics, parsed_end, summary.import_count);
    if (!status || parsed_end != range.end || index >= expected.size() ||
        index >= final_exports.size()) {
        return refuse_slot_shrink("Cannot verify original export entries for in-place shrink");
    }
    BinaryWriter original_exports(package.byte_swapped);
    status = expected.write(original_exports, summary.versions);
    if (!status ||
        !std::ranges::equal(original_exports.view(), original.subspan(start, end - start))) {
        return refuse_slot_shrink("In-place export shrink would normalize original table bytes");
    }
    const ExportEntry& edited = final_exports[index];
    ExportEntry& original_entry = expected[index];
    original_entry.serial_size = edited.serial_size;
    original_entry.script_serialization_start_offset = edited.script_serialization_start_offset;
    original_entry.script_serialization_end_offset = edited.script_serialization_end_offset;
    if (expected != final_exports) {
        return refuse_slot_shrink("In-place export shrink would change other export fields");
    }
    return {};
}

} // namespace libuasset
