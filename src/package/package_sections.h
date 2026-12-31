// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"

namespace libuasset {

/**
 * Searchable-name entry mapping a package index to its searchable FNames.
 */
struct SearchableNameEntry {
    /** Package index owning the names. */
    std::int32_t package_index = 0;
    /** Searchable name references. */
    std::vector<NameRef> names;

    friend bool operator==(const SearchableNameEntry& left,
                           const SearchableNameEntry& right) = default;
};

/**
 * Searchable names section of a package.
 */
struct SearchableNamesSection {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Parsed searchable name entries. */
    std::vector<SearchableNameEntry> entries;

    /**
     * Parses the section within the header bounds.
     *
     * @param reader Reader positioned over the package buffer.
     * @param section_offset Section start offset.
     * @param export_count Number of exports for index bounds.
     * @param import_count Number of imports for index bounds.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::uint64_t section_offset, std::int32_t export_count,
                std::int32_t import_count, const NameTable& names, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);
    /** Serializes the section to writer; returns empty Status on success. */
    Status write(BinaryWriter& writer) const;
};

/**
 * List of soft package reference FNames.
 */
struct SoftPackageReferenceList {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Soft package name references. */
    std::vector<NameRef> references;

    /**
     * Parses the reference list.
     *
     * @param reader Reader positioned over the package buffer.
     * @param count Reference count from the summary.
     * @param section_offset Section offset from the summary.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @param end_offset Receives the section end offset.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t section_offset,
                const NameTable& names, std::uint64_t header_limit, const ParseLimits& limits,
                Diagnostics& diagnostics, std::uint64_t& end_offset);
    /** Serializes the list to writer; returns empty Status on success. */
    Status write(BinaryWriter& writer) const;
};

/**
 * Key/value metadata tag attached to a metadata object.
 */
struct MetadataTag {
    /** Tag key name. */
    NameRef key;
    /** Tag value string. */
    FString value;
};

/**
 * Metadata entry for an object path and its tags.
 */
struct MetadataObjectEntry {
    /** Object path identifying the metadata target. */
    SoftObjectPath object_path;
    /**
     * Original soft-object-path table index when the section stored an indexed
     * archive value; -1 when the path was serialized inline.
     */
    std::int32_t soft_object_path_index = -1;
    /** Metadata tags attached to the object. */
    std::vector<MetadataTag> tags;
};

/**
 * Root-level metadata key/value entry.
 */
struct MetadataRootEntry {
    /** Root metadata key name. */
    NameRef key;
    /** Root metadata value string. */
    FString value;
};

/**
 * Localization metadata section of a package.
 */
struct MetadataSection {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Object-scoped metadata entries. */
    std::vector<MetadataObjectEntry> object_entries;
    /** Root-level metadata entries. */
    std::vector<MetadataRootEntry> root_entries;

    /**
     * Parses the metadata section.
     *
     * The section has no stored byte length: counts and entries are parsed
     * exactly and any following bytes belong to the next section, so trailing
     * unread-byte rejection is not possible without an external boundary.
     *
     * @param reader Reader positioned over the package buffer.
     * @param section_offset Section start offset.
     * @param versions Version view controlling encoding rules.
     * @param names Name table used to validate references.
     * @param soft_paths Parsed soft-object-path table for indexed values.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t section_offset, const VersionView& versions,
                const NameTable& names, const SoftObjectPathTable& soft_paths,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics);
    /**
     * Serializes the section using version-dependent encoding rules and the
     * package's soft-object-path table for indexed keys.
     */
    Status write(BinaryWriter& writer, const VersionView& versions,
                 const SoftObjectPathTable& soft_paths) const;
};

/** Forward declaration for recursive localization metadata objects. */
struct LocMetadataValue;
/**
 * Localization metadata object containing typed entries and nested values.
 */
struct LocMetadataObject {
    /**
     * Single typed localization metadata entry.
     */
    struct Entry {
        /** Entry key string. */
        FString key;
        /** Entry type discriminator. */
        std::int32_t type = 0;
        /** Boolean payload when the entry type is boolean. */
        bool bool_value = false;
        /** String payload when the entry type is string. */
        FString string_value;
        /** Array payload when the entry type is array. */
        std::vector<LocMetadataValue> array_values;
        /** Nested object payload when the entry type is object (deep-cloned by transactions). */
        std::shared_ptr<LocMetadataObject> object_value;
    };
    /** Entries contained in the object. */
    std::vector<Entry> entries;
};

/**
 * Typed localization metadata value, recursively holding arrays/objects.
 */
struct LocMetadataValue {
    /** Value type discriminator. */
    std::int32_t type = 0;
    /** Boolean payload when the value type is boolean. */
    bool bool_value = false;
    /** String payload when the value type is string. */
    FString string_value;
    /** Array payload when the value type is array. */
    std::vector<LocMetadataValue> array_values;
    /** Nested object payload when the value type is object (deep-cloned by transactions). */
    std::shared_ptr<LocMetadataObject> object_value;
};

/**
 * Text source site context within a gatherable text entry.
 */
struct TextSourceSiteContext {
    /** Context key name. */
    FString key_name;
    /** Human-readable site description. */
    FString site_description;
    /** True when the context is editor-only. */
    bool is_editor_only = false;
    /** True when the context is optional. */
    bool is_optional = false;
    /** True when dev_notes is present. */
    bool has_dev_notes = false;
    /** Developer notes text when has_dev_notes is true. */
    FString dev_notes;
    /** Source metadata attached to the context. */
    LocMetadataObject info_metadata;
    /** Key metadata attached to the context. */
    LocMetadataObject key_metadata;
};

/**
 * Single gatherable text entry containing source string and site contexts.
 */
struct GatherableTextData {
    /** Text namespace. */
    FString namespace_name;
    /** Localized source string. */
    FString source_string;
    /** Metadata attached to the source string. */
    LocMetadataObject source_metadata;
    /** Source site contexts referencing this text. */
    std::vector<TextSourceSiteContext> contexts;
};

/**
 * Gatherable text section of a package.
 */
struct GatherableTextSection {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Parsed gatherable text entries. */
    std::vector<GatherableTextData> entries;

    /**
     * Parses the gatherable text section.
     *
     * @param reader Reader positioned over the package buffer.
     * @param count Entry count from the summary.
     * @param section_offset Section start offset.
     * @param versions Version view controlling encoding rules.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @param filter_editor_only True when the package has PKG_FilterEditorOnly,
     *        so editor-only DevNotes bytes are absent from the record.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t count, std::int32_t section_offset,
                const VersionView& versions, std::uint64_t header_limit, const ParseLimits& limits,
                Diagnostics& diagnostics, bool filter_editor_only = false);
    /**
     * Serializes the section using version-dependent encoding rules.
     *
     * @param writer Destination writer.
     * @param versions Version view controlling encoding rules.
     * @param filter_editor_only True when editor-only DevNotes fields must be
     *        omitted from each context record.
     * @return Empty Status on success or a serialization error.
     */
    Status write(BinaryWriter& writer, const VersionView& versions,
                 bool filter_editor_only = false) const;
};

/**
 * Level-of-detail streaming metadata for a world tile.
 */
struct WorldTileLodInfo {
    /** Relative streaming distance for this LOD. */
    std::int32_t relative_streaming_distance = 0;
    /** Reserved field 0. */
    float reserved0 = 0.0F;
    /** Reserved field 1. */
    float reserved1 = 0.0F;
    /** Reserved field 2. */
    std::int32_t reserved2 = 0;
    /** Reserved field 3. */
    std::int32_t reserved3 = 0;
};

/**
 * Layer metadata for a world tile.
 */
struct WorldTileLayerInfo {
    /** Layer name. */
    FString name;
    /** Reserved field 0. */
    std::int32_t reserved0 = 0;
    /** Reserved X coordinate value. */
    std::int32_t reserved1_x = 0;
    /** Reserved Y coordinate value. */
    std::int32_t reserved1_y = 0;
    /** Streaming distance for the layer. */
    std::int32_t streaming_distance = 0;
    /** True when distance streaming is enabled for the layer. */
    bool distance_streaming_enabled = false;
};

/**
 * World tile position, bounds, layer, and LOD metadata.
 */
struct WorldTileInfo {
    /** Tile position X coordinate. */
    std::int32_t position_x = 0;
    /** Tile position Y coordinate. */
    std::int32_t position_y = 0;
    /** Tile position Z coordinate. */
    std::int32_t position_z = 0;
    /** Six tile bounds values in serialized order. */
    std::array<float, 6> bounds{};
    /** World tile layer metadata. */
    WorldTileLayerInfo layer;
    /** True when the tile is hidden in tile view. */
    bool hide_in_tile_view = false;
    /** Parent tile package name. */
    FString parent_tile_package_name;
    /** LOD streaming entries. */
    std::vector<WorldTileLodInfo> lod_info;
    /** Draw order of the tile. */
    std::int32_t z_order = 0;
};

/**
 * World tile info section of a package.
 */
struct WorldTileInfoSection {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Parsed world tile info. */
    WorldTileInfo info;

    /**
     * Parses the world tile info section.
     *
     * @param reader Reader positioned over the package buffer.
     * @param section_offset Section start offset.
     * @param versions Package file versions controlling layout.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t section_offset,
                const PackageFileVersion& versions, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics);

    /**
     * Serializes the current UE4=522 world tile info layout.
     *
     * Refuses older ungated historical layouts and versions newer than the
     * supported package range. Validates LOD and string limits before emitting
     * bytes and appends to writer only on success. PIE AbsolutePosition is not
     * persisted and is not emitted.
     *
     * @param writer Destination writer; byte order controls multi-byte fields.
     * @param versions Package file versions controlling the world tile gate.
     * @param limits Parsing limits applied to counts and strings.
     * @return Empty Status on success or a validation/version error.
     */
    Status write(BinaryWriter& writer, const PackageFileVersion& versions,
                 const ParseLimits& limits) const;
};

/**
 * Type resource entry within an import type hierarchy.
 */
struct TypeResource {
    /** Type name. */
    NameRef type_name;
    /** Package name. */
    NameRef package_name;
    /** Class name. */
    NameRef class_name;
    /** Class package name. */
    NameRef class_package_name;
};

/**
 * Import type hierarchy entry for a package index.
 */
struct ImportTypeHierarchyEntry {
    /** Package index owning this hierarchy. */
    std::int32_t package_index = 0;
    /** Super type resources in hierarchy order. */
    std::vector<TypeResource> super_types;
};

/**
 * Import type hierarchy section of a package.
 */
struct ImportTypeHierarchySection {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Parsed hierarchy entries. */
    std::vector<ImportTypeHierarchyEntry> entries;

    /**
     * Parses the import type hierarchy section.
     *
     * @param reader Reader positioned over the package buffer.
     * @param section_offset Section start offset.
     * @param expected_count Entry count from the summary.
     * @param export_count Number of exports for index bounds.
     * @param import_count Number of imports for index bounds.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t section_offset, std::int32_t expected_count,
                std::int32_t export_count, std::int32_t import_count, const NameTable& names,
                std::uint64_t header_limit, const ParseLimits& limits, Diagnostics& diagnostics);
    /** Serializes the section to writer; returns empty Status on success. */
    Status write(BinaryWriter& writer) const;
};

/**
 * Encoded thumbnail image payload for an object.
 */
struct ObjectThumbnail {
    /** Image width in pixels. */
    std::int32_t width = 0;
    /** Image height in pixels. */
    std::int32_t height = 0;
    /** True when the encoded image data is JPEG rather than PNG. */
    bool is_jpeg = false;
    /** Encoded image bytes. */
    std::vector<std::uint8_t> compressed_data;
};

/**
 * Thumbnail table entry describing one object thumbnail payload.
 */
struct ThumbnailTableEntry {
    /** Object class name. */
    FString object_class_name;
    /** Object path with the package name removed. */
    FString object_path_without_package_name;
    /** Original file offset recorded in the thumbnail entry. */
    std::int32_t original_file_offset = 0;
    /** Decoded object thumbnail. */
    ObjectThumbnail thumbnail;
    /** Original payload file offset for preservation checks. */
    std::uint64_t original_payload_offset = 0;
    /** Original payload size for preservation checks. */
    std::uint64_t original_payload_size = 0;
};

/**
 * Object thumbnail table section of a package.
 */
struct ThumbnailSection {
    /** True when the section is present in the package. */
    bool present = false;
    /** Section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Parsed thumbnail entries. */
    std::vector<ThumbnailTableEntry> entries;

    /**
     * Parses the thumbnail table and payloads within header bounds.
     *
     * @param reader Reader positioned over the package buffer.
     * @param section_offset Section start offset.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @param section_starts Active section start offsets for independent payload bounds;
     *        empty uses header_limit.
     * @param payload_lower_limit Lower bound for table and payload offsets; 0U uses offset 1.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t section_offset, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics,
                std::span<const std::uint64_t> section_starts = {},
                std::uint64_t payload_lower_limit = 0U);
    /**
     * Serializes the table and payloads using section_file_offset as the base.
     */
    Status write(BinaryWriter& writer, std::uint64_t section_file_offset) const;
    /** Returns the serialized size of the table and payload blobs in bytes. */
    std::uint64_t serialized_size() const;
};

/**
 * Key/value tag stored in the asset registry object data.
 */
struct RegistryTag {
    /** Tag key. */
    FString key;
    /** Tag value. */
    FString value;
};

/**
 * Asset registry object entry with path, class name, and tags.
 */
struct RegistryObjectEntry {
    /** Object path string. */
    FString object_path;
    /** Object class name string. */
    FString object_class_name;
    /** Tags attached to the object. */
    std::vector<RegistryTag> tags;
};

/**
 * Bit array with a logical bit count and 32-bit storage words.
 */
struct BitArray {
    /** Number of logical bits. */
    std::int32_t num_bits = 0;
    /** Bit storage words; word i holds bits [32*i, 32*i+32). */
    std::vector<std::uint32_t> words;

    /**
     * Returns the bit at index, or false when index is out of range.
     *
     * @param index Zero-based bit index.
     */
    bool get(std::int32_t index) const noexcept;
};

/**
 * Extra package dependency recorded in asset registry dependency data.
 */
struct ExtraPackageDependency {
    /** Package name reference. */
    NameRef name;
    /** Dependency flags bitmask. */
    std::uint32_t flags = 0;
};

/**
 * Asset registry dependency metadata.
 */
struct RegistryDependencyData {
    /** True when dependency data is present. */
    bool present = false;
    /** Dependency data start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Dependency data end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** Bitset of imports used in game. */
    BitArray import_used_in_game;
    /** Bitset of soft package references used in game. */
    BitArray soft_package_used_in_game;
    /** Additional package dependencies. */
    std::vector<ExtraPackageDependency> extra_package_dependencies;
};

/**
 * Asset registry section containing objects and dependency metadata.
 */
struct AssetRegistrySection {
    /** True when the registry section is present in the package. */
    bool present = false;
    /** Main registry section start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Main registry section end offset in the package buffer. */
    std::uint64_t end_offset = 0;
    /** True when the summary includes the dependency data offset field. */
    bool has_dependency_offset_field = false;
    /** Recorded dependency data offset, or -1 when absent. */
    std::int64_t dependency_data_offset = -1;
    /** Asset registry objects. */
    std::vector<RegistryObjectEntry> objects;
    /** Asset registry dependency data. */
    RegistryDependencyData dependency;

    /**
     * Parses the asset registry section and its dependency data.
     *
     * @param reader Reader positioned over the package buffer.
     * @param section_offset Section start offset.
     * @param versions Package file versions controlling layout.
     * @param import_count Number of imports for bitset bounds.
     * @param soft_package_count Number of soft package references for bounds.
     * @param names Name table used to validate references.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @param filter_editor_only True when the package has PKG_FilterEditorOnly,
     *        which omits the DependencyDataOffset field even at UE4 >= 521.
     * @param section_starts Active section start offsets for independent dependency bounds;
     *        empty uses header_limit.
     * @param section_lower_limit Lower bound for section and dependency offsets; 0U disables
     *        the summary lower-bound check.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::int32_t section_offset,
                const PackageFileVersion& versions, std::int32_t import_count,
                std::int32_t soft_package_count, const NameTable& names, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics,
                bool filter_editor_only = false,
                std::span<const std::uint64_t> section_starts = {},
                std::uint64_t section_lower_limit = 0U);
    /**
     * Serializes the registry section using section_file_offset as base.
     */
    Status write(BinaryWriter& writer, const PackageFileVersion& versions,
                 std::uint64_t section_file_offset) const;
};

/**
 * Legacy offset table row.
 */
struct OffsetTableRow {
    /** Four-character chunk type tag. */
    std::array<char, 4> fourcc{};
    /** Reserved field. */
    std::uint16_t reserved = 0;
    /** Row data offset in the package file. */
    std::uint64_t offset = 0;
    /** Row data size in bytes. */
    std::uint64_t size = 0;
    /** File position of the row itself, distinct from the span it describes. */
    std::uint64_t wire_offset = 0;
};

/**
 * Location of one offset table block in the package buffer.
 */
struct OffsetTableRange {
    /** Start offset of the table block. */
    std::uint64_t offset = 0;
    /** End offset (exclusive) of the table block. */
    std::uint64_t end = 0;
};

/**
 * Legacy package offset table.
 */
struct OffsetTable {
    /** True when the offset table is present. */
    bool present = false;
    /** Offset table start offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Offset table format version byte. */
    std::uint8_t version = 0;
    /** Offset table entry size byte. */
    std::uint8_t entry_size = 0;
    /** Overflow offset field. */
    std::uint64_t overflow_offset = 0;
    /** Parsed rows. */
    std::vector<OffsetTableRow> rows;
    /** Offsets of nested tables, when present. */
    std::vector<std::uint64_t> table_offsets;
    /** Full primary/overflow table byte ranges in package order. */
    std::vector<OffsetTableRange> table_ranges;
    /** Offset table end offset in the package buffer. */
    std::uint64_t end_offset = 0;

    /**
     * Parses the legacy offset table.
     *
     * @param reader Reader positioned over the package buffer.
     * @param table_offset Offset table start offset.
     * @param header_limit End of the header region.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @param overflow_limit Upper bound for overflow tables; 0U uses the
     *        package end-tag-bounded file limit.
     * @param overflow_lower_limit Lower bound for overflow tables; 0U disables
     *        the lower-bound check.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::uint64_t table_offset, std::uint64_t header_limit,
                const ParseLimits& limits, Diagnostics& diagnostics,
                std::uint64_t overflow_limit = 0U,
                std::uint64_t overflow_lower_limit = 0U);
};

/**
 * Package trailer payload lookup entry.
 */
struct TrailerLookupEntry {
    /** 20-byte payload identifier (FIoHash). */
    std::array<std::uint8_t, 20> identifier{};
    /** Payload-data-relative for local, external-file-relative for referenced, or -1. */
    std::int64_t offset_in_file = -1;
    /** Compressed payload size. */
    std::uint64_t compressed_size = 0;
    /** Uncompressed payload size. */
    std::uint64_t raw_size = 0;
    /** Payload flags. */
    std::uint16_t flags = 0;
    /** Filter flags. */
    std::uint16_t filter_flags = 0;
    /** Access mode byte. */
    std::uint8_t access_mode = 0;

    /** True only when this entry's encoded payload is stored inside this package. */
    [[nodiscard]] bool is_local() const noexcept {
        constexpr std::uint8_t kLocalAccessMode = 0U;
        return access_mode == kLocalAccessMode;
    }
};

/**
 * Parsed package trailer lookup table.
 */
struct PackageTrailerInfo {
    /** True when a trailer is present. */
    bool present = false;
    /** Trailer offset in the package buffer. */
    std::uint64_t offset = 0;
    /** Trailer format version. */
    std::int32_t version = 0;
    /** Trailer header length in bytes. */
    std::uint32_t header_length = 0;
    /** Total payload data length in bytes. */
    std::uint64_t payloads_data_length = 0;
    /** Number of payload entries. */
    std::int32_t num_payloads = 0;
    /** Total serialized trailer length in bytes. */
    std::uint64_t trailer_length = 0;
    /** Parsed payload lookup entries. */
    std::vector<TrailerLookupEntry> entries;

    /**
     * Borrows one validated local FCompressedBuffer from the original package bytes.
     *
     * @param original Original buffer the trailer was parsed from.
     * @param entry Parsed lookup entry from this trailer.
     * @return Full encoded buffer, or an empty span for an unavailable/invalid range.
     */
    [[nodiscard]] std::span<const std::uint8_t>
    local_payload_view(std::span<const std::uint8_t> original,
                       const TrailerLookupEntry& entry) const noexcept;

    /**
     * Parses the package trailer.
     *
     * @param reader Reader positioned over the package buffer.
     * @param trailer_offset Trailer start offset.
     * @param file_size Total package buffer size for bounds checks.
     * @param limits Parsing limits.
     * @param diagnostics Receives non-fatal warnings.
     * @return Empty Status on success or a structural error.
     */
    Status read(BinaryReader& reader, std::uint64_t trailer_offset, std::uint64_t file_size,
                const ParseLimits& limits, Diagnostics& diagnostics);
};

} // namespace libuasset
