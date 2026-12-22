#ifndef LIBUASSET_LIBUASSET_METADATA_H
#define LIBUASSET_LIBUASSET_METADATA_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Presence or extraction state for an optional metadata field.
 */
typedef enum lu_metadata_state {
    /** The field is known to be absent from the parsed package. */
    LU_METADATA_ABSENT = 0,
    /** The field is present and was decoded. */
    LU_METADATA_PRESENT = 1,
    /** The field cannot be determined without additional schema/context. */
    LU_METADATA_UNKNOWN = 2,
    /** The field requires an unsupported serialization feature or layout. */
    LU_METADATA_UNSUPPORTED = 3,
    /** The field could not be decoded because an optional parse failed. */
    LU_METADATA_UNAVAILABLE = 4
} lu_metadata_state;

/**
 * Kinds of package GUID fields exposed by lu_package_get_guid.
 */
typedef enum lu_guid_kind {
    /** Legacy package GUID (UE5 < 1016 layout). */
    LU_GUID_LEGACY = 0,
    /** Persistent package GUID. */
    LU_GUID_PERSISTENT = 1,
    /** Owner persistent GUID (older UE4 layout). */
    LU_GUID_OWNER = 2
} lu_guid_kind;

/**
 * Kinds of engine version fields exposed by lu_package_get_engine_version.
 */
typedef enum lu_engine_version_kind {
    /** Engine build that saved the package. */
    LU_ENGINE_VERSION_SAVED = 0,
    /** Engine version the package is compatible with. */
    LU_ENGINE_VERSION_COMPATIBLE = 1
} lu_engine_version_kind;

/**
 * Extended package details for metadata inspection and verbose reporting.
 *
 * All fields are filled by lu_package_get_details, which sets struct_size.
 */
typedef struct lu_package_details {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Size of the source package buffer in bytes (0 for programmatic packages). */
    uint64_t file_size;
    /** Normalized package file tag (0x9E2A83C1). */
    uint32_t package_tag;
    /** Raw LegacyFileVersion value before offset-table unpacking. */
    int32_t raw_legacy_file_version;
    /** Opaque package source field from the summary. */
    uint32_t package_source;
    /** Legacy compression flags (0 for accepted packages). */
    uint32_t compression_flags;
    /** Number of legacy compressed chunk records (0 for accepted packages). */
    uint32_t compressed_chunk_count;
    /** Number of AdditionalPackagesToCook strings. */
    uint32_t additional_package_count;
    /** Number of summary chunk IDs. */
    uint32_t chunk_id_count;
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
    /** Number of embedded asset registry object records. */
    uint32_t asset_registry_object_count;
    /** Total asset registry tag pairs across all object records. */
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
    /** Bytes between BulkDataStartOffset and the end tag (0 when empty). */
    uint64_t bulk_data_region_size;
    /** Offset table overflow field. */
    uint64_t offset_table_overflow_offset;
    /** Offset table end offset in the package buffer. */
    uint64_t offset_table_end_offset;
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
    /** Number of leading names referenced from export data. */
    int32_t names_referenced_from_export_data_count;
    /** Nonzero when the package uses byte-swapped encoding. */
    uint8_t byte_swapped;
    /** Nonzero when the cooked package flag is set. */
    uint8_t is_cooked;
    /** Nonzero when the editor-only package flag is set. */
    uint8_t is_editor_only;
    /** Nonzero when the filter-editor-only package flag is set. */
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
} lu_package_details;

/**
 * Section range information exposed by lu_package_get_section.
 */
typedef struct lu_section_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the section is present in the package. */
    uint8_t present;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Section start offset in the package buffer. */
    uint64_t offset;
    /** Section end offset (exclusive) in the package buffer. */
    uint64_t end_offset;
    /** Serialized section size in bytes. */
    uint64_t size;
} lu_section_info;

/**
 * Engine version metadata exposed by lu_package_get_engine_version.
 */
typedef struct lu_engine_version_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Engine major version. */
    uint16_t major;
    /** Engine minor version. */
    uint16_t minor;
    /** Engine patch version. */
    uint16_t patch;
    /** Nonzero when the version field is present in the package. */
    uint8_t present;
    /** Nonzero when the changelist high bit marks a licensee build. */
    uint8_t is_licensee_build;
    /** Raw changelist value including any licensee flag bit. */
    uint32_t changelist;
    /** Changelist value with the licensee flag masked off. */
    uint32_t changelist_number;
} lu_engine_version_info;

/**
 * GUID metadata exposed by lu_package_get_guid.
 */
typedef struct lu_guid_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** First 32-bit GUID word. */
    uint32_t a;
    /** Second 32-bit GUID word. */
    uint32_t b;
    /** Third 32-bit GUID word. */
    uint32_t c;
    /** Fourth 32-bit GUID word. */
    uint32_t d;
    /** Nonzero when the GUID field is present. */
    uint8_t present;
    /** Reserved padding. */
    uint8_t reserved[3];
} lu_guid_info;

/**
 * Package summary generation record.
 */
typedef struct lu_generation_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Export count recorded for the generation. */
    int32_t export_count;
    /** Name count recorded for the generation. */
    int32_t name_count;
} lu_generation_info;

/**
 * Custom version entry exposed by lu_package_get_custom_version.
 */
typedef struct lu_custom_version_info {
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
    /** Nonzero when the key is a registered custom version. */
    uint8_t is_registered;
    /** Reserved padding. */
    uint8_t reserved[2];
} lu_custom_version_info;

/**
 * Thumbnail table entry summary exposed by lu_package_get_thumbnail.
 */
typedef struct lu_thumbnail_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Image width in pixels. */
    int32_t width;
    /** Image height in pixels. */
    int32_t height;
    /** Nonzero when the encoded image is JPEG rather than PNG. */
    uint8_t is_jpeg;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Original file offset recorded in the thumbnail table entry. */
    int32_t original_file_offset;
    /** Encoded image payload size in bytes. */
    uint64_t compressed_size;
    /** Payload file offset in the source package. */
    uint64_t payload_offset;
} lu_thumbnail_info;

/**
 * World tile info exposed by lu_package_get_world_tile_info.
 */
typedef struct lu_world_tile_info {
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
} lu_world_tile_info;

/**
 * World tile LOD record exposed by lu_package_get_world_tile_lod.
 */
typedef struct lu_world_tile_lod_info {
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
} lu_world_tile_lod_info;

/**
 * Package trailer summary exposed by lu_package_get_trailer_info.
 */
typedef struct lu_trailer_info {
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
} lu_trailer_info;

/**
 * Package trailer lookup entry exposed by lu_package_get_trailer_entry.
 */
typedef struct lu_trailer_entry_info {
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
    /** Payload file offset, or -1 for absent/virtualized payloads. */
    int64_t offset_in_file;
    /** Stored compressed payload size. */
    uint64_t compressed_size;
    /** Uncompressed payload size. */
    uint64_t raw_size;
    /** 20-byte content identifier. */
    uint8_t identifier[20];
} lu_trailer_entry_info;

/**
 * Derived export metadata exposed by lu_package_get_export_metadata.
 */
typedef struct lu_export_metadata {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** State of the derived ParentClass metadata (lu_metadata_state). */
    uint8_t parent_class_state;
    /** State of the derived GeneratedClass metadata (lu_metadata_state). */
    uint8_t generated_class_state;
    /** Reserved padding. */
    uint8_t reserved[2];
} lu_export_metadata;

/**
 * Diagnostic detail exposed by lu_package_get_diagnostic_detail.
 */
typedef struct lu_diagnostic_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Diagnostic severity. */
    lu_severity severity;
    /** Nonzero when offset is meaningful. */
    uint8_t has_offset;
    /** Reserved padding. */
    uint8_t reserved[3];
    /** Byte offset associated with the diagnostic. */
    uint64_t offset;
} lu_diagnostic_info;

/* Extended summary and section metadata queries. */
/**
 * Copies extended summary and section metadata into out_details.
 *
 * @param package Non-NULL package handle.
 * @param out_details Non-NULL output struct overwritten by the library.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_details(lu_package* package, lu_package_details* out_details,
                                        lu_error* error);
/**
 * Returns the number of named package sections, or 0 for NULL package.
 */
LU_API uint32_t lu_package_section_count(lu_package* package);
/**
 * Copies a named section's offset, size and presence.
 *
 * @param package Non-NULL package handle.
 * @param index Section index in [0, lu_package_section_count).
 * @param out_name Non-NULL output name released with lu_string_release.
 * @param out_info Non-NULL output range struct.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT/LU_ERROR_INTERNAL.
 */
LU_API lu_status lu_package_get_section(lu_package* package, uint32_t index, lu_string* out_name,
                                        lu_section_info* out_info, lu_error* error);
/**
 * Copies the summary PackageName string.
 *
 * @param package Non-NULL package handle.
 * @param out_name Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_package_name(lu_package* package, lu_string* out_name,
                                             lu_error* error);
/**
 * Copies the summary LocalizationId string (empty when absent).
 *
 * @param package Non-NULL package handle.
 * @param out_id Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_localization_id(lu_package* package, lu_string* out_id,
                                                lu_error* error);
/**
 * Decodes package flag bits into comma-separated symbolic names.
 *
 * Unknown set bits are reported as UNKNOWN_0xXXXXXXXX. When flags is zero the
 * result is "PKG_None".
 *
 * @param package Non-NULL package handle.
 * @param flags Raw package flag bits to decode.
 * @param out_names Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_describe_flags(lu_package* package, uint32_t flags,
                                           lu_string* out_names, lu_error* error);
/**
 * Copies a saved or compatible engine version and its branch string.
 *
 * @param package Non-NULL package handle.
 * @param kind Which engine version field to retrieve.
 * @param out_info Non-NULL output version struct.
 * @param out_branch Non-NULL output branch string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_engine_version(lu_package* package,
                                               lu_engine_version_kind kind,
                                               lu_engine_version_info* out_info,
                                               lu_string* out_branch, lu_error* error);
/**
 * Copies one package GUID field and its formatted GUID string.
 *
 * @param package Non-NULL package handle.
 * @param kind GUID field to retrieve.
 * @param out_info Non-NULL output GUID struct.
 * @param out_formatted Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_guid(lu_package* package, lu_guid_kind kind,
                                     lu_guid_info* out_info, lu_string* out_formatted,
                                     lu_error* error);
/**
 * Returns the number of generation records, or 0 for NULL package.
 */
LU_API uint32_t lu_package_generation_count(lu_package* package);
/**
 * Copies one generation record.
 *
 * @param package Non-NULL package handle.
 * @param index Generation index.
 * @param out_info Non-NULL output struct.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_generation(lu_package* package, uint32_t index,
                                           lu_generation_info* out_info, lu_error* error);
/**
 * Returns the number of custom version entries, or 0 for NULL package.
 */
LU_API uint32_t lu_package_custom_version_count(lu_package* package);
/**
 * Copies one custom version entry, formatted key, friendly name and registered name.
 *
 * friendly_name is empty when has_friendly_name is zero; registered_name is
 * empty when the GUID is not registered.
 *
 * @param package Non-NULL package handle.
 * @param index Custom version index.
 * @param out_info Non-NULL output struct.
 * @param out_key Non-NULL formatted GUID string released with lu_string_release.
 * @param out_friendly_name Non-NULL friendly name string released with lu_string_release.
 * @param out_registered_name Non-NULL registered name string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_custom_version(lu_package* package, uint32_t index,
                                               lu_custom_version_info* out_info,
                                               lu_string* out_key, lu_string* out_friendly_name,
                                               lu_string* out_registered_name, lu_error* error);
/**
 * Copies one summary chunk ID.
 *
 * @param package Non-NULL package handle.
 * @param index Chunk ID index.
 * @param out_chunk_id Non-NULL output receiving the chunk ID.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_chunk_id(lu_package* package, uint32_t index,
                                         int32_t* out_chunk_id, lu_error* error);
/**
 * Copies one AdditionalPackagesToCook string.
 *
 * @param package Non-NULL package handle.
 * @param index Additional package index.
 * @param out_name Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_additional_package(lu_package* package, uint32_t index,
                                                   lu_string* out_name, lu_error* error);

/* Asset registry queries. */
/**
 * Returns the number of embedded asset registry object records, or 0 for NULL package.
 */
LU_API uint32_t lu_package_asset_registry_object_count(lu_package* package);
/**
 * Copies an asset registry object's path, class name and tag count.
 *
 * @param package Non-NULL package handle.
 * @param index Object record index.
 * @param out_object_path Non-NULL output string released with lu_string_release.
 * @param out_class_name Non-NULL output string released with lu_string_release.
 * @param out_tag_count Non-NULL output receiving the tag pair count.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_asset_registry_object(lu_package* package, uint32_t index,
                                                      lu_string* out_object_path,
                                                      lu_string* out_class_name,
                                                      uint32_t* out_tag_count, lu_error* error);
/**
 * Copies one asset registry tag key/value pair.
 *
 * @param package Non-NULL package handle.
 * @param object_index Asset registry object index.
 * @param tag_index Tag index within the object.
 * @param out_key Non-NULL output string released with lu_string_release.
 * @param out_value Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_asset_registry_tag(lu_package* package, uint32_t object_index,
                                                   uint32_t tag_index, lu_string* out_key,
                                                   lu_string* out_value, lu_error* error);
/**
 * Returns the number of extra package dependencies, or 0 for NULL package.
 */
LU_API uint32_t lu_package_asset_registry_extra_dependency_count(lu_package* package);
/**
 * Copies one extra package dependency FName and raw flags value.
 *
 * @param package Non-NULL package handle.
 * @param index Extra dependency index.
 * @param out_name Non-NULL output name reference.
 * @param out_flags Non-NULL output receiving raw dependency flags.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_asset_registry_extra_dependency(lu_package* package,
                                                                uint32_t index,
                                                                lu_name_ref* out_name,
                                                                uint32_t* out_flags,
                                                                lu_error* error);

/* Package metadata section queries. */
/**
 * Returns the number of package metadata object entries, or 0 for NULL package.
 */
LU_API uint32_t lu_package_metadata_object_count(lu_package* package);
/**
 * Copies a package metadata object entry's formatted soft object path and tag count.
 *
 * @param package Non-NULL package handle.
 * @param index Object entry index.
 * @param out_object_path Non-NULL output string released with lu_string_release.
 * @param out_tag_count Non-NULL output receiving the tag count.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_metadata_object(lu_package* package, uint32_t index,
                                                lu_string* out_object_path,
                                                uint32_t* out_tag_count, lu_error* error);
/**
 * Copies one tag pair from a package metadata object entry.
 *
 * @param package Non-NULL package handle.
 * @param object_index Object entry index.
 * @param tag_index Tag index within the object entry.
 * @param out_key Non-NULL output string released with lu_string_release.
 * @param out_value Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_metadata_object_tag(lu_package* package, uint32_t object_index,
                                                    uint32_t tag_index, lu_string* out_key,
                                                    lu_string* out_value, lu_error* error);
/**
 * Returns the number of package metadata root entries, or 0 for NULL package.
 */
LU_API uint32_t lu_package_metadata_root_count(lu_package* package);
/**
 * Copies one package metadata root key/value entry.
 *
 * @param package Non-NULL package handle.
 * @param index Root entry index.
 * @param out_key Non-NULL output string released with lu_string_release.
 * @param out_value Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_metadata_root(lu_package* package, uint32_t index,
                                              lu_string* out_key, lu_string* out_value,
                                              lu_error* error);

/* Searchable names queries. */
/**
 * Returns the number of searchable-name map entries, or 0 for NULL package.
 */
LU_API uint32_t lu_package_searchable_name_entry_count(lu_package* package);
/**
 * Copies one searchable-name map entry's package index and name count.
 *
 * @param package Non-NULL package handle.
 * @param entry_index Entry index.
 * @param out_package_index Non-NULL output receiving the raw package index.
 * @param out_name_count Non-NULL output receiving the name count.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_searchable_name_entry(lu_package* package, uint32_t entry_index,
                                                      int32_t* out_package_index,
                                                      uint32_t* out_name_count, lu_error* error);
/**
 * Copies one resolved searchable FName.
 *
 * @param package Non-NULL package handle.
 * @param entry_index Entry index.
 * @param name_index Name index within the entry.
 * @param out_name Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_searchable_name(lu_package* package, uint32_t entry_index,
                                                uint32_t name_index, lu_string* out_name,
                                                lu_error* error);

/* Thumbnail queries. */
/**
 * Returns the number of thumbnail entries, or 0 for NULL package.
 */
LU_API uint32_t lu_package_thumbnail_count(lu_package* package);
/**
 * Copies thumbnail metadata, object class name and object path.
 *
 * @param package Non-NULL package handle.
 * @param index Thumbnail entry index.
 * @param out_info Non-NULL output struct.
 * @param out_object_class_name Non-NULL output string released with lu_string_release.
 * @param out_object_path Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_thumbnail(lu_package* package, uint32_t index,
                                          lu_thumbnail_info* out_info,
                                          lu_string* out_object_class_name,
                                          lu_string* out_object_path, lu_error* error);

/* World tile info queries. */
/**
 * Copies world tile info and its layer/parent package strings.
 *
 * @param package Non-NULL package handle.
 * @param out_info Non-NULL output struct with present flag.
 * @param out_layer_name Non-NULL output string released with lu_string_release.
 * @param out_parent_tile_package_name Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_world_tile_info(lu_package* package,
                                                lu_world_tile_info* out_info,
                                                lu_string* out_layer_name,
                                                lu_string* out_parent_tile_package_name,
                                                lu_error* error);
/**
 * Copies one world tile LOD record.
 *
 * @param package Non-NULL package handle.
 * @param index LOD record index.
 * @param out_info Non-NULL output struct.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_world_tile_lod(lu_package* package, uint32_t index,
                                               lu_world_tile_lod_info* out_info,
                                               lu_error* error);

/* Package trailer queries. */
/**
 * Copies package trailer summary information.
 *
 * @param package Non-NULL package handle.
 * @param out_info Non-NULL output struct with present flag.
 * @param error Optional error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT.
 */
LU_API lu_status lu_package_get_trailer_info(lu_package* package, lu_trailer_info* out_info,
                                             lu_error* error);
/**
 * Copies one package trailer lookup entry and access-mode name.
 *
 * @param package Non-NULL package handle.
 * @param index Lookup entry index.
 * @param out_info Non-NULL output struct.
 * @param out_access_mode_name Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_trailer_entry(lu_package* package, uint32_t index,
                                              lu_trailer_entry_info* out_info,
                                              lu_string* out_access_mode_name, lu_error* error);

/* Derived export metadata queries. */
/**
 * Extracts derived asset metadata available from an export table entry.
 *
 * Currently extracts ParentClass and GeneratedClass object references from the
 * export's tagged script-property stream when script serialization offsets are
 * present and the property stream parses. States distinguish absent, present,
 * unknown, unsupported and unavailable outcomes.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index.
 * @param out_metadata Non-NULL output struct receiving states.
 * @param out_parent_class Non-NULL output string released with lu_string_release.
 * @param out_generated_class Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_export_metadata(lu_package* package, uint32_t export_index,
                                                lu_export_metadata* out_metadata,
                                                lu_string* out_parent_class,
                                                lu_string* out_generated_class, lu_error* error);

/* Diagnostic detail queries. */
/**
 * Copies diagnostic severity, category, section, offset and message.
 *
 * @param package Non-NULL package handle.
 * @param index Diagnostic index.
 * @param out_info Non-NULL output struct.
 * @param out_category Non-NULL output string released with lu_string_release.
 * @param out_section Non-NULL output string released with lu_string_release.
 * @param out_message Non-NULL output string released with lu_string_release.
 * @param error Optional error output.
 * @return LU_OK or an argument/allocation error.
 */
LU_API lu_status lu_package_get_diagnostic_detail(lu_package* package, uint32_t index,
                                                  lu_diagnostic_info* out_info,
                                                  lu_string* out_category, lu_string* out_section,
                                                  lu_string* out_message, lu_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_LIBUASSET_METADATA_H */
