#include "validation/validation_report.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/versioning.h"
#include "format/saved_hash.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_util.h"
#include "package/package_validation.h"
#include "validation/semantic_consistency_validation.h"
#include "validation/soft_dependency_validation.h"

namespace libuasset {

namespace {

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

std::uint32_t classify_diagnostic(const Diagnostic& diagnostic) noexcept {
    if (is_compatibility_category(diagnostic.category) || diagnostic.section == "custom-versions") {
        return GCompatibilityLayer;
    }
    if (is_semantic_validation_section(diagnostic.section)) {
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
    const std::optional<Diagnostic> adjusted = apply_semantic_validation_policy(diagnostic, mode);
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

void add_error(BucketArray& buckets, std::uint32_t layer, const Error& error) {
    buckets[layer].push_back(diagnostic_from_error(error));
}

ValidationReportSavedHash append_saved_hash_check(const Package& package, bool verify,
                                                  BucketArray& buckets) {
    ValidationReportSavedHash info;
    const PackageSummary& summary = package.summary;
    if (!summary.has_saved_hash) {
        info.state = SavedHashReportState::absent;
        return info;
    }
    info.field_offset = summary.saved_hash_offset;
    std::memcpy(info.stored_hash.data(), summary.saved_hash.data(), info.stored_hash.size());
    const std::span<const std::uint8_t> bytes =
        package.loaded_from_source ? std::span<const std::uint8_t>(package.original_bytes.data(),
                                                                   package.original_bytes.size())
                                   : std::span<const std::uint8_t>();
    const SavedHashCoverage coverage =
        compute_saved_hash_coverage(summary, static_cast<std::uint64_t>(bytes.size()));
    if (coverage.valid) {
        info.coverage_offset = 0U;
        info.coverage_size = coverage.coverage_end;
    }
    if (!verify) {
        info.state = SavedHashReportState::unverified;
        return info;
    }
    if (!package.loaded_from_source || package.modified) {
        info.state = SavedHashReportState::unsupported;
        return info;
    }
    const SavedHashCheck check = check_saved_hash(summary, bytes);
    if (check.status == SavedHashCheckStatus::verified) {
        info.state = SavedHashReportState::verified;
        std::memcpy(info.computed_hash.data(), check.computed.data(), info.computed_hash.size());
        return info;
    }
    if (check.status == SavedHashCheckStatus::mismatch) {
        info.state = SavedHashReportState::mismatch;
        std::memcpy(info.computed_hash.data(), check.computed.data(), info.computed_hash.size());
        Error error = make_error(ErrorCategory::hash_mismatch,
                                 "SavedHash mismatch: recomputed Blake3 digest does not match "
                                 "stored value",
                                 "saved-hash", summary.saved_hash_offset);
        error.path = "summary.SavedHash";
        error.limit = "blake3-20-match";
        add_error(buckets, GStructuralLayer, error);
        return info;
    }
    info.state = SavedHashReportState::invalid;
    info.coverage_size = 0U;
    Error error = make_error(ErrorCategory::malformed_structure,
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
    Diagnostics summary_diagnostics;
    const Status summary_status =
        validate_package_summary(package.summary, file_size, ParseLimits{}, summary_diagnostics);
    if (!summary_status) {
        const std::uint32_t layer = is_compatibility_category(summary_status.error().category)
                                        ? GCompatibilityLayer
                                        : GStructuralLayer;
        add_error(buckets, layer, summary_status.error());
    }
    for (const Diagnostic& diagnostic : summary_diagnostics.items()) {
        buckets[classify_diagnostic(diagnostic)].push_back(diagnostic);
    }

    const Status header_status = validate_header_section_ranges(package);
    if (!header_status) {
        add_error(buckets, GStructuralLayer, header_status.error());
    }
    const Status preload_status = validate_preload_dependencies(package);
    if (!preload_status) {
        add_error(buckets, GStructuralLayer, preload_status.error());
    }
    const Status export_status = validate_export_ranges(package, file_size);
    if (!export_status) {
        add_error(buckets, GStructuralLayer, export_status.error());
    }
}

void append_semantic_checks(const Package& package, BucketArray& buckets, ValidationMode mode) {
    Diagnostics consistency;
    validate_editor_metadata_consistency(package, consistency);
    for (const Diagnostic& diagnostic : consistency.items()) {
        append_diagnostic(buckets, diagnostic, mode);
    }

    const ValueResult<std::vector<SoftDependencyFinding>> findings =
        collect_soft_dependency_findings(package);
    if (!findings) {
        add_error(buckets, GSemanticLayer, findings.error());
        return;
    }
    for (const SoftDependencyFinding& finding : *findings) {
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
        Error error = make_error(category, std::move(message), "validation.compatibility");
        error.path = std::move(path);
        error.limit = std::move(limit);
        add_error(buckets, GCompatibilityLayer, error);
    };

    if (versions.legacy_file_version >= 0 ||
        versions.legacy_file_version < kOldestSupportedLegacyFileVersion) {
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
    if (versions.ue4 < ue4_version::kOldestLoadable || versions.ue4 > kMaxSupportedUE4Version) {
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "FileVersionUE4 " + std::to_string(versions.ue4) +
                                    " is outside supported range " +
                                    std::to_string(ue4_version::kOldestLoadable) + ".." +
                                    std::to_string(kMaxSupportedUE4Version),
                                "summary.FileVersionUE4", "214..522");
    }
    if ((versions.ue5 != 0 && versions.ue5 < kFirstUE5Version) ||
        versions.ue5 > kMaxSupportedUE5Version) {
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "FileVersionUE5 " + std::to_string(versions.ue5) +
                                    " is outside supported range 0/1000..1018",
                                "summary.FileVersionUE5", "range=0/1000..1018");
    }
    if (versions.licensee > kMaxSupportedLicenseeVersion) {
        add_compatibility_error(ErrorCategory::unsupported_version,
                                "FileVersionLicenseeUE " + std::to_string(versions.licensee) +
                                    " is newer than supported stock version " +
                                    std::to_string(kMaxSupportedLicenseeVersion),
                                "summary.FileVersionLicenseeUE", "maximum=0");
    }

    const std::uint32_t forbidden = summary.package_flags & package_flags::kForbiddenMask;
    if (forbidden != 0U) {
        const std::string flag_names = describe_unsupported_package_flags(forbidden);
        if ((forbidden & package_flags::kUnversionedProperties) != 0U) {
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
        const Status strict_status = validate_strict_data_resource_offset(summary);
        if (!strict_status) {
            add_error(buckets, GCompatibilityLayer, strict_status.error());
        }
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        add_compatibility_error(ErrorCategory::unsupported_operation,
                                "Non-empty Verse cell import/export tables are unsupported",
                                "summary.CellExportCount", "required=0");
    }

    Diagnostics custom_diagnostics;
    const Status custom_status =
        validate_custom_version_container(summary.custom_versions, custom_diagnostics);
    for (const Diagnostic& diagnostic : custom_diagnostics.items()) {
        buckets[GCompatibilityLayer].push_back(diagnostic);
    }
    if (!custom_status) {
        add_error(buckets, GCompatibilityLayer, custom_status.error());
    }
}

} // namespace

ValidationReport build_validation_report(const Package& package,
                                         std::span<const Diagnostic> value_diagnostics,
                                         const ValidationReportOptions& options) {
    BucketArray buckets;
    for (const Diagnostic& diagnostic : package.diagnostics.items()) {
        append_diagnostic(buckets, diagnostic, options.validation_mode);
    }
    for (const Diagnostic& diagnostic : package.suppressed_diagnostics.items()) {
        append_diagnostic(buckets, diagnostic, options.validation_mode);
    }
    append_structural_checks(package, buckets);
    ValidationReport report;
    report.saved_hash = append_saved_hash_check(package, options.verify_saved_hash, buckets);
    append_semantic_checks(package, buckets, options.validation_mode);
    for (const Diagnostic& diagnostic : value_diagnostics) {
        append_diagnostic(buckets, diagnostic, options.validation_mode);
    }
    append_compatibility_checks(package, buckets, options.validation_mode);

    std::size_t total = 0U;
    for (const std::vector<Diagnostic>& bucket : buckets) {
        total += bucket.size();
    }
    report.entries.reserve(total);
    for (std::uint32_t layer = 0U; layer < GLayerCount; ++layer) {
        const std::vector<Diagnostic>& bucket = buckets[layer];
        for (const Diagnostic& diagnostic : bucket) {
            ValidationReportEntry entry;
            entry.layer = layer;
            entry.diagnostic = diagnostic;
            report.entries.push_back(std::move(entry));
        }
    }
    return report;
}

} // namespace libuasset
