// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/validation_report.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

#include "core/error.h"
#include "package/package.h"
#include "validation/validation_report.h"

struct uasset_validation_report {
    libuasset::ValidationReport report;
};

namespace {

using libuasset::Diagnostic;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::GLayerCount;
using libuasset::SavedHashReportState;
using libuasset::Severity;
using libuasset::ValidationMode;
using libuasset::ValidationReportEntry;
using libuasset::ValidationReportOptions;
using libuasset::ValidationReportSavedHash;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "validation-report";

bool parse_report_options(const uasset_validation_report_options* options,
                          ValidationReportOptions& out, std::string& error_message) {
    if (options == nullptr) {
        out.validation_mode = ValidationMode::lenient;
        return true;
    }
    if (options->struct_size != 0U &&
        options->struct_size < sizeof(uasset_validation_report_options)) {
        error_message = "uasset_validation_report_options.struct_size is too small";
        return false;
    }
    if (options->reserved[0] != 0U || options->reserved[1] != 0U || options->reserved[2] != 0U) {
        error_message = "uasset_validation_report_options reserved padding must be zero";
        return false;
    }
    out.verify_saved_hash = options->verify_saved_hash != 0U;
    out.validation_mode = ValidationMode::lenient;
    if (!libuasset::c_api_detail::parse_validation_mode_value(options->validation_mode,
                                                              out.validation_mode)) {
        error_message = "uasset_validation_report_options.validation_mode is not a valid "
                        "uasset_validation_mode";
        return false;
    }
    if (options->reserved2[0] != 0U || options->reserved2[1] != 0U || options->reserved2[2] != 0U) {
        error_message = "uasset_validation_report_options reserved padding must be zero";
        return false;
    }
    return true;
}

uasset_severity to_uasset_severity(Severity severity) noexcept {
    switch (severity) {
    case Severity::info:
        return UASSET_SEVERITY_INFO;
    case Severity::warning:
        return UASSET_SEVERITY_WARNING;
    case Severity::error:
        return UASSET_SEVERITY_ERROR;
    }
    return UASSET_SEVERITY_ERROR;
}

std::uint32_t to_uasset_saved_hash_state(SavedHashReportState state) noexcept {
    switch (state) {
    case SavedHashReportState::absent:
        return UASSET_SAVED_HASH_ABSENT;
    case SavedHashReportState::unverified:
        return UASSET_SAVED_HASH_UNVERIFIED;
    case SavedHashReportState::verified:
        return UASSET_SAVED_HASH_VERIFIED;
    case SavedHashReportState::mismatch:
        return UASSET_SAVED_HASH_MISMATCH;
    case SavedHashReportState::invalid:
        return UASSET_SAVED_HASH_INVALID;
    case SavedHashReportState::unsupported:
        return UASSET_SAVED_HASH_UNSUPPORTED;
    }
    return UASSET_SAVED_HASH_UNSUPPORTED;
}

uasset_validation_saved_hash_info
to_uasset_saved_hash_info(const ValidationReportSavedHash& source) {
    uasset_validation_saved_hash_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.state = to_uasset_saved_hash_state(source.state);
    info.field_offset = source.field_offset;
    info.coverage_offset = source.coverage_offset;
    info.coverage_size = source.coverage_size;
    std::memcpy(info.stored_hash, source.stored_hash.data(), sizeof(info.stored_hash));
    std::memcpy(info.computed_hash, source.computed_hash.data(), sizeof(info.computed_hash));
    return info;
}

} // namespace

void uasset_validation_report_options_init(uasset_validation_report_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(uasset_validation_report_options));
}

uasset_status uasset_package_validate_layers(const uasset_package* package,
                                             uasset_validation_report** out_report,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return uasset_package_validate_layers_with_options(package, nullptr, nullptr,
                                                               out_report, error);
        },
        GSection, "Unexpected layered validation failure");
}

uasset_status uasset_package_validate_layers_with_value(const uasset_package* package,
                                                        const uasset_property_value* value,
                                                        uasset_validation_report** out_report,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return uasset_package_validate_layers_with_options(package, value, nullptr, out_report,
                                                               error);
        },
        GSection, "Unexpected layered validation failure");
}

uasset_status uasset_package_validate_layers_with_options(
    const uasset_package* package, const uasset_property_value* value,
    const uasset_validation_report_options* options, uasset_validation_report** out_report,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and validation report output are required", GSection);
            }
            ValidationReportOptions parsed;
            std::string option_error;
            if (!parse_report_options(options, parsed, option_error)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, option_error.c_str(),
                                    GSection);
            }
            std::span<const Diagnostic> value_diagnostics;
            if (value != nullptr) {
                value_diagnostics = value->document.diagnostics;
            }
            std::unique_ptr<uasset_validation_report> report =
                std::make_unique<uasset_validation_report>();
            report->report =
                libuasset::build_validation_report(package->package, value_diagnostics, parsed);
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected layered validation failure");
}

std::uint32_t uasset_validation_report_count(const uasset_validation_report* report) {
    return report == nullptr ? 0U : static_cast<std::uint32_t>(report->report.entries.size());
}

uasset_status uasset_validation_report_layer_info(const uasset_validation_report* report,
                                                  std::uint32_t layer,
                                                  uasset_validation_layer_info* out_info,
                                                  uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected validation layer info failure", [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr || layer >= GLayerCount) {
                return libuasset::c_api_detail::make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Validation report, valid layer and output info are required", GSection);
            }
            std::uint32_t finding_count = 0U;
            bool has_warning = false;
            bool has_error = false;
            for (const ValidationReportEntry& entry : report->report.entries) {
                if (entry.layer != layer) {
                    continue;
                }
                ++finding_count;
                if (entry.diagnostic.severity == Severity::warning) {
                    has_warning = true;
                } else if (entry.diagnostic.severity == Severity::error) {
                    has_error = true;
                }
            }
            uasset_validation_layer_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.layer = layer;
            info.outcome = has_error ? UASSET_VALIDATION_OUTCOME_ERROR
                                     : (has_warning ? UASSET_VALIDATION_OUTCOME_WARNING
                                                    : UASSET_VALIDATION_OUTCOME_PASS);
            info.finding_count = finding_count;
            *out_info = info;
            return UASSET_OK;
        });
}

uasset_status uasset_validation_report_saved_hash_info(const uasset_validation_report* report,
                                                       uasset_validation_saved_hash_info* out_info,
                                                       uasset_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected validation saved hash info failure", [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr) {
                return libuasset::c_api_detail::make_error_status(
                    error, UASSET_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Validation report and saved hash info output are required", GSection);
            }
            *out_info = to_uasset_saved_hash_info(report->report.saved_hash);
            return UASSET_OK;
        });
}

uasset_status uasset_validation_report_get(const uasset_validation_report* report,
                                           std::uint32_t index,
                                           uasset_validation_finding_info* out_info,
                                           uasset_string* out_message, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_info == nullptr || out_message == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Validation report, finding info and message are required",
                                    GSection);
            }
            if (index >= report->report.entries.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Validation finding index is out of range", GSection);
            }
            const ValidationReportEntry& entry = report->report.entries[index];
            const Diagnostic& diagnostic = entry.diagnostic;
            uasset_validation_finding_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.layer = entry.layer;
            info.severity = to_uasset_severity(diagnostic.severity);
            info.has_offset = diagnostic.has_offset ? 1U : 0U;
            info.no_output = diagnostic.no_output ? 1U : 0U;
            info.offset = diagnostic.has_offset ? diagnostic.offset : 0U;
            const std::string_view category = libuasset::error_category_name(diagnostic.category);
            copy_c_string(info.category, sizeof(info.category), category);
            copy_c_string(info.section, sizeof(info.section), diagnostic.section);
            copy_c_string(info.path, sizeof(info.path), diagnostic.path);
            copy_c_string(info.limit, sizeof(info.limit), diagnostic.limit);
            uasset_string message{};
            const uasset_status status = make_uasset_string(diagnostic.message, &message, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_info = info;
            *out_message = message;
            return UASSET_OK;
        },
        GSection, "Unexpected validation finding access failure");
}

void uasset_validation_report_release(uasset_validation_report* report) {
    delete report;
}
