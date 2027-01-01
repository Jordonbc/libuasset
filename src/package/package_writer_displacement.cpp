// SPDX-License-Identifier: MPL-2.0

#include "package/package_writer_displacement.h"

#include <algorithm>
#include <array>
#include <limits>
#include <string>

#include "core/versioning.h"
#include "objects/object_payload_proof.h"
#include "package/package_sections.h"
#include "package/package_summary.h"
#include "package/package_tables.h"
#include "package/package_writer_offset_table.h"
#include "property/object_property_frame.h"
#include "property/properties.h"
#include "property/tagged_reconstruction_proof.h"

namespace libuasset {

namespace {

/** Rebuilds one preserved header section blob from original bytes. */
std::vector<std::uint8_t> original_blob(const std::span<const std::uint8_t> original,
                                        const SectionRange& range) {
    if (!range.present || range.end < range.offset || range.end > original.size()) {
        return {};
    }
    return std::vector<std::uint8_t>(original.begin() + static_cast<std::ptrdiff_t>(range.offset),
                                     original.begin() + static_cast<std::ptrdiff_t>(range.end));
}

constexpr const char* GSection = "proved-export-displacement";
constexpr std::size_t GEndTagBytes = sizeof(std::uint32_t);
constexpr std::size_t GMaximumProofExports = 256U;
constexpr std::uint64_t GMaximumProofPayloadBytes = 64U << 20;
constexpr std::int32_t GQualifiedLegacy = -9;
constexpr std::int32_t GQualifiedUE4 = ue4_version::kCorrectLicenseeFlag;
constexpr std::int32_t GQualifiedUE5 = ue5_version::kImportTypeHierarchies;
constexpr std::int32_t GQualifiedLicensee = 0;
constexpr std::int64_t GAbsentDataResources = -1;

/** True when private structural reconstruction provenance is active. */
bool reconstruction_active(const Package& package) {
    return package.reconstruction.present ||
           (package.reconstruction.structural_changes &&
            package.reconstruction.export_rows.size() == package.exports.size());
}

/** Reject a relocation candidate without making a write plan visible. */
Error refused(const char* reason) {
    return make_error(ErrorCategory::preservation, reason, GSection);
}

/**
 * Proves a replacement/duplicated/appended export payload is offset-independent.
 *
 * The stock exact UObject proof is tried first. For other class frames the
 * payload is accepted only when its authoritative script/marker or class/marker
 * framing is complete and the tagged stream is fully reconstructable, leaving
 * no opaque native prefix or tail bytes whose absolute offsets could move.
 */
Status prove_relocatable_export(const Package& package, const ExportEntry& entry,
                                std::span<const std::uint8_t> payload) {
    const Status status = prove_authoring_grounded_payload(package, entry, payload);
    if (!status) {
        return std::unexpected(refused(status.error().message.c_str()));
    }
    return {};
}

/** Restrict relocation to known parsed header sections without opaque world tile data. */
bool has_only_known_optional_header(const Package& package) {
    if (reconstruction_active(package)) {
        // An authoring transaction re-serializes known parsed sections and
        // independently validates them; opaque world tile / cell sections stay
        // refused because their internal absolute offsets cannot be rebuilt.
        return package.summary.data_resource_offset == GAbsentDataResources &&
               package.summary.cell_export_count == 0 && package.summary.cell_import_count == 0 &&
               package.preload_dependencies.empty() && !package.world_tile_info.present &&
               package.summary.world_tile_info_data_offset == 0 &&
               package.summary.package_flags == 0U;
    }
    return package.summary.data_resource_offset == GAbsentDataResources &&
           package.summary.cell_export_count == 0 && package.summary.cell_import_count == 0 &&
           package.soft_object_paths.entries.empty() && package.gatherable_text.entries.empty() &&
           package.soft_package_references.references.empty() &&
           package.searchable_names.entries.empty() &&
           package.import_type_hierarchies.entries.empty() &&
           package.preload_dependencies.empty() &&
           (package.offset_table.present ||
            package.summary.legacy_unpacked.offset_table_offset == 0);
}

/** Prove known sections completely cover the actual header, even if a gap is all zero. */
bool header_is_exactly_covered(const Package& package, std::uint64_t header_size) {
    std::vector<SectionRange> ranges{
        package.summary_range,       package.name_range,         package.soft_path_range,
        package.gatherable_range,    package.metadata_range,     package.import_range,
        package.export_range,        package.depends_range,      package.soft_ref_range,
        package.searchable_range,    package.ith_range,          package.thumbnail_table_range,
        package.registry_main_range, package.registry_dep_range, package.world_tile_range,
        package.preload_range};
    for (const SectionRange& range : package.thumbnail_payload_ranges) {
        ranges.push_back(range);
    }
    if (package.offset_table.present) {
        for (const OffsetTableRange& range : package.offset_table.table_ranges) {
            if (range.end > range.offset) {
                ranges.push_back(SectionRange{range.offset, range.end, true});
            }
        }
        if (package.offset_table.table_ranges.empty() &&
            package.offset_table.end_offset > package.offset_table.offset) {
            ranges.push_back(
                SectionRange{package.offset_table.offset, package.offset_table.end_offset, true});
        }
    }
    ranges.erase(std::remove_if(ranges.begin(), ranges.end(),
                                [](const SectionRange& range) {
                                    return !range.present || range.offset == range.end;
                                }),
                 ranges.end());
    std::ranges::sort(ranges, {}, [](const SectionRange& range) { return range.offset; });
    std::uint64_t cursor = 0;
    for (const SectionRange& range : ranges) {
        if (range.offset < cursor || range.end > header_size) {
            return false;
        }
        if (range.offset != cursor) {
            const bool table_padding =
                cursor == static_cast<std::uint64_t>(package.summary.summary_end_offset) &&
                package.offset_table.present && range.offset == package.offset_table.offset;
            if (!table_padding) {
                return false;
            }
            for (std::uint64_t offset = cursor; offset < range.offset; ++offset) {
                if (offset < package.original_bytes.size() &&
                    package.original_bytes[static_cast<std::size_t>(offset)] != 0U) {
                    return false;
                }
            }
        }
        cursor = range.end;
    }
    return cursor == header_size;
}

/** Compare all final header coordinates against an independently computed layout. */
bool same_offsets(const HeaderOffsets& left, const HeaderOffsets& right) {
    return left.name_offset == right.name_offset &&
           left.soft_path_offset == right.soft_path_offset &&
           left.gatherable_offset == right.gatherable_offset &&
           left.metadata_offset == right.metadata_offset &&
           left.import_offset == right.import_offset && left.export_offset == right.export_offset &&
           left.cell_export_offset == right.cell_export_offset &&
           left.cell_import_offset == right.cell_import_offset &&
           left.depends_offset == right.depends_offset &&
           left.soft_ref_offset == right.soft_ref_offset &&
           left.searchable_offset == right.searchable_offset &&
           left.ith_offset == right.ith_offset && left.thumbnail_offset == right.thumbnail_offset &&
           left.registry_offset == right.registry_offset &&
           left.world_tile_offset == right.world_tile_offset &&
           left.preload_offset == right.preload_offset &&
           left.offset_table_offset == right.offset_table_offset &&
           left.offset_table_size == right.offset_table_size &&
           left.total_header_size == right.total_header_size;
}

/** Parse the untouched original summary independently from the current object graph. */
ValueResult<PackageSummary> read_original_summary(const Package& package) {
    BinaryReader reader(package.original_bytes);
    SummaryReadOptions options;
    options.source_name = "<original-summary>";
    return read_package_summary(reader, package.limits, options);
}

/** Compare the original raw summary/entry range to the version-aware codecs. */
ValueResult<ExportTable> read_exact_original_exports(const Package& package,
                                                     const PackageSummary& original_summary,
                                                     const NameTable& original_names,
                                                     std::uint64_t header_size) {
    const std::span<const std::uint8_t> original(package.original_bytes);
    const SectionRange& summary_range = package.summary_range;
    const SectionRange& export_range = package.export_range;
    if (original_summary.export_count == 0) {
        if (summary_range.offset != 0 || !summary_range.present ||
            original_summary.summary_end_offset != summary_range.end ||
            original_summary.export_offset < 0 ||
            static_cast<std::uint64_t>(original_summary.export_offset) > header_size ||
            (export_range.present && export_range.size() != 0U) ||
            !package.original_export_offsets.empty()) {
            return std::unexpected(refused("Original zero-export summary is invalid"));
        }
        return ExportTable{};
    }
    if (!summary_range.present || summary_range.offset != 0 || !export_range.present ||
        !export_range.size() || export_range.end > header_size ||
        summary_range.end > export_range.offset ||
        original_summary.summary_end_offset != summary_range.end ||
        original_summary.export_offset != static_cast<std::int32_t>(export_range.offset) ||
        original_summary.export_count < 0 ||
        (!reconstruction_active(package) &&
         static_cast<std::size_t>(original_summary.export_count) > package.exports.size()) ||
        (reconstruction_active(package) &&
         static_cast<std::size_t>(original_summary.export_count) !=
             package.original_export_offsets.size())) {
        return std::unexpected(
            refused("Cannot verify the original summary and export table ranges"));
    }
    BinaryWriter summary_writer(package.byte_swapped);
    const Status summary_written = write_package_summary(summary_writer, original_summary);
    if (!summary_written ||
        !std::ranges::equal(summary_writer.view(), original.first(summary_range.end))) {
        return std::unexpected(refused("The original summary is not an exact canonical encoding"));
    }
    BinaryReader reader(original, package.byte_swapped);
    ExportTable table;
    Diagnostics diagnostics;
    std::uint64_t end = 0;
    const Status read =
        table.read(reader, original_summary.export_count, original_summary.export_offset,
                   original_summary.versions, original_names, header_size, package.limits,
                   diagnostics, end, original_summary.import_count);
    if (!read || end != export_range.end) {
        return std::unexpected(refused("The original export table could not be consumed exactly"));
    }
    BinaryWriter raw(package.byte_swapped);
    const Status written = table.write(raw, original_summary.versions);
    if (!written || !std::ranges::equal(
                        raw.view(), original.subspan(export_range.offset, export_range.size()))) {
        return std::unexpected(
            refused("The original export table is not an exact canonical encoding"));
    }
    return table;
}

/** Reads one endian-aware int32 from a bounded byte span at a byte offset. */
std::uint32_t wire_word(std::span<const std::uint8_t> bytes, std::size_t offset, bool swapped) {
    std::uint32_t value = 0U;
    for (std::size_t index = 0U; index < sizeof(std::uint32_t); ++index) {
        const std::size_t unit = swapped ? sizeof(std::uint32_t) - 1U - index : index;
        value |= static_cast<std::uint32_t>(bytes[offset + unit]) << (index * 8U);
    }
    return value;
}

/**
 * Allows only the two derived registry used-in-game TBitArrays to change while
 * requiring every other registry byte, including objects and extra dependencies,
 * to remain identical to the source bytes.
 */
Status verify_registry_bitarray_refresh(const Package& package,
                                        const std::vector<std::uint8_t>& blob,
                                        const SectionRange& range) {
    const std::span<const std::uint8_t> original(package.original_bytes);
    if (!package.registry_main_range.present || !package.registry_dep_range.present ||
        range.offset > original.size() || range.size() > original.size() - range.offset ||
        range.size() != blob.size()) {
        return std::unexpected(refused("Asset registry section changed while relocating"));
    }
    const std::uint64_t base = range.offset;
    const std::uint64_t main_size = package.registry_dep_range.offset - base;
    const std::uint64_t dep_start = package.registry_dep_range.offset - base;
    if (main_size == 0U || dep_start >= blob.size()) {
        return std::unexpected(refused("Asset registry section changed while relocating"));
    }
    const std::span<const std::uint8_t> source =
        original.subspan(static_cast<std::size_t>(base), static_cast<std::size_t>(range.size()));
    if (!std::ranges::equal(
            std::span<const std::uint8_t>(blob).first(static_cast<std::size_t>(dep_start)),
            source.first(static_cast<std::size_t>(dep_start)))) {
        return std::unexpected(refused("Asset registry main section changed while relocating"));
    }
    constexpr std::size_t kBitsSizeBytes = sizeof(std::uint32_t);
    constexpr std::uint32_t kBitsPerWord = 32U;
    const std::size_t expected_bits[2] = {package.imports.size(),
                                          package.soft_package_references.references.size()};
    std::size_t old_pos = static_cast<std::size_t>(dep_start);
    std::size_t new_pos = static_cast<std::size_t>(dep_start);
    for (std::size_t index = 0U; index < 2U; ++index) {
        if (old_pos + kBitsSizeBytes > source.size() || new_pos + kBitsSizeBytes > blob.size()) {
            return std::unexpected(refused("Asset registry bitset bounds are invalid"));
        }
        const std::uint32_t old_bits = wire_word(source, old_pos, package.byte_swapped);
        const std::uint32_t new_bits = wire_word(blob, new_pos, package.byte_swapped);
        const std::uint32_t new_words = (new_bits + kBitsPerWord - 1U) / kBitsPerWord;
        const std::uint32_t old_words = (old_bits + kBitsPerWord - 1U) / kBitsPerWord;
        if (new_bits != expected_bits[index] || new_bits < old_bits ||
            new_words > blob.size() - new_pos - kBitsSizeBytes ||
            old_words > source.size() - old_pos - kBitsSizeBytes) {
            return std::unexpected(refused("Asset registry bitset bounds are invalid"));
        }
        old_pos += kBitsSizeBytes + static_cast<std::size_t>(old_words) * kBitsSizeBytes;
        new_pos += kBitsSizeBytes + static_cast<std::size_t>(new_words) * kBitsSizeBytes;
    }
    if (old_pos > source.size() || new_pos > blob.size() ||
        source.size() - old_pos != blob.size() - new_pos ||
        !std::ranges::equal(std::span<const std::uint8_t>(blob).subspan(new_pos),
                            source.subspan(old_pos))) {
        return std::unexpected(refused("Asset registry dependencies changed while relocating"));
    }
    return {};
}

/** Validate that one unchanged section blob exactly reproduces original source bytes. */
Status check_preserved_blob(const Package& package, const std::vector<std::uint8_t>& blob,
                            const SectionRange& range, const char* name) {
    const std::span<const std::uint8_t> original(package.original_bytes);
    if (blob.size() != range.size()) {
        return std::unexpected(refused(name));
    }
    if (blob.empty()) {
        return {};
    }
    if (range.offset > original.size() || blob.size() > original.size() - range.offset ||
        !std::ranges::equal(blob, original.subspan(static_cast<std::size_t>(range.offset),
                                                   static_cast<std::size_t>(blob.size())))) {
        return std::unexpected(refused(name));
    }
    return {};
}

/**
 * Confirm every unedited header section is byte-preserved and the name table
 * only appends entries while keeping every original prefix byte intact.
 */
struct PreservedSection {
    const char* name;
    const std::vector<std::uint8_t>* blob;
    const SectionRange* range;
    bool present;
    std::uint64_t mask_bit = 0U;
};

Status check_preserved_header_sections(const Package& package, const HeaderBlobs& blobs) {
    const std::uint64_t rebuilt_mask =
        reconstruction_active(package) ? package.reconstruction.rebuilt_sections_mask : 0U;
    const auto rebuilt = [&](std::uint64_t bit) { return (rebuilt_mask & bit) != 0U; };
    const std::span<const std::uint8_t> original(package.original_bytes);
    if (!rebuilt(reconstruction_section::names)) {
        const std::uint64_t name_size = package.name_range.size();
        if (name_size > blobs.names.size() || name_size > original.size() ||
            package.name_range.offset > original.size() - name_size ||
            !std::ranges::equal(
                original.subspan(static_cast<std::size_t>(package.name_range.offset),
                                 static_cast<std::size_t>(name_size)),
                std::span<const std::uint8_t>(blobs.names).first(name_size))) {
            return std::unexpected(refused("The name table changed existing entries or ordering"));
        }
    }
    const PreservedSection sections[] = {
        {"Soft object path table changed while relocating", &blobs.soft_paths,
         &package.soft_path_range, blobs.has_soft_paths_field, reconstruction_section::soft_paths},
        {"Gatherable text section changed while relocating", &blobs.gatherable,
         &package.gatherable_range, blobs.has_gatherable_field, reconstruction_section::gatherable},
        {"Metadata section changed while relocating", &blobs.metadata, &package.metadata_range,
         blobs.has_metadata_field, reconstruction_section::metadata},
        {"Import table changed while relocating", &blobs.imports, &package.import_range,
         blobs.imports.size() == package.import_range.size(), reconstruction_section::imports},
        {"Depends map changed while relocating", &blobs.depends, &package.depends_range,
         blobs.depends_present && blobs.depends.size() == package.depends_range.size(),
         reconstruction_section::depends},
        {"Soft package references changed while relocating", &blobs.soft_refs,
         &package.soft_ref_range, blobs.has_soft_refs_field, reconstruction_section::soft_refs},
        {"Searchable names changed while relocating", &blobs.searchable, &package.searchable_range,
         blobs.has_searchable_field, reconstruction_section::searchable},
        {"Import type hierarchies changed while relocating", &blobs.ith, &package.ith_range,
         blobs.has_ith_field, reconstruction_section::import_type_hierarchies},
        {"Preload dependencies changed while relocating", &blobs.preload, &package.preload_range,
         blobs.has_preload_blob, 0U},
    };
    for (std::size_t index = 0U; index < sizeof(sections) / sizeof(sections[0]); ++index) {
        const PreservedSection& section = sections[index];
        if (section.mask_bit != 0U && rebuilt(section.mask_bit)) {
            continue;
        }
        if (!section.present) {
            if (!section.blob->empty()) {
                return std::unexpected(refused(section.name));
            }
            continue;
        }
        const Status same =
            check_preserved_blob(package, *section.blob, *section.range, section.name);
        if (!same) {
            return same;
        }
    }
    if (blobs.has_thumbnail) {
        if (!package.thumbnail_table_range.present ||
            blobs.thumbnail_placeholder.size() < package.thumbnail_table_range.size()) {
            return std::unexpected(refused("Thumbnail section shape is not proved"));
        }
        const std::uint64_t payload_total =
            blobs.thumbnail_placeholder.size() - package.thumbnail_table_range.size();
        if (payload_total > package.thumbnail_table_range.offset) {
            return std::unexpected(refused("Thumbnail payload region is not proved"));
        }
        const std::uint64_t section_start = package.thumbnail_table_range.offset - payload_total;
        BinaryWriter thumbnail_writer(package.byte_swapped);
        const Status thumbnail_status = blobs.thumbnails.write(thumbnail_writer, section_start);
        if (!thumbnail_status ||
            !check_preserved_blob(package, thumbnail_writer.bytes(),
                                  SectionRange{section_start,
                                               section_start + blobs.thumbnail_placeholder.size(),
                                               true},
                                  "Thumbnail section changed while relocating")) {
            return std::unexpected(refused("Thumbnail section changed while relocating"));
        }
    } else if (!blobs.thumbnail_placeholder.empty()) {
        return std::unexpected(refused("Thumbnail section presence changed while relocating"));
    }
    if (blobs.has_registry && !rebuilt(reconstruction_section::registry)) {
        SectionRange registry_range = package.registry_main_range;
        if (package.registry_dep_range.present &&
            package.registry_dep_range.end > registry_range.end) {
            registry_range.end = package.registry_dep_range.end;
        }
        // The dependency offset field is absolute; re-serialize at the original
        // section offset so relocation cannot disguise changed registry content.
        BinaryWriter registry_writer(package.byte_swapped);
        const Status registry_status = blobs.registry.write(
            registry_writer, package.summary.versions,
            static_cast<std::uint64_t>(package.summary.asset_registry_data_offset));
        if (!registry_status) {
            return std::unexpected(refused("Asset registry section could not be serialized"));
        }
        if (!check_preserved_blob(package, registry_writer.bytes(), registry_range,
                                  "Asset registry section changed while relocating")) {
            const Status refresh =
                verify_registry_bitarray_refresh(package, registry_writer.bytes(), registry_range);
            if (!refresh) {
                return refresh;
            }
        }
    } else if (!blobs.has_registry && !blobs.registry_placeholder.empty()) {
        return std::unexpected(refused("Asset registry presence changed while relocating"));
    }
    return {};
}

/** Validate that current entry fields match the original apart from allowed resize edits. */
bool exact_edit_metadata(const ExportEntry& original, const ExportEntry& current,
                         std::size_t payload_size, bool replaced) {
    ExportEntry expected = original;
    if (replaced) {
        expected.serial_size = static_cast<std::int64_t>(payload_size);
        expected.script_serialization_start_offset = current.script_serialization_start_offset;
        expected.script_serialization_end_offset = current.script_serialization_end_offset;
    }
    return current == expected;
}

/** Verify one emitted header span matches the independently computed blob bytes. */
Status check_header_blob(std::span<const std::uint8_t> header, std::uint64_t offset,
                         const std::vector<std::uint8_t>& blob, const char* name) {
    if (blob.empty()) {
        return {};
    }
    if (offset > header.size() || blob.size() > header.size() - offset ||
        !std::ranges::equal(blob, header.subspan(static_cast<std::size_t>(offset), blob.size()))) {
        return std::unexpected(refused(name));
    }
    return {};
}

} // namespace

ValueResult<ProvedObjectDisplacement>
prove_object_displacement(const Package& package, const HeaderBlobs& blobs,
                          const HeaderOffsets& offsets, bool using_original_layout,
                          std::span<const std::span<const std::uint8_t>> payloads) {
    const PackageSummary& summary = package.summary;
    const bool reconstructed = reconstruction_active(package);
    if (!package.loaded_from_source || package.programmatic ||
        summary.versions.legacy_file_version != GQualifiedLegacy ||
        summary.versions.ue4 != GQualifiedUE4 || summary.versions.ue5 != GQualifiedUE5 ||
        summary.versions.licensee != GQualifiedLicensee ||
        (!reconstructed && summary.package_flags != 0) ||
        !has_only_known_optional_header(package)) {
        return std::unexpected(
            refused("Relocation requires a stock canonical editor layout without opaque sections"));
    }
    const std::size_t count = payloads.size();
    const std::size_t original_count = package.original_export_offsets.size();
    if (count > GMaximumProofExports || package.original_export_sizes.size() != original_count ||
        (!reconstructed && original_count > count) || package.exports.size() != count ||
        package.export_payload_overrides.size() > count ||
        (package.loaded_export_append_proofs.size() > 0U &&
         package.loaded_export_append_proofs.size() < count) ||
        (reconstructed && package.reconstruction.export_rows.size() != count)) {
        return std::unexpected(
            refused("The export geometry is outside the displacement proof limits"));
    }
    if (reconstructed) {
        // Original rows must exist for every source row and be referenced by a
        // valid provenance record; each original row has at most one
        // original/modified owner while duplicates may share a source row.
        std::vector<bool> original_owned(original_count, false);
        for (const ExportRowProvenance& row : package.reconstruction.export_rows) {
            if (row.origin == ExportRowOrigin::appended) {
                continue;
            }
            if (row.original_index >= original_count) {
                return std::unexpected(
                    refused("Export reconstruction provenance references an unknown original row"));
            }
            if (row.origin != ExportRowOrigin::duplicated) {
                if (original_owned[row.original_index]) {
                    return std::unexpected(
                        refused("Two reconstructed rows claim the same original export row"));
                }
                original_owned[row.original_index] = true;
            }
        }
    }
    const ValueResult<PackageSummary> original_summary = read_original_summary(package);
    if (!original_summary) {
        return std::unexpected(
            refused("The original package summary could not be independently verified"));
    }
    const std::uint64_t header_size =
        static_cast<std::uint64_t>(original_summary->total_header_size);
    const std::uint64_t end = package.end_tag_offset;
    const std::span<const std::uint8_t> original(package.original_bytes);
    if (reconstructed && original_count > GMaximumProofExports) {
        return std::unexpected(refused("Original export inventory exceeds proof limits"));
    }
    if (original_summary->total_header_size <= 0 || header_size > end || end > original.size() ||
        package.original_bytes.size() < GEndTagBytes) {
        return std::unexpected(
            refused("The original header or body has an unproved region, bulk or trailer"));
    }
    const std::int64_t old_bulk = original_summary->bulk_data_start_offset;
    const bool old_bulk_bytes = old_bulk > 0 && static_cast<std::uint64_t>(old_bulk) < end;
    if (old_bulk > 0 && static_cast<std::uint64_t>(old_bulk) > end) {
        return std::unexpected(refused("Original bulk data offset exceeds the end tag"));
    }
    if (old_bulk_bytes && !package.bulk_region_override) {
        return std::unexpected(refused("Original bulk data or opaque tail bytes cannot be moved"));
    }
    const std::uint64_t expected_old_end =
        old_bulk_bytes ? static_cast<std::uint64_t>(old_bulk) : end;
    if (package.has_trailer) {
        if (original_summary->payload_toc_offset <= 0 ||
            static_cast<std::uint64_t>(original_summary->payload_toc_offset) !=
                end + GEndTagBytes ||
            end + GEndTagBytes > original.size() || !package.trailer.present ||
            package.trailer.offset != end + GEndTagBytes ||
            package.trailer.trailer_length != original.size() - (end + GEndTagBytes)) {
            return std::unexpected(refused("The original trailer placement is not canonical"));
        }
    } else {
        if (original_summary->payload_toc_offset > 0 || original.size() - end != GEndTagBytes) {
            return std::unexpected(refused("The original tail has unproved bytes or a trailer"));
        }
    }
    if (!header_is_exactly_covered(package, header_size)) {
        return std::unexpected(refused("The original header contains uninterpreted bytes"));
    }
    NameTable original_names;
    {
        BinaryReader source_reader(original, package.byte_swapped);
        Diagnostics original_diagnostics;
        std::uint64_t names_end = 0;
        const Status names_status =
            original_names.read(source_reader, original_summary->name_count,
                                original_summary->name_offset, original_summary->versions,
                                header_size, package.limits, original_diagnostics, names_end);
        if (!names_status) {
            return std::unexpected(refused("Original name table could not be read independently"));
        }
    }
    const ValueResult<ExportTable> baseline =
        read_exact_original_exports(package, *original_summary, original_names, header_size);
    if (!baseline) {
        return std::unexpected(baseline.error());
    }
    if ((*baseline).size() != original_count) {
        return std::unexpected(refused("The original and proposed export inventories differ"));
    }
    // Build an immutable source-context package so original payloads are proved
    // against the original name/import tables rather than edited candidate tables.
    Package source_context = package;
    source_context.exports = *baseline;
    {
        source_context.names = std::move(original_names);
        if (original_summary->import_count > 0) {
            BinaryReader import_reader(original, package.byte_swapped);
            ImportTable original_imports;
            Diagnostics import_diagnostics;
            std::uint64_t imports_end = 0;
            const Status imports_status = original_imports.read(
                import_reader, original_summary->import_count, original_summary->import_offset,
                original_summary->versions, source_context.names, header_size, package.limits,
                import_diagnostics, imports_end, original_summary->export_count);
            if (!imports_status) {
                return std::unexpected(
                    refused("Original import table could not be read independently"));
            }
            source_context.imports = std::move(original_imports);
        }
        if (original_summary->versions.ue5_at_least(ue5_version::kAddSoftObjectPathList) &&
            original_summary->soft_object_paths_count > 0) {
            BinaryReader soft_reader(original, package.byte_swapped);
            SoftObjectPathTable original_soft;
            Diagnostics soft_diagnostics;
            std::uint64_t soft_end = 0;
            const VersionView original_versions(original_summary->versions,
                                                original_summary->custom_versions);
            const Status soft_status = original_soft.read(
                soft_reader, original_summary->soft_object_paths_count,
                original_summary->soft_object_paths_offset, original_versions, source_context.names,
                header_size, package.limits, soft_diagnostics, soft_end);
            if (!soft_status) {
                return std::unexpected(
                    refused("Original soft object path table could not be read independently"));
            }
            source_context.soft_object_paths = std::move(original_soft);
        } else {
            source_context.soft_object_paths.entries.clear();
        }
    }
    HeaderBlobs baseline_blobs = blobs;
    baseline_blobs.imports = original_blob(original, package.import_range);
    baseline_blobs.depends = original_blob(original, package.depends_range);
    if (original_count > 0U && package.export_range.present) {
        BinaryWriter original_exports_writer(package.byte_swapped);
        const Status original_exports_written =
            baseline->write(original_exports_writer, original_summary->versions);
        if (!original_exports_written || (*baseline).empty() ||
            original_exports_writer.size() % (*baseline).size() != 0U) {
            return std::unexpected(refused("The original export row size is not uniform"));
        }
        const std::uint64_t row_size = original_exports_writer.size() / (*baseline).size();
        const std::uint64_t export_bytes = row_size * original_count;
        if (package.export_range.offset > original.size() ||
            export_bytes > original.size() - package.export_range.offset) {
            return std::unexpected(refused("The original export table range is invalid"));
        }
        baseline_blobs.exports_placeholder.assign(
            original.begin() + static_cast<std::ptrdiff_t>(package.export_range.offset),
            original.begin() +
                static_cast<std::ptrdiff_t>(package.export_range.offset + export_bytes));
    }
    const Status preserved = check_preserved_header_sections(package, baseline_blobs);
    if (!preserved) {
        return std::unexpected(preserved.error());
    }

    HeaderOffsets canonical;
    const Status layout =
        compute_canonical_layout(blobs, package, package.summary_range.end, canonical);
    if (!layout || !same_offsets(canonical, offsets)) {
        return std::unexpected(refused("The computed header placement is not canonical"));
    }
    if (package.offset_table.present) {
        const ValueResult<OffsetTableRebuildPlan> table = plan_offset_table_rebuild(
            package, blobs, using_original_layout, package.summary_range.end);
        if (!table || table->table_offset != offsets.offset_table_offset ||
            table->table_size != offsets.offset_table_size) {
            return std::unexpected(refused("The offset table cannot be rebuilt canonically"));
        }
    }

    ProvedObjectDisplacement proof;
    proof.exports.reserve(count);
    proof.original_layout = using_original_layout;
    proof.layout = offsets;
    std::uint64_t old_cursor = header_size;
    std::uint64_t new_cursor = offsets.total_header_size;
    std::uint64_t proved_payload_bytes = 0U;
    if (reconstructed) {
        // Verify the full original export body geometry and prove every source
        // row that is removed, moved or retained by provenance.
        if (original_count > 0U) {
            for (std::size_t index = 0; index < original_count; ++index) {
                const std::int64_t old_size_signed = package.original_export_sizes[index];
                const std::int64_t old_offset_signed = package.original_export_offsets[index];
                if (old_size_signed <= 0 || old_offset_signed < 0 ||
                    static_cast<std::uint64_t>(old_offset_signed) != old_cursor ||
                    static_cast<std::uint64_t>(old_size_signed) > end - old_cursor) {
                    return std::unexpected(
                        refused("An original export has a gap or ambiguous span"));
                }
                const ExportEntry& before = (*baseline)[index];
                if (before.serial_size != old_size_signed ||
                    before.serial_offset != old_offset_signed) {
                    return std::unexpected(
                        refused("The original export table disagrees with original offsets"));
                }
                const std::span<const std::uint8_t> previous =
                    original.subspan(static_cast<std::size_t>(old_cursor),
                                     static_cast<std::size_t>(old_size_signed));
                if (static_cast<std::uint64_t>(old_size_signed) > GMaximumProofPayloadBytes ||
                    proved_payload_bytes >
                        GMaximumProofPayloadBytes - static_cast<std::uint64_t>(old_size_signed)) {
                    return std::unexpected(
                        refused("Original export rows exceed proof byte limits"));
                }
                proved_payload_bytes += static_cast<std::uint64_t>(old_size_signed);
                const Status old_proved =
                    prove_relocatable_export(source_context, before, previous);
                if (!old_proved) {
                    return std::unexpected(
                        refused("An original export is not proved offset-independent"));
                }
                old_cursor += static_cast<std::uint64_t>(old_size_signed);
            }
            if (old_cursor != expected_old_end) {
                return std::unexpected(refused("The original export payloads do not end at the end "
                                               "tag or proved bulk region"));
            }
        }
    }
    for (std::size_t index = 0; index < count; ++index) {
        const bool is_original = reconstructed ? package.reconstruction.export_rows[index].origin !=
                                                     ExportRowOrigin::appended
                                               : index < original_count;
        const ExportEntry& current = package.exports[index];
        const bool replaced = is_original && index < package.export_payload_overrides.size() &&
                              package.export_payload_overrides[index].has_value();
        const std::uint64_t new_size = payloads[index].size();
        if (!reconstructed && new_size > GMaximumProofPayloadBytes) {
            return std::unexpected(refused("An appended or moved export exceeds proof limits"));
        }
        if (!reconstructed) {
            if (proved_payload_bytes > GMaximumProofPayloadBytes - new_size) {
                return std::unexpected(refused("An export row exceeds proof byte limits"));
            }
            proved_payload_bytes += new_size;
        }
        if (reconstructed) {
            if (new_size == 0U || new_size > GMaximumProofPayloadBytes ||
                proved_payload_bytes > GMaximumProofPayloadBytes - new_size) {
                return std::unexpected(refused("An export row exceeds proof byte limits"));
            }
            proved_payload_bytes += new_size;
        }
        if (reconstructed && is_original) {
            const ExportRowProvenance& provenance = package.reconstruction.export_rows[index];
            const ExportEntry& before = (*baseline)[provenance.original_index];
            const std::uint64_t old_size_signed = static_cast<std::uint64_t>(
                package.original_export_sizes[provenance.original_index]);
            const std::uint64_t old_offset_signed = static_cast<std::uint64_t>(
                package.original_export_offsets[provenance.original_index]);
            const std::span<const std::uint8_t> previous =
                original.subspan(static_cast<std::size_t>(old_offset_signed),
                                 static_cast<std::size_t>(old_size_signed));
            if (provenance.origin == ExportRowOrigin::original) {
                if (!exact_edit_metadata(before, current, new_size, replaced)) {
                    return std::unexpected(refused(
                        "An original export changed entry fields without modification provenance"));
                }
                if (replaced) {
                    const Status new_proved =
                        prove_relocatable_export(package, current, payloads[index]);
                    if (!new_proved) {
                        return std::unexpected(
                            refused("A replacement export is not proved offset-independent"));
                    }
                } else {
                    const std::uint32_t original_index = provenance.original_index;
                    if (original_index < package.original_export_offsets.size() &&
                        package.original_export_offsets[original_index] == current.serial_offset &&
                        package.original_export_sizes[original_index] == current.serial_size) {
                        // Unmoved original bytes must be identical.
                        if (!std::ranges::equal(previous, payloads[index])) {
                            return std::unexpected(refused("An unrelated export's bytes changed"));
                        }
                    } else {
                        if (!std::ranges::equal(previous, payloads[index])) {
                            return std::unexpected(refused("A relocated original export changed "
                                                           "payload bytes without override"));
                        }
                    }
                }
            } else if (provenance.origin == ExportRowOrigin::modified) {
                const Status new_proved =
                    prove_relocatable_export(package, current, payloads[index]);
                if (!new_proved) {
                    return std::unexpected(
                        refused("A modified export is not proved offset-independent"));
                }
            } else {
                // duplicated: duplicate payload is either the original proved
                // bytes or a newly proved replacement (which carries an override).
                if (replaced) {
                    const Status new_proved =
                        prove_relocatable_export(package, current, payloads[index]);
                    if (!new_proved) {
                        return std::unexpected(
                            refused("A duplicated export is not proved offset-independent"));
                    }
                } else if (!std::ranges::equal(previous, payloads[index])) {
                    return std::unexpected(
                        refused("A duplicated export payload differs from its source"));
                }
            }
        } else if (!reconstructed && is_original) {
            const ExportEntry& before = (*baseline)[index];
            const std::int64_t old_size_signed = package.original_export_sizes[index];
            const std::int64_t old_offset_signed = package.original_export_offsets[index];
            if (old_size_signed <= 0 || old_offset_signed < 0 ||
                before.serial_size != old_size_signed ||
                before.serial_offset != old_offset_signed ||
                static_cast<std::uint64_t>(old_offset_signed) != old_cursor ||
                static_cast<std::uint64_t>(old_size_signed) > end - old_cursor ||
                !exact_edit_metadata(before, current, payloads[index].size(), replaced)) {
                return std::unexpected(
                    refused("An export has a gap, ambiguous span or changed entry fields"));
            }
            const std::uint64_t old_size = static_cast<std::uint64_t>(old_size_signed);
            const std::span<const std::uint8_t> previous = original.subspan(old_cursor, old_size);
            const Status old_proved = prove_relocatable_export(source_context, before, previous);
            if (!old_proved) {
                return std::unexpected(
                    refused("An original export is not entirely proved offset-independent"));
            }
            if (replaced) {
                const Status new_proved =
                    prove_relocatable_export(package, current, payloads[index]);
                if (!new_proved) {
                    return std::unexpected(
                        refused("A replacement export is not entirely proved offset-independent"));
                }
            } else if (!std::ranges::equal(previous, payloads[index])) {
                return std::unexpected(refused("An unrelated export's bytes changed"));
            }
            old_cursor += old_size;
        } else {
            const LoadedExportAppendProof append_proof =
                index < package.loaded_export_append_proofs.size()
                    ? package.loaded_export_append_proofs[index]
                    : LoadedExportAppendProof::none;
            if (reconstructed) {
                const Status new_proved =
                    prove_relocatable_export(package, current, payloads[index]);
                if (!new_proved) {
                    return std::unexpected(
                        refused("An appended export is not proved offset-independent"));
                }
            } else {
                if (append_proof != LoadedExportAppendProof::canonical_offset_independent_uobject) {
                    return std::unexpected(
                        refused("An appended export lacks the canonical offset-independent proof"));
                }
                const Status new_proved =
                    prove_offset_independent_uobject(package, current, payloads[index]);
                if (!new_proved) {
                    return std::unexpected(
                        refused("An appended export is not a proved offset-independent UObject"));
                }
            }
        }
        ExportEntry moved = current;
        moved.serial_offset = static_cast<std::int64_t>(new_cursor);
        moved.serial_size = static_cast<std::int64_t>(new_size);
        proof.exports.push_back(moved);
        new_cursor += new_size;
    }
    if (!reconstructed && old_cursor != expected_old_end) {
        return std::unexpected(refused(
            "The original export payloads do not end at the end tag or proved bulk region"));
    }
    proof.body_end = new_cursor;
    proof.bulk_region_size = package.bulk_region_override ? package.staged_bulk_region.size() : 0U;
    if (proof.bulk_region_size > std::numeric_limits<std::uint64_t>::max() - proof.body_end) {
        return std::unexpected(refused("Final bulk region end overflows uint64"));
    }
    return proof;
}

Status verify_object_displacement_header(const Package& package,
                                         const ProvedObjectDisplacement& proof,
                                         const HeaderBlobs& blobs,
                                         const ExportTable& actual_exports,
                                         std::uint64_t bulk_start, std::uint64_t end_tag,
                                         std::span<const std::uint8_t> header) {
    const std::uint64_t expected_end = proof.body_end + proof.bulk_region_size;
    if (!std::ranges::equal(actual_exports, proof.exports) || bulk_start != proof.body_end ||
        end_tag != expected_end || header.size() != proof.layout.total_header_size) {
        return std::unexpected(
            refused("The assembled export offsets and end do not match the proof"));
    }
    const SectionRange& summary_range = package.summary_range;
    if (summary_range.offset != 0 || summary_range.end > header.size()) {
        return std::unexpected(refused("The summary range exceeds the assembled header"));
    }
    PackageSummary expected = package.summary;
    std::int64_t expected_toc = package.summary.payload_toc_offset;
    if (package.has_trailer) {
        if (end_tag >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) - GEndTagBytes) {
            return std::unexpected(refused("Relocated trailer offset exceeds int64"));
        }
        expected_toc = static_cast<std::int64_t>(end_tag + GEndTagBytes);
    } else if (expected_toc > 0) {
        expected_toc = -1;
    }
    if (proof.body_end > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
        return std::unexpected(refused("Relocated bulk data offset exceeds int64"));
    }
    const Status summary_status = apply_final_layout_summary(
        package, blobs, proof.layout, actual_exports, proof.original_layout,
        static_cast<std::int64_t>(proof.body_end), expected_toc, expected);
    if (!summary_status) {
        return std::unexpected(summary_status.error());
    }
    BinaryWriter writer(package.byte_swapped);
    const Status written = write_package_summary(writer, expected);
    if (!written || !std::ranges::equal(writer.view(), header.first(summary_range.end))) {
        return std::unexpected(refused("Relocation would change other summary fields"));
    }
    BinaryWriter table_writer(package.byte_swapped);
    const Status table_written = actual_exports.write(table_writer, package.summary.versions);
    if (!table_written) {
        return std::unexpected(refused("The proved export table could not be serialized"));
    }
    const Status table_span =
        check_header_blob(header, proof.layout.export_offset, table_writer.bytes(),
                          "The written export table does not match proved coordinates");
    if (!table_span) {
        return std::unexpected(table_span.error());
    }
    if (package.offset_table.present) {
        std::vector<std::uint8_t> offset_table_blob;
        const Status offset_table_status =
            build_offset_table_blob(package, blobs, proof.layout, proof.body_end, proof.body_end,
                                    expected_end, offset_table_blob);
        if (!offset_table_status) {
            return std::unexpected(refused("The proved offset table could not be serialized"));
        }
        const Status offset_table_span =
            check_header_blob(header, proof.layout.offset_table_offset, offset_table_blob,
                              "The written offset table does not match proved coordinates");
        if (!offset_table_span) {
            return std::unexpected(offset_table_span.error());
        }
    }
    struct HeaderSpan {
        std::uint64_t offset;
        const std::vector<std::uint8_t>* blob;
        const char* name;
        bool present;
    };
    const HeaderSpan spans[] = {
        {proof.layout.name_offset, &blobs.names, "Written name table mismatches proof", true},
        {proof.layout.soft_path_offset, &blobs.soft_paths,
         "Written soft object path table mismatches proof", blobs.has_soft_paths_field},
        {proof.layout.gatherable_offset, &blobs.gatherable,
         "Written gatherable text mismatches proof", blobs.has_gatherable_field},
        {proof.layout.metadata_offset, &blobs.metadata, "Written metadata section mismatches proof",
         blobs.has_metadata_field},
        {proof.layout.import_offset, &blobs.imports, "Written import table mismatches proof", true},
        {proof.layout.depends_offset, &blobs.depends, "Written depends map mismatches proof",
         blobs.depends_present},
        {proof.layout.soft_ref_offset, &blobs.soft_refs,
         "Written soft package references mismatch proof", blobs.has_soft_refs_field},
        {proof.layout.searchable_offset, &blobs.searchable,
         "Written searchable names mismatch proof", blobs.has_searchable_field},
        {proof.layout.ith_offset, &blobs.ith, "Written import type hierarchies mismatch proof",
         blobs.has_ith_field},
        {proof.layout.world_tile_offset, &blobs.world_tile,
         "Written world tile info mismatches proof", blobs.has_world_tile},
        {proof.layout.preload_offset, &blobs.preload, "Written preload dependencies mismatch proof",
         blobs.has_preload_blob},
    };
    for (std::size_t index = 0U; index < sizeof(spans) / sizeof(spans[0]); ++index) {
        const HeaderSpan& span = spans[index];
        if (!span.present) {
            continue;
        }
        const Status checked = check_header_blob(header, span.offset, *span.blob, span.name);
        if (!checked) {
            return std::unexpected(checked.error());
        }
    }
    if (blobs.has_registry) {
        BinaryWriter registry_writer(package.byte_swapped);
        const Status registry_status = blobs.registry.write(
            registry_writer, package.summary.versions, proof.layout.registry_offset);
        if (!registry_status) {
            return std::unexpected(refused("The proved registry section could not be serialized"));
        }
        const Status checked =
            check_header_blob(header, proof.layout.registry_offset, registry_writer.bytes(),
                              "Written asset registry section mismatches proof");
        if (!checked) {
            return std::unexpected(checked.error());
        }
    }
    if (blobs.has_thumbnail) {
        BinaryWriter thumbnail_writer(package.byte_swapped);
        const Status thumbnail_status =
            blobs.thumbnails.write(thumbnail_writer, proof.layout.thumbnail_offset);
        if (!thumbnail_status) {
            return std::unexpected(refused("The proved thumbnail section could not be serialized"));
        }
        const Status checked =
            check_header_blob(header, proof.layout.thumbnail_offset, thumbnail_writer.bytes(),
                              "Written thumbnail section mismatches proof");
        if (!checked) {
            return std::unexpected(checked.error());
        }
    }
    return {};
}

} // namespace libuasset
