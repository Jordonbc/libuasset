// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_summary.h"

namespace libuasset {

/**
 * Serialized header section blobs and presence flags used during writing.
 */
struct HeaderBlobs {
    /** Serialized name table blob. */
    std::vector<std::uint8_t> names;
    /** Serialized soft object path table blob. */
    std::vector<std::uint8_t> soft_paths;
    /** Serialized gatherable text section blob. */
    std::vector<std::uint8_t> gatherable;
    /** Serialized localization metadata section blob. */
    std::vector<std::uint8_t> metadata;
    /** Serialized import table blob. */
    std::vector<std::uint8_t> imports;
    /** Placeholder serialized export table blob (offsets patched later). */
    std::vector<std::uint8_t> exports_placeholder;
    /** Serialized depends map blob. */
    std::vector<std::uint8_t> depends;
    /** Serialized soft package reference list blob. */
    std::vector<std::uint8_t> soft_refs;
    /** Serialized searchable names section blob. */
    std::vector<std::uint8_t> searchable;
    /** Serialized import type hierarchy section blob. */
    std::vector<std::uint8_t> ith;
    /** Serialized world tile info section blob. */
    std::vector<std::uint8_t> world_tile;
    /** Serialized preload dependency blob. */
    std::vector<std::uint8_t> preload;
    /** Placeholder serialized asset registry section blob. */
    std::vector<std::uint8_t> registry_placeholder;
    /** Placeholder serialized thumbnail section blob. */
    std::vector<std::uint8_t> thumbnail_placeholder;
    /** Asset registry section copy used to build the blob. */
    AssetRegistrySection registry;
    /** Thumbnail section copy used to build the blob. */
    ThumbnailSection thumbnails;
    /** Metadata section copy used to build the blob. */
    MetadataSection metadata_section;
    /** True when the soft object path table field is serialized. */
    bool has_soft_paths_field = false;
    /** True when the gatherable text field is serialized. */
    bool has_gatherable_field = false;
    /** True when the metadata field is serialized. */
    bool has_metadata_field = false;
    /** True when the soft package reference field is serialized. */
    bool has_soft_refs_field = false;
    /** True when the searchable names field is serialized. */
    bool has_searchable_field = false;
    /** True when the import type hierarchy field is serialized. */
    bool has_ith_field = false;
    /** True when the thumbnail table field is serialized. */
    bool has_thumbnail = false;
    /** True when the asset registry field is serialized. */
    bool has_registry = false;
    /** True when the world tile info field is serialized. */
    bool has_world_tile = false;
    /** True when the preload dependency blob is serialized. */
    bool has_preload_blob = false;
    /** True when the depends map field is serialized. */
    bool depends_present = false;
};

/**
 * Computed header section file offsets for serialization.
 */
struct HeaderOffsets {
    /** Offset of the name table blob. */
    std::uint64_t name_offset = 0;
    /** Offset of the soft object path blob. */
    std::uint64_t soft_path_offset = 0;
    /** Offset of the gatherable text blob. */
    std::uint64_t gatherable_offset = 0;
    /** Offset of the metadata blob. */
    std::uint64_t metadata_offset = 0;
    /** Offset of the import table blob. */
    std::uint64_t import_offset = 0;
    /** Offset of the export table blob. */
    std::uint64_t export_offset = 0;
    /** Offset of the cell export table field (UE5). */
    std::uint64_t cell_export_offset = 0;
    /** Offset of the cell import table field (UE5). */
    std::uint64_t cell_import_offset = 0;
    /** Offset of the depends map blob. */
    std::uint64_t depends_offset = 0;
    /** Offset of the soft package reference blob. */
    std::uint64_t soft_ref_offset = 0;
    /** Offset of the searchable names blob. */
    std::uint64_t searchable_offset = 0;
    /** Offset of the import type hierarchy blob. */
    std::uint64_t ith_offset = 0;
    /** Offset of the thumbnail blob. */
    std::uint64_t thumbnail_offset = 0;
    /** Offset of the asset registry blob. */
    std::uint64_t registry_offset = 0;
    /** Offset of the world tile info blob. */
    std::uint64_t world_tile_offset = 0;
    /** Offset of the preload dependency blob. */
    std::uint64_t preload_offset = 0;
    /** Offset of the rebuilt primary offset table. */
    std::uint64_t offset_table_offset = 0;
    /** Serialized byte size of the rebuilt primary offset table. */
    std::uint64_t offset_table_size = 0;
    /** Total computed header size in bytes. */
    std::uint64_t total_header_size = 0;
};

/**
 * Serializes the name table into out using the requested byte order.
 */
Status build_names_blob(const Package& package, bool swapped, std::vector<std::uint8_t>& out);
/**
 * Serializes all supported header section blobs and sets their presence flags.
 *
 * Presence is derived from package versions and programmatic status.
 */
Status build_section_blobs(const Package& package, bool swapped, HeaderBlobs& blobs);
/**
 * Computes canonical offsets after the complete summary/offset-table prefix.
 */
Status compute_canonical_layout(const HeaderBlobs& blobs, const Package& package,
                                std::uint64_t header_prefix_size, HeaderOffsets& offsets);
/**
 * Attempts to preserve the source package's original header layout.
 *
 * Fails with preservation Error when the summary length or any section
 * size/presence differs from the source layout, or when the layout is
 * inconsistent.
 */
Status compute_original_layout(const Package& package, const HeaderBlobs& blobs,
                               std::uint64_t summary_length, HeaderOffsets& offsets);
/**
 * Rejects nonzero bytes in uninterpreted header gaps when relocating sections,
 * and rejects offset-table packages whose table would be invalidated.
 *
 * @param package Source package with original_bytes and section ranges.
 * @param old_header_size Original TotalHeaderSize.
 * @return Empty Status when relocation is safe, or preservation Error.
 */
Status check_unknown_header_bytes(const Package& package, std::uint64_t old_header_size);
/**
 * Rejects nonzero uninterpreted bytes in gaps between or after original export
 * payloads before relocating the export region.
 *
 * @param package Source package with original export offsets/sizes.
 * @param old_header_size Original TotalHeaderSize.
 * @param old_export_end End offset of the original export region.
 * @param old_end_tag_offset Original end-tag offset.
 * @return Empty Status when safe, or preservation Error.
 */
Status check_unknown_tail_gaps(const Package& package, std::uint64_t old_header_size,
                               std::uint64_t old_export_end, std::uint64_t old_end_tag_offset);
/**
 * Obtains the payload span for export_index with internal error checking.
 *
 * @param package Package providing export payloads.
 * @param export_index Export table index.
 * @param out Receives the payload span on success.
 * @return Empty Status on success, invalid_argument when unavailable, or
 *         internal_error when the index exceeds uint32 range.
 */
Status get_payload_span(const Package& package, std::size_t export_index,
                        std::span<const std::uint8_t>& out);
/**
 * Applies final header layout coordinates, counts and gated offsets to a
 * summary copy before it is serialized.
 *
 * Shared by the writer and relocation verification so both derive identical
 * summary fields from the same final layout and export table.
 *
 * @param package Source package providing section inventories and versions.
 * @param blobs Header section blobs providing presence and serialized sizes.
 * @param offsets Final computed header section offsets and header size.
 * @param final_exports Final export entries carrying payload offsets/sizes.
 * @param using_original_layout True when original header placement is preserved.
 * @param bulk_data_start_offset Final BulkDataStartOffset value.
 * @param payload_toc_offset Final PayloadTocOffset value when the field exists.
 * @param summary Summary copy updated in place.
 * @return Empty Status on success, or an invalid_argument error when a derived
 *         offset exceeds its field range.
 */
Status apply_final_layout_summary(const Package& package, const HeaderBlobs& blobs,
                                  const HeaderOffsets& offsets, const ExportTable& final_exports,
                                  bool using_original_layout, std::int64_t bulk_data_start_offset,
                                  std::int64_t payload_toc_offset, PackageSummary& summary);
/**
 * Normalizes summary counts, generation info, and version-gated flags for a
 * programmatic package before serialization.
 *
 * @param package Programmatic package being serialized.
 * @param summary Summary copy updated in place.
 * @param diagnostics Receives normalization diagnostics.
 * @return False when compression flags/chunks are present; true otherwise.
 */
bool normalize_programmatic_package(const Package& package, PackageSummary& summary,
                                    Diagnostics& diagnostics);

} // namespace libuasset
