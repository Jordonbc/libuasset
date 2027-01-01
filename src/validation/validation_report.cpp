// SPDX-License-Identifier: MPL-2.0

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
#include "package/package_script_span.h"
#include "package/package_summary.h"
#include "package/package_util.h"
#include "package/package_validation.h"
#include "package/package_writer.h"
#include "validation/editor_metadata_consistency.h"
#include "validation/semantic_validation_policy.h"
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

/**
 * Records a validator failure through the same layer and policy rules as
 * recorded package diagnostics.
 */
void append_reported_error(BucketArray& buckets, const Error& error, ValidationMode mode) {
    append_diagnostic(buckets, diagnostic_from_error(error), mode);
}

void append_structural_error(BucketArray& buckets, const char* message, const char* section,
                             ValidationMode mode) {
    append_reported_error(buckets, make_error(ErrorCategory::malformed_structure, message, section),
                          mode);
}

/**
 * Validates source header/offset-table geometry and export ranges together
 * while original source export extents are installed in the working copy.
 *
 * Replacement and appended exports have pending writer-computed offsets, so
 * their in-memory SerialOffset/SerialSize fields are not source extents.
 * Original extents are reconstructed from original_export_offsets and
 * original_export_sizes and checked against the immutable original_bytes
 * buffer. Header section and offset-row validation observes the same original
 * export extents. Effective export entries are restored afterwards so
 * subsequent semantic checks still inspect in-memory payload metadata.
 *
 * @param working Working copy of the loaded package.
 * @return First source header/offset-table/export-range failure, or empty.
 */
Status validate_original_source_layout(Package& working) {
    const std::vector<std::int64_t>& offsets = working.original_export_offsets;
    const std::vector<std::int64_t>& sizes = working.original_export_sizes;
    const std::size_t original_count = offsets.size();
    if (original_count != sizes.size() || original_count > working.exports.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Original export extent metadata does not match the "
                                          "loaded export table",
                                          "export-table"));
    }
    std::vector<ExportEntry> effective_exports = working.exports.take_entries();
    const auto restore_effective_exports = [&working, &effective_exports]() {
        working.exports.replace_entries(std::move(effective_exports));
    };
    working.exports.resize(original_count);
    for (std::size_t index = 0U; index < original_count; ++index) {
        ExportEntry& entry = working.exports[index];
        entry.serial_offset = offsets[index];
        entry.serial_size = sizes[index];
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = 0;
    }
    const Status header_status = validate_header_section_ranges(working);
    if (!header_status) {
        restore_effective_exports();
        return header_status;
    }
    const Status export_status =
        validate_export_ranges(working, static_cast<std::uint64_t>(working.original_bytes.size()));
    restore_effective_exports();
    return export_status;
}

/** Checks effective in-memory payload availability and script spans. */
Status validate_effective_payloads(const Package& package) {
    const bool stores_offsets =
        package.summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    const std::size_t original_count = package.original_export_offsets.size();
    for (std::size_t index = 0U; index < package.exports.size(); ++index) {
        const ExportEntry& entry = package.exports[index];
        const std::string path = "export[" + std::to_string(index) + "]";
        std::span<const std::uint8_t> payload;
        if (!package.get_export_payload(static_cast<std::uint32_t>(index), payload)) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              path + " has no effective payload bytes",
                                              "export-table"));
        }
        if (entry.serial_size < 0 ||
            static_cast<std::uint64_t>(entry.serial_size) != payload.size()) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                path + " SerialSize does not match the effective payload size", "export-table"));
        }
        if (const char* problem =
                export_script_span_error(stores_offsets, entry.script_serialization_start_offset,
                                         entry.script_serialization_end_offset, payload.size())) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              path + ": " + std::string(problem), "export-table"));
        }
        if (index < original_count && index < package.export_payload_overrides.size() &&
            package.export_payload_overrides[index].has_value() &&
            entry.serial_offset != package.original_export_offsets[index]) {
            return std::unexpected(make_error(
                ErrorCategory::malformed_structure,
                path + " replacement payload changed SerialOffset in memory", "export-table"));
        }
    }
    return {};
}

/**
 * Validates effective in-memory state for programmatic and modified loaded
 * packages without serializing or mutating the caller's package.
 *
 * Loaded packages validate original source extents against original_bytes and
 * separately validate effective payload availability, script spans and
 * object/dependency semantics. Pending extent relocation is left to the
 * writer and is never treated as a read-side defect.
 */
void append_effective_checks(const Package& package, BucketArray& buckets, ValidationMode mode) {
    const bool loaded_modified = package.loaded_from_source && package.modified;
    if (!package.programmatic && !loaded_modified) {
        return;
    }
    Package working = package;
    working.diagnostics.clear();
    working.suppressed_diagnostics.clear();

    const Status graph_status = validate_object_graph(working);
    if (!graph_status) {
        append_reported_error(buckets, graph_status.error(), mode);
    }
    if (package.programmatic) {
        if (graph_status) {
            const Status programmatic_status = validate_programmatic_package(working);
            if (!programmatic_status) {
                append_reported_error(buckets, programmatic_status.error(), mode);
            }
        }
    } else {
        const Status source_status = validate_original_source_layout(working);
        if (!source_status) {
            append_reported_error(buckets, source_status.error(), mode);
        }
        const Status preload_status = validate_preload_dependencies(working);
        if (!preload_status) {
            append_reported_error(buckets, preload_status.error(), mode);
        }
        if (package.depends_map.present &&
            package.depends_map.export_dependencies.size() != package.exports.size()) {
            append_structural_error(buckets,
                                    "DependsMap entry count does not match the effective "
                                    "ExportCount",
                                    "depends-map", mode);
        }
    }
    const Status payload_status = validate_effective_payloads(package);
    if (!payload_status) {
        append_reported_error(buckets, payload_status.error(), mode);
    }

    const Status semantic_status =
        validate_semantic_property_constraints(working, package.limits, ValidationMode::lenient);
    if (!semantic_status) {
        append_reported_error(buckets, semantic_status.error(), mode);
    }
    for (const Diagnostic& diagnostic : working.diagnostics.items()) {
        append_diagnostic(buckets, diagnostic, mode);
    }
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

/**
 * Reports null or out-of-range DependsMap indices as structural errors in
 * strict validation policy. Lenient policy keeps the load-time warning.
 */
void append_strict_depends_map_checks(const Package& package, BucketArray& buckets,
                                      ValidationMode mode) {
    if (mode != ValidationMode::strict || !package.depends_map.present) {
        return;
    }
    const std::int32_t export_count = static_cast<std::int32_t>(package.exports.size());
    const std::int32_t import_count = static_cast<std::int32_t>(package.imports.size());
    for (const std::vector<std::int32_t>& row : package.depends_map.export_dependencies) {
        for (std::int32_t dependency : row) {
            if (dependency == 0) {
                add_error(buckets, GStructuralLayer,
                          make_error(ErrorCategory::malformed_structure,
                                     "DependsMap contains a null package index", "depends-map"));
                return;
            }
            const Status valid = validate_package_index(dependency, export_count, import_count,
                                                        "depends-map entry", 0U);
            if (!valid) {
                add_error(buckets, GStructuralLayer, valid.error());
                return;
            }
        }
    }
}

void append_structural_checks(const Package& package, BucketArray& buckets, ValidationMode mode) {
    if (!package.loaded_from_source || package.modified) {
        return;
    }
    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    PackageSummary source_summary = package.summary;
    BinaryReader summary_reader(std::span<const std::uint8_t>(package.original_bytes.data(),
                                                              package.original_bytes.size()));
    const ValueResult<PackageSummary> parsed_summary =
        read_package_summary(summary_reader, ParseLimits{}, SummaryReadOptions{false, {}});
    if (parsed_summary) {
        source_summary = *parsed_summary;
    }
    Diagnostics summary_diagnostics;
    const Status summary_status =
        validate_package_summary(source_summary, file_size, ParseLimits{}, summary_diagnostics);
    if (!summary_status) {
        const bool reported_by_compatibility =
            summary_status.error().path == "summary.DataResourceOffset" &&
            summary_status.error().category == ErrorCategory::unsupported_cooked;
        if (!reported_by_compatibility) {
            const std::uint32_t layer = is_compatibility_category(summary_status.error().category)
                                            ? GCompatibilityLayer
                                            : GStructuralLayer;
            add_error(buckets, layer, summary_status.error());
        }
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
    Package graph_package = package;
    graph_package.diagnostics.clear();
    graph_package.suppressed_diagnostics.clear();
    const Status graph_status = validate_object_graph(graph_package);
    if (!graph_status) {
        append_reported_error(buckets, graph_status.error(), mode);
    }
    for (const Diagnostic& diagnostic : graph_package.diagnostics.items()) {
        append_diagnostic(buckets, diagnostic, mode);
    }
}

void append_semantic_checks(const Package& package, BucketArray& buckets,
                            const ValidationReportOptions& options) {
    Diagnostics consistency;
    validate_editor_metadata_consistency(package, consistency);
    for (const Diagnostic& diagnostic : consistency.items()) {
        append_diagnostic(buckets, diagnostic, options.validation_mode);
    }

    const ValueResult<std::vector<SoftDependencyFinding>> findings =
        collect_soft_dependency_findings(package);
    if (!findings) {
        add_error(buckets, GSemanticLayer, findings.error());
        return;
    }
    const bool suppress_unresolved_external_targets =
        options.validation_mode == ValidationMode::strict &&
        options.suppress_unresolved_external_soft_dependencies;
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
        if (finding.kind == SoftDependencyFindingKind::unresolved_target &&
            suppress_unresolved_external_targets) {
            buckets[GSemanticLayer].push_back(diagnostic);
            continue;
        }
        append_diagnostic(buckets, diagnostic, options.validation_mode);
    }
}

void append_compatibility_checks(const Package& package, BucketArray& buckets) {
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
    if (summary.data_resource_offset >= 0) {
        const Status offset_status = validate_strict_data_resource_offset(summary);
        if (!offset_status) {
            add_error(buckets, GCompatibilityLayer, offset_status.error());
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
    append_strict_depends_map_checks(package, buckets, options.validation_mode);
    append_structural_checks(package, buckets, options.validation_mode);
    append_effective_checks(package, buckets, options.validation_mode);
    ValidationReport report;
    report.saved_hash = append_saved_hash_check(package, options.verify_saved_hash, buckets);
    append_semantic_checks(package, buckets, options);
    for (const Diagnostic& diagnostic : value_diagnostics) {
        append_diagnostic(buckets, diagnostic, options.validation_mode);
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
            ValidationReportEntry entry;
            entry.layer = layer;
            entry.diagnostic = diagnostic;
            report.entries.push_back(std::move(entry));
        }
    }
    return report;
}

} // namespace libuasset
