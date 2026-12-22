#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "binary_io.hpp"
#include "error.hpp"
#include "limits.hpp"
#include "versioning.hpp"

namespace libuasset {

struct GenerationInfo {
    std::int32_t export_count = 0;
    std::int32_t name_count = 0;

    friend bool operator==(const GenerationInfo& left, const GenerationInfo& right) = default;
};

struct CompressedChunk {
    std::int32_t uncompressed_offset = 0;
    std::int32_t uncompressed_size = 0;
    std::int32_t compressed_offset = 0;
    std::int32_t compressed_size = 0;

    friend bool operator==(const CompressedChunk& left, const CompressedChunk& right) = default;
};

struct PackageSummary {
    std::uint32_t tag = kPackageFileTag;
    bool byte_swapped = false;

    std::int32_t raw_legacy_file_version = kCurrentLegacyFileVersion;
    LegacyFileVersionUnpacked legacy_unpacked;
    PackageFileVersion versions;
    CustomVersionContainer custom_versions;

    bool has_saved_hash = true;
    std::array<std::uint8_t, 20> saved_hash{};
    std::uint64_t saved_hash_offset = 0;

    bool has_legacy_guid = false;
    Guid legacy_guid;
    bool has_persistent_guid = false;
    Guid persistent_guid;
    bool has_owner_persistent_guid = false;
    Guid owner_persistent_guid;

    std::int32_t total_header_size = 0;
    FString package_name;
    std::uint32_t package_flags = 0;

    std::int32_t name_count = 0;
    std::int32_t name_offset = 0;
    std::int32_t soft_object_paths_count = 0;
    std::int32_t soft_object_paths_offset = 0;
    FString localization_id;
    std::int32_t gatherable_text_data_count = 0;
    std::int32_t gatherable_text_data_offset = 0;
    std::int32_t export_count = 0;
    std::int32_t export_offset = 0;
    std::int32_t import_count = 0;
    std::int32_t import_offset = 0;
    std::int32_t cell_export_count = 0;
    std::int32_t cell_export_offset = 0;
    std::int32_t cell_import_count = 0;
    std::int32_t cell_import_offset = 0;
    std::int32_t metadata_offset = 0;
    std::int32_t depends_offset = 0;
    std::int32_t soft_package_references_count = 0;
    std::int32_t soft_package_references_offset = 0;
    std::int32_t searchable_names_offset = 0;
    std::int32_t thumbnail_table_offset = 0;
    std::int32_t import_type_hierarchies_count = 0;
    std::int32_t import_type_hierarchies_offset = 0;

    std::int32_t generation_count = 0;
    std::vector<GenerationInfo> generations;

    bool has_saved_by_engine_version = false;
    EngineVersion saved_by_engine_version;
    bool has_legacy_engine_changelist = false;
    std::int32_t engine_changelist = 0;
    bool has_compatible_with_engine_version = false;
    EngineVersion compatible_with_engine_version;

    std::uint32_t compression_flags = 0;
    std::vector<CompressedChunk> compressed_chunks;
    std::uint32_t package_source = 0;

    std::vector<FString> additional_packages_to_cook;
    bool has_num_texture_allocations = false;
    std::int32_t num_texture_allocations = 0;

    std::int32_t asset_registry_data_offset = 0;
    std::int64_t bulk_data_start_offset = 0;
    std::int32_t world_tile_info_data_offset = 0;
    bool has_legacy_chunk_id = false;
    std::int32_t legacy_chunk_id = 0;
    std::vector<std::int32_t> chunk_ids;
    std::int32_t preload_dependency_count = -1;
    std::int32_t preload_dependency_offset = 0;
    std::int32_t names_referenced_from_export_data_count = 0;
    std::int64_t payload_toc_offset = -1;
    std::int32_t data_resource_offset = -1;

    std::uint64_t summary_end_offset = 0;
    std::uint64_t end_tag_offset = 0;

    std::uint32_t effective_package_flags() const noexcept {
        return package_flags & ~package_flags::kTransientMask;
    }
    bool is_filter_editor_only() const noexcept {
        return (package_flags & package_flags::kFilterEditorOnly) != 0;
    }
};

struct SummaryReadOptions {
    bool verify_saved_hash = false;
    std::string source_name;
};

ValueResult<PackageSummary> read_package_summary(BinaryReader& reader, const ParseLimits& limits,
                                                 const SummaryReadOptions& options);
Status write_package_summary(BinaryWriter& writer, const PackageSummary& summary,
                             std::uint64_t* saved_hash_offset = nullptr);

Status validate_package_summary(const PackageSummary& summary, std::uint64_t file_size,
                                const ParseLimits& limits, Diagnostics& diagnostics);

PackageSummary make_default_summary();

} // namespace libuasset
