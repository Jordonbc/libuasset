#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "binary_io.hpp"
#include "binary_types.hpp"
#include "error.hpp"
#include "limits.hpp"
#include "package_tables.hpp"
#include "versioning.hpp"

namespace libuasset {

struct SearchableNameEntry {
    std::int32_t package_index = 0;
    std::vector<NameRef> names;

    friend bool operator==(const SearchableNameEntry& left,
                           const SearchableNameEntry& right) = default;
};

struct SearchableNamesSection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    std::vector<SearchableNameEntry> entries;

    Status read(BinaryReader& reader, std::uint64_t section_offset, std::int32_t export_count,
                std::int32_t import_count, const NameTable& names, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);
    Status write(BinaryWriter& writer) const;
};

struct SoftPackageReferenceList {
    bool present = false;
    std::uint64_t offset = 0;
    std::vector<NameRef> references;

    Status read(BinaryReader& reader, std::int32_t count, std::int32_t section_offset,
                const NameTable& names, std::uint64_t header_limit, const ParseLimits& limits,
                Diagnostics& diagnostics, std::uint64_t& end_offset);
    Status write(BinaryWriter& writer) const;
};

struct MetadataTag {
    NameRef key;
    FString value;
};

struct MetadataObjectEntry {
    SoftObjectPath object_path;
    std::vector<MetadataTag> tags;
};

struct MetadataRootEntry {
    NameRef key;
    FString value;
};

struct MetadataSection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    std::vector<MetadataObjectEntry> object_entries;
    std::vector<MetadataRootEntry> root_entries;

    Status read(BinaryReader& reader, std::int32_t section_offset, const VersionView& versions,
                const NameTable& names, std::uint64_t header_limit, const ParseLimits& limits,
                Diagnostics& diagnostics);
    Status write(BinaryWriter& writer, const VersionView& versions) const;
};

struct LocMetadataValue;
struct LocMetadataObject {
    struct Entry {
        FString key;
        std::int32_t type = 0;
        bool bool_value = false;
        FString string_value;
        std::vector<LocMetadataValue> array_values;
        std::shared_ptr<LocMetadataObject> object_value;
    };
    std::vector<Entry> entries;
};

struct LocMetadataValue {
    std::int32_t type = 0;
    bool bool_value = false;
    FString string_value;
    std::vector<LocMetadataValue> array_values;
    std::shared_ptr<LocMetadataObject> object_value;
};

struct TextSourceSiteContext {
    FString key_name;
    FString site_description;
    bool is_editor_only = false;
    bool is_optional = false;
    bool has_dev_notes = false;
    FString dev_notes;
    LocMetadataObject info_metadata;
    LocMetadataObject key_metadata;
};

struct GatherableTextData {
    FString namespace_name;
    FString source_string;
    LocMetadataObject source_metadata;
    std::vector<TextSourceSiteContext> contexts;
};

struct GatherableTextSection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    std::vector<GatherableTextData> entries;

    Status read(BinaryReader& reader, std::int32_t count, std::int32_t section_offset,
                const VersionView& versions, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);
    Status write(BinaryWriter& writer, const VersionView& versions) const;
};

struct WorldTileLodInfo {
    std::int32_t relative_streaming_distance = 0;
    float reserved0 = 0.0F;
    float reserved1 = 0.0F;
    std::int32_t reserved2 = 0;
    std::int32_t reserved3 = 0;
};

struct WorldTileLayerInfo {
    FString name;
    std::int32_t reserved0 = 0;
    std::int32_t reserved1_x = 0;
    std::int32_t reserved1_y = 0;
    std::int32_t streaming_distance = 0;
    bool distance_streaming_enabled = false;
};

struct WorldTileInfo {
    std::int32_t position_x = 0;
    std::int32_t position_y = 0;
    std::int32_t position_z = 0;
    std::array<float, 6> bounds{};
    WorldTileLayerInfo layer;
    bool hide_in_tile_view = false;
    FString parent_tile_package_name;
    std::vector<WorldTileLodInfo> lod_info;
    std::int32_t z_order = 0;
};

struct WorldTileInfoSection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    WorldTileInfo info;

    Status read(BinaryReader& reader, std::int32_t section_offset,
                const PackageFileVersion& versions, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);
};

struct TypeResource {
    NameRef type_name;
    NameRef package_name;
    NameRef class_name;
    NameRef class_package_name;
};

struct ImportTypeHierarchyEntry {
    std::int32_t package_index = 0;
    std::vector<TypeResource> super_types;
};

struct ImportTypeHierarchySection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    std::vector<ImportTypeHierarchyEntry> entries;

    Status read(BinaryReader& reader, std::int32_t section_offset, std::int32_t expected_count,
                std::int32_t export_count, std::int32_t import_count, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics);
    Status write(BinaryWriter& writer) const;
};

struct ObjectThumbnail {
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool is_jpeg = false;
    std::vector<std::uint8_t> compressed_data;
};

struct ThumbnailTableEntry {
    FString object_class_name;
    FString object_path_without_package_name;
    std::int32_t original_file_offset = 0;
    ObjectThumbnail thumbnail;
    std::uint64_t original_payload_offset = 0;
    std::uint64_t original_payload_size = 0;
};

struct ThumbnailSection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    std::vector<ThumbnailTableEntry> entries;

    Status read(BinaryReader& reader, std::int32_t section_offset, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);
    Status write(BinaryWriter& writer, std::uint64_t section_file_offset) const;
    std::uint64_t serialized_size() const;
};

struct RegistryTag {
    FString key;
    FString value;
};

struct RegistryObjectEntry {
    FString object_path;
    FString object_class_name;
    std::vector<RegistryTag> tags;
};

struct BitArray {
    std::int32_t num_bits = 0;
    std::vector<std::uint32_t> words;

    bool get(std::int32_t index) const noexcept;
};

struct ExtraPackageDependency {
    NameRef name;
    std::uint32_t flags = 0;
};

struct RegistryDependencyData {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    BitArray import_used_in_game;
    BitArray soft_package_used_in_game;
    std::vector<ExtraPackageDependency> extra_package_dependencies;
};

struct AssetRegistrySection {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    bool has_dependency_offset_field = false;
    std::int64_t dependency_data_offset = -1;
    std::vector<RegistryObjectEntry> objects;
    RegistryDependencyData dependency;

    Status read(BinaryReader& reader, std::int32_t section_offset,
                const PackageFileVersion& versions, std::int32_t import_count,
                std::int32_t soft_package_count, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics);
    Status write(BinaryWriter& writer, const PackageFileVersion& versions,
                 std::uint64_t section_file_offset) const;
};

struct OffsetTableRow {
    std::array<char, 4> fourcc{};
    std::uint16_t reserved = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

struct OffsetTable {
    bool present = false;
    std::uint64_t offset = 0;
    std::uint8_t version = 0;
    std::uint8_t entry_size = 0;
    std::uint64_t overflow_offset = 0;
    std::vector<OffsetTableRow> rows;
    std::vector<std::uint64_t> table_offsets;
    std::uint64_t end_offset = 0;

    Status read(BinaryReader& reader, std::uint64_t table_offset, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);
};

struct TrailerLookupEntry {
    std::array<std::uint8_t, 20> identifier{};
    std::int64_t offset_in_file = -1;
    std::uint64_t compressed_size = 0;
    std::uint64_t raw_size = 0;
    std::uint16_t flags = 0;
    std::uint16_t filter_flags = 0;
    std::uint8_t access_mode = 0;
};

struct PackageTrailerInfo {
    bool present = false;
    std::uint64_t offset = 0;
    std::int32_t version = 0;
    std::uint32_t header_length = 0;
    std::uint64_t payloads_data_length = 0;
    std::int32_t num_payloads = 0;
    std::uint64_t trailer_length = 0;
    std::vector<TrailerLookupEntry> entries;

    Status read(BinaryReader& reader, std::uint64_t trailer_offset, std::uint64_t file_size,
                const ParseLimits& limits, Diagnostics& diagnostics);
};

} // namespace libuasset
