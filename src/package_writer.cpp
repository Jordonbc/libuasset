#include "package_writer.h"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "package_sections.h"
#include "package_summary.h"
#include "package_tables.h"
#include "package_validation.h"
#include "saved_hash.h"
#include "versioning.h"

#include "package_writer_displacement.h"
#include "package_writer_layout.h"
#include "package_writer_slot.h"
#include "package_writer_spot.h"
#include "package_writer_spot_authoring.h"

namespace libuasset {

namespace {

/** Serialized package file tag size in bytes. */
constexpr std::uint64_t kPackageFileTagSize = sizeof(std::uint32_t);

/** Extra capacity reserved beyond the end tag when assembling output. */
constexpr std::size_t kOutputReserveSlack = 1024U;

/** Sentinel marking an absent optional offset. */
constexpr std::int64_t kAbsentOffset = -1;

/** Fixed header size of one serialized thumbnail payload. */
constexpr std::uint64_t kThumbnailPayloadHeaderSize = 12U;

std::uint64_t thumbnail_payload_serialized_size(const ThumbnailSection& section) {
    std::uint64_t total = 0;
    for (const ThumbnailTableEntry& entry : section.entries) {
        const std::uint64_t size =
            kThumbnailPayloadHeaderSize +
            static_cast<std::uint64_t>(entry.thumbnail.compressed_data.size());
        if (total > std::numeric_limits<std::uint64_t>::max() - size) {
            return std::numeric_limits<std::uint64_t>::max();
        }
        total += size;
    }
    return total;
}

} // namespace

ValueResult<std::vector<std::uint8_t>> serialize_original_buffer(const Package& package) {
    if (!package.loaded_from_source) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Package was not loaded from an original buffer"));
    }
    return package.original_bytes;
}

namespace {

/** Both writer entry points use the same serializer; stationary preflight never falls back. */
ValueResult<WriteResult> serialize_with_layout(const Package& package, const WriteOptions& options,
                                               bool require_stationary_source_layout) {
    const bool source = package.loaded_from_source;
    const bool swapped = package.byte_swapped;
    PackageSummary summary = package.summary;
    Diagnostics diagnostics = package.diagnostics;

    if ((summary.package_flags & package_flags::kUnversionedProperties) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_unversioned,
                       "Cannot serialize package with PKG_UnversionedProperties set"));
    }
    if ((summary.package_flags & package_flags::kForbiddenMask) != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_cooked,
                       "Cannot serialize package with cooked/filtered package flags set"));
    }
    if (summary.versions.is_unversioned_native()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_unversioned,
                                          "Cannot serialize package with zero global versions"));
    }
    if (package.offset_table.present) {
        const Status table_physical_status = validate_offset_table_physical_ranges(package);
        if (!table_physical_status) {
            Error table_error = table_physical_status.error();
            table_error.category = ErrorCategory::preservation;
            return std::unexpected(std::move(table_error));
        }
    }
    if (!source) {
        if (!normalize_programmatic_package(package, summary, diagnostics)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_compression,
                           "Cannot serialize programmatic package with compressed chunks/flags"));
        }
        const Status validation = validate_programmatic_package(package);
        if (!validation) {
            return std::unexpected(validation.error());
        }
    }
    if (summary.compression_flags != 0U || !summary.compressed_chunks.empty()) {
        return std::unexpected(
            make_error(ErrorCategory::unsupported_compression,
                       "Cannot serialize package with legacy compression fields set"));
    }
    if (!source) {
        summary.data_resource_offset = static_cast<std::int32_t>(kAbsentOffset);
    }
    summary.compression_flags = 0;
    summary.compressed_chunks.clear();

    HeaderBlobs blobs;
    Status status = build_section_blobs(package, swapped, blobs);
    if (!status) {
        return std::unexpected(status.error());
    }

    // Determine summary length using current summary fields (offsets do not
    // affect field lengths).
    std::uint64_t summary_length = 0;
    {
        BinaryWriter summary_writer(swapped);
        status = write_package_summary(summary_writer, summary);
        if (!status) {
            return std::unexpected(status.error());
        }
        summary_length = summary_writer.size();
    }

    const ValueResult<std::uint64_t> prefix = plan_primary_spot(package, summary, summary_length);
    if (!prefix) {
        return std::unexpected(prefix.error());
    }
    HeaderOffsets offsets;
    bool using_original_layout = false;
    if (source) {
        const Status original_status =
            compute_original_layout(package, blobs, summary_length, offsets);
        if (original_status) {
            using_original_layout = true;
        } else if (original_status.error().category != ErrorCategory::preservation) {
            return std::unexpected(original_status.error());
        }
    }
    if (!using_original_layout) {
        if (source) {
            status = check_unknown_header_bytes(
                package, static_cast<std::uint64_t>(package.summary.total_header_size));
            if (!status) {
                return std::unexpected(status.error());
            }
        }
        status = compute_canonical_layout(blobs, package, *prefix, offsets);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (offsets.total_header_size >
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "TotalHeaderSize exceeds int32 maximum"));
    }

    // Prepare export table entries and tail layout.
    ExportTable final_exports = package.exports;
    std::vector<std::span<const std::uint8_t>> payloads(final_exports.entries().size());
    for (std::size_t index = 0; index < payloads.size(); ++index) {
        status = get_payload_span(package, index, payloads[index]);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const std::uint64_t new_header_size = offsets.total_header_size;
    bool preserve_tail_positions = false;
    bool can_preserve_tail =
        source && payloads.size() == package.original_export_offsets.size() &&
        new_header_size == static_cast<std::uint64_t>(package.summary.total_header_size);
    if (can_preserve_tail) {
        for (std::size_t index = 0; index < payloads.size(); ++index) {
            if (package.original_export_sizes[index] < 0 ||
                static_cast<std::uint64_t>(package.original_export_sizes[index]) !=
                    payloads[index].size()) {
                can_preserve_tail = false;
                break;
            }
        }
    }
    if (source && require_stationary_source_layout &&
        (!using_original_layout || !can_preserve_tail)) {
        return std::unexpected(
            make_error(ErrorCategory::preservation,
                       "This edit requires the original source header, export and tail positions",
                       "package-writer"));
    }
    // Use the first out-of-range export index as an explicit no-plan sentinel.
    const std::size_t no_pinned_shrink = payloads.size();
    const std::size_t pinned_shrink =
        !can_preserve_tail && using_original_layout && !options.allow_opaque_export_relocation
            ? find_pinned_export_shrink(package, payloads).value_or(no_pinned_shrink)
            : no_pinned_shrink;
    const bool use_pinned_shrink = pinned_shrink < no_pinned_shrink;
    preserve_tail_positions = can_preserve_tail || use_pinned_shrink;
    std::optional<SpotResizePlan> spot_plan;
    if (package.offset_table.present && !preserve_tail_positions) {
        const ValueResult<SpotResizePlan> plan =
            plan_spot_resize(package, offsets, using_original_layout);
        if (!plan) {
            return std::unexpected(plan.error());
        }
        spot_plan = *plan;
    }

    std::optional<ProvedObjectDisplacement> displacement;
    std::vector<std::uint8_t> pre_bulk_gap;
    std::vector<std::uint8_t> bulk_region;
    std::uint64_t new_bulk_start = 0;
    std::uint64_t new_end_tag_offset = 0;
    std::int64_t new_payload_toc_offset = summary.payload_toc_offset;

    if (preserve_tail_positions) {
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            final_exports.entries()[index].serial_offset = package.original_export_offsets[index];
            final_exports.entries()[index].serial_size =
                pinned_shrink == index ? static_cast<std::int64_t>(payloads[index].size())
                                       : package.original_export_sizes[index];
            if (payloads[index].size() !=
                static_cast<std::size_t>(final_exports.entries()[index].serial_size)) {
                return std::unexpected(
                    make_error(ErrorCategory::internal_error, "Export payload size mismatch"));
            }
        }
        new_bulk_start = summary.bulk_data_start_offset >= 0
                             ? static_cast<std::uint64_t>(summary.bulk_data_start_offset)
                             : 0;
        new_end_tag_offset = package.end_tag_offset;
        if (package.has_trailer) {
            new_payload_toc_offset = package.summary.payload_toc_offset;
        } else {
            new_payload_toc_offset = package.summary.payload_toc_offset <= 0
                                         ? package.summary.payload_toc_offset
                                         : kAbsentOffset;
        }
    } else {
        std::uint64_t cursor = new_header_size;
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            const std::uint64_t new_offset = cursor;
            const std::uint64_t size = payloads[index].size();
            const bool overridden = index < package.export_payload_overrides.size() &&
                                    package.export_payload_overrides[index].has_value();
            if (source && !overridden && index < package.original_export_offsets.size()) {
                const std::int64_t old_offset = package.original_export_offsets[index];
                const std::int64_t old_size = package.original_export_sizes[index];
                if (old_offset < 0 || static_cast<std::uint64_t>(old_offset) != new_offset) {
                    if (!options.allow_opaque_export_relocation && !displacement &&
                        (old_size != 0 || size != 0)) {
                        ValueResult<ProvedObjectDisplacement> plan = prove_object_displacement(
                            package, blobs, offsets, using_original_layout, payloads);
                        if (!plan) {
                            return std::unexpected(make_error(
                                ErrorCategory::preservation,
                                "Relocating unmodified export " + std::to_string(index) +
                                    " without a complete proof is unsafe: " + plan.error().message,
                                "package-writer", new_offset));
                        }
                        displacement = std::move(*plan);
                    }
                }
            }
            if (cursor > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) ||
                size >
                    static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) - cursor) {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument, "Export offsets exceed int64"));
            }
            final_exports.entries()[index].serial_offset = static_cast<std::int64_t>(cursor);
            final_exports.entries()[index].serial_size = static_cast<std::int64_t>(size);
            cursor += size;
        }
        const std::uint64_t exports_end = cursor;
        if (source) {
            const std::uint64_t old_header_size =
                static_cast<std::uint64_t>(package.summary.total_header_size);
            const std::uint64_t old_end_tag = package.end_tag_offset;
            const std::uint64_t old_bulk_start =
                package.summary.bulk_data_start_offset >= 0
                    ? static_cast<std::uint64_t>(package.summary.bulk_data_start_offset)
                    : 0;
            std::uint64_t old_export_end = old_header_size;
            for (std::size_t index = 0; index < package.original_export_offsets.size(); ++index) {
                const std::int64_t offset = package.original_export_offsets[index];
                const std::int64_t size = package.original_export_sizes[index];
                if (offset < 0 || size < 0) {
                    return std::unexpected(make_error(ErrorCategory::preservation,
                                                      "Original export range is invalid"));
                }
                const std::uint64_t end =
                    static_cast<std::uint64_t>(offset) + static_cast<std::uint64_t>(size);
                if (end > old_export_end) {
                    old_export_end = end;
                }
            }
            if (old_export_end > old_end_tag || old_end_tag > package.original_bytes.size()) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Original tail layout is invalid"));
            }
            std::uint64_t gap_start = old_export_end;
            std::uint64_t gap_end = old_export_end;
            std::uint64_t bulk_begin = old_export_end;
            if (old_bulk_start != 0) {
                if (old_bulk_start < old_export_end || old_bulk_start > old_end_tag) {
                    return std::unexpected(make_error(
                        ErrorCategory::preservation,
                        "Original BulkDataStartOffset is inconsistent with export bounds"));
                }
                gap_end = old_bulk_start;
                bulk_begin = old_bulk_start;
            }
            status = check_unknown_tail_gaps(package, old_header_size, old_export_end, old_end_tag);
            if (!status) {
                return std::unexpected(status.error());
            }
            pre_bulk_gap.assign(
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(gap_start),
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(gap_end));
            bulk_region.assign(
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(bulk_begin),
                package.original_bytes.begin() + static_cast<std::ptrdiff_t>(old_end_tag));
            if (!options.allow_opaque_export_relocation &&
                (!pre_bulk_gap.empty() || !bulk_region.empty())) {
                return std::unexpected(make_error(
                    ErrorCategory::preservation,
                    "Relocating nonempty opaque bytes between exports and the end tag is unsafe "
                    "without decoding their absolute offset references; preserving tail positions "
                    "or explicitly allowing opaque relocation is required",
                    "package-writer", old_export_end));
            }
        }
        new_bulk_start = exports_end + pre_bulk_gap.size();
        new_end_tag_offset = new_bulk_start + bulk_region.size();
        if (package.has_trailer) {
            new_payload_toc_offset =
                static_cast<std::int64_t>(new_end_tag_offset + kPackageFileTagSize);
        } else {
            new_payload_toc_offset =
                summary.payload_toc_offset <= 0 ? summary.payload_toc_offset : kAbsentOffset;
        }
    }

    // Populate summary with final layout values.
    summary.name_count = static_cast<std::int32_t>(package.names.entries().size());
    summary.name_offset = static_cast<std::int32_t>(offsets.name_offset);
    if (blobs.has_soft_paths_field) {
        summary.soft_object_paths_count =
            static_cast<std::int32_t>(package.soft_object_paths.entries.size());
        summary.soft_object_paths_offset = static_cast<std::int32_t>(offsets.soft_path_offset);
    }
    if (blobs.has_gatherable_field) {
        summary.gatherable_text_data_count =
            static_cast<std::int32_t>(package.gatherable_text.entries.size());
        summary.gatherable_text_data_offset = static_cast<std::int32_t>(offsets.gatherable_offset);
    }
    if (blobs.has_metadata_field) {
        summary.metadata_offset = static_cast<std::int32_t>(offsets.metadata_offset);
    } else {
        summary.metadata_offset = source ? static_cast<std::int32_t>(offsets.metadata_offset) : 0;
    }
    summary.import_count = static_cast<std::int32_t>(package.imports.entries().size());
    summary.import_offset = static_cast<std::int32_t>(offsets.import_offset);
    summary.export_count = static_cast<std::int32_t>(final_exports.entries().size());
    summary.export_offset = static_cast<std::int32_t>(offsets.export_offset);
    if (summary.versions.ue5_at_least(ue5_version::kVerseCells)) {
        summary.cell_export_count = 0;
        summary.cell_import_count = 0;
        summary.cell_export_offset = static_cast<std::int32_t>(offsets.cell_export_offset);
        summary.cell_import_offset = static_cast<std::int32_t>(offsets.cell_import_offset);
    }
    summary.depends_offset = static_cast<std::int32_t>(offsets.depends_offset);
    if (summary.versions.ue4_at_least(ue4_version::kSoftPackageReferences)) {
        summary.soft_package_references_count =
            static_cast<std::int32_t>(package.soft_package_references.references.size());
        summary.soft_package_references_offset = static_cast<std::int32_t>(offsets.soft_ref_offset);
    }
    if (summary.versions.ue4_at_least(ue4_version::kSearchableNames)) {
        summary.searchable_names_offset = static_cast<std::int32_t>(offsets.searchable_offset);
    }
    if (blobs.has_thumbnail && !using_original_layout) {
        const std::uint64_t payload_bytes = thumbnail_payload_serialized_size(blobs.thumbnails);
        if (offsets.thumbnail_offset >
                static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) ||
            payload_bytes > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) -
                                offsets.thumbnail_offset) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Thumbnail table offset exceeds int32"));
        }
        summary.thumbnail_table_offset =
            static_cast<std::int32_t>(offsets.thumbnail_offset + payload_bytes);
    } else {
        summary.thumbnail_table_offset = static_cast<std::int32_t>(offsets.thumbnail_offset);
    }
    if (summary.versions.ue5_at_least(ue5_version::kImportTypeHierarchies)) {
        summary.import_type_hierarchies_count =
            static_cast<std::int32_t>(package.import_type_hierarchies.entries.size());
        summary.import_type_hierarchies_offset = static_cast<std::int32_t>(offsets.ith_offset);
    }
    summary.asset_registry_data_offset = static_cast<std::int32_t>(offsets.registry_offset);
    summary.bulk_data_start_offset = static_cast<std::int64_t>(new_bulk_start);
    if (summary.versions.ue4_at_least(ue4_version::kWorldLevelInfo)) {
        summary.world_tile_info_data_offset = static_cast<std::int32_t>(offsets.world_tile_offset);
    }
    if (summary.versions.ue4_at_least(ue4_version::kPreloadDependencies)) {
        if (!using_original_layout || summary.preload_dependency_count > 0) {
            summary.preload_dependency_offset = static_cast<std::int32_t>(offsets.preload_offset);
        } else {
            summary.preload_dependency_offset = package.summary.preload_dependency_offset;
        }
    }
    summary.total_header_size = static_cast<std::int32_t>(offsets.total_header_size);
    if (summary.versions.ue5_at_least(ue5_version::kPayloadToc)) {
        summary.payload_toc_offset = new_payload_toc_offset;
    }

    // Build final summary blob.
    std::uint64_t saved_hash_offset = 0;
    std::vector<std::uint8_t> summary_blob;
    {
        BinaryWriter writer(swapped);
        status = write_package_summary(writer, summary, &saved_hash_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        summary_blob = writer.take_bytes();
    }
    if (summary_blob.size() != summary_length) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error,
                       "Summary placeholder length does not match final summary length"));
    }
    summary.saved_hash_offset = saved_hash_offset;

    // Build final export table, registry and thumbnail blobs with final offsets.
    std::vector<std::uint8_t> exports_blob;
    {
        BinaryWriter writer(swapped);
        status = final_exports.write(writer, summary.versions);
        if (!status) {
            return std::unexpected(status.error());
        }
        exports_blob = writer.take_bytes();
    }
    if (exports_blob.size() != blobs.exports_placeholder.size()) {
        return std::unexpected(make_error(ErrorCategory::internal_error,
                                          "Export table length changed between passes"));
    }

    std::vector<std::uint8_t> registry_blob;
    if (blobs.has_registry) {
        BinaryWriter writer(swapped);
        status = blobs.registry.write(writer, summary.versions, offsets.registry_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        registry_blob = writer.take_bytes();
        if (registry_blob.size() != blobs.registry_placeholder.size()) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Registry blob length changed"));
        }
    }
    std::vector<std::uint8_t> thumbnail_blob;
    if (blobs.has_thumbnail && !using_original_layout) {
        BinaryWriter writer(swapped);
        status = blobs.thumbnails.write(writer, offsets.thumbnail_offset);
        if (!status) {
            return std::unexpected(status.error());
        }
        thumbnail_blob = writer.take_bytes();
        if (thumbnail_blob.size() != blobs.thumbnail_placeholder.size()) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Thumbnail blob length changed"));
        }
    }

    // Build header bytes.
    std::vector<std::uint8_t> header;
    if (using_original_layout) {
        if (package.summary.total_header_size <= 0 ||
            static_cast<std::size_t>(package.summary.total_header_size) >
                package.original_bytes.size()) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Original header range is invalid"));
        }
        header.assign(package.original_bytes.begin(),
                      package.original_bytes.begin() +
                          static_cast<std::ptrdiff_t>(package.summary.total_header_size));
    } else {
        header.assign(static_cast<std::size_t>(offsets.total_header_size), 0);
    }
    if (summary_blob.size() > header.size()) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "Summary exceeds header buffer"));
    }
    std::copy(summary_blob.begin(), summary_blob.end(), header.begin());
    if (package.write_primary_spot) {
        status = emit_primary_spot(summary, offsets, blobs, new_bulk_start, swapped, header);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    const auto write_at = [&](std::uint64_t offset, const std::vector<std::uint8_t>& blob) {
        if (blob.empty()) {
            return;
        }
        if (offset > header.size() || blob.size() > header.size() - offset) {
            return;
        }
        std::copy(blob.begin(), blob.end(), header.begin() + static_cast<std::ptrdiff_t>(offset));
    };
    write_at(offsets.name_offset, blobs.names);
    if (blobs.has_soft_paths_field) {
        write_at(offsets.soft_path_offset, blobs.soft_paths);
    }
    if (blobs.has_gatherable_field) {
        write_at(offsets.gatherable_offset, blobs.gatherable);
    }
    if (blobs.has_metadata_field) {
        write_at(offsets.metadata_offset, blobs.metadata);
    }
    write_at(offsets.import_offset, blobs.imports);
    write_at(offsets.export_offset, exports_blob);
    if (blobs.depends_present) {
        write_at(offsets.depends_offset, blobs.depends);
    }
    if (blobs.has_soft_refs_field) {
        write_at(offsets.soft_ref_offset, blobs.soft_refs);
    }
    if (blobs.has_searchable_field) {
        write_at(offsets.searchable_offset, blobs.searchable);
    }
    if (blobs.has_ith_field) {
        write_at(offsets.ith_offset, blobs.ith);
    }
    if (blobs.has_thumbnail && !using_original_layout) {
        write_at(offsets.thumbnail_offset, thumbnail_blob);
    }
    if (blobs.has_registry) {
        write_at(offsets.registry_offset, registry_blob);
    }
    if (blobs.has_world_tile) {
        write_at(offsets.world_tile_offset, blobs.world_tile);
    }
    if (blobs.has_preload_blob) {
        write_at(offsets.preload_offset, blobs.preload);
    }

    if (spot_plan) {
        status = finish_spot_resize(package, *spot_plan, final_exports, new_end_tag_offset, header);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    if (use_pinned_shrink) {
        status = verify_pinned_shrink_header(package, final_exports, pinned_shrink, header);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    if (displacement) {
        status = verify_object_displacement_header(package, *displacement, final_exports,
                                                   new_bulk_start, new_end_tag_offset, header);
        if (!status) {
            return std::unexpected(status.error());
        }
    }

    // Build output body.
    std::vector<std::uint8_t> output;
    output.reserve(static_cast<std::size_t>(new_end_tag_offset) + kPackageFileTagSize +
                   kOutputReserveSlack);
    output.insert(output.end(), header.begin(), header.end());

    BinaryWriter tag_writer(swapped);
    tag_writer.write_u32(kPackageFileTag);
    const std::vector<std::uint8_t> end_tag_bytes = tag_writer.bytes();

    if (preserve_tail_positions) {
        const std::uint64_t old_header_size =
            static_cast<std::uint64_t>(package.summary.total_header_size);
        const std::uint64_t old_end_tag = package.end_tag_offset;
        if (old_header_size > package.original_bytes.size() ||
            old_end_tag > package.original_bytes.size() || old_end_tag < old_header_size) {
            return std::unexpected(
                make_error(ErrorCategory::preservation, "Original tail range is invalid"));
        }
        output.insert(output.end(),
                      package.original_bytes.begin() + static_cast<std::ptrdiff_t>(old_header_size),
                      package.original_bytes.begin() + static_cast<std::ptrdiff_t>(old_end_tag));
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            const std::int64_t offset = final_exports.entries()[index].serial_offset;
            const std::int64_t size = final_exports.entries()[index].serial_size;
            if (offset < 0 || size < 0 || static_cast<std::uint64_t>(offset) < new_header_size ||
                static_cast<std::uint64_t>(offset) + static_cast<std::uint64_t>(size) >
                    output.size()) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Export payload range is invalid"));
            }
            const std::uint64_t payload_offset = static_cast<std::uint64_t>(offset);
            const std::uint64_t payload_end = payload_offset + static_cast<std::uint64_t>(size);
            for (std::size_t table_index = 0U;
                 table_index < package.offset_table.table_ranges.size(); ++table_index) {
                const OffsetTableRange& table_range =
                    package.offset_table.table_ranges[table_index];
                if (payload_offset < table_range.end && table_range.offset < payload_end) {
                    return std::unexpected(make_error(
                        ErrorCategory::preservation,
                        "Export payload replacement would overwrite an offset table range",
                        "package-writer", payload_offset,
                        "offset-table.ranges[" + std::to_string(table_index) + "].Span",
                        "offset-table=[" + std::to_string(table_range.offset) + ", " +
                            std::to_string(table_range.end) + ")|export=[" +
                            std::to_string(payload_offset) + ", " + std::to_string(payload_end) +
                            ")"));
                }
            }
            std::copy(payloads[index].begin(), payloads[index].end(),
                      output.begin() + static_cast<std::ptrdiff_t>(offset));
            if (pinned_shrink == index) {
                // Only the replaced export owns this unused suffix.
                const std::size_t original_size =
                    static_cast<std::size_t>(package.original_export_sizes[index]);
                std::fill_n(output.begin() + static_cast<std::ptrdiff_t>(offset + size),
                            original_size - static_cast<std::size_t>(size), 0U);
            }
        }
        output.insert(output.end(), end_tag_bytes.begin(), end_tag_bytes.end());
        if (package.has_trailer) {
            const std::uint64_t old_toc =
                static_cast<std::uint64_t>(package.summary.payload_toc_offset);
            if (old_toc > package.original_bytes.size() || old_toc != output.size()) {
                return std::unexpected(make_error(ErrorCategory::preservation,
                                                  "Original trailer offset is inconsistent"));
            }
            output.insert(output.end(),
                          package.original_bytes.begin() + static_cast<std::ptrdiff_t>(old_toc),
                          package.original_bytes.end());
        }
    } else {
        for (std::size_t index = 0; index < final_exports.entries().size(); ++index) {
            const std::uint64_t expected =
                static_cast<std::uint64_t>(final_exports.entries()[index].serial_offset);
            if (output.size() != expected) {
                return std::unexpected(
                    make_error(ErrorCategory::internal_error, "Export offset assembly mismatch"));
            }
            output.insert(output.end(), payloads[index].begin(), payloads[index].end());
        }
        if (output.size() != new_bulk_start - pre_bulk_gap.size()) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Bulk start assembly mismatch"));
        }
        output.insert(output.end(), pre_bulk_gap.begin(), pre_bulk_gap.end());
        if (output.size() != new_bulk_start) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "Bulk gap assembly mismatch"));
        }
        output.insert(output.end(), bulk_region.begin(), bulk_region.end());
        if (output.size() != new_end_tag_offset) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "End tag offset assembly mismatch"));
        }
        output.insert(output.end(), end_tag_bytes.begin(), end_tag_bytes.end());
        if (package.has_trailer) {
            const std::uint64_t old_toc =
                static_cast<std::uint64_t>(package.summary.payload_toc_offset);
            if (old_toc > package.original_bytes.size()) {
                return std::unexpected(
                    make_error(ErrorCategory::preservation, "Original trailer range is invalid"));
            }
            output.insert(output.end(),
                          package.original_bytes.begin() + static_cast<std::ptrdiff_t>(old_toc),
                          package.original_bytes.end());
        }
    }

    if (summary.has_saved_hash) {
        if (saved_hash_offset + kSavedHashSize > output.size() ||
            saved_hash_offset + kSavedHashSize >
                static_cast<std::uint64_t>(summary.total_header_size)) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error, "SavedHash field is outside output"));
        }
        const SavedHashCoverage coverage =
            compute_saved_hash_coverage(summary, static_cast<std::uint64_t>(output.size()));
        if (!coverage.valid) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument, "SavedHash coverage range is invalid"));
        }
        const std::array<std::uint8_t, kSavedHashSize> digest =
            compute_saved_hash_digest(std::span<const std::uint8_t>(output.data(), output.size()),
                                      saved_hash_offset, coverage.coverage_end);
        std::copy(digest.begin(), digest.end(),
                  output.begin() + static_cast<std::ptrdiff_t>(saved_hash_offset));
    }

    WriteResult result;
    result.byte_identical_to_source = source && output == package.original_bytes;
    result.bytes = std::move(output);

    if (options.verify_after_write) {
        OpenOptions open_options;
        open_options.verify_saved_hash = options.verify_saved_hash && summary.has_saved_hash;
        open_options.source_name = "<serialized-package>";
        ValueResult<Package> reparsed = load_package_from_memory(result.bytes, open_options);
        if (!reparsed) {
            return std::unexpected(
                make_error(ErrorCategory::internal_error,
                           "Serialized package failed self-validation (" +
                               std::string(error_category_name(reparsed.error().category)) +
                               "): " + reparsed.error().message));
        }
    }
    return result;
}

} // namespace

ValueResult<WriteResult> serialize_package(const Package& package, const WriteOptions& options) {
    return serialize_with_layout(package, options, false);
}

ValueResult<WriteResult> serialize_stationary_package(const Package& package) {
    return serialize_with_layout(package, WriteOptions{}, true);
}

} // namespace libuasset
