// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_PACKAGE_METADATA_H
#define LIBUASSET_ADVANCED_PACKAGE_METADATA_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Presence or extraction state for an optional metadata field.
 */
typedef enum uasset_metadata_state {
    /** Field is known to be absent. */
    UASSET_METADATA_ABSENT = 0,
    /** Field is present and decoded. */
    UASSET_METADATA_PRESENT = 1,
    /** Field requires additional schema or context. */
    UASSET_METADATA_UNKNOWN = 2,
    /** Field requires an unsupported feature or layout. */
    UASSET_METADATA_UNSUPPORTED = 3,
    /** Field could not be decoded because an optional parse failed. */
    UASSET_METADATA_UNAVAILABLE = 4
} uasset_metadata_state;

/**
 * Kinds of package GUID fields exposed by uasset_package_get_guid.
 */
typedef enum uasset_guid_kind {
    /** Legacy package GUID. */
    UASSET_GUID_LEGACY = 0,
    /** Persistent package GUID. */
    UASSET_GUID_PERSISTENT = 1,
    /** Owner persistent GUID. */
    UASSET_GUID_OWNER = 2
} uasset_guid_kind;

/**
 * Kinds of engine version fields exposed by uasset_package_get_engine_version.
 */
typedef enum uasset_engine_version_kind {
    /** Engine version that saved the package. */
    UASSET_ENGINE_VERSION_SAVED = 0,
    /** Engine version the package is compatible with. */
    UASSET_ENGINE_VERSION_COMPATIBLE = 1,
    /**
     * Stored saved-by engine version before historical 4.26 licensee-bit
     * correction; present only when that field was captured from source.
     */
    UASSET_ENGINE_VERSION_RAW_SAVED = 2,
    /**
     * Stored compatible engine version before historical 4.26 licensee-bit
     * correction; absent when the field was within the 16-byte field or derived
     * on load (pre-336 or pre-444 packages).
     */
    UASSET_ENGINE_VERSION_RAW_COMPATIBLE = 3
} uasset_engine_version_kind;

/**
 * Extended package summary and section metadata snapshot.
 */
typedef struct uasset_package_details {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Source package buffer size in bytes (0 for programmatic packages). */
    uint64_t file_size;
    /** Normalized package file tag. */
    uint32_t package_tag;
    /** Raw LegacyFileVersion value before offset-table unpacking. */
    int32_t raw_legacy_file_version;
    /** Opaque package source field from the summary. */
    uint32_t package_source;
    /** Legacy compression flags. */
    uint32_t compression_flags;
    /** Number of legacy compressed chunk records. */
    uint32_t compressed_chunk_count;
    /** Number of AdditionalPackagesToCook strings. */
    uint32_t additional_package_count;
    /** Number of summary chunk IDs. */
    uint32_t chunk_id_count;
    /** Legacy single chunk id when serialized before the chunk-id array. */
    int32_t legacy_chunk_id;
    /** Total per-export dependency entries in the depends map. */
    uint32_t depends_entry_count;
    /** Number of generation records. */
    uint32_t generation_count;
    /** Number of informational diagnostics. */
    uint32_t diagnostic_info_count;
    /** Number of warning diagnostics. */
    uint32_t diagnostic_warning_count;
    /** Number of error diagnostics. */
    uint32_t diagnostic_error_count;
    /** Number of gatherable text entries. */
    uint32_t gatherable_text_count;
    /** Number of package metadata object entries. */
    uint32_t metadata_object_entry_count;
    /** Number of package metadata root entries. */
    uint32_t metadata_root_entry_count;
    /** Number of searchable-name map entries. */
    uint32_t searchable_name_entry_count;
    /** Total searchable FName entries across all maps. */
    uint32_t searchable_name_total_count;
    /** Number of thumbnail table entries. */
    uint32_t thumbnail_count;
    /** Total encoded thumbnail payload bytes. */
    uint64_t thumbnail_payload_bytes;
    /** Number of asset registry object records. */
    uint32_t asset_registry_object_count;
    /** Total asset registry tag pairs across all objects. */
    uint32_t asset_registry_tag_total_count;
    /** Number of extra package dependency records. */
    uint32_t asset_registry_extra_dependency_count;
    /** Number of set ImportUsedInGame bits. */
    uint32_t asset_registry_import_used_bits;
    /** Total ImportUsedInGame bit count. */
    int32_t asset_registry_import_used_bit_count;
    /** Number of set SoftPackageUsedInGame bits. */
    uint32_t asset_registry_soft_package_used_bits;
    /** Total SoftPackageUsedInGame bit count. */
    int32_t asset_registry_soft_package_used_bit_count;
    /** Number of import type hierarchy entries. */
    uint32_t import_type_hierarchy_count;
    /** Number of offset table rows. */
    uint32_t offset_table_row_count;
    /** Number of nested offset-table offsets. */
    uint32_t offset_table_nested_count;
    /** Offset table format version byte widened to 32 bits. */
    uint32_t offset_table_version;
    /** Offset table entry-size byte widened to 32 bits. */
    uint32_t offset_table_entry_size;
    /** Number of package trailer lookup entries. */
    uint32_t trailer_entry_count;
    /** Trailer format version. */
    int32_t trailer_version;
    /** Trailer header length in bytes. */
    uint32_t trailer_header_length;
    /** Trailer NumPayloads field. */
    int32_t trailer_num_payloads;
    /** Number of world tile LOD records. */
    uint32_t world_tile_lod_count;
    /** Summary end offset in the package buffer. */
    uint64_t summary_end_offset;
    /** Offset of the trailing package end tag. */
    uint64_t end_tag_offset;
    /** Unpacked offset-table offset from LegacyFileVersion. */
    uint64_t packed_offset_table_offset;
    /** Bytes between BulkDataStartOffset and the end tag. */
    uint64_t bulk_data_region_size;
    /** Offset table overflow field. */
    uint64_t offset_table_overflow_offset;
    /** Offset table end offset in the package buffer. */
    uint64_t offset_table_end_offset;
    /** Stored CellExportOffset value (non-negative when accepted). */
    uint64_t cell_export_offset;
    /** Stored CellImportOffset value (non-negative when accepted). */
    uint64_t cell_import_offset;
    /** Trailer payload data length. */
    uint64_t trailer_payloads_data_length;
    /** Total serialized trailer length. */
    uint64_t trailer_length;
    /** Trailer start offset in the package buffer. */
    uint64_t trailer_offset;
    /** Recorded asset registry dependency data offset, or -1. */
    int64_t asset_registry_dependency_data_offset;
    /** Legacy engine changelist for packages before UE4 336. */
    int32_t legacy_engine_changelist;
    /** Legacy texture allocation count when serialized. */
    int32_t num_texture_allocations;
    /** Summary preload dependency count (-1 when absent). */
    int32_t preload_dependency_count;
    /** Number of loaded preload dependency indices. */
    uint32_t preload_dependency_loaded_count;
    /** Stored CellExportCount value (zero when accepted; nonzero rejected). */
    int32_t cell_export_count;
    /** Stored CellImportCount value (zero when accepted; nonzero rejected). */
    int32_t cell_import_count;
    /** Number of leading names referenced from export data. */
    int32_t names_referenced_from_export_data_count;
    /** Nonzero when the package uses byte-swapped encoding. */
    uint8_t byte_swapped;
    /** Nonzero when the cooked package flag is set. */
    uint8_t is_cooked;
    /** Nonzero when the editor-only package flag is set. */
    uint8_t is_editor_only;
    /** Nonzero when the filter-editor-only flag is set. */
    uint8_t is_filter_editor_only;
    /** Nonzero when the unversioned-properties flag is set. */
    uint8_t is_unversioned;
    /** Nonzero when PKG_ContainsMap is set. */
    uint8_t contains_map;
    /** Nonzero when PKG_ContainsMapData is set. */
    uint8_t contains_map_data;
    /** Nonzero when PKG_ContainsNoAsset is set. */
    uint8_t contains_no_asset;
    /** Nonzero when PKG_ContainsScript is set. */
    uint8_t contains_script;
    /** Nonzero when a legacy package GUID field is present. */
    uint8_t has_legacy_guid;
    /** Nonzero when a persistent package GUID field is present. */
    uint8_t has_persistent_guid;
    /** Nonzero when an owner persistent GUID field is present. */
    uint8_t has_owner_persistent_guid;
    /** Nonzero when LegacyFileVersion packed an offset-table location. */
    uint8_t has_packed_offset_table;
    /** Nonzero when the legacy engine changelist field is present. */
    uint8_t has_legacy_engine_changelist;
    /** Nonzero when NumTextureAllocations was serialized. */
    uint8_t has_num_texture_allocations;
    /** Nonzero when a legacy single chunk id was serialized. */
    uint8_t has_legacy_chunk_id;
    /** Nonzero when the embedded asset registry section is present. */
    uint8_t has_asset_registry;
    /** Nonzero when asset registry dependency data is present. */
    uint8_t has_asset_registry_dependency;
    /** Nonzero when the summary carries the dependency offset field. */
    uint8_t has_asset_registry_dependency_offset_field;
    /** Nonzero when a package trailer is present. */
    uint8_t has_package_trailer;
    /** Nonzero when world tile info is present. */
    uint8_t has_world_tile;
    /** Nonzero when an offset table is present. */
    uint8_t has_offset_table;
    /** Nonzero when the summary carries a SavedHash field. */
    uint8_t has_saved_hash;
    /** Nonzero when the stored SavedHash was verified. */
    uint8_t saved_hash_verified;
    /** Nonzero when a SavedByEngineVersion field is present. */
    uint8_t has_saved_engine_version;
    /** Nonzero when a CompatibleWithEngineVersion field is present. */
    uint8_t has_compatible_engine_version;
    /** Reserved padding. */
    uint8_t reserved[3];
} uasset_package_details;

/**
 * Named package section range.
 */
typedef struct uasset_section_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the section is present. */
    uint8_t present;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Section start offset. */
    uint64_t offset;
    /** Section end offset (exclusive). */
    uint64_t end_offset;
    /** Serialized section size in bytes. */
    uint64_t size;
} uasset_section_info;

/**
 * Engine version metadata.
 */
typedef struct uasset_engine_version_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Engine major version. */
    uint16_t major;
    /** Engine minor version. */
    uint16_t minor;
    /** Engine patch version. */
    uint16_t patch;
    /** Nonzero when an engine version is available, including a derived legacy view. */
    uint8_t present;
    /** Nonzero when the changelist high bit marks a licensee build. */
    uint8_t is_licensee_build;
    /** Raw changelist including any licensee flag bit. */
    uint32_t changelist;
    /** Changelist with the licensee flag masked off. */
    uint32_t changelist_number;
} uasset_engine_version_info;

/**
 * GUID metadata.
 */
typedef struct uasset_guid_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** First GUID word. */
    uint32_t a;
    /** Second GUID word. */
    uint32_t b;
    /** Third GUID word. */
    uint32_t c;
    /** Fourth GUID word. */
    uint32_t d;
    /** Nonzero when the GUID field is present. */
    uint8_t present;
    /** Reserved padding. */
    uint8_t reserved[3];
} uasset_guid_info;

/**
 * Package summary generation record.
 */
typedef struct uasset_generation_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export count recorded for the generation. */
    int32_t export_count;
    /** Name count recorded for the generation. */
    int32_t name_count;
} uasset_generation_info;

/**
 * Custom version entry metadata.
 */
typedef struct uasset_custom_version_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Custom version key GUID word A. */
    uint32_t key_a;
    /** Custom version key GUID word B. */
    uint32_t key_b;
    /** Custom version key GUID word C. */
    uint32_t key_c;
    /** Custom version key GUID word D. */
    uint32_t key_d;
    /** Custom version numeric value. */
    int32_t version;
    /** Nonzero when a friendly name string was serialized. */
    uint8_t has_friendly_name;
    /** Nonzero when the key is registered. */
    uint8_t is_registered;
    /** Reserved padding. */
    uint8_t reserved[2];
} uasset_custom_version_info;

/**
 * Thumbnail entry summary.
 */
typedef struct uasset_thumbnail_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Image width in pixels. */
    int32_t width;
    /** Image height in pixels. */
    int32_t height;
    /** Nonzero when the encoded image is JPEG. */
    uint8_t is_jpeg;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Original file offset recorded in the thumbnail table entry. */
    int32_t original_file_offset;
    /** Encoded image payload size in bytes. */
    uint64_t compressed_size;
    /** Payload file offset in the source package. */
    uint64_t payload_offset;
} uasset_thumbnail_info;

/**
 * World tile info metadata.
 */
typedef struct uasset_world_tile_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Tile position X coordinate. */
    int32_t position_x;
    /** Tile position Y coordinate. */
    int32_t position_y;
    /** Tile position Z coordinate. */
    int32_t position_z;
    /** Six tile bounds values in serialized order. */
    float bounds[6];
    /** Layer reserved field 0. */
    int32_t layer_reserved0;
    /** Layer reserved X coordinate value. */
    int32_t layer_reserved1_x;
    /** Layer reserved Y coordinate value. */
    int32_t layer_reserved1_y;
    /** Layer streaming distance. */
    int32_t layer_streaming_distance;
    /** Tile draw order. */
    int32_t z_order;
    /** Number of LOD records. */
    uint32_t lod_count;
    /** Nonzero when world tile info is present. */
    uint8_t present;
    /** Nonzero when hidden in tile view. */
    uint8_t hide_in_tile_view;
    /** Nonzero when layer distance streaming is enabled. */
    uint8_t layer_distance_streaming_enabled;
    /** Reserved padding. */
    uint8_t reserved;
} uasset_world_tile_info;

/**
 * World tile LOD record.
 */
typedef struct uasset_world_tile_lod_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Relative streaming distance for this LOD. */
    int32_t relative_streaming_distance;
    /** Reserved field 0. */
    float reserved0;
    /** Reserved field 1. */
    float reserved1;
    /** Reserved field 2. */
    int32_t reserved2;
    /** Reserved field 3. */
    int32_t reserved3;
} uasset_world_tile_lod_info;

/**
 * Package trailer summary.
 */
typedef struct uasset_trailer_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Trailer format version. */
    int32_t version;
    /** Number of payload lookup entries. */
    int32_t num_payloads;
    /** Trailer header length in bytes. */
    uint32_t header_length;
    /** Number of parsed lookup entries. */
    uint32_t entry_count;
    /** Payload data length in bytes. */
    uint64_t payloads_data_length;
    /** Total trailer length in bytes. */
    uint64_t trailer_length;
    /** Trailer start offset in the package buffer. */
    uint64_t offset;
    /** Nonzero when a trailer is present. */
    uint8_t present;
    /** Reserved padding. */
    uint8_t reserved[7];
} uasset_trailer_info;

/**
 * Package trailer lookup entry.
 */
typedef struct uasset_trailer_entry_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Payload flags bitmask. */
    uint16_t flags;
    /** Virtualization filter reason bitmask. */
    uint16_t filter_flags;
    /** Payload access mode byte (0 local, 1 referenced, 2 virtualized). */
    uint8_t access_mode;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Payload file offset, or -1. */
    int64_t offset_in_file;
    /** Stored compressed payload size. */
    uint64_t compressed_size;
    /** Uncompressed payload size. */
    uint64_t raw_size;
    /** 20-byte content identifier. */
    uint8_t identifier[20];
} uasset_trailer_entry_info;

/**
 * Derived export metadata states.
 */
typedef struct uasset_export_metadata {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** ParentClass metadata state (uasset_metadata_state). */
    uint8_t parent_class_state;
    /** GeneratedClass metadata state (uasset_metadata_state). */
    uint8_t generated_class_state;
    /** Reserved padding. */
    uint8_t reserved[2];
} uasset_export_metadata;

/**
 * Diagnostic detail metadata.
 */
typedef struct uasset_diagnostic_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Diagnostic severity. */
    uasset_severity severity;
    /** Nonzero when offset is meaningful. */
    uint8_t has_offset;
    /** Nonzero when the diagnostic corresponds to a no-output failure. */
    uint8_t no_output;
    /** Reserved padding. */
    uint8_t reserved[2];
    /** Byte offset associated with the diagnostic. */
    uint64_t offset;
    /** Logical section/object/property path when known; NUL-terminated. */
    char path[256];
    /** Offending value/limit description when known; NUL-terminated. */
    char limit[128];
    /** Nonzero when custom-version context fields are populated. */
    uint8_t has_custom_version;
    /** Nonzero when custom_version_bound is meaningful. */
    uint8_t has_custom_version_bound;
    /** Reserved padding; must be zero. */
    uint8_t custom_version_reserved[2];
    /** Custom-version GUID key words A..D when has_custom_version is nonzero. */
    uint32_t custom_version_key_words[4];
    /** Stored custom-version revision when has_custom_version is nonzero. */
    int32_t custom_version_stored;
    /** Allowed custom-version bound when has_custom_version_bound is nonzero. */
    int32_t custom_version_bound;
} uasset_diagnostic_info;

/* Extended summary and section queries. */
/**
 * Populates extended summary details for a package.
 *
 * @param package Non-NULL package handle.
 * @param out_details Non-NULL destination structure.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_package_get_details(uasset_package* package,
                                                    uasset_package_details* out_details,
                                                    uasset_error* error);
/**
 * Returns the number of named section ranges, or 0 for a NULL package.
 */
UASSET_API uint32_t uasset_package_section_count(uasset_package* package);
/**
 * Copies a named section range and presence flag.
 *
 * @param package Non-NULL package handle.
 * @param index Section index.
 * @param out_name Non-NULL output name released with uasset_string_release.
 * @param out_info Non-NULL output range metadata.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_package_get_section(uasset_package* package, uint32_t index,
                                                    uasset_string* out_name,
                                                    uasset_section_info* out_info,
                                                    uasset_error* error);
/**
 * Copies the package name string from the summary.
 */
UASSET_API uasset_status uasset_package_get_package_name(uasset_package* package,
                                                         uasset_string* out_name,
                                                         uasset_error* error);
/**
 * Copies the package localization ID string from the summary.
 */
UASSET_API uasset_status uasset_package_get_localization_id(uasset_package* package,
                                                            uasset_string* out_id,
                                                            uasset_error* error);
/**
 * Decodes a raw package flag mask into a comma-separated name list.
 */
UASSET_API uasset_status uasset_package_describe_flags(uasset_package* package, uint32_t flags,
                                                       uasset_string* out_names,
                                                       uasset_error* error);
/**
 * Queries the saved-by or compatible engine version and branch string.
 *
 * UE4 object versions below 336 stored only a legacy changelist. A nonzero
 * value is returned as 4.0.0 with that changelist and an empty branch; the
 * compatible view defaults to the same value. A zero legacy changelist
 * remains absent. This interpretation does not set the serialized-field
 * presence flags returned by uasset_package_get_details.
 */
UASSET_API uasset_status uasset_package_get_engine_version(uasset_package* package,
                                                           uasset_engine_version_kind kind,
                                                           uasset_engine_version_info* out_info,
                                                           uasset_string* out_branch,
                                                           uasset_error* error);
/**
 * Evaluates engine version compatibility between package metadata and a target
 * engine version (Specifications/04-Versioning.md section 5).
 *
 * Requires matching major/minor, matching patch unless the compatible patch is
 * zero, and compatible full 32-bit changelist <= target changelist (licensee
 * high bit preserved). Empty versions compare equal only to empty versions.
 * The compatibility flag is written only on success.
 *
 * @param compatible Non-NULL package compatible engine version info.
 * @param engine Non-NULL target engine version info.
 * @param out_compatible Non-NULL output receiving 1 when compatible, else 0.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for NULL pointers.
 */
UASSET_API uasset_status uasset_engine_version_is_compatible(
    const uasset_engine_version_info* compatible, const uasset_engine_version_info* engine,
    uint8_t* out_compatible, uasset_error* error);

/**
 * Queries a package GUID field and its formatted representation.
 */
UASSET_API uasset_status uasset_package_get_guid(uasset_package* package, uasset_guid_kind kind,
                                                 uasset_guid_info* out_info,
                                                 uasset_string* out_formatted, uasset_error* error);
/**
 * Returns the number of generation records, or 0 for a NULL package.
 */
UASSET_API uint32_t uasset_package_generation_count(uasset_package* package);
/**
 * Copies one generation export/name count record.
 */
UASSET_API uasset_status uasset_package_get_generation(uasset_package* package, uint32_t index,
                                                       uasset_generation_info* out_info,
                                                       uasset_error* error);
/**
 * Returns the number of custom version entries, or 0 for a NULL package.
 */
UASSET_API uint32_t uasset_package_custom_version_count(uasset_package* package);
/**
 * Copies a custom version entry including its GUID key, value and names.
 */
UASSET_API uasset_status uasset_package_get_custom_version(uasset_package* package, uint32_t index,
                                                           uasset_custom_version_info* out_info,
                                                           uasset_string* out_key,
                                                           uasset_string* out_friendly_name,
                                                           uasset_string* out_registered_name,
                                                           uasset_error* error);
/**
 * Copies a summary chunk ID entry.
 */
UASSET_API uasset_status uasset_package_get_chunk_id(uasset_package* package, uint32_t index,
                                                     int32_t* out_chunk_id, uasset_error* error);
/**
 * Copies an additional-package-to-cook string.
 */
UASSET_API uasset_status uasset_package_get_additional_package(uasset_package* package,
                                                               uint32_t index,
                                                               uasset_string* out_name,
                                                               uasset_error* error);

/* Asset registry queries. */
/** Extra-package dependency flag bits (EExtraDependencyFlags). */
#define UASSET_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_NONE 0U
#define UASSET_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_BUILD 1U
#define UASSET_ASSET_REGISTRY_EXTRA_DEPENDENCY_FLAG_PROPAGATE_MANAGE 2U

/** Trailer payload filter flag bits (EFilterFlags). */
#define UASSET_TRAILER_FILTER_FLAG_NONE 0U
#define UASSET_TRAILER_FILTER_FLAG_ASSET 1U
#define UASSET_TRAILER_FILTER_FLAG_PATH 2U
#define UASSET_TRAILER_FILTER_FLAG_MIN_SIZE 4U
#define UASSET_TRAILER_FILTER_FLAG_EDITOR_BULK_DATA_CODE 8U
#define UASSET_TRAILER_FILTER_FLAG_MAP_CONTENT 16U

/** Trailer payload access modes. */
#define UASSET_TRAILER_ACCESS_MODE_LOCAL 0U
#define UASSET_TRAILER_ACCESS_MODE_REFERENCED 1U
#define UASSET_TRAILER_ACCESS_MODE_VIRTUALIZED 2U

/**
 * Decodes raw extra-package dependency flags into a comma-separated name list.
 *
 * Known bits map to Build and PropagateManage; unknown bits are reported as
 * UNKNOWN_0x... so callers do not lose raw information. Flags zero returns
 * "None". out_flags is unchanged on error.
 */
UASSET_API uasset_status uasset_asset_registry_describe_extra_dependency_flags(
    uint32_t flags, uasset_string* out_flags, uasset_error* error);

/**
 * Dependency classes reported by package-level aggregation.
 *
 * Classes remain distinct as required by Specifications/09-Dependencies.md
 * section 7; values are derived from parsed package sections only.
 */
typedef enum uasset_dependency_class {
    /** Hard dependencies from imports, class packages, and DependsMap imports. */
    UASSET_DEPENDENCY_HARD = 0,
    /** Soft package declarations from the soft package reference list. */
    UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION = 1,
    /** Package parts of soft object path table entries. */
    UASSET_DEPENDENCY_SOFT_OBJECT_PATH = 2,
    /** Registry-derived used-in-game import packages. */
    UASSET_DEPENDENCY_REGISTRY_USED_IMPORT = 3,
    /** Registry-derived used-in-game soft package declarations. */
    UASSET_DEPENDENCY_REGISTRY_USED_SOFT_PACKAGE = 4,
    /** Registry-derived extra package dependency names. */
    UASSET_DEPENDENCY_REGISTRY_EXTRA = 5
} uasset_dependency_class;

/**
 * Derived preload dependency edge metadata.
 */
typedef struct uasset_dependency_edge_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export index owning the dependency range. */
    int32_t source_export_index;
    /** Ordering category 1..4 (serialization/creation ordering). */
    int32_t category;
    /** Raw package index stored in the preload dependency array. */
    int32_t target_package_index;
    /** Reserved padding. */
    uint32_t reserved;
} uasset_dependency_edge_info;

/**
 * Returns the number of aggregated dependency names for a class, or 0.
 */
UASSET_API uint32_t uasset_package_dependency_count(const uasset_package* package,
                                                    uasset_dependency_class kind);
/**
 * Copies one aggregated dependency package name for a class.
 *
 * Self-references are excluded from these reported sets; underlying sections
 * are unchanged. Names are sorted in deterministic discovery order.
 */
UASSET_API uasset_status uasset_package_get_dependency(const uasset_package* package,
                                                       uasset_dependency_class kind, uint32_t index,
                                                       uasset_string* out_package_name,
                                                       uasset_error* error);
/**
 * Returns the number of derived preload dependency edges, or 0.
 */
UASSET_API uint32_t uasset_package_dependency_edge_count(const uasset_package* package);
/**
 * Copies one preload dependency edge and its resolved target package name.
 *
 * The target package name is empty for local/unresolved targets; the raw
 * target package index is always recorded.
 */
UASSET_API uasset_status uasset_package_get_dependency_edge(const uasset_package* package,
                                                            uint32_t index,
                                                            uasset_dependency_edge_info* out_info,
                                                            uasset_string* out_target_package_name,
                                                            uasset_error* error);

/**
 * Region classification of an unknown/intervening byte range.
 */
typedef enum uasset_unknown_range_region {
    /** Uninterpreted gap within the package header region. */
    UASSET_UNKNOWN_RANGE_HEADER = 0,
    /** Uninterpreted gap between header/export data and the end tag. */
    UASSET_UNKNOWN_RANGE_DATA = 1,
    /** Gap at/after the package end tag, including around a trailer. */
    UASSET_UNKNOWN_RANGE_TRAILER = 2
} uasset_unknown_range_region;

/**
 * Unknown/intervening byte range in a loaded package's original buffer.
 */
typedef struct uasset_unknown_range_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_unknown_range_region value. */
    uint32_t region;
    /** Start offset in the original package buffer. */
    uint64_t offset;
    /** Byte length (always nonzero). */
    uint64_t size;
} uasset_unknown_range_info;

/**
 * Returns the number of unknown/intervening byte ranges, or 0.
 *
 * Ranges are sorted, non-overlapping complements of parsed header sections,
 * offset-table blocks, export payloads, trailer and end tag in the original
 * source buffer. Programmatic or non-source packages return 0.
 */
UASSET_API uint32_t uasset_package_unknown_range_count(const uasset_package* package);
/**
 * Copies one unknown/intervening byte range descriptor.
 *
 * The underlying bytes remain available via uasset_package_get_original_bytes and
 * are preserved on rewrite.
 */
UASSET_API uasset_status uasset_package_get_unknown_range(const uasset_package* package,
                                                          uint32_t index,
                                                          uasset_unknown_range_info* out_info,
                                                          uasset_error* error);

/**
 * Returns the number of asset registry objects, or 0 for a NULL package.
 */
UASSET_API uint32_t uasset_package_asset_registry_object_count(uasset_package* package);
/**
 * Copies an asset registry object path, class name and tag count.
 */
UASSET_API uasset_status uasset_package_get_asset_registry_object(
    uasset_package* package, uint32_t index, uasset_string* out_object_path,
    uasset_string* out_class_name, uint32_t* out_tag_count, uasset_error* error);
/**
 * Copies one key/value tag for an asset registry object.
 */
UASSET_API uasset_status uasset_package_get_asset_registry_tag(
    uasset_package* package, uint32_t object_index, uint32_t tag_index, uasset_string* out_key,
    uasset_string* out_value, uasset_error* error);
/**
 * Returns the number of extra package dependency records.
 */
UASSET_API uint32_t uasset_package_asset_registry_extra_dependency_count(uasset_package* package);
/**
 * Copies an extra package dependency name reference and flags mask.
 */
UASSET_API uasset_status uasset_package_get_asset_registry_extra_dependency(
    uasset_package* package, uint32_t index, uasset_name_ref* out_name, uint32_t* out_flags,
    uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_PACKAGE_METADATA_H */
