// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/alignment_inspection.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

#include "api/common/c_api_internal.h"
#include "validation/alignment_inspection.h"

namespace {

using libuasset::AlignmentReport;
using libuasset::AlignmentRequirement;
using libuasset::AlignmentSpan;
using libuasset::AlignmentSpanKind;
using libuasset::ErrorCategory;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::set_bounded_error;

/** Error section used for alignment inspection failures. */
constexpr const char* GSection = "alignment-inspection";
/** Required start alignment for offset table blocks. */
constexpr std::uint64_t kFourByteAlignment = 4U;

/** Converts vector size to public count, clamping only above the API range. */
std::uint32_t public_count(std::size_t count) noexcept {
    if (count > std::numeric_limits<std::uint32_t>::max()) {
        return std::numeric_limits<std::uint32_t>::max();
    }
    return static_cast<std::uint32_t>(count);
}

/** Maps one private span kind to its stable public enumeration value. */
std::uint32_t public_span_kind(AlignmentSpanKind kind) noexcept {
    switch (kind) {
    case AlignmentSpanKind::summary:
        return UASSET_ALIGNMENT_SPAN_SUMMARY;
    case AlignmentSpanKind::offset_table_primary:
        return UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PRIMARY;
    case AlignmentSpanKind::offset_table_overflow:
        return UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_OVERFLOW;
    case AlignmentSpanKind::offset_table_padding:
        return UASSET_ALIGNMENT_SPAN_OFFSET_TABLE_PADDING;
    case AlignmentSpanKind::name_table:
        return UASSET_ALIGNMENT_SPAN_NAME_TABLE;
    case AlignmentSpanKind::soft_object_paths:
        return UASSET_ALIGNMENT_SPAN_SOFT_OBJECT_PATHS;
    case AlignmentSpanKind::gatherable_text:
        return UASSET_ALIGNMENT_SPAN_GATHERABLE_TEXT;
    case AlignmentSpanKind::metadata:
        return UASSET_ALIGNMENT_SPAN_METADATA;
    case AlignmentSpanKind::import_table:
        return UASSET_ALIGNMENT_SPAN_IMPORT_TABLE;
    case AlignmentSpanKind::export_table:
        return UASSET_ALIGNMENT_SPAN_EXPORT_TABLE;
    case AlignmentSpanKind::depends_map:
        return UASSET_ALIGNMENT_SPAN_DEPENDS_MAP;
    case AlignmentSpanKind::soft_package_references:
        return UASSET_ALIGNMENT_SPAN_SOFT_PACKAGE_REFERENCES;
    case AlignmentSpanKind::searchable_names:
        return UASSET_ALIGNMENT_SPAN_SEARCHABLE_NAMES;
    case AlignmentSpanKind::import_type_hierarchies:
        return UASSET_ALIGNMENT_SPAN_IMPORT_TYPE_HIERARCHIES;
    case AlignmentSpanKind::thumbnail_table:
        return UASSET_ALIGNMENT_SPAN_THUMBNAIL_TABLE;
    case AlignmentSpanKind::thumbnail_payload:
        return UASSET_ALIGNMENT_SPAN_THUMBNAIL_PAYLOAD;
    case AlignmentSpanKind::asset_registry:
        return UASSET_ALIGNMENT_SPAN_ASSET_REGISTRY;
    case AlignmentSpanKind::asset_registry_dependencies:
        return UASSET_ALIGNMENT_SPAN_ASSET_REGISTRY_DEPENDENCIES;
    case AlignmentSpanKind::world_tile_info:
        return UASSET_ALIGNMENT_SPAN_WORLD_TILE_INFO;
    case AlignmentSpanKind::preload_dependencies:
        return UASSET_ALIGNMENT_SPAN_PRELOAD_DEPENDENCIES;
    case AlignmentSpanKind::export_payload:
        return UASSET_ALIGNMENT_SPAN_EXPORT_PAYLOAD;
    }
    return UASSET_ALIGNMENT_SPAN_SUMMARY;
}

/** Maps one private alignment requirement to its stable public value. */
std::uint32_t public_requirement(AlignmentRequirement requirement) noexcept {
    return requirement == AlignmentRequirement::four_byte ? UASSET_ALIGNMENT_REQUIREMENT_4_BYTE
                                                          : UASSET_ALIGNMENT_REQUIREMENT_NONE;
}

/** Returns nonzero when span satisfies its documented requirement. */
std::uint32_t span_aligned(const AlignmentSpan& span) noexcept {
    if (span.requirement != AlignmentRequirement::four_byte) {
        return 1U;
    }
    return (span.offset % kFourByteAlignment) == 0U ? 1U : 0U;
}

/** Maps one internal span to the public fixed-layout structure. */
void fill_span_info(const AlignmentSpan& span, uasset_alignment_span_info& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    out.kind = public_span_kind(span.kind);
    out.requirement = public_requirement(span.requirement);
    out.aligned = span_aligned(span);
    out.item_index = span.item_index;
    out.offset = span.offset;
    out.size = span.size;
}

/** Maps one internal report to the public fixed-layout structure. */
void fill_report_info(const AlignmentReport& report, uasset_alignment_report_info& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    out.applicable = report.applicable ? 1U : 0U;
    out.alignment_checks_passed = report.alignment_checks_passed ? 1U : 0U;
    out.offset_table_present = report.offset_table_present ? 1U : 0U;
    out.offset_table_block_count = public_count(report.offset_table_block_count);
    out.alignment_padding_count = public_count(report.alignment_padding_count);
    out.span_count = public_count(report.spans.size());
    out.file_size = report.file_size;
    out.summary_end_offset = report.summary_end_offset;
    out.offset_table_offset = report.offset_table_offset;
    out.offset_table_end_offset = report.offset_table_end_offset;
    out.bulk_data_start_offset = report.bulk_data_start_offset;
}

} // namespace

extern "C" {

uint32_t uasset_package_alignment_span_count(const uasset_package* package) try {
    if (package == nullptr) {
        return 0U;
    }
    const std::vector<AlignmentSpan> spans = libuasset::collect_alignment_spans(package->package);
    return public_count(spans.size());
} catch (...) {
    return 0U;
}

uasset_status uasset_package_get_alignment_span(const uasset_package* package, uint32_t index,
                                                uasset_alignment_span_info* out_info,
                                                uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and span output info must be non-NULL");
    }
    const std::vector<AlignmentSpan> spans = libuasset::collect_alignment_spans(package->package);
    if (index >= spans.size()) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Alignment span index is out of range");
    }
    fill_span_info(spans[index], *out_info);
    return UASSET_OK;
} catch (const std::bad_alloc&) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Failed to allocate alignment span result", GSection);
} catch (const std::length_error&) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             GSection);
} catch (...) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Unexpected failure reading alignment span", GSection);
}

uasset_status uasset_package_get_alignment_report(const uasset_package* package,
                                                  uasset_alignment_report_info* out_info,
                                                  uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and report output info must be non-NULL");
    }
    const AlignmentReport report = libuasset::inspect_package_alignment(package->package);
    fill_report_info(report, *out_info);
    return UASSET_OK;
} catch (const std::bad_alloc&) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Failed to allocate alignment report result", GSection);
} catch (const std::length_error&) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             GSection);
} catch (...) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Unexpected failure reading alignment report", GSection);
}

uasset_status uasset_package_validate_alignment(const uasset_package* package,
                                                uasset_error* error) try {
    if (error != nullptr) {
        uasset_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument, "Package must be non-NULL");
    }
    const libuasset::Status status = libuasset::validate_package_alignment(package->package);
    if (!status) {
        return libuasset::c_api_detail::set_error(error, status.error());
    }
    return UASSET_OK;
} catch (...) {
    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                             "Unexpected failure validating alignment", GSection);
}

} // extern "C"
