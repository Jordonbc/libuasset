#include <libuasset/libuasset_validation_report.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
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
#include "saved_hash.h"
#include "semantic_consistency_validation.h"
#include "soft_dependency_validation.h"
#include "versioning.h"

struct ReportEntry {
    std::uint32_t layer = 0U;
    libuasset::Diagnostic diagnostic;
};

struct lu_validation_report {
    std::vector<ReportEntry> entries;
    lu_validation_saved_hash_info saved_hash{};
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
using libuasset::ValidationMode;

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

std::uint32_t classify_diagnostic(const Diagnostic& diagnostic) noexcept {
    if (is_compatibility_category(diagnostic.category) || diagnostic.section == "custom-versions") {
        return GCompatibilityLayer;
    }
    if (libuasset::is_semantic_validation_section(diagnostic.section)) {
        return GSemanticLayer;
    }
    return GStructuralLayer;
}

/**
 * Appends one diagnostic after applying the semantic validation policy.
 *
 * Semantic warning findings are escalated to errors in strict mode and dropped
 * in suppress-warnings mode. Structural and compatibility diagnostics keep
 * their severity and presence unchanged.
 */
void append_diagnostic(BucketArray& buckets, const Diagnostic& diagnostic, ValidationMode mode) {
    const std::optional<Diagnostic> adjusted =
        libuasset::apply_semantic_validation_policy(diagnostic, mode);
    if (!adjusted.has_value()) {
        return;
    }
    buckets[classify_diagnostic(*adjusted)].push_back(*adjusted);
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

struct ReportOptions {
    bool verify_saved_hash = false;
    ValidationMode validation_mode = ValidationMode::lenient;
};

bool parse_report_options(const lu_validation_report_options* options, ReportOptions& out,
                          std::string& error_message) {
    if (options == nullptr) {
        out.validation_mode = ValidationMode::lenient;
        return true;
    }
    if (options->struct_size != 0U && options->struct_size < sizeof(lu_validation_report_options)) {
        error_message = "lu_validation_report_options.struct_size is too small";
        return false;
    }
    if (options->reserved[0] != 0U || options->reserved[1] != 0U || options->reserved[2] != 0U) {
        error_message = "lu_validation_report_options reserved padding must be zero";
        return false;
    }
    out.verify_saved_hash = options->verify_saved_hash != 0U;
    out.validation_mode = ValidationMode::lenient;
    if (!libuasset::c_api_detail::parse_validation_mode_value(options->validation_mode,
                                                              out.validation_mode)) {
        error_message =
            "lu_validation_report_options.validation_mode is not a valid lu_validation_mode";
        return false;
    }
    if (options->reserved2[0] != 0U || options->reserved2[1] != 0U || options->reserved2[2] != 0U) {
        error_message = "lu_validation_report_options reserved padding must be zero";
        return false;
    }
    return true;
}

void add_error(BucketArray& buckets, std::uint32_t layer, const Error& error) {
    buckets[layer].push_back(diagnostic_from_error(error));
}

lu_validation_saved_hash_info append_saved_hash_check(const Package& package, bool verify,
                                                      BucketArray& buckets) {
    lu_validation_saved_hash_info info{};
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    const PackageSummary& summary = package.summary;
    if (!summary.has_saved_hash) {
        info.state = static_cast<std::uint32_t>(LU_SAVED_HASH_ABSENT);
        return info;
    }
    info.field_offset = summary.saved_hash_offset;
    std::memcpy(info.stored_hash, summary.saved_hash.data(), sizeof(info.stored_hash));
    const std::span<const std::uint8_t> bytes =
        package.loaded_from_source ? std::span<const std::uint8_t>(package.original_bytes.data(),
                                                                   package.original_bytes.size())
                                   : std::span<const std::uint8_t>();
    const libuasset::SavedHashCoverage coverage =
        libuasset::compute_saved_hash_coverage(summary, static_cast<std::uint64_t>(bytes.size()));
    if (coverage.valid) {
        info.coverage_offset = 0U;
        info.coverage_size = coverage.coverage_end;
    }
    if (!verify) {
        info.state = static_cast<std::uint32_t>(LU_SAVED_HASH_UNVERIFIED);
        return info;
    }
    if (!package.loaded_from_source || package.modified) {
        info.state = static_cast<std::uint32_t>(LU_SAVED_HASH_UNSUPPORTED);
        return info;
    }
    const libuasset::SavedHashCheck check = libuasset::check_saved_hash(summary, bytes);
    if (check.status == libuasset::SavedHashCheckStatus::verified) {
        info.state = static_cast<std::uint32_t>(LU_SAVED_HASH_VERIFIED);
        std::memcpy(info.computed_hash, check.computed.data(), sizeof(info.computed_hash));
        return info;
    }
    if (check.status == libuasset::SavedHashCheckStatus::mismatch) {
        info.state = static_cast<std::uint32_t>(LU_SAVED_HASH_MISMATCH);
        std::memcpy(info.computed_hash, check.computed.data(), sizeof(info.computed_hash));
        Error error = libuasset::make_error(
            ErrorCategory::hash_mismatch,
            "SavedHash mismatch: recomputed Blake3 digest does not match stored value",
            "saved-hash", summary.saved_hash_offset);
        error.path = "summary.SavedHash";
        error.limit = "blake3-20-match";
        add_error(buckets, GStructuralLayer, error);
        return info;
    }
    info.state = static_cast<std::uint32_t>(LU_SAVED_HASH_INVALID);
    info.coverage_size = 0U;
    Error error =
        libuasset::make_error(ErrorCategory::malformed_structure,
                              "SavedHash coverage range or hash field is outside package bounds",
                              "saved-hash", summary.saved_hash_offset);
    error.path = "summary.SavedHash";
    error.limit = "coverage=[0,PayloadTocOffset)|[0,fileSize)";
    add_error(buckets, GStructuralLayer, error);
    return info;
}

void append_structural_checks(const Package& package, BucketArray& buckets) {
    if (!package.loaded_from_source) {
        return;
    }
    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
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

void append_semantic_checks(const Package& package, BucketArray& buckets, ValidationMode mode) {
    libuasset::Diagnostics consistency;
    libuasset::validate_editor_metadata_consistency(package, consistency);
    for (const Diagnostic& diagnostic : consistency.items()) {
        append_diagnostic(buckets, diagnostic, mode);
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
        append_diagnostic(buckets, diagnostic, mode);
    }
}

void append_compatibility_checks(const Package& package, BucketArray& buckets,
                                 ValidationMode mode) {
    const PackageSummary& summary = package.summary;
    const PackageFileVersion& versions = summary.versions;

    const auto add_compatibility_error = [&buckets](ErrorCategory category, std::string message,
                                                    std::string path, std::string limit) {
        Error error =
            libuasset::make_error(category, std::move(message), "validation.compatibility");
        error.path = std::move(path);
        error.limit = std::move(limit);
        add_error(buckets, GCompatibilityLayer, error);
    };

    if (versions.legacy_file_version >= 0 ||
        versions.legacy_file_version < libuasset::kOldestSupportedLegacyFileVersion) {
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "LegacyFileVersion " +
                                    std::to_string(versions.legacy_file_version) +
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
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "FileVersionUE4 " + std::to_string(versions.ue4) +
                                    " is outside supported range " +
                                    std::to_string(libuasset::ue4_version::kOldestLoadable) + ".." +
                                    std::to_string(libuasset::kMaxSupportedUE4Version),
                                "summary.FileVersionUE4", "214..522");
    }
    if ((versions.ue5 != 0 && versions.ue5 < libuasset::kFirstUE5Version) ||
        versions.ue5 > libuasset::kMaxSupportedUE5Version) {
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "FileVersionUE5 " + std::to_string(versions.ue5) +
                                    " is outside supported range 0/1000..1018",
                                "summary.FileVersionUE5", "range=0/1000..1018");
    }
    if (versions.licensee > libuasset::kMaxSupportedLicenseeVersion) {
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "FileVersionLicenseeUE " + std::to_string(versions.licensee) +
                                    " is newer than supported stock version " +
                                    std::to_string(libuasset::kMaxSupportedLicenseeVersion),
                                "summary.FileVersionLicenseeUE", "maximum=0");
    }

    const std::uint32_t forbidden =
        summary.package_flags & libuasset::package_flags::kForbiddenMask;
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
        add_compatibility_error(ErrorCategory::unsupported_cooked,
                                "DataResourceOffset is positive (" +
                                    std::to_string(summary.data_resource_offset) +
                                    "), indicating a cooked-only data resource table",
                                "summary.DataResourceOffset", "absent-sentinel=-1|0");
    } else if (mode == ValidationMode::strict && summary.data_resource_offset == 0) {
        const Status strict_status = libuasset::validate_strict_data_resource_offset(summary);
        if (!strict_status) {
            add_error(buckets, GCompatibilityLayer, strict_status.error());
        }
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        add_compatibility_error(ErrorCategory::unsupported_operation,
                                "Non-empty Verse cell import/export tables are unsupported",
                                "summary.CellExportCount", "required=0");
    }

    libuasset::Diagnostics custom_diagnostics;
    const Status custom_status =
        libuasset::validate_custom_version_container(summary.custom_versions, custom_diagnostics);
    for (const Diagnostic& diagnostic : custom_diagnostics.items()) {
        buckets[GCompatibilityLayer].push_back(diagnostic);
    }
    if (!custom_status) {
        add_error(buckets, GCompatibilityLayer, custom_status.error());
    }
}

void build_report(const Package& package, const lu_property_value* value, bool verify_saved_hash,
                  ValidationMode mode, lu_validation_report& report) {
    BucketArray buckets;
    for (const Diagnostic& diagnostic : package.diagnostics.items()) {
        append_diagnostic(buckets, diagnostic, mode);
    }
    for (const Diagnostic& diagnostic : package.suppressed_diagnostics.items()) {
        append_diagnostic(buckets, diagnostic, mode);
    }
    append_structural_checks(package, buckets);
    report.saved_hash = append_saved_hash_check(package, verify_saved_hash, buckets);
    append_semantic_checks(package, buckets, mode);
    if (value != nullptr) {
        for (const Diagnostic& diagnostic : value->document.diagnostics) {
            append_diagnostic(buckets, diagnostic, mode);
        }
    }
    append_compatibility_checks(package, buckets, mode);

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

void lu_validation_report_options_init(lu_validation_report_options* options) {
    if (options == nullptr) {
        return;
    }
    std::memset(options, 0, sizeof(*options));
    options->struct_size = static_cast<std::uint32_t>(sizeof(lu_validation_report_options));
}

lu_status lu_package_validate_layers(const lu_package* package, lu_validation_report** out_report,
                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return lu_package_validate_layers_with_options(package, nullptr, nullptr, out_report,
                                                           error);
        },
        GSection, "Unexpected layered validation failure");
}

lu_status lu_package_validate_layers_with_value(const lu_package* package,
                                                const lu_property_value* value,
                                                lu_validation_report** out_report,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return lu_package_validate_layers_with_options(package, value, nullptr, out_report,
                                                           error);
        },
        GSection, "Unexpected layered validation failure");
}

lu_status lu_package_validate_layers_with_options(const lu_package* package,
                                                  const lu_property_value* value,
                                                  const lu_validation_report_options* options,
                                                  lu_validation_report** out_report,
                                                  lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and validation report output are required", GSection);
            }
            ReportOptions parsed;
            std::string option_error;
            if (!parse_report_options(options, parsed, option_error)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, option_error.c_str(),
                                    GSection);
            }
            std::unique_ptr<lu_validation_report> report = std::make_unique<lu_validation_report>();
            build_report(package->package, value, parsed.verify_saved_hash, parsed.validation_mode,
                         *report);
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

lu_status lu_validation_report_saved_hash_info(const lu_validation_report* report,
                                               lu_validation_saved_hash_info* out_info,
                                               lu_error* error) {
    return libuasset::c_api_detail::guard_c_api_operation(
        error, GSection, "Unexpected validation saved hash info failure", [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr) {
                return libuasset::c_api_detail::make_error_status(
                    error, LU_ERROR_INVALID_ARGUMENT, ErrorCategory::invalid_argument,
                    "Validation report and saved hash info output are required", GSection);
            }
            *out_info = report->saved_hash;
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

void lu_validation_report_release(lu_validation_report* report) {
    delete report;
}
