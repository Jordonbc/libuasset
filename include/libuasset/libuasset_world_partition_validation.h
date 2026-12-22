#ifndef LIBUASSET_LIBUASSET_WORLD_PARTITION_VALIDATION_H
#define LIBUASSET_LIBUASSET_WORLD_PARTITION_VALIDATION_H

#include "libuasset_world_partition.h"
#include "libuasset_world_partition_descriptor.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Read-side consistency findings for one package's OFPA metadata. */
#define LU_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT 0x00000001U
#define LU_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG 0x00000002U
#define LU_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG 0x00000004U
#define LU_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG 0x00000008U
#define LU_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE 0x00000010U
#define LU_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY 0x00000020U
#define LU_OFPA_VALIDATION_ISSUE_ACTOR_CLASS_PATH_MISMATCH 0x00000040U
#define LU_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH 0x00000080U

/**
 * Read-only OFPA content and registry metadata consistency report.
 *
 * The validator inspects package flags, export classes, package name and
 * ActorMetaData/ActorMetaDataClass tags through existing public readers. It
 * does not rewrite registry tags, descriptor bytes, package paths, GUIDs or
 * opaque custom-version data. External package files are never opened, so
 * external reference existence is reported as unverified rather than guessed.
 */
typedef struct lu_ofpa_package_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bitwise union of LU_OFPA_VALIDATION_ISSUE_* values. */
    uint32_t issue_flags;
    /** Total exports in the package. */
    uint32_t export_count;
    /** Exports resolving to /Script/Engine.World. */
    uint32_t world_export_count;
    /** Exports resolving to /Script/Engine.WorldPartition. */
    uint32_t world_partition_export_count;
    /** First actor-registry object index when has_actor_registry_metadata. */
    uint32_t actor_registry_object_index;
    /** Total ActorMetaData custom-version entries. */
    uint32_t actor_metadata_version_count;
    /** ActorMetaData entries with a documented gate maximum. */
    uint32_t actor_metadata_known_version_count;
    /** ActorMetaData entries with an undocumented GUID key. */
    uint32_t actor_metadata_unknown_version_count;
    /** ActorMetaData entries older than documented maximum gates. */
    uint32_t actor_metadata_historical_gate_count;
    /** lu_ofpa_package_kind for the package summary name. */
    uint32_t package_path_kind;
    /** lu_ofpa_packaging_scheme inferred from the external filename. */
    uint32_t package_path_scheme;
    /** Decoded ActorMetaData descriptor payload byte length. */
    uint64_t descriptor_size;
    /** Nonzero when PKG_ContainsMap is stored. */
    uint8_t contains_map;
    /** Nonzero when PKG_ContainsMapData is stored. */
    uint8_t contains_map_data;
    /** Nonzero when WorldTileInfoDataOffset is present. */
    uint8_t has_world_tile;
    /** Nonzero when at least one World export exists. */
    uint8_t has_world_export;
    /** Nonzero when at least one WorldPartition export exists. */
    uint8_t has_world_partition_export;
    /** Nonzero when ActorMetaData/ActorMetaDataClass tags were found. */
    uint8_t has_actor_registry_metadata;
    /** Nonzero when descriptor payload must remain opaque. */
    uint8_t actor_registry_opaque_required;
    /** Nonzero when descriptor class comparison was performed. */
    uint8_t actor_registry_consistency_checked;
    /** Nonzero when ActorMetaDataClass matches descriptor BaseClass. */
    uint8_t actor_registry_class_matches_base;
    /** Nonzero when ActorMetaDataClass matches descriptor NativeClass. */
    uint8_t actor_registry_class_matches_native;
    /** Nonzero when descriptor carried BaseClass/NativeClass fields. */
    uint8_t actor_registry_has_class_fields;
    /** Nonzero when the summary package name is an OFPA external path. */
    uint8_t package_path_is_ofpa;
    /** Nonzero when a packaging scheme was inferred from the path key. */
    uint8_t package_path_has_scheme;
    /** Nonzero always: external package files are not opened or checked. */
    uint8_t external_package_existence_unverified;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} lu_ofpa_package_validation;

/**
 * Validates OFPA metadata and content-marker consistency for one package.
 *
 * Reads package details, exports, the summary package name and optional actor
 * registry metadata. Reported findings cover map/world/partition marker
 * consistency, OFPA package-path classification, and registry tag validation
 * through lu_package_validate_actor_registry_metadata. Unknown descriptor
 * versions, historical gates and opaque tails are preserved and reported; no
 * descriptor bytes are re-encoded. Malformed or duplicate registry metadata
 * and unsupported version values fail closed with outputs unchanged.
 */
LU_API lu_status lu_package_validate_ofpa_package_metadata(
    const lu_package* package, const lu_world_partition_versions* versions,
    lu_ofpa_package_validation* out, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif
