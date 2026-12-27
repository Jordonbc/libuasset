// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <string>
#include <vector>

namespace cli {

struct InfoCommandOptions {
    std::string path;
    bool json = false;
    bool verbose = false;
    bool verify_hash = false;
};

struct StringPair {
    std::string first;
    std::string second;
};

struct FileMetadata {
    std::string path;
    std::string filename;
    std::string extension;
    std::uint64_t size_bytes = 0;
    std::uint32_t package_tag = 0;
    bool byte_swapped = false;
};

struct GuidMetadata {
    bool present = false;
    std::string formatted;
};

struct EngineVersionMetadata {
    bool present = false;
    std::uint16_t major = 0;
    std::uint16_t minor = 0;
    std::uint16_t patch = 0;
    bool is_licensee_build = false;
    std::uint32_t changelist = 0;
    std::uint32_t changelist_number = 0;
    std::string branch;
};

struct GenerationMetadata {
    std::int32_t export_count = 0;
    std::int32_t name_count = 0;
};

struct CustomVersionMetadata {
    std::string key;
    std::int32_t version = 0;
    bool has_friendly_name = false;
    std::string friendly_name;
    bool is_registered = false;
    std::string registered_name;
};

struct SectionMetadata {
    std::string name;
    bool present = false;
    std::uint64_t offset = 0;
    std::uint64_t end_offset = 0;
    std::uint64_t size = 0;
};

struct DependencyMetadata {
    std::int32_t raw_index = 0;
    std::string resolved_path;
};

struct ExportMetadata {
    std::uint32_t index = 0;
    std::string object_name;
    std::string object_path;
    std::string class_name;
    std::string class_path;
    std::uint8_t class_path_state = UASSET_METADATA_ABSENT;
    std::string super_class_path;
    std::uint8_t super_class_state = UASSET_METADATA_ABSENT;
    std::uint8_t parent_class_state = UASSET_METADATA_ABSENT;
    std::string parent_class;
    std::uint8_t generated_class_state = UASSET_METADATA_ABSENT;
    std::string generated_class;
    std::uint32_t object_flags = 0;
    std::uint32_t package_flags = 0;
    std::int32_t class_index = 0;
    std::int32_t super_index = 0;
    std::int32_t template_index = 0;
    std::int32_t outer_index = 0;
    std::int64_t serial_offset = 0;
    std::int64_t serial_size = 0;
    std::int64_t script_start = 0;
    std::int64_t script_end = 0;
    bool is_asset = false;
    bool forced_export = false;
    bool not_for_client = false;
    bool not_for_server = false;
    bool is_inherited_instance = false;
    bool not_always_loaded_for_editor_game = false;
    bool has_script_offsets = false;
    std::vector<DependencyMetadata> dependencies;
};

struct RegistryObjectMetadata {
    std::string object_path;
    std::string class_name;
    std::vector<StringPair> tags;
};

struct ExtraDependencyMetadata {
    std::string name;
    std::uint32_t flags = 0;
};

struct MetadataObjectMetadata {
    std::string object_path;
    std::vector<StringPair> tags;
};

struct MetadataRootMetadata {
    std::string key;
    std::string value;
};

struct SearchableNameMetadata {
    std::int32_t package_index = 0;
    std::string resolved_path;
    std::vector<std::string> names;
};

struct LocMetadataEntryMetadata;
struct LocMetadataValueMetadata {
    std::int32_t type = 0;
    bool bool_value = false;
    std::string string_value;
    std::vector<LocMetadataValueMetadata> array_values;
    std::vector<LocMetadataEntryMetadata> object_entries;
};

struct LocMetadataEntryMetadata {
    std::string key;
    LocMetadataValueMetadata value;
};

struct GatherableTextContextMetadata {
    uasset_gatherable_text_context_info info{};
    std::string key_name;
    std::string site_description;
    std::string dev_notes;
    LocMetadataValueMetadata info_metadata;
    LocMetadataValueMetadata key_metadata;
};

struct GatherableTextMetadata {
    uasset_gatherable_text_info info{};
    std::string namespace_name;
    std::string source_string;
    LocMetadataValueMetadata source_metadata;
    std::vector<GatherableTextContextMetadata> contexts;
};

struct TypeResourceMetadata {
    std::string type_name;
    std::string package_name;
    std::string class_name;
    std::string class_package_name;
};

struct ImportTypeHierarchyMetadata {
    std::int32_t package_index = 0;
    std::string resolved_path;
    std::vector<TypeResourceMetadata> super_types;
};

struct OffsetTableRowMetadata {
    uasset_offset_table_row_info info{};
    std::string fourcc;
};

struct ThumbnailMetadata {
    uasset_thumbnail_info info{};
    std::string object_class_name;
    std::string object_path;
};

struct WorldTileLodMetadata {
    uasset_world_tile_lod_info info{};
};

struct WorldTileMetadata {
    uasset_world_tile_info info{};
    std::string layer_name;
    std::string parent_tile_package_name;
    std::vector<WorldTileLodMetadata> lods;
};

struct TrailerEntryMetadata {
    uasset_trailer_entry_info info{};
    std::string identifier_hex;
    std::string access_mode_name;
};

struct TrailerMetadata {
    uasset_trailer_info info{};
    std::vector<TrailerEntryMetadata> entries;
};

struct DiagnosticMetadata {
    uasset_severity severity = UASSET_SEVERITY_INFO;
    std::string category;
    std::string section;
    bool has_offset = false;
    std::uint64_t offset = 0;
    std::string message;
};

struct NameEntryMetadata {
    std::uint32_t index = 0;
    std::string name;
};

struct ImportMetadata {
    std::uint32_t index = 0;
    std::string class_package;
    std::string class_name;
    std::string object_name;
    std::string package_name;
    std::int32_t outer_index = 0;
    bool has_package_name = false;
    bool import_optional = false;
};

struct PackageSnapshot {
    FileMetadata file;
    uasset_package_info info{};
    uasset_package_details details{};
    std::string package_name;
    std::string localization_id;
    std::string flags_decoded;
    std::string effective_flags_decoded;
    GuidMetadata legacy_guid;
    GuidMetadata persistent_guid;
    GuidMetadata owner_guid;
    std::string saved_hash_hex;
    EngineVersionMetadata saved_engine;
    EngineVersionMetadata compatible_engine;
    bool has_legacy_engine_changelist = false;
    std::int32_t legacy_engine_changelist = 0;
    std::vector<GenerationMetadata> generations;
    std::vector<CustomVersionMetadata> custom_versions;
    std::vector<std::int32_t> chunk_ids;
    std::vector<std::string> additional_packages;
    std::vector<SectionMetadata> sections;
    std::vector<ExportMetadata> exports;
    std::vector<ExportMetadata> assets;
    std::vector<NameEntryMetadata> names;
    std::vector<ImportMetadata> imports;
    std::vector<RegistryObjectMetadata> registry_objects;
    std::vector<ExtraDependencyMetadata> extra_dependencies;
    std::vector<std::uint32_t> import_used_in_game_words;
    std::vector<std::uint32_t> soft_package_used_in_game_words;
    std::vector<MetadataObjectMetadata> metadata_objects;
    std::vector<MetadataRootMetadata> metadata_roots;
    std::vector<SearchableNameMetadata> searchable_names;
    std::vector<GatherableTextMetadata> gatherable_text;
    std::vector<ImportTypeHierarchyMetadata> import_type_hierarchies;
    std::vector<OffsetTableRowMetadata> offset_table_rows;
    std::vector<std::uint64_t> offset_table_nested_offsets;
    std::vector<std::int32_t> preload_dependencies;
    std::vector<ThumbnailMetadata> thumbnails;
    WorldTileMetadata world_tile;
    TrailerMetadata trailer;
    std::vector<std::string> soft_package_references;
    std::vector<std::string> soft_object_paths;
    std::vector<DiagnosticMetadata> diagnostics;
    bool validation_ok = true;
    std::string validation_category;
    std::string validation_message;
    std::string validation_section;
    bool validation_has_offset = false;
    std::uint64_t validation_offset = 0;
    bool verify_hash_requested = false;
    std::uint32_t warning_count = 0;
    std::uint32_t error_count = 0;
    std::uint32_t info_diagnostic_count = 0;
};

/**
 * Extracts the display filename component from a package path string.
 *
 * @param path Path supplied by the user.
 * @return Final path component.
 */
std::string filename_from_path(const std::string& path);

/**
 * Extracts a lowercase extension including the leading dot from a path.
 *
 * @param path Path supplied by the user.
 * @return Extension such as ".uasset", or empty when absent.
 */
std::string extension_from_path(const std::string& path);

/**
 * Populates a metadata snapshot from a parsed package handle using only the
 * public C ABI.
 *
 * @param package Open package handle.
 * @param path Package path supplied by the user.
 * @param full True to collect exhaustive lower-level metadata.
 * @param out Snapshot overwritten on success.
 * @param error Receives diagnostic detail if a required C ABI query fails.
 * @return True on success, false on error.
 */
bool collect_package_metadata(uasset_package* package, const std::string& path, bool full,
                              PackageSnapshot& out, uasset_error& error);

/**
 * Collects exhaustive auxiliary section metadata (gatherable text, import type
 * hierarchies, offset table rows and preload dependencies).
 *
 * @param package Open package handle.
 * @param out Snapshot overwritten with extracted detail lists.
 * @param error Receives diagnostic detail on failure.
 * @return True on success, false on error.
 */
bool collect_section_snapshots(uasset_package* package, PackageSnapshot& out, uasset_error& error);

/**
 * Collects raw asset registry dependency bitset words.
 *
 * @param package Open package handle.
 * @param out Snapshot receiving the bitset word arrays.
 * @param error Receives diagnostic detail on failure.
 * @return True on success, false on error.
 */
bool collect_registry_bitsets(uasset_package* package, PackageSnapshot& out, uasset_error& error);

/**
 * Executes the info/default metadata inspection command.
 *
 * @param options Parsed CLI command options.
 * @return Process exit code.
 */
int run_info_command(const InfoCommandOptions& options);

} // namespace cli
