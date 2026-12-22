#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "binary_types.h"
#include "error.h"
#include "limits.h"
#include "package_sections.h"
#include "package_summary.h"
#include "package_tables.h"
#include "versioning.h"

namespace libuasset {

struct SectionRange {
    std::uint64_t offset = 0;
    std::uint64_t end = 0;
    bool present = false;

    std::uint64_t size() const noexcept { return end >= offset ? end - offset : 0; }
};

struct OpenOptions {
    bool verify_saved_hash = false;
    ParseLimits limits{};
    std::string source_name;
};

struct Package {
    bool loaded_from_source = false;
    bool programmatic = false;
    bool modified = false;
    bool byte_swapped = false;
    std::vector<std::uint8_t> original_bytes;

    PackageSummary summary;
    NameTable names;
    SoftObjectPathTable soft_object_paths;
    GatherableTextSection gatherable_text;
    MetadataSection metadata;
    ImportTable imports;
    ExportTable exports;
    DependsMap depends_map;
    SoftPackageReferenceList soft_package_references;
    SearchableNamesSection searchable_names;
    ThumbnailSection thumbnails;
    AssetRegistrySection asset_registry;
    WorldTileInfoSection world_tile_info;
    ImportTypeHierarchySection import_type_hierarchies;
    std::vector<std::int32_t> preload_dependencies;
    OffsetTable offset_table;
    PackageTrailerInfo trailer;
    bool has_trailer = false;
    std::uint64_t end_tag_offset = 0;
    Diagnostics diagnostics;
    bool saved_hash_verified = false;

    SectionRange summary_range;
    SectionRange name_range;
    SectionRange soft_path_range;
    SectionRange gatherable_range;
    SectionRange metadata_range;
    SectionRange import_range;
    SectionRange export_range;
    SectionRange depends_range;
    SectionRange soft_ref_range;
    SectionRange searchable_range;
    SectionRange ith_range;
    SectionRange thumbnail_table_range;
    std::vector<SectionRange> thumbnail_payload_ranges;
    SectionRange registry_main_range;
    SectionRange registry_dep_range;
    SectionRange world_tile_range;
    SectionRange preload_range;

    std::vector<std::optional<std::vector<std::uint8_t>>> export_payload_overrides;
    std::vector<std::int64_t> original_export_offsets;
    std::vector<std::int64_t> original_export_sizes;

    std::size_t export_count() const noexcept { return exports.entries().size(); }
    std::size_t import_count() const noexcept { return imports.entries().size(); }
    std::size_t name_count() const noexcept { return names.entries().size(); }

    bool get_export_payload(std::uint32_t export_index,
                            std::span<const std::uint8_t>& out) const noexcept;
    Status set_export_payload(std::uint32_t export_index, std::span<const std::uint8_t> bytes,
                              std::int64_t script_start, std::int64_t script_end);
    Status set_package_flags(std::uint32_t flags);

    Status add_name(std::string_view utf8, std::uint32_t& out_index);
    Status add_import(const ImportEntry& entry, std::uint32_t& out_index);
    Status add_export(const ExportEntry& entry, std::span<const std::uint8_t> payload,
                      std::uint32_t& out_index);
};

ValueResult<Package> load_package_from_memory(std::span<const std::uint8_t> bytes,
                                              const OpenOptions& options);
ValueResult<Package> load_package_from_file(const std::filesystem::path& path,
                                            const OpenOptions& options);
ValueResult<Package> create_empty_package();

Status classify_package_path(const std::filesystem::path& path);
Status check_split_segments(const std::filesystem::path& path);

ValueResult<std::string> resolve_name_ref(const Package& package, const NameRef& reference);
ValueResult<std::string> resolve_object_path(const Package& package, std::int32_t package_index,
                                             std::string_view package_path_hint = {});

} // namespace libuasset
