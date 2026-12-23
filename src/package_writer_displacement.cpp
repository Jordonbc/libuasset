#include "package_writer_displacement.h"

#include <algorithm>
#include <array>

#include "tagged_reconstruction_proof.h"
#include "versioning.h"

namespace libuasset {

namespace {

constexpr const char* GSection = "proved-export-displacement";
constexpr std::size_t GEndTagBytes = sizeof(std::uint32_t);
constexpr std::size_t GMaximumProofExports = 256U;
constexpr std::uint64_t GMaximumProofPayloadBytes = 64U << 20;
constexpr std::int32_t GAbsentDataResources = -1;
// Pin the exact qualified layout, not the moving library defaults.
constexpr std::int32_t GQualifiedLegacy = -9;
constexpr std::int32_t GQualifiedUE4 = ue4_version::kCorrectLicenseeFlag;
constexpr std::int32_t GQualifiedUE5 = ue5_version::kImportTypeHierarchies;
constexpr std::int32_t GQualifiedLicensee = 0;

/** Reject a relocation candidate without making a write plan visible. */
Error refused(const char* reason) {
    return make_error(ErrorCategory::preservation, reason, GSection);
}

/** Restrict optional sections to the recognizable ordinary canonical empty shape. */
bool has_only_known_optional_header(const Package& package) {
    return !package.offset_table.present &&
           package.summary.legacy_unpacked.offset_table_offset == 0 && !package.has_trailer &&
           package.summary.payload_toc_offset <= 0 &&
           package.summary.data_resource_offset == GAbsentDataResources &&
           package.summary.cell_export_count == 0 && package.summary.cell_import_count == 0 &&
           !package.world_tile_info.present && !package.thumbnails.present &&
           package.thumbnail_payload_ranges.empty() && package.preload_dependencies.empty() &&
           package.soft_object_paths.entries.empty() && package.gatherable_text.entries.empty() &&
           package.metadata.object_entries.empty() && package.metadata.root_entries.empty() &&
           package.soft_package_references.references.empty() &&
           package.searchable_names.entries.empty() &&
           package.import_type_hierarchies.entries.empty() &&
           package.asset_registry.objects.empty() &&
           package.asset_registry.dependency.extra_package_dependencies.empty();
}

/** Prove known sections completely cover the actual header, even if a gap is all zero. */
bool header_is_exactly_covered(const Package& package, std::uint64_t header_size) {
    // The modern writer serializes the empty ImportTypeHierarchy count too.
    // Include its parsed span rather than ignoring a gap after SearchableNames.
    std::array<const SectionRange*, 10> ranges{
        &package.summary_range,     &package.name_range,    &package.import_range,
        &package.export_range,      &package.depends_range, &package.metadata_range,
        &package.searchable_range,  &package.ith_range,     &package.registry_main_range,
        &package.registry_dep_range};
    std::ranges::sort(ranges, {}, [](const SectionRange* range) { return range->offset; });
    std::uint64_t cursor = 0;
    for (const SectionRange* range : ranges) {
        if (!range->present || range->offset == range->end) {
            continue;
        }
        if (range->offset != cursor || range->end < cursor || range->end > header_size) {
            return false;
        }
        cursor = range->end;
    }
    return cursor == header_size;
}

/** Compare the original raw summary/entry range to the version-aware codecs. */
ValueResult<ExportTable> read_exact_original_exports(const Package& package,
                                                     std::uint64_t header_size) {
    const PackageSummary& summary = package.summary;
    const std::span<const std::uint8_t> original(package.original_bytes);
    const SectionRange& summary_range = package.summary_range;
    const SectionRange& export_range = package.export_range;
    if (!summary_range.present || summary_range.offset != 0 || !export_range.present ||
        !export_range.size() || export_range.end > header_size ||
        summary_range.end > export_range.offset) {
        return std::unexpected(
            refused("Cannot verify the original summary and export table ranges"));
    }
    BinaryWriter summary_writer(package.byte_swapped);
    const Status summary_written = write_package_summary(summary_writer, summary);
    if (!summary_written ||
        !std::ranges::equal(summary_writer.view(), original.first(summary_range.end))) {
        return std::unexpected(refused("The original summary is not an exact canonical encoding"));
    }
    BinaryReader reader(original, package.byte_swapped);
    ExportTable table;
    Diagnostics diagnostics;
    std::uint64_t end = 0;
    const Status read =
        table.read(reader, summary.export_count, summary.export_offset, summary.versions,
                   package.names, header_size, package.limits, diagnostics, end);
    if (!read || end != export_range.end) {
        return std::unexpected(refused("The original export table could not be consumed exactly"));
    }
    BinaryWriter raw(package.byte_swapped);
    const Status written = table.write(raw, summary.versions);
    if (!written || !std::ranges::equal(
                        raw.view(), original.subspan(export_range.offset, export_range.size()))) {
        return std::unexpected(
            refused("The original export table is not an exact canonical encoding"));
    }
    return table;
}

/** All absolute header section locations must agree with the canonical pass. */
std::array<std::uint64_t, 17> section_offsets(const HeaderOffsets& offsets) {
    return {offsets.name_offset,        offsets.soft_path_offset,   offsets.gatherable_offset,
            offsets.metadata_offset,    offsets.import_offset,      offsets.export_offset,
            offsets.cell_export_offset, offsets.cell_import_offset, offsets.depends_offset,
            offsets.soft_ref_offset,    offsets.searchable_offset,  offsets.ith_offset,
            offsets.thumbnail_offset,   offsets.registry_offset,    offsets.world_tile_offset,
            offsets.preload_offset,     offsets.total_header_size};
}

/** Validate that current entry fields match the original apart from the one allowed edit. */
bool exact_edit_metadata(const ExportEntry& original, const ExportEntry& current,
                         std::size_t payload_size, bool replaced) {
    ExportEntry expected = original;
    if (replaced) {
        expected.serial_size = static_cast<std::int64_t>(payload_size);
        expected.script_serialization_start_offset = 0;
        expected.script_serialization_end_offset = current.script_serialization_end_offset;
    }
    return current == expected;
}

} // namespace

ValueResult<ProvedObjectDisplacement>
prove_object_displacement(const Package& package, const HeaderBlobs& blobs,
                          const HeaderOffsets& offsets, bool using_original_layout,
                          std::span<const std::span<const std::uint8_t>> payloads) {
    const PackageSummary& summary = package.summary;
    if (!using_original_layout || !package.loaded_from_source || package.programmatic ||
        summary.versions.legacy_file_version != GQualifiedLegacy ||
        summary.versions.ue4 != GQualifiedUE4 || summary.versions.ue5 != GQualifiedUE5 ||
        summary.versions.licensee != GQualifiedLicensee || summary.package_flags != 0 ||
        !has_only_known_optional_header(package)) {
        return std::unexpected(
            refused("Relocation requires a stock canonical editor layout without opaque sections"));
    }
    const std::size_t count = payloads.size();
    if (count == 0 || count > GMaximumProofExports || package.exports.entries().size() != count ||
        package.original_export_offsets.size() != count ||
        package.original_export_sizes.size() != count ||
        package.export_payload_overrides.size() > count) {
        return std::unexpected(
            refused("The export geometry is outside the displacement proof limits"));
    }
    const std::uint64_t header_size = offsets.total_header_size;
    const std::uint64_t end = package.end_tag_offset;
    const std::span<const std::uint8_t> original(package.original_bytes);
    if (summary.total_header_size <= 0 ||
        header_size != static_cast<std::uint64_t>(summary.total_header_size) || header_size > end ||
        end > original.size() || original.size() - end != GEndTagBytes ||
        summary.bulk_data_start_offset < 0 ||
        static_cast<std::uint64_t>(summary.bulk_data_start_offset) != end ||
        end - header_size > GMaximumProofPayloadBytes ||
        !header_is_exactly_covered(package, header_size)) {
        return std::unexpected(
            refused("The original header or body has an unproved region, bulk or trailer"));
    }

    HeaderOffsets canonical;
    const Status layout =
        compute_canonical_layout(blobs, package, package.summary_range.end, canonical);
    if (!layout || section_offsets(canonical) != section_offsets(offsets)) {
        return std::unexpected(refused("The original header placement is not canonical"));
    }
    const ValueResult<ExportTable> baseline = read_exact_original_exports(package, header_size);
    if (!baseline) {
        return std::unexpected(baseline.error());
    }
    if (baseline->entries().size() != count) {
        return std::unexpected(refused("The original and proposed export inventories differ"));
    }

    ProvedObjectDisplacement proof;
    proof.exports.reserve(count);
    std::uint64_t old_cursor = header_size;
    std::uint64_t new_cursor = header_size;
    std::size_t changes = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const ExportEntry& before = baseline->entries()[index];
        const ExportEntry& current = package.exports.entries()[index];
        const bool replaced = index < package.export_payload_overrides.size() &&
                              package.export_payload_overrides[index].has_value();
        const std::uint64_t new_size = payloads[index].size();
        const std::int64_t old_size_signed = package.original_export_sizes[index];
        const std::int64_t old_offset_signed = package.original_export_offsets[index];
        if (old_size_signed <= 0 || old_offset_signed < 0 ||
            before.serial_size != old_size_signed || before.serial_offset != old_offset_signed ||
            static_cast<std::uint64_t>(old_offset_signed) != old_cursor ||
            static_cast<std::uint64_t>(old_size_signed) > end - old_cursor || new_size == 0U ||
            new_size > GMaximumProofPayloadBytes ||
            new_cursor - header_size > GMaximumProofPayloadBytes - new_size ||
            !exact_edit_metadata(before, current, payloads[index].size(), replaced)) {
            return std::unexpected(
                refused("An export has a gap, ambiguous span or changed entry fields"));
        }
        const std::uint64_t old_size = static_cast<std::uint64_t>(old_size_signed);
        const std::span<const std::uint8_t> previous = original.subspan(old_cursor, old_size);
        const Status old_proved = prove_offset_independent_uobject(package, before, previous);
        if (!old_proved) {
            return std::unexpected(
                refused("An original export is not entirely proved offset-independent"));
        }
        if (replaced) {
            if (++changes != 1U || new_size <= old_size) {
                return std::unexpected(refused("Displacement requires a single growing export"));
            }
            const Status new_proved =
                prove_offset_independent_uobject(package, current, payloads[index]);
            if (!new_proved) {
                return std::unexpected(
                    refused("The replacement export is not entirely proved offset-independent"));
            }
        } else if (!std::ranges::equal(previous, payloads[index])) {
            return std::unexpected(refused("An unrelated export's bytes changed"));
        }
        ExportEntry moved = current;
        moved.serial_offset = static_cast<std::int64_t>(new_cursor);
        moved.serial_size = static_cast<std::int64_t>(new_size);
        proof.exports.push_back(moved);
        old_cursor += old_size;
        new_cursor += new_size;
    }
    if (changes != 1U || old_cursor != end) {
        return std::unexpected(
            refused("The original export payloads do not end exactly at the end tag"));
    }
    proof.body_end = new_cursor;
    return proof;
}

Status verify_object_displacement_header(const Package& package,
                                         const ProvedObjectDisplacement& proof,
                                         const ExportTable& actual_exports,
                                         std::uint64_t bulk_start, std::uint64_t end_tag,
                                         std::span<const std::uint8_t> header) {
    if (actual_exports.entries() != proof.exports || bulk_start != proof.body_end ||
        end_tag != proof.body_end ||
        header.size() != static_cast<std::uint64_t>(package.summary.total_header_size)) {
        return std::unexpected(
            refused("The assembled export offsets and end do not match the proof"));
    }
    const SectionRange& summary_range = package.summary_range;
    const SectionRange& exports = package.export_range;
    const std::span<const std::uint8_t> original(package.original_bytes.data(), header.size());
    if (!std::ranges::equal(
            header.subspan(summary_range.end, exports.offset - summary_range.end),
            original.subspan(summary_range.end, exports.offset - summary_range.end)) ||
        !std::ranges::equal(header.subspan(exports.end), original.subspan(exports.end))) {
        return std::unexpected(refused("Relocation would also change unrelated header bytes"));
    }
    PackageSummary expected = package.summary;
    expected.bulk_data_start_offset = static_cast<std::int64_t>(proof.body_end);
    BinaryWriter writer(package.byte_swapped);
    const Status written = write_package_summary(writer, expected);
    if (!written || !std::ranges::equal(writer.view(), header.first(summary_range.end))) {
        return std::unexpected(refused("Relocation would change other summary fields"));
    }
    ExportTable proved_exports;
    proved_exports.entries() = proof.exports;
    BinaryWriter table_writer(package.byte_swapped);
    const Status table_written = proved_exports.write(table_writer, package.summary.versions);
    if (!table_written ||
        !std::ranges::equal(table_writer.view(), header.subspan(exports.offset, exports.size()))) {
        return std::unexpected(
            refused("The written export table does not match proved coordinates"));
    }
    return {};
}

} // namespace libuasset
