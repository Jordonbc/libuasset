#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_VALIDATION_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_VALIDATION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Level-instance GUID uniqueness finding/issue flags. */
#define LU_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_LEVEL_INSTANCE_ACTOR_GUID 0x00000001U
#define LU_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_ACTOR_INSTANCE_GUID 0x00000002U
#define LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MISSING_LEVEL_INSTANCE_ACTOR_GUID 0x00000004U
#define LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY 0x00000008U
/** Native LevelInstanceActorGuid boundary could not be proven from package data. */
#define LU_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY 0x00000010U

/** One level-instance GUID validation finding. */
typedef struct lu_level_instance_guid_finding_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** One LU_LEVEL_INSTANCE_VALIDATION_ISSUE_* value. */
    uint32_t kind;
    /** Source export index, or UINT32_MAX when not export-specific. */
    uint32_t export_index;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** First FGuid words A..D (LevelInstanceActorGuid or ActorGuid). */
    uint32_t guid_words[4];
    /** Second FGuid words A..D for FActorInstanceGuid, zero otherwise. */
    uint32_t second_guid_words[4];
} lu_level_instance_guid_finding_info;

/** Summary counts for in-package level-instance GUID validation. */
typedef struct lu_level_instance_validation_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Total exports inspected. */
    uint32_t export_count;
    /** Exports resolving to /Script/Engine.LevelInstance. */
    uint32_t level_instance_export_count;
    /** Native LevelInstanceActorGuid values decoded from proven boundaries. */
    uint32_t level_instance_actor_guid_count;
    /** FActorInstanceGuid property occurrences decoded. */
    uint32_t actor_instance_guid_count;
    /** Total findings recorded. */
    uint32_t finding_count;
    /** Bitwise union of LU_LEVEL_INSTANCE_VALIDATION_ISSUE_* values. */
    uint32_t issue_flags;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
    /** LevelInstance exports whose native GUID boundary was inconclusive. */
    uint32_t unverified_level_instance_export_count;
} lu_level_instance_validation_summary;

/** Opaque read-only level-instance GUID validation report. */
typedef struct lu_level_instance_validation_report lu_level_instance_validation_report;

/**
 * Validates in-package uniqueness of level-instance GUID properties.
 *
 * Decodes ALevelInstance::LevelInstanceActorGuid from the proven native
 * position after the export's script/lazy-GUID boundary. Per spec 20.2 §1 the
 * GUID is native data, not a tagged property; a tagged property with that name
 * is ignored. When the native tail after the boundary is exactly 16 bytes the
 * GUID is decoded and checked for uniqueness. When the export property frame
 * cannot be established or the native tail size is not exactly 16 bytes the
 * export is reported as unverified/inconclusive rather than missing.
 * Tagged ActorInstanceGuid (FActorInstanceGuid: two consecutive FGuid values)
 * occurrences are validated when present. Duplicates and malformed tagged
 * values are findings in a successful report; values are never regenerated.
 * Release success with lu_level_instance_validation_report_release.
 */
LU_API lu_status lu_package_validate_level_instance_guids(
    const lu_package* package, lu_level_instance_validation_report** out_report, lu_error* error);

/** Copies the fixed validation summary. */
LU_API lu_status lu_level_instance_validation_report_get_summary(
    const lu_level_instance_validation_report* report, lu_level_instance_validation_summary* out,
    lu_error* error);

/** Returns the number of findings (0 for NULL report). */
LU_API uint32_t lu_level_instance_validation_report_finding_count(
    const lu_level_instance_validation_report* report);

/** Copies one finding. Out unchanged on error. */
LU_API lu_status lu_level_instance_validation_report_get_finding(
    const lu_level_instance_validation_report* report, uint32_t index,
    lu_level_instance_guid_finding_info* out_info, lu_error* error);

/** Releases a level-instance validation report. NULL is accepted. */
LU_API void
lu_level_instance_validation_report_release(lu_level_instance_validation_report* report);

/** World-composition consistency issue flags. */
#define LU_WORLD_COMPOSITION_ISSUE_WORLD_TILE_WITHOUT_COMPOSITION 0x00000001U
#define LU_WORLD_COMPOSITION_ISSUE_COMPOSITION_WITHOUT_WORLD_TILE 0x00000002U
#define LU_WORLD_COMPOSITION_ISSUE_DUPLICATE_TILE_PACKAGE_NAME 0x00000004U
#define LU_WORLD_COMPOSITION_ISSUE_EMPTY_TILE_PACKAGE_NAME 0x00000008U
#define LU_WORLD_COMPOSITION_ISSUE_TILE_LOD_COUNT_MISMATCH 0x00000010U
#define LU_WORLD_COMPOSITION_ISSUE_DISABLED_WITH_TILES 0x00000020U
#define LU_WORLD_COMPOSITION_ISSUE_ENABLED_WITHOUT_COMPOSITION 0x00000040U
#define LU_WORLD_COMPOSITION_ISSUE_TILE_METADATA_MISMATCH 0x00000080U
#define LU_WORLD_COMPOSITION_ISSUE_MULTIPLE_COMPOSITION_EXPORTS 0x00000100U

/** Single-package World Composition consistency validation summary. */
typedef struct lu_world_composition_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bitwise union of LU_WORLD_COMPOSITION_ISSUE_* values. */
    uint32_t issue_flags;
    /** Total exports inspected. */
    uint32_t export_count;
    /** Exports resolving to /Script/Engine.WorldComposition. */
    uint32_t composition_export_count;
    /** Exports resolving to /Script/Engine.WorldSettings. */
    uint32_t world_settings_export_count;
    /** Decoded UWorldComposition Tiles entries. */
    uint32_t tile_count;
    /** Tiles with duplicate PackageName. */
    uint32_t duplicate_tile_name_count;
    /** Tiles whose LOD count differs from LODPackageNames count. */
    uint32_t lod_mismatch_count;
    /** Nonzero when summary WorldTileInfoDataOffset section is present. */
    uint8_t has_world_tile_section;
    /** Nonzero when a UWorldComposition export exists. */
    uint8_t has_composition_export;
    /** Nonzero when at least one tile was decoded. */
    uint8_t has_composition_tiles;
    /** Nonzero when a WorldSettings export exists. */
    uint8_t has_world_settings;
    /** Nonzero when bEnableWorldComposition was present. */
    uint8_t has_enable_world_composition;
    /** Decoded bEnableWorldComposition value. */
    uint8_t enable_world_composition;
    /** Nonzero always: referenced tile package files are not opened. */
    uint8_t cross_package_existence_unverified;
    /** Reserved padding; zero. */
    uint8_t reserved;
} lu_world_composition_validation;

/**
 * Validates single-package world-composition consistency.
 *
 * Compares the summary world-tile section with UWorldComposition Tiles
 * package names, LOD counts, tile metadata matching the local package and
 * AWorldSettings::bEnableWorldComposition. Referenced external tile packages
 * are never opened; cross-package existence remains unverified. Semantic
 * inconsistencies are reported as issue flags in a successful result; only
 * invalid arguments, malformed stored values or allocation failures fail, with
 * out unchanged.
 */
LU_API lu_status lu_package_validate_world_composition_consistency(
    const lu_package* package, lu_world_composition_validation* out, lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_VALIDATION_H */
