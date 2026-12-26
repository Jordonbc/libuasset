#include "validation/alignment_inspection.h"

#include <algorithm>
#include <limits>

namespace libuasset {

namespace {

/** Documented offset-table start alignment in bytes. */
constexpr std::uint64_t kFourByteAlignment = 4U;
/** Mask used for 4-byte alignment arithmetic. */
constexpr std::uint64_t kFourByteAlignmentMask = kFourByteAlignment - 1U;
/** Error section associated with alignment validation. */
constexpr const char* GAlignmentSection = "alignment-inspection";

/**
 * Checks whether a package has source bytes whose layout can be inspected.
 */
bool has_source_layout(const Package& package) noexcept {
    return package.loaded_from_source && !package.original_bytes.empty();
}

/**
 * Appends one nonempty span to the output list.
 */
void add_span(std::vector<AlignmentSpan>& spans, uasset_alignment_span_kind kind,
              uasset_alignment_requirement requirement, std::uint32_t item_index, std::uint64_t offset,
              std::uint64_t size) {
    if (size == 0U) {
        return;
    }
    AlignmentSpan span;
    span.kind = kind;
    span.requirement = requirement;
    span.item_index = item_index;
    span.offset = offset;
    span.size = size;
    spans.push_back(span);
}

/**
 * Appends one present nonempty header section range.
 */
void add_section_span(std::vector<AlignmentSpan>& spans, const SectionRange& range,
                      uasset_alignment_span_kind kind) {
    if (!range.present || range.end <= range.offset) {
        return;
    }
    add_span(spans, kind, UASSET_ALIGNMENT_REQUIREMENT_NONE, 0U, range.offset,
             range.end - range.offset);
}

/** Returns the first byte offset after applying 4-byte alignment to value. */
bool aligned_up(std::uint64_t value, std::uint64_t& out) noexcept {
    if (value > std::numeric_limits<std::uint64_t>::max() - kFourByteAlignmentMask) {
        return false;
    }
    out = (value + kFourByteAlignmentMask) & ~kFourByteAlignmentMask;
    return true;
}

/** Returns true when a span satisfies its documented requirement. */
bool span_alignment_satisfied(const AlignmentSpan& span) noexcept {
    if (span.requirement != UASSET_ALIGNMENT_REQUIREMENT_4_BYTE) {
        return true;
    }
    return (span.offset & kFourByteAlignmentMask) == 0U;
}

/** Returns true when a reported span kind has the optional offset-table block rule. */
bool is_offset_table_block(uasset_alignment_span_kind kind) noexcept {
    return kind == UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY ||
           kind == UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_OVERFLOW;
}

/**
 * Appends primary, overflow and minimal alignment-padding spans for offset tables.
 */
void add_offset_table_spans(const Package& package, std::vector<AlignmentSpan>& spans) {
    if (!package.offset_table.present) {
        return;
    }
    bool has_primary = false;
    std::uint64_t primary_offset = 0U;
    if (!package.offset_table.table_ranges.empty()) {
        for (std::size_t index = 0U; index < package.offset_table.table_ranges.size(); ++index) {
            const OffsetTableRange& range = package.offset_table.table_ranges[index];
            if (range.end <= range.offset) {
                continue;
            }
            const std::uint64_t size = range.end - range.offset;
            if (index == 0U) {
                has_primary = true;
                primary_offset = range.offset;
                add_span(spans, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY,
                         UASSET_ALIGNMENT_REQUIREMENT_4_BYTE, 0U, range.offset, size);
            } else {
                const std::size_t item_value = index - 1U;
                const std::uint32_t item_index =
                    item_value <= std::numeric_limits<std::uint32_t>::max()
                        ? static_cast<std::uint32_t>(item_value)
                        : std::numeric_limits<std::uint32_t>::max();
                add_span(spans, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_OVERFLOW,
                         UASSET_ALIGNMENT_REQUIREMENT_4_BYTE, item_index, range.offset, size);
            }
        }
    } else if (package.offset_table.end_offset > package.offset_table.offset) {
        has_primary = true;
        const std::uint64_t size = package.offset_table.end_offset - package.offset_table.offset;
        add_span(spans, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY, UASSET_ALIGNMENT_REQUIREMENT_4_BYTE, 0U,
                 package.offset_table.offset, size);
    }
    if (!has_primary || !package.summary_range.present ||
        package.summary_range.end >= primary_offset) {
        return;
    }
    const std::uint64_t summary_end = package.summary_range.end;
    std::uint64_t next_aligned = 0U;
    if (!aligned_up(summary_end, next_aligned) || primary_offset != next_aligned ||
        primary_offset == summary_end) {
        return;
    }
    add_span(spans, UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING, UASSET_ALIGNMENT_REQUIREMENT_NONE, 0U,
             summary_end, primary_offset - summary_end);
}

/** Appends export payload spans from original offsets or parsed entries. */
void add_export_payload_spans(const Package& package, std::vector<AlignmentSpan>& spans) {
    const std::size_t export_count = package.exports.entries().size();
    const bool have_original = package.original_export_offsets.size() == export_count &&
                               package.original_export_sizes.size() == export_count;
    for (std::size_t index = 0U; index < export_count; ++index) {
        if (index > std::numeric_limits<std::uint32_t>::max()) {
            break;
        }
        std::int64_t offset_value = 0;
        std::int64_t size_value = 0;
        if (have_original) {
            offset_value = package.original_export_offsets[index];
            size_value = package.original_export_sizes[index];
        } else {
            const ExportEntry& entry = package.exports.entries()[index];
            offset_value = entry.serial_offset;
            size_value = entry.serial_size;
        }
        if (offset_value < 0 || size_value <= 0) {
            continue;
        }
        add_span(spans, UASSET_ALIGNMENT_SPAN_EXPORT_PAYLOAD, UASSET_ALIGNMENT_REQUIREMENT_NONE,
                 static_cast<std::uint32_t>(index), static_cast<std::uint64_t>(offset_value),
                 static_cast<std::uint64_t>(size_value));
    }
}

/** Comparator enforcing deterministic span order by offset, kind and sub-index. */
bool alignment_span_before(const AlignmentSpan& left, const AlignmentSpan& right) noexcept {
    if (left.offset != right.offset) {
        return left.offset < right.offset;
    }
    if (left.kind != right.kind) {
        return static_cast<int>(left.kind) < static_cast<int>(right.kind);
    }
    return left.item_index < right.item_index;
}

} // namespace

std::vector<AlignmentSpan> collect_alignment_spans(const Package& package) {
    std::vector<AlignmentSpan> spans;
    if (!has_source_layout(package)) {
        return spans;
    }
    add_section_span(spans, package.summary_range, UASSET_ALIGNMENT_SPAN_SUMMARY);
    add_offset_table_spans(package, spans);
    add_section_span(spans, package.name_range, UASSET_ALIGNMENT_SPAN_NAME_TABLE);
    add_section_span(spans, package.soft_path_range, UASSET_ALIGNMENT_SPAN_SOFT_OBJECT_PATHS);
    add_section_span(spans, package.gatherable_range, UASSET_ALIGNMENT_SPAN_GATHERABLE_TEXT);
    add_section_span(spans, package.metadata_range, UASSET_ALIGNMENT_SPAN_METADATA);
    add_section_span(spans, package.import_range, UASSET_ALIGNMENT_SPAN_IMPORT_TABLE);
    add_section_span(spans, package.export_range, UASSET_ALIGNMENT_SPAN_EXPORT_TABLE);
    add_section_span(spans, package.depends_range, UASSET_ALIGNMENT_SPAN_DEPENDS_MAP);
    add_section_span(spans, package.soft_ref_range, UASSET_ALIGNMENT_SPAN_SOFT_PACKAGE_REFERENCES);
    add_section_span(spans, package.searchable_range, UASSET_ALIGNMENT_SPAN_SEARCHABLE_NAMES);
    add_section_span(spans, package.ith_range, UASSET_ALIGNMENT_SPAN_IMPORT_TYPE_HIERARCHIES);
    add_section_span(spans, package.thumbnail_table_range, UASSET_ALIGNMENT_SPAN_THUMBNAIL_TABLE);
    for (std::size_t index = 0U; index < package.thumbnail_payload_ranges.size(); ++index) {
        if (index > std::numeric_limits<std::uint32_t>::max()) {
            break;
        }
        const SectionRange& range = package.thumbnail_payload_ranges[index];
        if (!range.present || range.end <= range.offset) {
            continue;
        }
        add_span(spans, UASSET_ALIGNMENT_SPAN_THUMBNAIL_PAYLOAD, UASSET_ALIGNMENT_REQUIREMENT_NONE,
                 static_cast<std::uint32_t>(index), range.offset, range.end - range.offset);
    }
    add_section_span(spans, package.registry_main_range, UASSET_ALIGNMENT_SPAN_ASSET_REGISTRY);
    add_section_span(spans, package.registry_dep_range,
                     UASSET_ALIGNMENT_SPAN_ASSET_REGISTRY_DEPENDENCIES);
    add_section_span(spans, package.world_tile_range, UASSET_ALIGNMENT_SPAN_WORLD_TILE_INFO);
    add_section_span(spans, package.preload_range, UASSET_ALIGNMENT_SPAN_PRELOAD_DEPENDENCIES);
    add_export_payload_spans(package, spans);
    std::sort(spans.begin(), spans.end(), alignment_span_before);
    return spans;
}

AlignmentReport inspect_package_alignment(const Package& package) {
    AlignmentReport report;
    report.applicable = has_source_layout(package);
    if (!report.applicable) {
        return report;
    }
    report.bulk_data_start_offset = package.summary.bulk_data_start_offset;
    report.file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    report.summary_end_offset =
        package.summary_range.present
            ? package.summary_range.end
            : static_cast<std::uint64_t>(package.summary.summary_end_offset);
    report.offset_table_present = package.offset_table.present;
    report.offset_table_offset = package.offset_table.offset;
    report.offset_table_end_offset = package.offset_table.end_offset;
    report.spans = collect_alignment_spans(package);
    bool passed = true;
    for (const AlignmentSpan& span : report.spans) {
        if (is_offset_table_block(span.kind)) {
            ++report.offset_table_block_count;
        }
        if (span.kind == UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING) {
            ++report.alignment_padding_count;
        }
        if (!span_alignment_satisfied(span)) {
            passed = false;
        }
    }
    report.alignment_checks_passed = passed;
    return report;
}

Status validate_package_alignment(const Package& package) {
    const std::vector<AlignmentSpan> spans = collect_alignment_spans(package);
    for (const AlignmentSpan& span : spans) {
        if (span_alignment_satisfied(span)) {
            continue;
        }
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Offset table block is not 4-byte aligned",
                                          GAlignmentSection, span.offset));
    }
    return {};
}

} // namespace libuasset
