#ifndef LIBUASSET_ADVANCED_PACKAGE_CAPABILITIES_H
#define LIBUASSET_ADVANCED_PACKAGE_CAPABILITIES_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** ABI layout/version identifier returned by lu_abi_version(). */
#define LU_ABI_VERSION 1U

/* Package lifecycle and I/O feature bits (lu_capabilities.package_features). */
#define LU_CAP_PACKAGE_OPEN_MEMORY (1ULL << 0)
#define LU_CAP_PACKAGE_OPEN_FILE (1ULL << 1)
#define LU_CAP_PACKAGE_OPEN_STREAM (1ULL << 2)
#define LU_CAP_PACKAGE_WRITE_MEMORY (1ULL << 3)
#define LU_CAP_PACKAGE_WRITE_FILE (1ULL << 4)
#define LU_CAP_PACKAGE_WRITE_STREAM (1ULL << 5)
#define LU_CAP_PACKAGE_SAVED_HASH_VERIFY (1ULL << 6)
#define LU_CAP_PACKAGE_PRIMARY_SPOT_AUTHORING (1ULL << 7)
#define LU_CAP_PACKAGE_CUSTOM_VERSION_DECLARE (1ULL << 8)
#define LU_CAP_PACKAGE_RAW_EXPORT_REPLACE (1ULL << 9)
#define LU_CAP_PACKAGE_CONFIGURABLE_LIMITS (1ULL << 10)
#define LU_CAP_PACKAGE_ORIGINAL_BYTES_VIEW (1ULL << 11)
#define LU_CAP_PACKAGE_TAGGED_STRUCT_AUTHORING (1ULL << 12)
#define LU_CAP_PACKAGE_PROVED_EXPORT_DISPLACEMENT (1ULL << 13)
#define LU_CAP_PACKAGE_DEPENDENCY_AGGREGATION (1ULL << 14)
#define LU_CAP_PACKAGE_CUSTOM_VERSION_REGISTER (1ULL << 15)
#define LU_CAP_PACKAGE_ENGINE_VERSION_COMPATIBILITY (1ULL << 16)
#define LU_CAP_PACKAGE_PATH_EQUALITY (1ULL << 17)
#define LU_CAP_PACKAGE_TRAILER_PAYLOAD_CLASSIFICATION (1ULL << 18)
#define LU_CAP_PACKAGE_BULK_RECORD_VALIDATION (1ULL << 19)
#define LU_CAP_PACKAGE_EDITOR_BULK_CLASSIFICATION (1ULL << 20)
#define LU_CAP_PACKAGE_WORLD_NATIVE_DECODE (1ULL << 21)
#define LU_CAP_PACKAGE_WORLD_PARTITION_DECODE (1ULL << 22)
#define LU_CAP_PACKAGE_WORLD_COMPOSITION_DECODE (1ULL << 23)
#define LU_CAP_PACKAGE_ASSET_TYPE_DECODE (1ULL << 24)
#define LU_CAP_PACKAGE_OBJECT_PAYLOAD_DECODE (1ULL << 25)
#define LU_CAP_PACKAGE_OBJECT_GRAPH (1ULL << 26)
#define LU_CAP_PACKAGE_SCHEMA_REGISTRY (1ULL << 27)
#define LU_CAP_PACKAGE_SCHEMA_PROPERTY_MATCH (1ULL << 28)
#define LU_CAP_PACKAGE_MAPPED_FILE_INPUT (1ULL << 29)
#define LU_CAP_PACKAGE_UNKNOWN_RANGE_DESCRIPTORS (1ULL << 30)
#define LU_CAP_PACKAGE_ERROR_SEVERITY (1ULL << 31)
#define LU_CAP_PACKAGE_PROPERTY_LOOKUP (1ULL << 32)
#define LU_CAP_PACKAGE_ENUM_OBJECT_REFLECTION (1ULL << 33)
#define LU_CAP_PACKAGE_CLASS_SCHEMA_LAYOUTS (1ULL << 34)
#define LU_CAP_PACKAGE_PROPERTY_DELTA_DEFAULTS (1ULL << 35)
#define LU_CAP_PACKAGE_NATIVE_OBJECT_REGISTRY (1ULL << 36)
#define LU_CAP_PACKAGE_LAZY_GUID_REMAP_CLASSIFY (1ULL << 37)
#define LU_CAP_PACKAGE_WORLD_PARTITION_NATIVE (1ULL << 38)
#define LU_CAP_PACKAGE_OFPA_VALIDATION (1ULL << 39)
#define LU_CAP_PACKAGE_ASSET_TAGGED_LOOKUP (1ULL << 40)
#define LU_CAP_PACKAGE_BULK_PLACEMENT_VALIDATION (1ULL << 41)
/** Borrowed uncompressed inline and local end-of-package payloads. */
#define LU_CAP_PACKAGE_LOCAL_BULK_PAYLOAD (1ULL << 42)
/** Borrow stored metadata strings without allocating converted copies. */
#define LU_CAP_PACKAGE_METADATA_STRING_VIEWS (1ULL << 43)
/** Read-only selective table inspection without decoding the entire package. */
#define LU_CAP_PACKAGE_SECTION_INSPECTION (1ULL << 44)
/** Read-only alignment/padding span inspection and required-alignment validation. */
#define LU_CAP_PACKAGE_ALIGNMENT_INSPECTION (1ULL << 45)
/** Read-only editor metadata and asset-registry consistency warnings. */
#define LU_CAP_PACKAGE_SEMANTIC_CONSISTENCY (1ULL << 46)
/** Read-only soft dependency declaration validation findings. */
#define LU_CAP_PACKAGE_DEPENDENCY_VALIDATION (1ULL << 47)
/** Layered structural/semantic/compatibility report, optionally with value diagnostics. */
#define LU_CAP_PACKAGE_VALIDATION_LAYERS (1ULL << 48)
/** Read-only world/level/actor/component ownership validation findings. */
#define LU_CAP_PACKAGE_WORLD_OWNERSHIP_VALIDATION (1ULL << 49)
/** DataTable reflected-field, raw data/row and caller-schema row value inspection. */
#define LU_CAP_PACKAGE_DATA_TABLE_INSPECTION (1ULL << 50)
/** Raw stored summary metadata snapshot. */
#define LU_CAP_PACKAGE_SUMMARY_METADATA (1ULL << 51)
/** Lightweight export tagged-prefix detection and framing. */
#define LU_CAP_PACKAGE_EXPORT_PREFIX_DETECTION (1ULL << 52)
/** Version-gated name-table duplicate/hash diagnostics. */
#define LU_CAP_PACKAGE_NAME_TABLE_DIAGNOSTICS (1ULL << 53)
/** Package-local World Partition actor registry discovery. */
#define LU_CAP_PACKAGE_WORLD_PARTITION_REGISTRY_DISCOVERY (1ULL << 54)
/** Read-only asset preservation inspection report. */
#define LU_CAP_PACKAGE_ASSET_PRESERVATION_INSPECTION (1ULL << 55)
/** Package-aware persisted FEditorBulkData flag/bounds/trailer validation. */
#define LU_CAP_PACKAGE_EDITOR_BULK_VALIDATION (1ULL << 56)
/** Layered validation SavedHash coverage reporting and opt-in verification. */
#define LU_CAP_PACKAGE_VALIDATION_SAVED_HASH (1ULL << 57)
/** Structured custom-version key/revision/bound diagnostic fields. */
#define LU_CAP_PACKAGE_CUSTOM_VERSION_DIAGNOSTICS (1ULL << 58)
/** Offset-table row span consistency validation against decoded sections. */
#define LU_CAP_PACKAGE_OFFSET_TABLE_SPAN_VALIDATION (1ULL << 59)
/** CDO tagged-body property resolution against caller schema/default context. */
#define LU_CAP_PACKAGE_CDO_PROPERTY_RESOLUTION (1ULL << 60)
/** Property-delta save-context filtering and classification diagnostics. */
#define LU_CAP_PACKAGE_PROPERTY_DELTA_SAVE_CONTEXT (1ULL << 61)
/** Lenient, strict and warning-suppression validation policy modes. */
#define LU_CAP_PACKAGE_VALIDATION_MODES (1ULL << 62)
/** In-package level-instance and world-composition validation reports. */
#define LU_CAP_PACKAGE_WORLD_VALIDATION (1ULL << 63)

/* Parsed package section feature bits (lu_capabilities.section_features). */
#define LU_CAP_SECTION_NAMES (1ULL << 0)
#define LU_CAP_SECTION_IMPORTS (1ULL << 1)
#define LU_CAP_SECTION_EXPORTS (1ULL << 2)
#define LU_CAP_SECTION_SOFT_OBJECT_PATHS (1ULL << 3)
#define LU_CAP_SECTION_GATHERABLE_TEXT (1ULL << 4)
#define LU_CAP_SECTION_PACKAGE_METADATA (1ULL << 5)
#define LU_CAP_SECTION_DEPENDS (1ULL << 6)
#define LU_CAP_SECTION_SOFT_PACKAGE_REFS (1ULL << 7)
#define LU_CAP_SECTION_SEARCHABLE_NAMES (1ULL << 8)
#define LU_CAP_SECTION_THUMBNAILS (1ULL << 9)
#define LU_CAP_SECTION_ASSET_REGISTRY (1ULL << 10)
#define LU_CAP_SECTION_WORLD_TILE_INFO (1ULL << 11)
#define LU_CAP_SECTION_IMPORT_TYPE_HIERARCHIES (1ULL << 12)
#define LU_CAP_SECTION_PRELOAD_DEPENDENCIES (1ULL << 13)
#define LU_CAP_SECTION_OFFSET_TABLE (1ULL << 14)
#define LU_CAP_SECTION_TRAILER_V1 (1ULL << 15)
#define LU_CAP_SECTION_TRAILER_V2 (1ULL << 16)
#define LU_CAP_SECTION_THUMBNAIL_PAYLOAD_VIEW (1ULL << 17)
#define LU_CAP_SECTION_TRAILER_PAYLOAD_VIEW (1ULL << 18)
#define LU_CAP_SECTION_TRAILER_COMPRESSED_VALIDATION (1ULL << 19)
#define LU_CAP_SECTION_TRAILER_PAYLOAD_ENTRY (1ULL << 20)
#define LU_CAP_SECTION_TRAILER_PAYLOAD_VALIDATION (1ULL << 21)
#define LU_CAP_SECTION_COMPRESSED_BLOCK_VALIDATION (1ULL << 22)

/* Property type value decoding feature bits. */
#define LU_CAP_PROPERTY_SCALARS (1ULL << 0)
#define LU_CAP_PROPERTY_BOOL (1ULL << 1)
#define LU_CAP_PROPERTY_BYTE_ENUM (1ULL << 2)
#define LU_CAP_PROPERTY_NAME (1ULL << 3)
#define LU_CAP_PROPERTY_FSTRING (1ULL << 4)
#define LU_CAP_PROPERTY_COMPACT_STRINGS (1ULL << 5)
#define LU_CAP_PROPERTY_TEXT (1ULL << 6)
#define LU_CAP_PROPERTY_OBJECT_REFERENCES (1ULL << 7)
#define LU_CAP_PROPERTY_WEAK_LAZY_INTERFACE (1ULL << 8)
#define LU_CAP_PROPERTY_SOFT_PATHS (1ULL << 9)
#define LU_CAP_PROPERTY_DELEGATES (1ULL << 10)
#define LU_CAP_PROPERTY_FIELD_PATH (1ULL << 11)
#define LU_CAP_PROPERTY_STRUCTS (1ULL << 12)
#define LU_CAP_PROPERTY_ARRAY (1ULL << 13)
#define LU_CAP_PROPERTY_SET (1ULL << 14)
#define LU_CAP_PROPERTY_MAP (1ULL << 15)
#define LU_CAP_PROPERTY_OPTIONAL (1ULL << 16)
#define LU_CAP_PROPERTY_LEGACY_TAGS (1ULL << 17)
#define LU_CAP_PROPERTY_OVERRIDE_RECORDS (1ULL << 18)
#define LU_CAP_PROPERTY_UNKNOWN_PRESERVATION (1ULL << 19)
#define LU_CAP_PROPERTY_TEXT_FORMATTING_OPTIONS (1ULL << 20)
#define LU_CAP_PROPERTY_DELEGATE_FORMATS (1ULL << 21)
#define LU_CAP_PROPERTY_FIELD_PATH_OWNER_GATE (1ULL << 22)
#define LU_CAP_PROPERTY_HISTORICAL_REFERENCE_TAGS (1ULL << 23)
#define LU_CAP_PROPERTY_VALUE_CONVERSION (1ULL << 24)
#define LU_CAP_PROPERTY_ENUM_TYPE_TREE_VALIDATION (1ULL << 25)
#define LU_CAP_PROPERTY_STRUCT_IDENTITY (1ULL << 26)
#define LU_CAP_PROPERTY_SNAPSHOT_DIAGNOSTICS (1ULL << 27)
#define LU_CAP_PROPERTY_LIST_DIAGNOSTICS (1ULL << 28)
#define LU_CAP_PROPERTY_FTEXT_CALLER_HOOKS (1ULL << 29)
#define LU_CAP_PROPERTY_DELEGATE_PAYLOAD_HOOKS (1ULL << 30)
#define LU_CAP_PROPERTY_SEMANTIC_DUPLICATE_WARNINGS (1ULL << 31)
/** Resolve stored enum names and flag combinations with a supplied schema. */
#define LU_CAP_PROPERTY_ENUM_MEMBER_RESOLUTION (1ULL << 32)
/** Match stored struct identities using explicit path or GUID mappings. */
#define LU_CAP_PROPERTY_STRUCT_IDENTITY_MAPPING (1ULL << 33)
/** Struct-property redirect/mismatch/fallback diagnostics with raw preservation. */
#define LU_CAP_PROPERTY_STRUCT_PROPERTY_DIAGNOSTICS (1ULL << 34)
/** Caller enum schema resolution for decoded values and enum conversions. */
#define LU_CAP_PROPERTY_ENUM_VALUE_RESOLUTION (1ULL << 35)
/** Multicast delegate load-time compaction/removal of compactable entries. */
#define LU_CAP_PROPERTY_MULTICAST_COMPACTION (1ULL << 36)
/** Resolved-schema static ArrayIndex versus ArrayDim validation. */
#define LU_CAP_PROPERTY_ARRAY_INDEX_VALIDATION (1ULL << 37)
/** Implicit schema matching by expected custom struct GUID identity. */
#define LU_CAP_PROPERTY_EXPECTED_STRUCT_GUID (1ULL << 38)
/** Pre-LWC float core struct values widened to double semantic leaves on load. */
#define LU_CAP_PROPERTY_LWC_VALUE_WIDENING (1ULL << 39)

/* Native structure / object feature bits. */
#define LU_CAP_STRUCT_NATIVE_MATH (1ULL << 0)
#define LU_CAP_STRUCT_NATIVE_GEOMETRY (1ULL << 1)
#define LU_CAP_STRUCT_NATIVE_CORE (1ULL << 2)
#define LU_CAP_STRUCT_TAGGED_STREAM (1ULL << 3)
#define LU_CAP_STRUCT_LWC_VARIANTS (1ULL << 4)
#define LU_CAP_STRUCT_SCHEMA_LIST (1ULL << 5)
#define LU_CAP_STRUCT_NATIVE_OBJECT_FIELDS (1ULL << 6)
#define LU_CAP_STRUCT_BLUEPRINT_PIN_TYPE (1ULL << 7)
#define LU_CAP_STRUCT_COMPRESSED_BUFFER (1ULL << 8)
#define LU_CAP_STRUCT_BULK_RECORD (1ULL << 9)
#define LU_CAP_STRUCT_NATIVE_EXTRA (1ULL << 10)
#define LU_CAP_STRUCT_FTEXT_RECORDS (1ULL << 11)
#define LU_CAP_STRUCT_REFERENCE_VALUES (1ULL << 12)
#define LU_CAP_STRUCT_DELEGATE_RECORDS (1ULL << 13)
#define LU_CAP_STRUCT_FIELD_PATH_RECORDS (1ULL << 14)
#define LU_CAP_STRUCT_WORLD_LEVELS (1ULL << 15)
#define LU_CAP_STRUCT_WORLD_PARTITION (1ULL << 16)
#define LU_CAP_STRUCT_WORLD_COMPOSITION (1ULL << 17)
#define LU_CAP_STRUCT_ASSET_TYPES (1ULL << 18)
#define LU_CAP_STRUCT_BULK_EDITOR (1ULL << 19)
#define LU_CAP_STRUCT_OBJECT_PAYLOAD (1ULL << 20)
#define LU_CAP_STRUCT_OBJECT_GRAPH (1ULL << 21)
#define LU_CAP_STRUCT_SCHEMA_REGISTRY (1ULL << 22)
#define LU_CAP_STRUCT_COMPRESSED_BLOCK_TABLE (1ULL << 23)
#define LU_CAP_STRUCT_IMMUTABLE_SCHEMA_DECODE (1ULL << 24)
#define LU_CAP_STRUCT_BLUEPRINT_OBJECTS (1ULL << 25)
#define LU_CAP_STRUCT_BLUEPRINT_GRAPH_VALIDATION (1ULL << 26)
#define LU_CAP_STRUCT_BLUEPRINT_VARIANTS (1ULL << 27)
#define LU_CAP_STRUCT_KISMET_FRAMING (1ULL << 28)
#define LU_CAP_STRUCT_WORLD_PARTITION_NATIVE (1ULL << 29)
#define LU_CAP_STRUCT_WORLD_PARTITION_OFPA (1ULL << 30)
#define LU_CAP_STRUCT_ASSET_PREFIX_FIELDS (1ULL << 31)
#define LU_CAP_STRUCT_CLASS_SCHEMA_LAYOUTS (1ULL << 32)
/** Tagged frame rate, frame time, qualified frame time and timecode reads. */
#define LU_CAP_STRUCT_FRAME_TIMING (1ULL << 33)
/** Standalone FString/FUtf8String wire validation and raw-unit inspection. */
#define LU_CAP_STRUCT_STRING_WIRE_VALIDATION (1ULL << 34)
/** Public binary primitive helpers and version-layout state. */
#define LU_CAP_STRUCT_BINARY_PRIMITIVES (1ULL << 35)
/** Dedicated asset extension readers (audio, textures, meshes, UMG, AI, materials, data assets,
 * DataTable, animation). */
#define LU_CAP_STRUCT_ASSET_EXTENSION_READERS (1ULL << 36)
/** Animation Blueprint reflected field readers. */
#define LU_CAP_STRUCT_ANIMATION_BLUEPRINT_READERS (1ULL << 37)
/** Compressed animation stream/bulk/codec-tail boundary inspection. */
#define LU_CAP_STRUCT_ANIMATION_COMPRESSED_BOUNDS (1ULL << 38)
/** Actor/component named member arrays (Children, components, layers, soft assets). */
#define LU_CAP_STRUCT_WORLD_ACTOR_MEMBERS (1ULL << 39)
/** Tagged-only stock struct classification and schema-less generic field support. */
#define LU_CAP_STRUCT_TAGGED_STOCK_STRUCT (1ULL << 40)
/** Extended tagged native core/float struct access and edit support. */
#define LU_CAP_STRUCT_TAGGED_NATIVE_EXTENDED (1ULL << 41)
/** EActorPackagingScheme resolution/inference policy helpers. */
#define LU_CAP_STRUCT_ACTOR_PACKAGING_SCHEME (1ULL << 42)
/** Structured FLevelInstanceID identity and equality helpers. */
#define LU_CAP_STRUCT_LEVEL_INSTANCE_IDENTITY (1ULL << 43)
/** Level-instance GUID uniqueness validation report. */
#define LU_CAP_STRUCT_LEVEL_INSTANCE_VALIDATION (1ULL << 44)
/** Single-package world-composition consistency validation report. */
#define LU_CAP_STRUCT_WORLD_COMPOSITION_VALIDATION (1ULL << 45)
/** Runtime-cell typed UPROPERTY decoding helpers. */
#define LU_CAP_STRUCT_WORLD_RUNTIME_CELL_PROPERTIES (1ULL << 46)
/** Spatial-hash grid configuration tagged-field decoding helpers. */
#define LU_CAP_STRUCT_WORLD_SPATIAL_HASH_CONFIG (1ULL << 47)
/** Borrowed external-package schema context and cross-package RowStruct resolution. */
#define LU_CAP_STRUCT_EXTERNAL_SCHEMA_CONTEXT (1ULL << 48)
/** Read-only decoding of the 10 documented UWorldPartition reflected top-level fields without
 * schema lookup. */
#define LU_CAP_STRUCT_WORLD_PARTITION_REFLECTED (1ULL << 49)
/** Cross-export data-layer membership consistency observation reports. */
#define LU_CAP_STRUCT_DATA_LAYER_MEMBERSHIP_CONSISTENCY (1ULL << 50)
/** Effective inherited class/struct schema resolution across local and external packages. */
#define LU_CAP_STRUCT_RESOLVED_CLASS_SCHEMA (1ULL << 51)
/** Automatic class-schema tagged property resolution and save-context filtering. */
#define LU_CAP_STRUCT_CLASS_PROPERTY_RESOLUTION (1ULL << 52)

/**
 * Runtime capability and configured format-limit discovery.
 *
 * Bit flags describe implemented library capabilities; limits report the
 * compiled default bounds used by parsing and property decoding. Consumers
 * should test feature bits rather than infer support from package versions.
 */
typedef struct lu_capabilities {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Public ABI version (LU_ABI_VERSION). */
    uint32_t abi_version;
    /** Package-info structure layout version. */
    uint32_t file_format_version;
    /** Reserved field; zero. */
    uint32_t reserved0;
    /** Minimum supported FileVersionUE4. */
    int32_t min_file_version_ue4;
    /** Maximum supported FileVersionUE4. */
    int32_t max_file_version_ue4;
    /** Minimum supported FileVersionUE5 (0 means UE4-era absent). */
    int32_t min_file_version_ue5;
    /** Maximum supported FileVersionUE5. */
    int32_t max_file_version_ue5;
    /** Maximum supported FileVersionLicenseeUE. */
    int32_t max_licensee_version;
    /** Default maximum general FString characters. */
    uint32_t max_string_characters;
    /** Default maximum property type-tree nodes. */
    uint32_t max_type_tree_nodes;
    /** Default maximum nesting depth. */
    uint32_t max_nesting_depth;
    /** Default maximum non-terminating property tags per stream. */
    uint32_t max_property_tags;
    /** Default maximum container elements. */
    uint32_t max_container_elements;
    /** Maximum decoded property value bytes (8 MiB). */
    uint32_t max_property_value_bytes;
    /** Maximum decoded property value nodes (65,536). */
    uint32_t max_property_nodes;
    /** Maximum schema-list nodes (65,536). */
    uint32_t max_schema_nodes;
    /** Package lifecycle/I/O feature bits. */
    uint64_t package_features;
    /** Parsed package section feature bits. */
    uint64_t section_features;
    /** Property value decode feature bits. */
    uint64_t property_type_features;
    /** Native structure and auxiliary decode feature bits. */
    uint64_t struct_features;
    /** Default maximum characters in a name-table FString. */
    uint32_t max_name_characters;
    /** Default maximum entries in a package section or table. */
    uint32_t max_section_entries;
    /** Default maximum entries in a metadata section. */
    uint32_t max_metadata_entries;
    /** Default maximum recursion depth for decoded property values (64). */
    uint32_t max_property_depth;
} lu_capabilities;

/** Returns the numeric public ABI version. */
LU_API uint32_t lu_abi_version(void);

/** Returns a static string naming the public ABI version ("1"). */
LU_API const char* lu_abi_version_string(void);

/**
 * Fills the capability and default-limit descriptor. out is unchanged on
 * error. error may be NULL.
 */
LU_API lu_status lu_library_get_capabilities(lu_capabilities* out, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PACKAGE_CAPABILITIES_H */
