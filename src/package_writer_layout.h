#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "package.h"
#include "package_sections.h"
#include "package_summary.h"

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
