#include "libuasset/libuasset_alignment_inspection.h"

#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <vector>

#include "alignment_inspection.h"
#include "c_api_internal.h"

namespace {

using libuasset::AlignmentReport;
using libuasset::AlignmentSpan;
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

/** Returns nonzero when span satisfies its documented requirement. */
std::uint32_t span_aligned(const AlignmentSpan& span) noexcept {
    if (span.requirement != LU_ALIGNMENT_REQUIREMENT_4_BYTE) {
        return 1U;
    }
    return (span.offset % kFourByteAlignment) == 0U ? 1U : 0U;
}

/** Maps one internal span to the public fixed-layout structure. */
void fill_span_info(const AlignmentSpan& span, lu_alignment_span_info& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    out.kind = static_cast<std::uint32_t>(span.kind);
    out.requirement = static_cast<std::uint32_t>(span.requirement);
    out.aligned = span_aligned(span);
    out.item_index = span.item_index;
    out.offset = span.offset;
    out.size = span.size;
}

/** Maps one internal report to the public fixed-layout structure. */
void fill_report_info(const AlignmentReport& report, lu_alignment_report_info& out) noexcept {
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

uint32_t lu_package_alignment_span_count(const lu_package* package) try {
    if (package == nullptr) {
        return 0U;
    }
    const std::vector<AlignmentSpan> spans =
        libuasset::collect_alignment_spans(package->package);
    return public_count(spans.size());
} catch (...) {
    return 0U;
}

lu_status lu_package_get_alignment_span(const lu_package* package, uint32_t index,
                                        lu_alignment_span_info* out_info, lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and span output info must be non-NULL");
    }
    const std::vector<AlignmentSpan> spans =
        libuasset::collect_alignment_spans(package->package);
    if (index >= spans.size()) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Alignment span index is out of range");
    }
    fill_span_info(spans[index], *out_info);
    return LU_OK;
} catch (const std::bad_alloc&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Failed to allocate alignment span result",
                             GSection);
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             GSection);
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected failure reading alignment span",
                             GSection);
}

lu_status lu_package_get_alignment_report(const lu_package* package,
                                          lu_alignment_report_info* out_info,
                                          lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr || out_info == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package and report output info must be non-NULL");
    }
    const AlignmentReport report = libuasset::inspect_package_alignment(package->package);
    fill_report_info(report, *out_info);
    return LU_OK;
} catch (const std::bad_alloc&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Failed to allocate alignment report result",
                             GSection);
} catch (const std::length_error&) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Operation exceeded supported bounds",
                             GSection);
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected failure reading alignment report",
                             GSection);
}

lu_status lu_package_validate_alignment(const lu_package* package, lu_error* error) try {
    if (error != nullptr) {
        lu_error_clear(error);
    }
    if (package == nullptr) {
        return make_error_status(error, LU_ERROR_INVALID_ARGUMENT,
                                 ErrorCategory::invalid_argument,
                                 "Package must be non-NULL");
    }
    const libuasset::Status status =
        libuasset::validate_package_alignment(package->package);
    if (!status) {
        return libuasset::c_api_detail::set_error(error, status.error());
    }
    return LU_OK;
} catch (...) {
    return set_bounded_error(error, LU_ERROR_INTERNAL, "Unexpected failure validating alignment",
                             GSection);
}

} // extern "C"
