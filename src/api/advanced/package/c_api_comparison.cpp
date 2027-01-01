// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/comparison.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "package/package.h"
#include "package/package_comparison.h"
#include "package/package_writer.h"

struct uasset_package_comparison_report {
    libuasset::ComparisonResult result;
};

namespace {

using libuasset::ErrorCategory;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::status_from_category;

constexpr const char* GSection = "package-comparison";

using ProfileUnderlying = std::underlying_type_t<uasset_comparison_profile>;

ProfileUnderlying raw_profile(const uasset_comparison_profile& profile) noexcept {
    ProfileUnderlying raw{};
    std::memcpy(&raw, &profile, sizeof(raw));
    return raw;
}

bool valid_profile(ProfileUnderlying raw) noexcept {
    return raw >= static_cast<ProfileUnderlying>(UASSET_COMPARISON_CONTENT) &&
           raw <= static_cast<ProfileUnderlying>(UASSET_COMPARISON_BYTE);
}

libuasset::ComparisonProfile parse_profile(ProfileUnderlying raw) noexcept {
    switch (raw) {
    case static_cast<ProfileUnderlying>(UASSET_COMPARISON_CONTENT):
        return libuasset::ComparisonProfile::content;
    case static_cast<ProfileUnderlying>(UASSET_COMPARISON_FULL_EDITOR):
        return libuasset::ComparisonProfile::full_editor;
    case static_cast<ProfileUnderlying>(UASSET_COMPARISON_COMPATIBILITY):
        return libuasset::ComparisonProfile::compatibility;
    case static_cast<ProfileUnderlying>(UASSET_COMPARISON_BYTE):
        return libuasset::ComparisonProfile::byte;
    }
    return libuasset::ComparisonProfile::content;
}

} // namespace

extern "C" {

uasset_status uasset_package_compare(const uasset_package* left, const uasset_package* right,
                                     uasset_comparison_profile profile,
                                     uasset_package_comparison_report** out_report,
                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package comparison failure", [&]() -> uasset_status {
            if (left == nullptr || right == nullptr || out_report == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Both packages and the report output are required", GSection);
            }
            const ProfileUnderlying raw = raw_profile(profile);
            if (!valid_profile(raw)) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Unknown uasset_comparison_profile value", GSection);
            }
            libuasset::ValueResult<libuasset::ComparisonResult> compared =
                libuasset::compare_packages(left->package, right->package, parse_profile(raw));
            if (!compared) {
                set_error(error, compared.error());
                return status_from_category(compared.error().category);
            }
            std::unique_ptr<uasset_package_comparison_report> report =
                std::make_unique<uasset_package_comparison_report>();
            report->result = std::move(*compared);
            *out_report = report.release();
            return UASSET_OK;
        });
}

uasset_status uasset_package_comparison_get_summary(const uasset_package_comparison_report* report,
                                                    uasset_comparison_summary* out,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected comparison summary failure", [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison report and summary output are required", GSection);
            }
            uasset_comparison_summary summary{};
            summary.struct_size = static_cast<std::uint32_t>(sizeof(summary));
            summary.profile = static_cast<std::uint32_t>(report->result.profile);
            summary.byte_identical = report->result.byte_identical ? 1U : 0U;
            summary.semantic_equal = report->result.semantic_equal ? 1U : 0U;
            summary.has_first_diff_offset =
                report->result.first_differing_offset.has_value() ? 1U : 0U;
            summary.first_diff_offset = report->result.first_differing_offset.value_or(0U);
            summary.byte_range_count =
                static_cast<std::uint32_t>(report->result.byte_ranges.size());
            summary.difference_count =
                static_cast<std::uint32_t>(report->result.differences.size());
            summary.normalization_reason_count =
                static_cast<std::uint32_t>(report->result.normalization_reasons.size());
            summary.opaque_marker_count =
                static_cast<std::uint32_t>(report->result.opaque_markers.size());
            *out = summary;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_comparison_get_byte_range(const uasset_package_comparison_report* report,
                                         uint32_t index, uasset_comparison_byte_range* out,
                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected comparison byte range failure", [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison report and byte range output are required", GSection);
            }
            if (index >= report->result.byte_ranges.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Comparison byte range index is out of range", GSection);
            }
            const libuasset::ByteDifferenceRange& range = report->result.byte_ranges[index];
            uasset_comparison_byte_range info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.offset = range.offset;
            info.end = range.end;
            copy_c_string(info.section, sizeof(info.section), range.section);
            *out = info;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_comparison_get_difference(const uasset_package_comparison_report* report,
                                         uint32_t index, uasset_comparison_difference* out,
                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected comparison difference failure", [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison report and difference output are required", GSection);
            }
            if (index >= report->result.differences.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         ErrorCategory::invalid_argument,
                                         "Comparison difference index is out of range", GSection);
            }
            const libuasset::ComparisonDifference& difference = report->result.differences[index];
            uasset_comparison_difference info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.representational = difference.representational ? 1U : 0U;
            info.opaque = difference.opaque ? 1U : 0U;
            info.has_offset = difference.offset.has_value() ? 1U : 0U;
            info.offset = difference.offset.value_or(0U);
            copy_c_string(info.category, sizeof(info.category), difference.category);
            copy_c_string(info.section, sizeof(info.section), difference.section);
            copy_c_string(info.object_path, sizeof(info.object_path), difference.object_path);
            copy_c_string(info.property_path, sizeof(info.property_path), difference.property_path);
            copy_c_string(info.left, sizeof(info.left), difference.left);
            copy_c_string(info.right, sizeof(info.right), difference.right);
            *out = info;
            return UASSET_OK;
        });
}

uasset_status
uasset_package_comparison_get_normalization_reason(const uasset_package_comparison_report* report,
                                                   uint32_t index, uasset_string* out,
                                                   uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected comparison normalization reason failure",
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison report and reason output are required", GSection);
            }
            if (index >= report->result.normalization_reasons.size()) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison normalization reason index is out of range", GSection);
            }
            return make_uasset_string(report->result.normalization_reasons[index], out, error);
        });
}

uasset_status
uasset_package_comparison_get_opaque_marker(const uasset_package_comparison_report* report,
                                            uint32_t index, uasset_comparison_opaque_marker* out,
                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected comparison opaque marker failure", [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison report and opaque marker output are required", GSection);
            }
            if (index >= report->result.opaque_markers.size()) {
                return make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Comparison opaque marker index is out of range", GSection);
            }
            const libuasset::ComparisonOpaqueMarker& marker = report->result.opaque_markers[index];
            uasset_comparison_opaque_marker info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.equal = marker.equal ? 1U : 0U;
            copy_c_string(info.category, sizeof(info.category), marker.category);
            copy_c_string(info.object_path, sizeof(info.object_path), marker.object_path);
            copy_c_string(info.descriptor, sizeof(info.descriptor), marker.descriptor);
            *out = info;
            return UASSET_OK;
        });
}

void uasset_package_comparison_report_release(uasset_package_comparison_report* report) {
    delete report;
}

} // extern "C"
