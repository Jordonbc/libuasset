#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "package.h"
#include "package_sections.h"
#include "package_summary.h"

namespace libuasset {

struct HeaderBlobs {
    std::vector<std::uint8_t> names;
    std::vector<std::uint8_t> soft_paths;
    std::vector<std::uint8_t> gatherable;
    std::vector<std::uint8_t> metadata;
    std::vector<std::uint8_t> imports;
    std::vector<std::uint8_t> exports_placeholder;
    std::vector<std::uint8_t> depends;
    std::vector<std::uint8_t> soft_refs;
    std::vector<std::uint8_t> searchable;
    std::vector<std::uint8_t> ith;
    std::vector<std::uint8_t> world_tile;
    std::vector<std::uint8_t> preload;
    std::vector<std::uint8_t> registry_placeholder;
    std::vector<std::uint8_t> thumbnail_placeholder;
    AssetRegistrySection registry;
    ThumbnailSection thumbnails;
    MetadataSection metadata_section;
    bool has_soft_paths_field = false;
    bool has_gatherable_field = false;
    bool has_metadata_field = false;
    bool has_soft_refs_field = false;
    bool has_searchable_field = false;
    bool has_ith_field = false;
    bool has_thumbnail = false;
    bool has_registry = false;
    bool has_world_tile = false;
    bool has_preload_blob = false;
    bool depends_present = false;
};

struct HeaderOffsets {
    std::uint64_t name_offset = 0;
    std::uint64_t soft_path_offset = 0;
    std::uint64_t gatherable_offset = 0;
    std::uint64_t metadata_offset = 0;
    std::uint64_t import_offset = 0;
    std::uint64_t export_offset = 0;
    std::uint64_t cell_export_offset = 0;
    std::uint64_t cell_import_offset = 0;
    std::uint64_t depends_offset = 0;
    std::uint64_t soft_ref_offset = 0;
    std::uint64_t searchable_offset = 0;
    std::uint64_t ith_offset = 0;
    std::uint64_t thumbnail_offset = 0;
    std::uint64_t registry_offset = 0;
    std::uint64_t world_tile_offset = 0;
    std::uint64_t preload_offset = 0;
    std::uint64_t total_header_size = 0;
};

Status build_names_blob(const Package& package, bool swapped, std::vector<std::uint8_t>& out);
Status build_section_blobs(const Package& package, bool swapped, HeaderBlobs& blobs);
Status compute_canonical_layout(const HeaderBlobs& blobs, const Package& package,
                                std::uint64_t summary_length, HeaderOffsets& offsets);
Status compute_original_layout(const Package& package, const HeaderBlobs& blobs,
                               std::uint64_t summary_length, HeaderOffsets& offsets);
Status check_unknown_header_bytes(const Package& package, std::uint64_t old_header_size);
Status check_unknown_tail_gaps(const Package& package, std::uint64_t old_header_size,
                               std::uint64_t old_export_end, std::uint64_t old_end_tag_offset);
Status get_payload_span(const Package& package, std::size_t export_index,
                        std::span<const std::uint8_t>& out);
bool normalize_programmatic_package(const Package& package, PackageSummary& summary,
                                    Diagnostics& diagnostics);

} // namespace libuasset
