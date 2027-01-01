// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/merge.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "package/package.h"
#include "package/package_merge.h"

struct uasset_package_merge_report {
    libuasset::MergeResult result;
};

namespace {

using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_error_status;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::status_from_category;

constexpr const char* GSection = "package-merge";
constexpr std::size_t GMinimumAllocationSize = 1U;

uasset_package_merge_conflict to_public_conflict(const libuasset::MergeConflict& source,
                                                 bool metadata_stale) {
    uasset_package_merge_conflict out{};
    out.struct_size = static_cast<std::uint32_t>(sizeof(out));
    out.auto_resolved = source.auto_resolved ? 1U : 0U;
    out.metadata_stale = metadata_stale ? 1U : 0U;
    copy_c_string(out.category, sizeof(out.category), source.category);
    copy_c_string(out.object_path, sizeof(out.object_path), source.object_path);
    copy_c_string(out.property_path, sizeof(out.property_path), source.property_path);
    copy_c_string(out.base_value, sizeof(out.base_value), source.base_value);
    copy_c_string(out.ours_value, sizeof(out.ours_value), source.ours_value);
    copy_c_string(out.theirs_value, sizeof(out.theirs_value), source.theirs_value);
    copy_c_string(out.resolution, sizeof(out.resolution), source.resolution);
    return out;
}

} // namespace

extern "C" {

uasset_status uasset_package_merge(const uasset_package* base, const uasset_package* ours,
                                   const uasset_package* theirs,
                                   uasset_package_merge_report** out_report, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected package merge failure", [&]() -> uasset_status {
            if (base == nullptr || ours == nullptr || theirs == nullptr || out_report == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Base, ours, theirs and report output are required",
                                         GSection);
            }
            libuasset::ValueResult<libuasset::MergeResult> merged =
                libuasset::merge_packages(base->package, ours->package, theirs->package);
            if (!merged) {
                set_error(error, merged.error());
                return status_from_category(merged.error().category);
            }
            std::unique_ptr<uasset_package_merge_report> report =
                std::make_unique<uasset_package_merge_report>();
            report->result = std::move(*merged);
            *out_report = report.release();
            return UASSET_OK;
        });
}

uasset_status uasset_package_merge_report_get_output(const uasset_package_merge_report* report,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected merge output failure", [&]() -> uasset_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Merge report and output pointers are required", GSection);
            }
            if (!report->result.output_produced) {
                return make_error_status(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         libuasset::ErrorCategory::unsupported_operation,
                                         "Unresolved merge conflicts prevented producing output",
                                         GSection);
            }
            const size_t size = report->result.output_bytes.size();
            uint8_t* buffer =
                static_cast<uint8_t*>(std::malloc(size == 0 ? GMinimumAllocationSize : size));
            if (buffer == nullptr) {
                return make_error_status(error, UASSET_ERROR_INTERNAL,
                                         libuasset::ErrorCategory::internal_error,
                                         "Failed to allocate merge output buffer", GSection);
            }
            if (size != 0) {
                std::memcpy(buffer, report->result.output_bytes.data(), size);
            }
            *out_data = buffer;
            *out_size = size;
            return UASSET_OK;
        });
}

uint32_t uasset_package_merge_report_conflict_count(const uasset_package_merge_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->result.conflicts.size());
}

uint32_t
uasset_package_merge_report_auto_resolution_count(const uasset_package_merge_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->result.auto_resolved.size());
}

uint8_t uasset_package_merge_report_metadata_stale(const uasset_package_merge_report* report) {
    return report != nullptr && report->result.metadata_stale ? 1U : 0U;
}

uasset_status uasset_package_merge_report_get_conflict(const uasset_package_merge_report* report,
                                                       uint32_t index,
                                                       uasset_package_merge_conflict* out,
                                                       uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected merge conflict failure", [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Merge report and conflict output are required", GSection);
            }
            if (index >= report->result.conflicts.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Merge conflict index is out of range", GSection);
            }
            *out = to_public_conflict(report->result.conflicts[index], false);
            return UASSET_OK;
        });
}

uasset_status
uasset_package_merge_report_get_auto_resolution(const uasset_package_merge_report* report,
                                                uint32_t index, uasset_package_merge_conflict* out,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected merge auto-resolution failure", [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Merge report and resolution output are required",
                                         GSection);
            }
            if (index >= report->result.auto_resolved.size()) {
                return make_error_status(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         libuasset::ErrorCategory::invalid_argument,
                                         "Merge auto-resolution index is out of range", GSection);
            }
            *out = to_public_conflict(report->result.auto_resolved[index],
                                      report->result.metadata_stale);
            return UASSET_OK;
        });
}

void uasset_package_merge_report_release(uasset_package_merge_report* report) {
    delete report;
}

} // extern "C"
