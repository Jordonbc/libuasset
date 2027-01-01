// SPDX-License-Identifier: MPL-2.0

#include "package/package.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "format/package_format_constants.h"
#include "format/saved_hash.h"
#include "format/section_util.h"
#include "package/package_input_validation.h"
#include "package/package_script_span.h"
#include "package/package_util.h"
#include "package/package_validation.h"
#include "package/package_writer_displacement.h"
#include "property/tagged_reconstruction_proof.h"
#include "validation/editor_metadata_consistency.h"
#include "validation/semantic_validation_policy.h"

namespace libuasset {
constexpr std::size_t GMinimumPackageSize = 32;
constexpr std::uint64_t GPackageEndTagSize = 4;
namespace {
/** Formats an engine version for compatibility-gate diagnostics. */
std::string describe_engine_version(const EngineVersion& version) {
    std::string text = std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
                       std::to_string(version.patch) + " CL " + std::to_string(version.changelist);
    if (!version.branch.is_semantically_empty()) {
        text += " branch '" + version.branch.to_utf8() + "'";
    }
    return text;
}
/**
 * Returns the compatible engine version used by the load compatibility gate.
 *
 * Pre-336 packages store only a legacy changelist; the reader reconstructs
 * 4.0.0 with that changelist and treats it as the default compatible version
 * (Specifications/03-Package-Summary.md section 7).
 */
EngineVersion effective_compatible_engine_version(const PackageSummary& summary) {
    if (!summary.has_compatible_with_engine_version && summary.has_legacy_engine_changelist &&
        summary.engine_changelist != 0) {
        EngineVersion legacy{};
        legacy.major = 4U;
        legacy.changelist = static_cast<std::uint32_t>(summary.engine_changelist);
        return legacy;
    }
    return summary.compatible_with_engine_version;
}
/** Maximum number of exports accepted by an int32 table count. */
constexpr std::size_t GMaximumExportEntries =
    static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max());

/**
 * Grows a vector's capacity geometrically when it cannot fit needed elements.
 *
 * Existing elements are never copied; only reallocation (which moves existing
 * elements) happens on growth. Capacity is doubled to amortize repeated
 * appends and bounded by the int32 table limit.
 */
template <typename T> void reserve_for_append(std::vector<T>& values, std::size_t needed) {
    if (values.capacity() >= needed) {
        return;
    }
    const std::size_t doubled = values.capacity() > GMaximumExportEntries / 2U
                                    ? GMaximumExportEntries
                                    : values.capacity() * 2U;
    values.reserve(std::max(needed, doubled));
}

/** Grows an export table's capacity geometrically when it cannot fit needed. */
void reserve_exports_for_append(ExportTable& table, std::size_t needed) {
    if (table.capacity() >= needed) {
        return;
    }
    const std::size_t doubled = table.capacity() > GMaximumExportEntries / 2U
                                    ? GMaximumExportEntries
                                    : table.capacity() * 2U;
    table.reserve(std::max(needed, doubled));
}

} // namespace
bool Package::get_export_payload(std::uint32_t export_index,
                                 std::span<const std::uint8_t>& out) const noexcept {
    if (static_cast<std::size_t>(export_index) >= exports.size()) {
        return false;
    }
    if (export_index < export_payload_overrides.size() &&
        export_payload_overrides[export_index].has_value()) {
        const std::vector<std::uint8_t>& bytes = *export_payload_overrides[export_index];
        out = std::span<const std::uint8_t>(bytes.data(), bytes.size());
        return true;
    }
    const ExportEntry& entry = exports[export_index];
    if (!loaded_from_source || entry.serial_offset < 0 || entry.serial_size < 0) {
        out = {};
        return false;
    }
    const std::uint64_t offset = static_cast<std::uint64_t>(entry.serial_offset);
    const std::uint64_t size = static_cast<std::uint64_t>(entry.serial_size);
    if (offset > original_bytes.size() || size > original_bytes.size() - offset) {
        out = {};
        return false;
    }
    out = std::span<const std::uint8_t>(original_bytes.data() + offset,
                                        static_cast<std::size_t>(size));
    return true;
}

Status Package::set_export_payload(std::uint32_t export_index, std::span<const std::uint8_t> bytes,
                                   std::int64_t script_start, std::int64_t script_end) {
    if (export_index >= exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Export index " + std::to_string(export_index) + " is out of range"));
    }
    if (bytes.size() > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export payload is too large"));
    }
    const bool stores_offsets =
        summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    if (const char* problem =
            export_script_span_error(stores_offsets, script_start, script_end, bytes.size())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, problem, "export-table"));
    }

    // Complete validation and copy the new bytes before publishing metadata.
    std::vector<std::uint8_t> stored(bytes.begin(), bytes.end());
    if (export_payload_overrides.size() < exports.size()) {
        export_payload_overrides.resize(exports.size());
    }
    export_payload_overrides[export_index] = std::move(stored);
    ExportEntry& entry = exports[export_index];
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    entry.serial_size = static_cast<std::int64_t>(bytes.size());
    modified = true;
    raise_loaded_name_boundary_to_end(*this);
    return {};
}

Status Package::set_package_flags(std::uint32_t flags) {
    if ((flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_unversioned,
                       "Cannot set PKG_UnversionedProperties on a supported package"));
    }
    const std::uint32_t forbidden =
        flags & (package_flags::kCooked | package_flags::kFilterEditorOnly |
                 package_flags::kLoadUncooked | package_flags::kCookGenerated);
    if (forbidden != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_cooked,
                       "Cannot set cooked/filtered package flags on a supported package"));
    }
    summary.package_flags = flags;
    modified = true;
    return {};
}

Status Package::add_name(std::string_view utf8, std::uint32_t& out_index) {
    if (!programmatic && !loaded_from_source) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Name table append requires a loaded or programmatic "
                                          "package"));
    }
    ValueResult<FString> parsed = FString::from_utf8(utf8);
    if (!parsed) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Name is not valid UTF-8: " + parsed.error().message));
    }
    const std::string utf8_text = parsed->to_utf8();
    for (std::size_t index = 0; index < names.size(); ++index) {
        const NameEntry& entry = names[index];
        if (entry.name.to_utf8() == utf8_text && entry.name.is_wide() == parsed->is_wide()) {
            out_index = static_cast<std::uint32_t>(index);
            raise_loaded_name_boundary(*this, out_index);
            return {};
        }
    }
    if (names.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, "Name table is full"));
    }
    NameEntry entry;
    entry.name = std::move(*parsed);
    const std::uint32_t index = static_cast<std::uint32_t>(names.size());
    names.push_back(std::move(entry));
    summary.name_count = static_cast<std::int32_t>(names.size());
    raise_loaded_name_boundary(*this, index);
    if (loaded_from_source) {
        modified = true;
    }
    out_index = index;
    return {};
}

Status Package::add_import(const ImportEntry& entry, std::uint32_t& out_index) {
    const bool loading = loaded_from_source && !programmatic;
    if (!programmatic && !loading) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Adding import entries requires a loaded or programmatic package", "loaded-append"));
    }
    if (loading) {
        const Status layout = validate_loaded_append(*this, 1U, 0U);
        if (!layout) {
            return layout;
        }
    }
    const Status names_status = validate_import_entry_names(names, entry, limits);
    if (!names_status) {
        return names_status;
    }
    if (imports.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, "Import table is full"));
    }
    const std::uint32_t index = static_cast<std::uint32_t>(imports.size());
    imports.push_back(entry);
    summary.import_count = static_cast<std::int32_t>(imports.size());
    if (loading) {
        try {
            BitArray& bits = asset_registry.dependency.import_used_in_game;
            if (asset_registry.dependency.present &&
                bits.num_bits == static_cast<std::int32_t>(index)) {
                const std::uint32_t word = index / kBitArrayWordBits;
                if (bits.words.size() <= word) {
                    bits.words.resize(static_cast<std::size_t>(word) + 1U, 0U);
                }
                bits.words[word] |= 1U << (index & kBitArrayWordMask);
                bits.num_bits = summary.import_count;
            }
        } catch (...) {
            imports.pop_back();
            summary.import_count = static_cast<std::int32_t>(imports.size());
            throw;
        }
        modified = true;
    }
    out_index = index;
    return {};
}

Status Package::add_export(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                           std::uint32_t& out_index, LoadedExportAppendProof proof) {
    const bool loading = loaded_from_source && !programmatic;
    if (!programmatic && !loading) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_operation,
            "Adding export entries requires a loaded or programmatic package", "loaded-append"));
    }
    if (loading) {
        if (proof != LoadedExportAppendProof::canonical_offset_independent_uobject) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "Loaded export append requires an explicit canonical offset-independent "
                           "UObject proof contract",
                           "loaded-append"));
        }
        const Status layout = validate_loaded_append(*this, 0U, 1U);
        if (!layout) {
            return layout;
        }
    }
    // Only cooked event-driven loading authors an explicit template index.
    // Reject rather than writing one into an uncooked package or silently
    // losing it on an older version without the field.
    if (entry.template_index != 0) {
        return std::unexpected(make_error(
            ErrorCategory::invalid_argument,
            "TemplateIndex must be 0 for a newly authored uncooked export", "export-table"));
    }
    Status status = names.validate_reference(entry.object_name, limits);
    if (!status) {
        return status;
    }
    if (payload.size() > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export payload is too large"));
    }
    const bool stores_offsets =
        summary.versions.ue5_at_least(ue5_version::kScriptSerializationOffset);
    if (const char* problem =
            export_script_span_error(stores_offsets, entry.script_serialization_start_offset,
                                     entry.script_serialization_end_offset, payload.size())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, problem, "export-table"));
    }
    if (exports.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, "Export table is full"));
    }
    const std::uint32_t index = static_cast<std::uint32_t>(exports.size());
    ExportEntry stored = entry;
    stored.has_script_offsets = stores_offsets;
    stored.serial_size = static_cast<std::int64_t>(payload.size());
    stored.serial_offset = 0;
    if (loading) {
        const Status payload_proof = prove_offset_independent_uobject(*this, stored, payload);
        if (!payload_proof) {
            Error error = payload_proof.error();
            error.category = ErrorCategory::preservation;
            error.section = "loaded-append";
            error.no_output = true;
            return std::unexpected(std::move(error));
        }
    }

    // Stage the one new potentially-throwing allocation (the payload bytes)
    // and reserve growth for every container before committing any state, so
    // no existing payload override or dependency inner buffer is copied and a
    // failure leaves the package logically unchanged.
    std::vector<std::uint8_t> staged_payload(payload.begin(), payload.end());
    const std::size_t new_count = exports.size() + 1U;
    reserve_exports_for_append(exports, new_count);
    reserve_for_append(export_payload_overrides, new_count);
    reserve_for_append(depends_map.export_dependencies, new_count);
    if (loading) {
        reserve_for_append(loaded_export_append_proofs, new_count);
    }

    // Commit: every operation below is non-throwing after the reserve above.
    exports.push_back(std::move(stored));
    if (export_payload_overrides.size() < new_count) {
        export_payload_overrides.resize(new_count);
    }
    export_payload_overrides[index] = std::move(staged_payload);
    if (depends_map.export_dependencies.size() < new_count) {
        depends_map.export_dependencies.resize(new_count);
    }
    if (loading) {
        if (loaded_export_append_proofs.size() < new_count) {
            loaded_export_append_proofs.resize(new_count, LoadedExportAppendProof::none);
        }
        loaded_export_append_proofs[index] = proof;
    }
    summary.export_count = static_cast<std::int32_t>(exports.size());
    depends_map.present = true;
    if (loading) {
        modified = true;
        raise_loaded_name_boundary_to_end(*this);
    }
    out_index = index;
    return {};
}
std::uint64_t payload_region_end(std::uint64_t file_size, std::uint64_t end_tag_offset) noexcept {
    if (end_tag_offset != 0U && end_tag_offset < file_size) {
        return end_tag_offset;
    }
    return file_size;
}

namespace {
/**
 * Applies the loaded package semantic validation policy.
 *
 * Suppresses published semantic warnings before property constraint checks when
 * configured, then enforces strict semantic diagnostics or suppresses the
 * published warnings after validation.
 *
 * @param package Package receiving semantic diagnostics.
 * @param options Effective open options controlling validation mode and limits.
 * @return Status of the semantic validation policy, or the first violation.
 */
Status apply_loaded_semantic_policy(Package& package, const OpenOptions& options) {
    if (options.validation_mode == ValidationMode::suppress_warnings) {
        suppress_published_semantic_warnings(package);
    }
    const Status status =
        validate_semantic_property_constraints(package, options.limits, options.validation_mode);
    if (!status) {
        return status;
    }
    if (options.validation_mode == ValidationMode::strict) {
        if (package.depends_map.present) {
            for (const std::vector<std::int32_t>& row : package.depends_map.export_dependencies) {
                for (std::int32_t dependency : row) {
                    if (dependency == 0) {
                        return std::unexpected(
                            make_error(ErrorCategory::malformed_structure,
                                       "DependsMap contains a null package index", "depends-map"));
                    }
                }
            }
        }
        for (const Diagnostic& diagnostic : package.diagnostics.items()) {
            if (is_semantic_warning(diagnostic)) {
                return std::unexpected(error_from_semantic_diagnostic(diagnostic));
            }
        }
        Diagnostics consistency;
        validate_editor_metadata_consistency(package, consistency);
        for (const Diagnostic& diagnostic : consistency.items()) {
            if (is_semantic_warning(diagnostic)) {
                return std::unexpected(error_from_semantic_diagnostic(diagnostic));
            }
        }
    } else if (options.validation_mode == ValidationMode::suppress_warnings) {
        suppress_published_semantic_warnings(package);
    }
    return {};
}

/**
 * Finalizes loaded package state after semantic validation.
 *
 * @param package Loaded package to finalize.
 */
void finalize_loaded_state(Package& package) {
    package.loaded_name_count = package.names.size();
    package.export_payload_overrides.resize(package.exports.size());
}

/**
 * Verifies the loaded package SavedHash or reports an all-zero placeholder.
 *
 * @param package Loaded package whose SavedHash is checked or warned about.
 * @param options Effective open options controlling SavedHash verification.
 * @return Status of SavedHash verification.
 */
Status verify_loaded_saved_hash(Package& package, const OpenOptions& options) {
    if (options.verify_saved_hash && package.summary.has_saved_hash) {
        const SavedHashCheck hash_check = check_saved_hash(
            package.summary, std::span<const std::uint8_t>(package.original_bytes.data(),
                                                           package.original_bytes.size()));
        if (hash_check.status == SavedHashCheckStatus::invalid_range) {
            return std::unexpected(make_error(
                ErrorCategory::hash_mismatch,
                "SavedHash coverage range or hash field is outside package bounds", "saved-hash"));
        }
        if (hash_check.status == SavedHashCheckStatus::mismatch) {
            return std::unexpected(make_error(
                ErrorCategory::hash_mismatch,
                "SavedHash mismatch: recomputed Blake3 digest does not match stored value",
                "saved-hash", package.summary.saved_hash_offset));
        }
        package.saved_hash_verified = true;
    } else if (package.summary.has_saved_hash &&
               is_all_zero(std::span<const std::uint8_t>(package.summary.saved_hash.data(),
                                                         package.summary.saved_hash.size()))) {
        package.diagnostics.warning(
            ErrorCategory::hash_mismatch,
            "SavedHash is all zero (placeholder or uncomputed); use verify_saved_hash when a "
            "computed hash is required",
            "saved-hash", true, package.summary.saved_hash_offset);
    }
    return {};
}
} // namespace

std::uint64_t package_payload_region_end(const Package& package,
                                         std::uint64_t minimum_offset) noexcept {
    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    std::uint64_t end = payload_region_end(file_size, package.end_tag_offset);
    if (!package.offset_table.present) {
        return end;
    }
    const std::array<char, 4> bulk_fourcc = {'b', 'u', 'l', 'k'};
    for (const OffsetTableRange& range : package.offset_table.table_ranges) {
        if (range.offset >= minimum_offset && range.offset < end) {
            end = range.offset;
        }
    }
    for (const OffsetTableRow& row : package.offset_table.rows) {
        if (row.size == 0U || row.offset < minimum_offset || row.offset >= end ||
            row.fourcc == bulk_fourcc) {
            continue;
        }
        end = row.offset;
    }
    return end;
}

ValueResult<Package> load_package_from_storage(ByteStorage storage, const OpenOptions& options) {
    OpenOptions effective = options;
    if (storage.size() < GMinimumPackageSize) {
        return std::unexpected(add_source_context(
            make_error(ErrorCategory::malformed_structure,
                       "Package is shorter than the advisory 32-byte minimum", "summary", 0),
            effective.source_name));
    }
    Package package;
    package.limits = effective.limits;
    package.validation_mode = effective.validation_mode;
    package.loaded_from_source = true;
    package.original_bytes = std::move(storage);
    const Status early_custom_versions =
        validate_early_custom_versions(package.original_bytes, effective.limits);
    if (!early_custom_versions) {
        return std::unexpected(
            add_source_context(early_custom_versions.error(), effective.source_name));
    }
    BinaryReader reader(package.original_bytes);

    ValueResult<PackageSummary> summary_result = read_package_summary(
        reader, effective.limits, SummaryReadOptions{false, effective.source_name});
    if (!summary_result) {
        return std::unexpected(add_source_context(summary_result.error(), effective.source_name));
    }
    package.summary = std::move(*summary_result);
    package.byte_swapped = package.summary.byte_swapped;

    Status status =
        validate_custom_version_container(package.summary.custom_versions, package.diagnostics);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_package_summary(package.summary,
                                      static_cast<std::uint64_t>(package.original_bytes.size()),
                                      effective.limits, package.diagnostics);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    if (effective.validation_mode == ValidationMode::strict) {
        status = validate_strict_data_resource_offset(package.summary);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
    }
    if (effective.require_compatible_engine) {
        const EngineVersion compatible_version =
            effective_compatible_engine_version(package.summary);
        if (!engine_version_is_compatible(compatible_version, effective.target_engine)) {
            return std::unexpected(
                add_source_context(make_error(ErrorCategory::unsupported_version,
                                              "CompatibleWithEngineVersion " +
                                                  describe_engine_version(compatible_version) +
                                                  " is incompatible with target engine " +
                                                  describe_engine_version(effective.target_engine),
                                              "summary.CompatibleWithEngineVersion"),
                                   effective.source_name));
        }
    }
    package.summary_range = SectionRange{0, package.summary.summary_end_offset, true};

    const std::uint64_t file_size = static_cast<std::uint64_t>(package.original_bytes.size());
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const std::uint64_t header_limit =
        static_cast<std::uint64_t>(package.summary.total_header_size);

    if (package.summary.payload_toc_offset > 0) {
        const std::uint64_t trailer_offset =
            static_cast<std::uint64_t>(package.summary.payload_toc_offset);
        if (trailer_offset < GPackageEndTagSize || trailer_offset > file_size) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "PayloadTocOffset is outside file bounds", "trailer", trailer_offset),
                effective.source_name));
        }
        BinaryReader end_tag_reader;
        status = make_reader_at(reader, trailer_offset - GPackageEndTagSize, GPackageEndTagSize,
                                "end-tag", end_tag_reader);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        std::uint32_t end_tag = 0;
        status = end_tag_reader.read_u32(end_tag);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        if (end_tag != kPackageFileTag) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "Ordinary package end tag precedes trailer but has invalid value",
                           "end-tag", trailer_offset - GPackageEndTagSize),
                effective.source_name));
        }
        package.end_tag_offset = trailer_offset - GPackageEndTagSize;
        ValueResult<PackageTrailerInfo> trailer = PackageTrailerInfo{};
        PackageTrailerInfo info;
        status =
            info.read(reader, trailer_offset, file_size, effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.trailer = std::move(info);
        package.has_trailer = true;
    } else {
        if (file_size < GPackageEndTagSize) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure, "Package has no end tag", "end-tag"),
                effective.source_name));
        }
        package.end_tag_offset = file_size - GPackageEndTagSize;
        BinaryReader end_tag_reader;
        status = make_reader_at(reader, package.end_tag_offset, GPackageEndTagSize, "end-tag",
                                end_tag_reader);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        std::uint32_t end_tag = 0;
        status = end_tag_reader.read_u32(end_tag);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        if (end_tag != kPackageFileTag) {
            return std::unexpected(add_source_context(
                make_error(ErrorCategory::malformed_structure,
                           "Final 4 bytes of package do not match the package end tag", "end-tag",
                           package.end_tag_offset),
                effective.source_name));
        }
    }

    if (package.summary.legacy_unpacked.offset_table_offset > 0) {
        const std::uint64_t table_offset =
            static_cast<std::uint64_t>(package.summary.legacy_unpacked.offset_table_offset);
        if (table_offset < package.summary.summary_end_offset || table_offset > header_limit) {
            return std::unexpected(
                add_source_context(make_error(ErrorCategory::malformed_structure,
                                              "Packed offset-table location is outside the header",
                                              "offset-table", table_offset),
                                   effective.source_name));
        }
        status = package.offset_table.read(reader, table_offset, header_limit, effective.limits,
                                           package.diagnostics, package.end_tag_offset,
                                           package.summary.summary_end_offset);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
    }

    std::uint64_t name_end = 0;
    status = package.names.read(reader, package.summary.name_count, package.summary.name_offset,
                                package.summary.versions, header_limit, effective.limits,
                                package.diagnostics, name_end);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.name_range = SectionRange{static_cast<std::uint64_t>(package.summary.name_offset),
                                      name_end, package.summary.name_count != 0};

    if (versions.ue5_at_least(ue5_version::kAddSoftObjectPathList)) {
        std::uint64_t end = static_cast<std::uint64_t>(package.summary.soft_object_paths_offset);
        status = package.soft_object_paths.read(reader, package.summary.soft_object_paths_count,
                                                package.summary.soft_object_paths_offset, versions,
                                                package.names, header_limit, effective.limits,
                                                package.diagnostics, end);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.soft_path_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_object_paths_offset), end,
                         package.summary.soft_object_paths_count != 0};
    }

    if (versions.ue4_at_least(ue4_version::kSerializeTextInPackages)) {
        status = package.gatherable_text.read(reader, package.summary.gatherable_text_data_count,
                                              package.summary.gatherable_text_data_offset, versions,
                                              header_limit, effective.limits, package.diagnostics,
                                              package.summary.is_filter_editor_only());
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.gatherable_range = SectionRange{
            static_cast<std::uint64_t>(package.summary.gatherable_text_data_offset),
            package.gatherable_text.end_offset, package.summary.gatherable_text_data_count != 0};
    }

    if (versions.ue5_at_least(ue5_version::kMetadataSerializationOffset)) {
        status = package.metadata.read(reader, package.summary.metadata_offset, versions,
                                       package.names, package.soft_object_paths, header_limit,
                                       effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.metadata_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.metadata_offset),
                         package.metadata.end_offset, package.metadata.present};
    }

    std::uint64_t import_end = 0;
    status =
        package.imports.read(reader, package.summary.import_count, package.summary.import_offset,
                             package.summary.versions, package.names, header_limit,
                             effective.limits, package.diagnostics, import_end,
                             package.summary.export_count, package.summary.is_filter_editor_only());
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.import_range = SectionRange{static_cast<std::uint64_t>(package.summary.import_offset),
                                        import_end, package.summary.import_count != 0};

    package.original_export_offsets.clear();
    package.original_export_sizes.clear();
    std::uint64_t export_end = 0;
    status = package.exports.read(reader, package.summary.export_count,
                                  package.summary.export_offset, package.summary.versions,
                                  package.names, header_limit, effective.limits,
                                  package.diagnostics, export_end, package.summary.import_count);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.export_range = SectionRange{static_cast<std::uint64_t>(package.summary.export_offset),
                                        export_end, package.summary.export_count != 0};
    package.original_export_offsets.reserve(package.exports.size());
    package.original_export_sizes.reserve(package.exports.size());
    for (const ExportEntry& entry : package.exports) {
        package.original_export_offsets.push_back(entry.serial_offset);
        package.original_export_sizes.push_back(entry.serial_size);
    }

    std::uint64_t depends_end = 0;
    status =
        package.depends_map.read(reader, package.summary.export_count,
                                 package.summary.depends_offset, package.summary.import_count,
                                 header_limit, effective.limits, package.diagnostics, depends_end);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    package.depends_range = SectionRange{static_cast<std::uint64_t>(package.summary.depends_offset),
                                         depends_end, package.depends_map.present};

    if (versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        std::uint64_t end =
            static_cast<std::uint64_t>(package.summary.soft_package_references_offset);
        status = package.soft_package_references.read(
            reader, package.summary.soft_package_references_count,
            package.summary.soft_package_references_offset, package.names, header_limit,
            effective.limits, package.diagnostics, end);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.soft_ref_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.soft_package_references_offset),
                         end, package.soft_package_references.present};
    }

    if (versions.ue4_at_least(ue4_version::kSearchableNames)) {
        status = package.searchable_names.read(
            reader, static_cast<std::uint64_t>(package.summary.searchable_names_offset),
            package.summary.export_count, package.summary.import_count, package.names, header_limit,
            effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.searchable_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.searchable_names_offset),
                         package.searchable_names.end_offset, package.searchable_names.present};
    }

    if (versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        status = package.import_type_hierarchies.read(
            reader, package.summary.import_type_hierarchies_offset,
            package.summary.import_type_hierarchies_count, package.summary.export_count,
            package.summary.import_count, package.names, header_limit, effective.limits,
            package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.ith_range = SectionRange{
            static_cast<std::uint64_t>(package.summary.import_type_hierarchies_offset),
            package.import_type_hierarchies.end_offset, package.import_type_hierarchies.present};
    }

    if (package.summary.thumbnail_table_offset != 0) {
        status = package.thumbnails.read(reader, package.summary.thumbnail_table_offset,
                                         header_limit, effective.limits, package.diagnostics, {},
                                         package.summary.summary_end_offset);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.thumbnail_table_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.thumbnail_table_offset),
                         package.thumbnails.end_offset, package.thumbnails.present};
        for (const ThumbnailTableEntry& entry : package.thumbnails.entries) {
            package.thumbnail_payload_ranges.push_back(
                SectionRange{entry.original_payload_offset,
                             entry.original_payload_offset + entry.original_payload_size, true});
        }
    }

    if (package.summary.asset_registry_data_offset != 0) {
        status = package.asset_registry.read(
            reader, package.summary.asset_registry_data_offset, package.summary.versions,
            package.summary.import_count, package.summary.soft_package_references_count,
            package.names, header_limit, effective.limits, package.diagnostics, false, {},
            package.summary.summary_end_offset);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.registry_main_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.asset_registry_data_offset),
                         package.asset_registry.end_offset, package.asset_registry.present};
        if (package.asset_registry.dependency.present) {
            package.registry_dep_range =
                SectionRange{package.asset_registry.dependency.offset,
                             package.asset_registry.dependency.end_offset, true};
        }
    }

    if (versions.ue4_at_least(ue4_version::kWorldLevelInfo) &&
        package.summary.world_tile_info_data_offset != 0) {
        status = package.world_tile_info.read(reader, package.summary.world_tile_info_data_offset,
                                              package.summary.versions, header_limit,
                                              effective.limits, package.diagnostics);
        if (!status) {
            return std::unexpected(add_source_context(status.error(), effective.source_name));
        }
        package.world_tile_range =
            SectionRange{static_cast<std::uint64_t>(package.summary.world_tile_info_data_offset),
                         package.world_tile_info.end_offset, package.world_tile_info.present};
    }

    status = load_preload_dependencies(package, reader, header_limit, effective.limits);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }

    status = validate_header_section_ranges(package);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_object_graph(package);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_preload_dependencies(package);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = validate_export_ranges(package, file_size);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }
    status = apply_loaded_semantic_policy(package, effective);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }

    finalize_loaded_state(package);

    status = verify_loaded_saved_hash(package, effective);
    if (!status) {
        return std::unexpected(add_source_context(status.error(), effective.source_name));
    }

    return package;
}

ValueResult<Package> load_package_from_memory(std::span<const std::uint8_t> bytes,
                                              const OpenOptions& options) {
    ByteStorage storage;
    storage.assign(bytes.begin(), bytes.end());
    return load_package_from_storage(std::move(storage), options);
}
ValueResult<Package> load_package_from_mapped_memory(std::span<const std::uint8_t> bytes,
                                                     std::shared_ptr<const void> owner,
                                                     const OpenOptions& options) {
    return load_package_from_storage(ByteStorage::from_mapped(bytes, std::move(owner)), options);
}
ValueResult<Package> create_empty_package() {
    Package package;
    package.limits = ParseLimits{};
    package.programmatic = true;
    package.loaded_from_source = false;
    package.summary = make_default_summary();
    package.summary.total_header_size = 0;
    package.summary.generation_count = 1;
    package.summary.generations = {GenerationInfo{0, 0}};
    package.summary.preload_dependency_count = -1;
    package.summary.names_referenced_from_export_data_count = 0;
    package.summary.payload_toc_offset = -1;
    package.summary.data_resource_offset = -1;
    package.summary.has_saved_hash = true;
    package.summary.saved_hash.fill(0);
    package.summary.has_persistent_guid = true;

    // Name table starts with the conventional index-0 "None" entry.
    NameEntry none_entry;
    none_entry.name = FString::from_ascii("None");
    package.names.push_back(std::move(none_entry));
    package.summary.name_count = 1;
    package.summary.names_referenced_from_export_data_count = 1;

    package.metadata.present = true;
    package.searchable_names.present = true;
    package.import_type_hierarchies.present = true;
    package.asset_registry.present = true;
    package.asset_registry.has_dependency_offset_field = true;
    package.asset_registry.dependency.present = true;
    package.asset_registry.dependency.import_used_in_game.num_bits = 0;
    package.asset_registry.dependency.soft_package_used_in_game.num_bits = 0;
    package.depends_map.present = true;
    package.soft_package_references.present = true;
    return package;
}

} // namespace libuasset
