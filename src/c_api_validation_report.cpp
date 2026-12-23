#include <libuasset/libuasset_validation_report.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "c_api_error_guard.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "c_api_values_internal.h"
#include "error.h"
#include "package.h"
#include "package_summary.h"
#include "package_util.h"
#include "package_validation.h"
#include "semantic_consistency_validation.h"
#include "soft_dependency_validation.h"
#include "versioning.h"

struct ReportEntry {
    std::uint32_t layer = 0U;
    libuasset::Diagnostic diagnostic;
};

struct lu_validation_report {
    std::vector<ReportEntry> entries;
};

namespace {

using libuasset::Diagnostic;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::Package;
using libuasset::PackageFileVersion;
using libuasset::PackageSummary;
using libuasset::Severity;
using libuasset::Status;
using libuasset::c_api_detail::copy_c_string;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "validation-report";
constexpr std::uint32_t GStructuralLayer = LU_VALIDATION_LAYER_STRUCTURAL;
constexpr std::uint32_t GSemanticLayer = LU_VALIDATION_LAYER_SEMANTIC_SCHEMA;
constexpr std::uint32_t GCompatibilityLayer = LU_VALIDATION_LAYER_COMPATIBILITY_SCOPE;
constexpr std::size_t GLayerCount = 3U;

using BucketArray = std::array<std::vector<Diagnostic>, GLayerCount>;

bool is_compatibility_category(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::unsupported_version:
    case ErrorCategory::unsupported_cooked:
    case ErrorCategory::unsupported_segment:
    case ErrorCategory::unsupported_unversioned:
    case ErrorCategory::unsupported_container:
    case ErrorCategory::unsupported_text_format:
    case ErrorCategory::unsupported_compression:
    case ErrorCategory::unsupported_operation:
        return true;
    default:
        return false;
    }
}

bool is_semantic_section(const std::string& section) noexcept {
    return section == "property-values" || section == "property-convert" ||
           section == "object-graph" || section == "package-metadata" ||
           section == "asset-registry" || section == "gatherable-text" ||
           section == "searchable-names" || section == "thumbnails" ||
           section == "semantic-consistency" || section == "soft-dependencies";
}

std::uint32_t classify_diagnostic(const Diagnostic& diagnostic) noexcept {
    if (is_compatibility_category(diagnostic.category) ||
        diagnostic.section == "custom-versions") {
        return GCompatibilityLayer;
    }
    if (is_semantic_section(diagnostic.section)) {
        return GSemanticLayer;
    }
    return GStructuralLayer;
}

Diagnostic diagnostic_from_error(const Error& error) {
    Diagnostic diagnostic;
    diagnostic.severity = Severity::error;
    diagnostic.category = error.category;
    diagnostic.message = error.message;
    diagnostic.section = error.section;
    diagnostic.offset = error.offset;
    diagnostic.has_offset = error.has_offset;
    diagnostic.path = error.path;
    diagnostic.limit = error.limit;
    diagnostic.no_output = error.no_output;
    return diagnostic;
}

void add_error(BucketArray& buckets, std::uint32_t layer, const Error& error) {
    buckets[layer].push_back(diagnostic_from_error(error));
}

void append_structural_checks(const Package& package, BucketArray& buckets) {
    if (!package.loaded_from_source) {
        return;
    }
    const std::uint64_t file_size =
        static_cast<std::uint64_t>(package.original_bytes.size());
    libuasset::Diagnostics summary_diagnostics;
    const Status summary_status = libuasset::validate_package_summary(
        package.summary, file_size, libuasset::ParseLimits{}, summary_diagnostics);
    if (!summary_status) {
        const std::uint32_t layer = is_compatibility_category(summary_status.error().category)
                                        ? GCompatibilityLayer
                                        : GStructuralLayer;
        add_error(buckets, layer, summary_status.error());
    }
    for (const Diagnostic& diagnostic : summary_diagnostics.items()) {
        buckets[classify_diagnostic(diagnostic)].push_back(diagnostic);
    }

    const Status header_status = libuasset::validate_header_section_ranges(package);
    if (!header_status) {
        add_error(buckets, GStructuralLayer, header_status.error());
    }
    const Status preload_status = libuasset::validate_preload_dependencies(package);
    if (!preload_status) {
        add_error(buckets, GStructuralLayer, preload_status.error());
    }
    const Status export_status = libuasset::validate_export_ranges(package, file_size);
    if (!export_status) {
        add_error(buckets, GStructuralLayer, export_status.error());
    }
}

void append_semantic_checks(const Package& package, BucketArray& buckets) {
    libuasset::Diagnostics consistency;
    libuasset::validate_editor_metadata_consistency(package, consistency);
    for (const Diagnostic& diagnostic : consistency.items()) {
        buckets[GSemanticLayer].push_back(diagnostic);
    }

    const libuasset::ValueResult<std::vector<libuasset::SoftDependencyFinding>> findings =
        libuasset::collect_soft_dependency_findings(package);
    if (!findings) {
        add_error(buckets, GSemanticLayer, findings.error());
        return;
    }
    for (const libuasset::SoftDependencyFinding& finding : *findings) {
        Diagnostic diagnostic;
        diagnostic.severity = Severity::warning;
        diagnostic.category = ErrorCategory::none;
        diagnostic.section = "soft-dependencies";
        diagnostic.message = finding.detail;
        if (!finding.package_name.empty()) {
            diagnostic.message += " (" + finding.package_name + ")";
        }
        diagnostic.no_output = false;
        buckets[GSemanticLayer].push_back(std::move(diagnostic));
    }
}

void append_compatibility_checks(const Package& package, BucketArray& buckets) {
    const PackageSummary& summary = package.summary;
    const PackageFileVersion& versions = summary.versions;

    const auto add_compatibility_error = [&buckets](ErrorCategory category,
                                                    std::string message, std::string path,
                                                    std::string limit) {
        Error error = libuasset::make_error(category, std::move(message),
                                            "validation.compatibility");
        error.path = std::move(path);
        error.limit = std::move(limit);
        add_error(buckets, GCompatibilityLayer, error);
    };

    if (versions.legacy_file_version >= 0 ||
        versions.legacy_file_version < libuasset::kOldestSupportedLegacyFileVersion) {
        add_compatibility_error(
            ErrorCategory::unsupported_version,
            "LegacyFileVersion " + std::to_string(versions.legacy_file_version) +
                " is outside supported format generations -9..-1",
            "summary.LegacyFileVersion", "supported=-9..-1");
    }
    if (versions.is_unversioned_native()) {
        add_compatibility_error(ErrorCategory::unsupported_unversioned,
                                "All stored global versions are zero (unversioned-native)",
                                "summary.global_versions", "nonzero-global-version-required");
    }
    if (versions.ue4 < libuasset::ue4_version::kOldestLoadable ||
        versions.ue4 > libuasset::kMaxSupportedUE4Version) {
        add_compatibility_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE4 " + std::to_string(versions.ue4) +
                " is outside supported range " +
                std::to_string(libuasset::ue4_version::kOldestLoadable) + ".." +
                std::to_string(libuasset::kMaxSupportedUE4Version),
            "summary.FileVersionUE4", "214..522");
    }
    if ((versions.ue5 != 0 && versions.ue5 < libuasset::kFirstUE5Version) ||
        versions.ue5 > libuasset::kMaxSupportedUE5Version) {
        add_compatibility_error(
            ErrorCategory::unsupported_version,
            "FileVersionUE5 " + std::to_string(versions.ue5) +
                " is outside supported range 0/1000..1018",
            "summary.FileVersionUE5", "range=0/1000..1018");
    }
    if (versions.licensee > libuasset::kMaxSupportedLicenseeVersion) {
        add_compatibility_error(
            ErrorCategory::unsupported_version,
            "FileVersionLicenseeUE " + std::to_string(versions.licensee) +
                " is newer than supported stock version " +
                std::to_string(libuasset::kMaxSupportedLicenseeVersion),
            "summary.FileVersionLicenseeUE", "maximum=0");
    }

    const std::uint32_t forbidden = summary.package_flags & libuasset::package_flags::kForbiddenMask;
    if (forbidden != 0U) {
        const std::string flag_names = libuasset::describe_unsupported_package_flags(forbidden);
        if ((forbidden & libuasset::package_flags::kUnversionedProperties) != 0U) {
            add_compatibility_error(
                ErrorCategory::unsupported_unversioned,
                "PackageFlags contains unsupported unversioned-properties flag: " + flag_names,
                "summary.PackageFlags", "unversioned-properties-unsupported");
        } else {
            add_compatibility_error(ErrorCategory::unsupported_cooked,
                                    "PackageFlags contains unsupported flags: " + flag_names,
                                    "summary.PackageFlags", "cooked-or-filtered-unsupported");
        }
    }
    if (summary.compression_flags != 0U || !summary.compressed_chunks.empty()) {
        add_compatibility_error(
            ErrorCategory::unsupported_compression,
            "Legacy package-level compression flags or compressed chunks are unsupported",
            "summary.CompressionFlags", "required=0|empty-chunks");
    }
    if (summary.data_resource_offset > 0) {
        add_compatibility_error(
            ErrorCategory::unsupported_cooked,
            "DataResourceOffset is positive (" + std::to_string(summary.data_resource_offset) +
                "), indicating a cooked-only data resource table",
            "summary.DataResourceOffset", "absent-sentinel=-1|0");
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        add_compatibility_error(
            ErrorCategory::unsupported_operation,
            "Non-empty Verse cell import/export tables are unsupported",
            "summary.CellExportCount", "required=0");
    }

    libuasset::Diagnostics custom_diagnostics;
    const Status custom_status = libuasset::validate_custom_version_container(
        summary.custom_versions, custom_diagnostics);
    for (const Diagnostic& diagnostic : custom_diagnostics.items()) {
        buckets[GCompatibilityLayer].push_back(diagnostic);
    }
    if (!custom_status) {
        add_error(buckets, GCompatibilityLayer, custom_status.error());
    }
}

void build_report(const Package& package, const lu_property_value* value,
                  lu_validation_report& report) {
    BucketArray buckets;
    for (const Diagnostic& diagnostic : package.diagnostics.items()) {
        buckets[classify_diagnostic(diagnostic)].push_back(diagnostic);
    }
    append_structural_checks(package, buckets);
    append_semantic_checks(package, buckets);
    if (value != nullptr) {
        for (const Diagnostic& diagnostic : value->document.diagnostics) {
            buckets[classify_diagnostic(diagnostic)].push_back(diagnostic);
        }
    }
    append_compatibility_checks(package, buckets);

    std::size_t total = 0U;
    for (const std::vector<Diagnostic>& bucket : buckets) {
        total += bucket.size();
    }
    report.entries.reserve(total);
    for (std::uint32_t layer = 0U; layer < GLayerCount; ++layer) {
        const std::vector<Diagnostic>& bucket = buckets[layer];
        for (const Diagnostic& diagnostic : bucket) {
            ReportEntry entry;
            entry.layer = layer;
            entry.diagnostic = diagnostic;
            report.entries.push_back(std::move(entry));
        }
    }
}

lu_severity to_lu_severity(Severity severity) noexcept {
    switch (severity) {
    case Severity::info:
        return LU_SEVERITY_INFO;
    case Severity::warning:
        return LU_SEVERITY_WARNING;
    case Severity::error:
        return LU_SEVERITY_ERROR;
    }
    return LU_SEVERITY_ERROR;
}

} // namespace

lu_status lu_package_validate_layers(const lu_package* package,
                                     lu_validation_report** out_report, lu_error* error) {
    return lu_package_validate_layers_with_value(package, nullptr, out_report, error);
}

lu_status lu_package_validate_layers_with_value(const lu_package* package,
                                                const lu_property_value* value,
                                                lu_validation_report** out_report,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and validation report output are required", GSection);
            }
            std::unique_ptr<lu_validation_report> report = std::make_unique<lu_validation_report>();
            build_report(package->package, value, *report);
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected layered validation failure");
}

std::uint32_t lu_validation_report_count(const lu_validation_report* report) {
    return report == nullptr ? 0U : static_cast<std::uint32_t>(report->entries.size());
}

lu_status lu_validation_report_layer_info(const lu_validation_report* report, std::uint32_t layer,
                                          lu_validation_layer_info* out_info, lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected validation layer info failure", [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr || layer >= GLayerCount) {
                return libuasset::c_api_detail::make_error_status(
                    error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Validation report, valid layer and output info are required", GSection);
            }
            std::uint32_t finding_count = 0U;
            bool has_warning = false;
            bool has_error = false;
            for (const ReportEntry& entry : report->entries) {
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
            lu_validation_layer_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.layer = layer;
            info.outcome = has_error ? LU_VALIDATION_OUTCOME_ERROR
                                     : (has_warning ? LU_VALIDATION_OUTCOME_WARNING
                                                    : LU_VALIDATION_OUTCOME_PASS);
            info.finding_count = finding_count;
            *out_info = info;
            return LU_OK;
        });
}

lu_status lu_validation_report_get(const lu_validation_report* report, std::uint32_t index,
                                   lu_validation_finding_info* out_info, lu_string* out_message,
                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr || out_message == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Validation report, finding info and message are required",
                                    GSection);
            }
            if (index >= report->entries.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Validation finding index is out of range", GSection);
            }
            const ReportEntry& entry = report->entries[index];
            const Diagnostic& diagnostic = entry.diagnostic;
            lu_validation_finding_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.layer = entry.layer;
            info.severity = to_lu_severity(diagnostic.severity);
            info.has_offset = diagnostic.has_offset ? 1U : 0U;
            info.no_output = diagnostic.no_output ? 1U : 0U;
            info.offset = diagnostic.has_offset ? diagnostic.offset : 0U;
            const std::string_view category = libuasset::error_category_name(diagnostic.category);
            copy_c_string(info.category, sizeof(info.category), category);
            copy_c_string(info.section, sizeof(info.section), diagnostic.section);
            copy_c_string(info.path, sizeof(info.path), diagnostic.path);
            copy_c_string(info.limit, sizeof(info.limit), diagnostic.limit);
            lu_string message{};
            const lu_status status = make_lu_string(diagnostic.message, &message, error);
            if (status != LU_OK) {
                return status;
            }
            *out_info = info;
            *out_message = message;
            return LU_OK;
        },
        GSection, "Unexpected validation finding access failure");
}

void lu_validation_report_release(lu_validation_report* report) { delete report; }
