// SPDX-License-Identifier: MPL-2.0

#include "package/package_summary.h"

#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "format/saved_hash.h"
#include "package/package_util.h"

namespace libuasset {

namespace {

/** Sentinel stored for absent offsets and counts in the summary. */
constexpr std::int32_t GAbsentOffsetSentinel = -1;
/** Serialized size of the package end tag immediately before a trailer. */
constexpr std::uint64_t GPackageEndTagSize = 4U;
/** Number of hexadecimal digits in a formatted uint32. */
constexpr int GHexU32Digits = 8;
/** Bits per hexadecimal digit. */
constexpr unsigned GHexNibbleBits = 4U;
/** Mask selecting one hexadecimal digit. */
constexpr std::uint32_t GHexNibbleMask = 0xFU;

/** Formats a uint32 as eight lowercase hexadecimal digits. */
std::string format_hex_u32(std::uint32_t value) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out(static_cast<std::size_t>(GHexU32Digits), '0');
    for (int index = GHexU32Digits - 1; index >= 0; --index) {
        out[static_cast<std::size_t>(GHexU32Digits - 1 - index)] =
            kDigits[(value >> (static_cast<unsigned>(index) * GHexNibbleBits)) & GHexNibbleMask];
    }
    return out;
}

/** Builds a malformed summary validation error with structured fields. */
Error validation_error(std::string message, std::string path, std::string limit) {
    Error error = make_error(ErrorCategory::malformed_structure, std::move(message), "summary");
    error.path = std::move(path);
    error.limit = std::move(limit);
    return error;
}

/** Validates that a positive table count has a nonzero section offset. */
Status validate_count_offset(std::int32_t count, std::int32_t offset, std::string_view field) {
    if (count > 0 && offset == 0) {
        return std::unexpected(validation_error(
            std::string(field) + " is 0 while its summary count is " + std::to_string(count),
            std::string(field), "nonzero-required-for-positive-count"));
    }
    return {};
}

Status validate_header_section_offset(const PackageSummary& summary, std::int32_t offset,
                                      std::string_view field) {
    if (offset < 0) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       std::string("Negative ") + std::string(field) + " " + std::to_string(offset),
                       std::string(field)));
    }
    if (offset == 0) {
        return {};
    }
    const std::uint64_t value = static_cast<std::uint64_t>(offset);
    if (value < summary.summary_end_offset ||
        value > static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          std::string(field) + " " + std::to_string(offset) +
                                              " is outside the header section bounds",
                                          std::string(field), value));
    }
    return {};
}

/** Checks that a table count and offset pair is plausible for layout probing. */
bool plausible_count_offset_pair(std::int32_t count, std::int32_t offset,
                                 std::uint64_t minimum_offset, const ParseLimits& limits) noexcept {
    if (count < 0 || static_cast<std::uint64_t>(count) > limits.max_section_entries) {
        return false;
    }
    if (count > 0 && (offset <= 0 || static_cast<std::uint64_t>(offset) <= minimum_offset)) {
        return false;
    }
    return true;
}

/** Shared bound and read coverage across filtered-layout probe candidates. */
struct ProbeSharedBound {
    std::uint64_t bound = 0U;
    std::uint64_t max_read_end = 0U;
    bool crossed = false;
};

/** Tracks candidate read extent and attempted boundary crossings. */
struct ProbeReadRecorder {
    BinaryReader* reader = nullptr;
    ProbeSharedBound* shared = nullptr;
    bool completed = false;

    ~ProbeReadRecorder() {
        if (shared == nullptr || reader == nullptr) {
            return;
        }
        if (reader->position() > shared->max_read_end) {
            shared->max_read_end = reader->position();
        }
        if (!completed && reader->position() == reader->size() && reader->size() == shared->bound) {
            shared->crossed = true;
        }
    }
};

/** Applies a probe-discovered active locator bound to a probe reader. */
Status tighten_probe_reader(BinaryReader& reader, bool active, std::int32_t section_offset,
                            ProbeSharedBound* shared) {
    if (!active || section_offset <= 0) {
        return {};
    }
    const std::uint64_t bound = static_cast<std::uint64_t>(section_offset);
    if (shared != nullptr && bound <= reader.size()) {
        if (bound < reader.position()) {
            shared->crossed = true;
        } else if (bound < shared->bound) {
            shared->bound = bound;
        }
    }
    if (bound < reader.position() || bound > reader.size()) {
        return {};
    }
    ValueResult<BinaryReader> narrowed = reader.reader_at(0U, bound);
    if (!narrowed) {
        return std::unexpected(narrowed.error());
    }
    const Status seek_status = narrowed->seek(reader.position());
    if (!seek_status) {
        return seek_status;
    }
    reader = std::move(*narrowed);
    return {};
}

/** Caps a candidate reader to the shared probe boundary bucket. */
void apply_shared_probe_bound(BinaryReader& reader, ProbeSharedBound* shared) {
    if (shared == nullptr || shared->bound >= reader.size()) {
        return;
    }
    if (shared->bound < reader.position()) {
        shared->crossed = true;
        return;
    }
    ValueResult<BinaryReader> narrowed = reader.reader_at(0U, shared->bound);
    if (!narrowed) {
        shared->crossed = true;
        return;
    }
    if (!narrowed->seek(reader.position())) {
        shared->crossed = true;
        return;
    }
    reader = std::move(*narrowed);
}

/**
 * Probes whether the summary fields following PackageFlags are present in the
 * layout that assumes PKG_FilterEditorOnly omitted its gated fields.
 */
ValueResult<bool> peek_summary_layout(BinaryReader reader, const PackageSummary& summary,
                                      bool fields_present, const ParseLimits& limits,
                                      std::uint64_t minimum_offset, ProbeSharedBound* shared) {
    ProbeReadRecorder recorder{&reader, shared, false};
    apply_shared_probe_bound(reader, shared);
    auto failed = [](const Status& status) -> std::optional<Error> {
        if (!status && status.error().category == ErrorCategory::io_error) {
            return status.error();
        }
        return std::nullopt;
    };
    if (fields_present) {
        const ValueResult<FString> localization = reader.read_fstring(limits);
        if (!localization) {
            const Status localization_status = std::unexpected(localization.error());
            if (std::optional<Error> error = failed(localization_status)) {
                return std::unexpected(std::move(*error));
            }
            return false;
        }
    }
    std::int32_t gatherable_count = 0;
    std::int32_t gatherable_offset = 0;
    if (summary.versions.ue4 >= ue4_version::kSerializeTextInPackages) {
        const Status first = reader.read_i32(gatherable_count);
        if (std::optional<Error> error = failed(first)) {
            return std::unexpected(std::move(*error));
        }
        if (!first) {
            return false;
        }
        const Status second = reader.read_i32(gatherable_offset);
        if (std::optional<Error> error = failed(second)) {
            return std::unexpected(std::move(*error));
        }
        if (!second) {
            return false;
        }
        const Status bound =
            tighten_probe_reader(reader, gatherable_count > 0, gatherable_offset, shared);
        if (std::optional<Error> error = failed(bound)) {
            return std::unexpected(std::move(*error));
        }
        if (!bound) {
            return false;
        }
    }
    std::int32_t export_count = 0;
    std::int32_t export_offset = 0;
    std::int32_t import_count = 0;
    std::int32_t import_offset = 0;
    const Status export_count_status = reader.read_i32(export_count);
    if (std::optional<Error> error = failed(export_count_status)) {
        return std::unexpected(std::move(*error));
    }
    if (!export_count_status) {
        return false;
    }
    const Status export_offset_status = reader.read_i32(export_offset);
    if (std::optional<Error> error = failed(export_offset_status)) {
        return std::unexpected(std::move(*error));
    }
    if (!export_offset_status) {
        return false;
    }
    const Status export_bound =
        tighten_probe_reader(reader, export_count > 0, export_offset, shared);
    if (std::optional<Error> error = failed(export_bound)) {
        return std::unexpected(std::move(*error));
    }
    if (!export_bound) {
        return false;
    }
    const Status import_count_status = reader.read_i32(import_count);
    if (std::optional<Error> error = failed(import_count_status)) {
        return std::unexpected(std::move(*error));
    }
    if (!import_count_status) {
        return false;
    }
    const Status import_offset_status = reader.read_i32(import_offset);
    if (std::optional<Error> error = failed(import_offset_status)) {
        return std::unexpected(std::move(*error));
    }
    if (!import_offset_status) {
        return false;
    }
    const Status import_bound =
        tighten_probe_reader(reader, import_count > 0, import_offset, shared);
    if (std::optional<Error> error = failed(import_bound)) {
        return std::unexpected(std::move(*error));
    }
    if (!import_bound) {
        return false;
    }
    recorder.completed = true;
    return plausible_count_offset_pair(gatherable_count, gatherable_offset, minimum_offset,
                                       limits) &&
           plausible_count_offset_pair(export_count, export_offset, minimum_offset, limits) &&
           plausible_count_offset_pair(import_count, import_offset, minimum_offset, limits);
}

/** Cooperative strict probe state for one filtered/full candidate layout. */
struct StrictProbeCandidate {
    BinaryReader reader;
    bool fields_present = false;
    bool has_gatherable = true;
    int phase = 0;
    std::int32_t gatherable_count = 0;
    std::int32_t gatherable_offset = 0;
    std::int32_t export_count = 0;
    std::int32_t export_offset = 0;
    std::int32_t import_count = 0;
    std::int32_t import_offset = 0;
    std::uint64_t body_size = 0U;
    bool body_utf16 = false;
    bool failed = false;
    bool completed = false;
    bool plausible = false;
    bool pending = false;
    bool pending_body = false;
    bool pending_locator = false;
    std::uint64_t pending_start = 0U;
    std::uint64_t pending_end = 0U;
};

/** Returns the phase following localization parsing for a candidate. */
int strict_probe_first_field_phase(const StrictProbeCandidate& candidate) {
    return candidate.has_gatherable ? 2 : 4;
}

/** Prepares the next positioned read operation for a strict candidate. */
void prepare_strict_candidate(StrictProbeCandidate& candidate) {
    if (candidate.failed || candidate.completed) {
        candidate.pending = false;
        return;
    }
    if (candidate.phase == 1) {
        candidate.pending = true;
        candidate.pending_body = true;
        candidate.pending_locator = false;
        candidate.pending_start = candidate.reader.position();
        candidate.pending_end = candidate.pending_start + candidate.body_size;
        return;
    }
    if (candidate.phase >= 0 && candidate.phase <= 7) {
        candidate.pending = true;
        candidate.pending_body = false;
        candidate.pending_locator =
            candidate.phase == 3 || candidate.phase == 5 || candidate.phase == 7;
        candidate.pending_start = candidate.reader.position();
        candidate.pending_end = candidate.pending_start + 4U;
        return;
    }
    candidate.completed = true;
    candidate.pending = false;
}

/** Executes one strict candidate operation and returns any source error. */
ValueResult<bool> execute_strict_candidate(StrictProbeCandidate& candidate,
                                           const ParseLimits& limits) {
    if (candidate.pending_body) {
        std::vector<std::uint8_t> body(static_cast<std::size_t>(candidate.body_size));
        const Status status = candidate.reader.read_into(body);
        if (!status) {
            if (status.error().category == ErrorCategory::io_error) {
                return std::unexpected(status.error());
            }
            return false;
        }
        const bool terminated =
            candidate.body_utf16
                ? (body.size() >= 2U && body[body.size() - 2U] == 0U && body.back() == 0U)
                : (body.back() == 0U);
        if (!terminated) {
            return false;
        }
        candidate.phase = strict_probe_first_field_phase(candidate);
        return true;
    }
    std::int32_t value = 0;
    const Status status = candidate.reader.read_i32(value);
    if (!status) {
        if (status.error().category == ErrorCategory::io_error) {
            return std::unexpected(status.error());
        }
        return false;
    }
    switch (candidate.phase) {
    case 0: {
        if (value == 0) {
            candidate.phase = strict_probe_first_field_phase(candidate);
            return true;
        }
        if (value == std::numeric_limits<std::int32_t>::min()) {
            return false;
        }
        if (value > 0) {
            const std::uint64_t count = static_cast<std::uint64_t>(value);
            if (count - 1U > limits.max_string_characters) {
                return false;
            }
            candidate.body_size = count;
            candidate.body_utf16 = false;
        } else {
            const std::uint64_t units =
                static_cast<std::uint64_t>(-static_cast<std::int64_t>(value));
            if (units - 1U > limits.max_string_characters) {
                return false;
            }
            candidate.body_size = units * 2U;
            candidate.body_utf16 = true;
        }
        candidate.phase = 1;
        return true;
    }
    case 2:
        candidate.gatherable_count = value;
        candidate.phase = 3;
        return true;
    case 3:
        candidate.gatherable_offset = value;
        candidate.phase = 4;
        return true;
    case 4:
        candidate.export_count = value;
        candidate.phase = 5;
        return true;
    case 5:
        candidate.export_offset = value;
        candidate.phase = 6;
        return true;
    case 6:
        candidate.import_count = value;
        candidate.phase = 7;
        return true;
    case 7:
        candidate.import_offset = value;
        candidate.phase = 8;
        return true;
    default:
        return false;
    }
}

/** Runs both probe layouts cooperatively in ascending read-end order. */
ValueResult<bool> probe_layouts_strict(const PackageSummary& summary, BinaryReader base_reader,
                                       const ParseLimits& limits, std::uint64_t minimum_offset,
                                       std::uint64_t probe_bound) {
    ProbeSharedBound shared{probe_bound, minimum_offset, false};
    const bool has_gatherable = summary.versions.ue4 >= ue4_version::kSerializeTextInPackages;
    StrictProbeCandidate candidates[2];
    for (int index = 0; index < 2; ++index) {
        candidates[index].reader = base_reader;
        candidates[index].fields_present = index == 1;
        candidates[index].has_gatherable = has_gatherable;
        candidates[index].phase = candidates[index].fields_present
                                      ? 0
                                      : strict_probe_first_field_phase(candidates[index]);
    }
    while (true) {
        prepare_strict_candidate(candidates[0]);
        prepare_strict_candidate(candidates[1]);
        if (!candidates[0].pending && !candidates[1].pending) {
            break;
        }
        int selected = -1;
        for (int index = 0; index < 2; ++index) {
            if (!candidates[index].pending) {
                continue;
            }
            if (selected < 0) {
                selected = index;
                continue;
            }
            const StrictProbeCandidate& current = candidates[index];
            const StrictProbeCandidate& best = candidates[selected];
            if (current.pending_end < best.pending_end ||
                (current.pending_end == best.pending_end && current.pending_locator &&
                 !best.pending_locator)) {
                selected = index;
            }
        }
        StrictProbeCandidate& candidate = candidates[selected];
        if (candidate.pending_end > shared.bound) {
            shared.crossed = true;
            candidate.failed = true;
            candidate.pending = false;
            continue;
        }
        if (candidate.pending_end > candidate.reader.size()) {
            candidate.failed = true;
            candidate.pending = false;
            continue;
        }
        const std::uint64_t operation_start = candidate.pending_start;
        const std::uint64_t operation_end = candidate.pending_end;
        const bool was_locator = candidate.pending_locator;
        const int operation_phase = candidate.phase;
        candidate.pending = false;
        const ValueResult<bool> executed = execute_strict_candidate(candidate, limits);
        if (!executed) {
            return std::unexpected(executed.error());
        }
        if (!*executed) {
            candidate.failed = true;
            continue;
        }
        if (operation_end > shared.max_read_end) {
            shared.max_read_end = operation_end;
        }
        if (was_locator) {
            const std::int32_t count = operation_phase == 3   ? candidate.gatherable_count
                                       : operation_phase == 5 ? candidate.export_count
                                                              : candidate.import_count;
            const std::int32_t offset = operation_phase == 3   ? candidate.gatherable_offset
                                        : operation_phase == 5 ? candidate.export_offset
                                                               : candidate.import_offset;
            if (count > 0 && offset > 0) {
                const std::uint64_t bound = static_cast<std::uint64_t>(offset);
                if (bound <= candidate.reader.size()) {
                    if (bound < operation_end) {
                        return std::unexpected(make_error(
                            ErrorCategory::malformed_structure,
                            "Filtered summary layout probe discovered a locator behind its "
                            "read cursor",
                            "summary", bound));
                    }
                    if (bound < shared.bound) {
                        shared.bound = bound;
                    }
                }
            }
        }
        (void)operation_start;
    }
    for (StrictProbeCandidate& candidate : candidates) {
        if (!candidate.failed && !candidate.completed) {
            continue;
        }
        if (candidate.failed) {
            candidate.plausible = false;
            continue;
        }
        candidate.plausible =
            plausible_count_offset_pair(candidate.gatherable_count, candidate.gatherable_offset,
                                        minimum_offset, limits) &&
            plausible_count_offset_pair(candidate.export_count, candidate.export_offset,
                                        minimum_offset, limits) &&
            plausible_count_offset_pair(candidate.import_count, candidate.import_offset,
                                        minimum_offset, limits);
    }
    if (shared.crossed || shared.max_read_end > shared.bound) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "Filtered summary layout probe crossed an active section boundary",
                       "summary", shared.bound));
    }
    return candidates[1].plausible && !candidates[0].plausible;
}

} // namespace

ValueResult<bool> summary_filter_fields_present_after_flags(const PackageSummary& summary,
                                                            BinaryReader& reader,
                                                            const ParseLimits& limits,
                                                            bool strict_boundaries) {
    if (!summary.is_filter_editor_only() || summary.versions.ue4 < ue4_version::kLocalizationId) {
        return false;
    }
    const std::uint64_t minimum_offset = reader.position();
    std::uint64_t probe_bound = reader.size();
    if (summary.name_count > 0 && summary.name_offset > 0 &&
        static_cast<std::uint64_t>(summary.name_offset) > minimum_offset &&
        static_cast<std::uint64_t>(summary.name_offset) < probe_bound) {
        probe_bound = static_cast<std::uint64_t>(summary.name_offset);
    }
    if (summary.soft_object_paths_count > 0 && summary.soft_object_paths_offset > 0 &&
        static_cast<std::uint64_t>(summary.soft_object_paths_offset) > minimum_offset &&
        static_cast<std::uint64_t>(summary.soft_object_paths_offset) < probe_bound) {
        probe_bound = static_cast<std::uint64_t>(summary.soft_object_paths_offset);
    }
    ValueResult<BinaryReader> probe_reader = reader.reader_at(0U, probe_bound);
    if (!probe_reader) {
        return std::unexpected(probe_reader.error());
    }
    const Status probe_seek = probe_reader->seek(minimum_offset);
    if (!probe_seek) {
        return std::unexpected(probe_seek.error());
    }
    if (strict_boundaries) {
        return probe_layouts_strict(summary, *probe_reader, limits, minimum_offset, probe_bound);
    }
    const ValueResult<bool> filtered_plausible =
        peek_summary_layout(*probe_reader, summary, false, limits, minimum_offset, nullptr);
    if (!filtered_plausible) {
        return std::unexpected(filtered_plausible.error());
    }
    const ValueResult<bool> full_plausible =
        peek_summary_layout(*probe_reader, summary, true, limits, minimum_offset, nullptr);
    if (!full_plausible) {
        return std::unexpected(full_plausible.error());
    }
    return *full_plausible && !*filtered_plausible;
}

Status validate_package_summary(const PackageSummary& summary, std::uint64_t file_size,
                                const ParseLimits& limits, Diagnostics& diagnostics) {
    (void)limits;
    if (summary.summary_end_offset > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary extends beyond file size", "summary"));
    }
    if (summary.total_header_size < 0 ||
        static_cast<std::uint64_t>(summary.total_header_size) > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "TotalHeaderSize " +
                                              std::to_string(summary.total_header_size) +
                                              " is outside file size",
                                          "summary"));
    }
    if (summary.summary_end_offset > static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary end offset exceeds TotalHeaderSize", "summary"));
    }
    if (summary.name_count < 0 || summary.export_count < 0 || summary.import_count < 0 ||
        summary.soft_object_paths_count < 0 || summary.gatherable_text_data_count < 0 ||
        summary.soft_package_references_count < 0 || summary.import_type_hierarchies_count < 0 ||
        summary.cell_export_count < 0 || summary.cell_import_count < 0) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Summary contains a negative table count", "summary"));
    }
    if (summary.names_referenced_from_export_data_count < 0 ||
        summary.names_referenced_from_export_data_count > summary.name_count) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_structure,
                       "NamesReferencedFromExportDataCount is outside [0, NameCount]", "summary"));
    }
    if (summary.preload_dependency_count < GAbsentOffsetSentinel) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "PreloadDependencyCount is below the -1 sentinel",
                                          "summary"));
    }
    /** Summary table count and offset pair checked for consistency. */
    struct CountOffsetField {
        std::string_view field;
        std::int32_t count;
        std::int32_t offset;
    };
    const CountOffsetField count_offsets[] = {
        {"NameOffset", summary.name_count, summary.name_offset},
        {"SoftObjectPathsOffset", summary.soft_object_paths_count,
         summary.soft_object_paths_offset},
        {"GatherableTextDataOffset", summary.gatherable_text_data_count,
         summary.gatherable_text_data_offset},
        {"ExportOffset", summary.export_count, summary.export_offset},
        {"ImportOffset", summary.import_count, summary.import_offset},
        {"SoftPackageReferencesOffset", summary.soft_package_references_count,
         summary.soft_package_references_offset},
        {"ImportTypeHierarchiesOffset", summary.import_type_hierarchies_count,
         summary.import_type_hierarchies_offset},
        {"PreloadDependencyOffset", summary.preload_dependency_count,
         summary.preload_dependency_offset},
    };
    for (const CountOffsetField& entry : count_offsets) {
        const Status status = validate_count_offset(entry.count, entry.offset, entry.field);
        if (!status) {
            return status;
        }
    }
    if (summary.bulk_data_start_offset < 0 ||
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) > file_size) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "BulkDataStartOffset is outside file bounds", "summary"));
    }
    if (summary.bulk_data_start_offset != 0 &&
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) <
            static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(validation_error(
            "BulkDataStartOffset " + std::to_string(summary.bulk_data_start_offset) +
                " precedes TotalHeaderSize " + std::to_string(summary.total_header_size),
            "summary.BulkDataStartOffset", "minimum=TotalHeaderSize"));
    }
    struct HeaderOffsetField {
        std::string_view name;
        std::int32_t value;
    };
    const HeaderOffsetField header_offsets[] = {
        {"NameOffset", summary.name_offset},
        {"SoftObjectPathsOffset", summary.soft_object_paths_offset},
        {"GatherableTextDataOffset", summary.gatherable_text_data_offset},
        {"ExportOffset", summary.export_offset},
        {"ImportOffset", summary.import_offset},
        {"CellExportOffset", summary.cell_export_offset},
        {"CellImportOffset", summary.cell_import_offset},
        {"MetaDataOffset", summary.metadata_offset},
        {"DependsOffset", summary.depends_offset},
        {"SoftPackageReferencesOffset", summary.soft_package_references_offset},
        {"SearchableNamesOffset", summary.searchable_names_offset},
        {"ThumbnailTableOffset", summary.thumbnail_table_offset},
        {"ImportTypeHierarchiesOffset", summary.import_type_hierarchies_offset},
        {"AssetRegistryDataOffset", summary.asset_registry_data_offset},
        {"WorldTileInfoDataOffset", summary.world_tile_info_data_offset},
    };
    for (const HeaderOffsetField& field : header_offsets) {
        const Status status = validate_header_section_offset(summary, field.value, field.name);
        if (!status) {
            return status;
        }
    }
    // Specifications/09-Dependencies.md section 5.2: count values below 1,
    // including the uncooked -1 sentinel and count 0, mean the preload array
    // is absent and PreloadDependencyOffset is ignored.
    if (summary.preload_dependency_count > 0) {
        const Status preload_offset_status = validate_header_section_offset(
            summary, summary.preload_dependency_offset, "PreloadDependencyOffset");
        if (!preload_offset_status) {
            return preload_offset_status;
        }
    }
    if (summary.payload_toc_offset > 0) {
        const std::uint64_t trailer_offset = static_cast<std::uint64_t>(summary.payload_toc_offset);
        if (trailer_offset > file_size) {
            return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                              "PayloadTocOffset is beyond end of file", "summary"));
        }
        const std::uint64_t minimum_trailer_offset =
            static_cast<std::uint64_t>(summary.total_header_size) + GPackageEndTagSize;
        if (trailer_offset < minimum_trailer_offset) {
            return std::unexpected(validation_error(
                "PayloadTocOffset " + std::to_string(summary.payload_toc_offset) +
                    " overlaps the header or leaves no room for the preceding end tag",
                "summary.PayloadTocOffset", "minimum=TotalHeaderSize+4"));
        }
    }
    if (summary.has_saved_hash && summary.saved_hash_offset + kSavedHashSize >
                                      static_cast<std::uint64_t>(summary.total_header_size)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "SavedHash field lies outside header", "summary"));
    }
    // Parsed summaries carry exact offsets captured while reading the source
    // bytes. Authored summaries have no source positions and keep zeros rather
    // than replaying the field layout.
    const PackageSummary::ParsedFieldOffsets& offsets = summary.parsed_field_offsets;
    const std::uint32_t unsupported_flags = summary.package_flags & package_flags::kForbiddenMask;
    if (unsupported_flags != 0U) {
        const std::string flag_names = describe_unsupported_package_flags(unsupported_flags);
        const std::string flag_limit =
            "unsupported-mask=0x" + format_hex_u32(package_flags::kForbiddenMask);
        const ErrorCategory category =
            (unsupported_flags & package_flags::kUnversionedProperties) != 0U
                ? ErrorCategory::unsupported_unversioned
                : ErrorCategory::unsupported_cooked;
        Error error = make_error(category,
                                 "PackageFlags 0x" + format_hex_u32(summary.package_flags) +
                                     " contains unsupported flags: " + flag_names,
                                 "summary", offsets.package_flags);
        error.path = "summary.PackageFlags";
        error.limit = flag_limit;
        return std::unexpected(std::move(error));
    }
    if (summary.compression_flags != 0U) {
        Error error = make_error(
            ErrorCategory::unsupported_compression,
            "Legacy package-level CompressionFlags is nonzero (0x" +
                format_hex_u32(summary.compression_flags) +
                "); supported packages use 0 and the specification does not enumerate valid "
                "compression masks",
            "summary", offsets.compression_flags);
        error.path = "summary.CompressionFlags";
        error.limit = "required=0";
        return std::unexpected(std::move(error));
    }
    if (!summary.compressed_chunks.empty()) {
        Error error = make_error(ErrorCategory::unsupported_compression,
                                 "Non-empty legacy CompressedChunks array is unsupported (count " +
                                     std::to_string(summary.compressed_chunks.size()) + ")",
                                 "summary", offsets.compressed_chunks);
        error.path = "summary.CompressedChunks";
        error.limit = "count=0";
        return std::unexpected(std::move(error));
    }
    if (summary.data_resource_offset < GAbsentOffsetSentinel) {
        Error error = make_error(ErrorCategory::malformed_structure,
                                 "DataResourceOffset is below the -1 absent sentinel (" +
                                     std::to_string(summary.data_resource_offset) + ")",
                                 "summary", offsets.data_resource);
        error.path = "summary.DataResourceOffset";
        error.limit = "absent-sentinel=-1";
        return std::unexpected(std::move(error));
    }
    if (summary.data_resource_offset >= 0) {
        Error error = make_error(ErrorCategory::unsupported_cooked,
                                 "DataResourceOffset is non-negative (" +
                                     std::to_string(summary.data_resource_offset) +
                                     "), indicating a cooked-only data resource table",
                                 "summary", offsets.data_resource);
        error.path = "summary.DataResourceOffset";
        error.limit = "absent-sentinel=-1";
        return std::unexpected(std::move(error));
    }
    if (summary.cell_export_count != 0 || summary.cell_import_count != 0) {
        const bool export_nonempty = summary.cell_export_count != 0;
        Error error = make_error(
            ErrorCategory::unsupported_operation,
            "Non-empty Verse cell import/export tables are present (CellExportCount=" +
                std::to_string(summary.cell_export_count) +
                ", CellImportCount=" + std::to_string(summary.cell_import_count) +
                "); their payload layout is not specified by the supplied specification",
            "summary", export_nonempty ? offsets.cell_export_count : offsets.cell_import_count);
        error.path = export_nonempty ? "summary.CellExportCount" : "summary.CellImportCount";
        error.limit = "count=0";
        return std::unexpected(std::move(error));
    }
    (void)diagnostics;
    return {};
}

} // namespace libuasset
