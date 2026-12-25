#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_OWNERSHIP_VALIDATION_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_OWNERSHIP_VALIDATION_H

#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Sentinel for findings not tied to a local export index. */
#define LU_WORLD_OWNERSHIP_NO_EXPORT UINT32_MAX

/** Read-side ownership and reference finding kinds for worlds/levels/actors. */
typedef enum lu_world_ownership_finding_kind {
    /** A direct outer reference is outside the package import/export tables. */
    LU_WORLD_OWNERSHIP_FINDING_OUTER_REFERENCE_INVALID = 1,
    /** An export or import outer chain contains a cycle or deeper bad reference. */
    LU_WORLD_OWNERSHIP_FINDING_OUTER_CHAIN_INVALID_OR_CYCLIC = 2,
    /** A world/level/actor/component property reference is outside package tables. */
    LU_WORLD_OWNERSHIP_FINDING_REFERENCE_INVALID = 3,
    /** A reference targets an imported external package that cannot be resolved here. */
    LU_WORLD_OWNERSHIP_FINDING_UNRESOLVED_EXTERNAL_REFERENCE = 4,
    /** A UWorld PersistentLevel reference is null. */
    LU_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_MISSING = 5,
    /** A local UWorld PersistentLevel target is not a ULevel export. */
    LU_WORLD_OWNERSHIP_FINDING_WORLD_PERSISTENT_LEVEL_CLASS_MISMATCH = 6,
    /** A local ULevel export outer target is not a UWorld export. */
    LU_WORLD_OWNERSHIP_FINDING_LEVEL_OUTER_NOT_WORLD = 7,
    /** A local ULevel WorldSettings target is not a UWorldSettings export. */
    LU_WORLD_OWNERSHIP_FINDING_LEVEL_WORLD_SETTINGS_CLASS_MISMATCH = 8,
    /** An actor outer chain does not end at a local level or external actor package. */
    LU_WORLD_OWNERSHIP_FINDING_ACTOR_OUTER_UNEXPECTED = 9,
    /** An actor component outer chain does not reach a local actor export. */
    LU_WORLD_OWNERSHIP_FINDING_COMPONENT_OUTER_NOT_ACTOR = 10,
    /** An actor Children reference does not target an actor export. */
    LU_WORLD_OWNERSHIP_FINDING_ACTOR_CHILD_NOT_ACTOR = 11,
    /** An actor Root/Parent/Instance/Blueprint component reference is not a component. */
    LU_WORLD_OWNERSHIP_FINDING_ACTOR_COMPONENT_NOT_COMPONENT = 12,
    /** A component AssetUserData reference is not an asset-user-data export. */
    LU_WORLD_OWNERSHIP_FINDING_COMPONENT_ASSET_USER_DATA_CLASS_MISMATCH = 13
} lu_world_ownership_finding_kind;

/** One read-side ownership/reference finding. */
typedef struct lu_world_ownership_finding_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Finding kind value (lu_world_ownership_finding_kind). */
    uint32_t kind;
    /** Source export index, or LU_WORLD_OWNERSHIP_NO_EXPORT when not export-specific. */
    uint32_t source_export_index;
    /** Target export index, or LU_WORLD_OWNERSHIP_NO_EXPORT when not a local export. */
    uint32_t target_export_index;
    /** Source signed package index (positive export, negative import, zero package-level). */
    int32_t source_package_index;
    /** Referenced signed package index when the finding involves a reference. */
    int32_t target_package_index;
    /** Nonzero when the finding records an unresolved imported external package. */
    uint8_t is_unresolved_external;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_world_ownership_finding_info;

/** Package-level summary counts for world ownership validation. */
typedef struct lu_world_ownership_summary {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Total exports inspected. */
    uint32_t export_count;
    /** Total imports inspected. */
    uint32_t import_count;
    /** Exports resolving to /Script/Engine.World or a local subclass. */
    uint32_t world_export_count;
    /** Exports resolving to /Script/Engine.Level or a local subclass. */
    uint32_t level_export_count;
    /** Exports resolving to /Script/Engine.Actor or a local subclass. */
    uint32_t actor_export_count;
    /** Exports resolving to /Script/Engine.ActorComponent or a local subclass. */
    uint32_t actor_component_export_count;
    /** Total findings in the report. */
    uint32_t finding_count;
    /** Findings about invalid direct outer references or outer chains. */
    uint32_t outer_chain_finding_count;
    /** Findings about unresolved imported external package references. */
    uint32_t unresolved_external_finding_count;
    /** All other class/ownership relationship findings. */
    uint32_t relationship_finding_count;
    /** Nonzero when the summary package name classifies as an OFPA external actor package. */
    uint8_t package_is_external_actor_package;
    /** Nonzero when any outer-chain finding was recorded. */
    uint8_t has_outer_chain_findings;
    /** Nonzero when any unresolved external reference finding was recorded. */
    uint8_t has_unresolved_external_findings;
    /** Nonzero when any relationship/class finding was recorded. */
    uint8_t has_relationship_findings;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_world_ownership_summary;

/** Opaque read-only world ownership validation report. */
typedef struct lu_world_ownership_report lu_world_ownership_report;

/**
 * Validates documented world/level/actor/component ownership relationships.
 *
 * Inspects every export and import outer chain, classifies UWorld PersistentLevel
 * and ULevel WorldSettings references, checks ULevel/AActor/UActorComponent
 * outer placement, and validates actor member references exposed by the actor
 * member readers. Local targets are checked for documented class identity;
 * references to imported external packages are reported as unresolved-external
 * findings without opening or guessing external packages. All semantic issues
 * are findings in a successful report; only invalid arguments or allocation
 * failures return an error. Unknown class hierarchies and unsupported native
 * layouts are not guessed. Release success with
 * lu_world_ownership_report_release.
 */
LU_API lu_status lu_package_validate_world_ownership(const lu_package* package,
                                                     lu_world_ownership_report** out_report,
                                                     lu_error* error);

/** Returns the number of findings, or 0 for NULL report. */
LU_API uint32_t lu_world_ownership_report_finding_count(const lu_world_ownership_report* report);

/** Copies the package-level validation summary. */
LU_API lu_status lu_world_ownership_report_get_summary(const lu_world_ownership_report* report,
                                                       lu_world_ownership_summary* out,
                                                       lu_error* error);

/**
 * Copies one finding and its owned technical detail text.
 *
 * out_info and out_detail are required. out_detail is released with
 * lu_string_release on success. Outputs are unchanged on error.
 */
LU_API lu_status lu_world_ownership_report_get_finding(const lu_world_ownership_report* report,
                                                       uint32_t index,
                                                       lu_world_ownership_finding_info* out_info,
                                                       lu_string* out_detail, lu_error* error);

/** Releases a world ownership validation report. NULL is accepted. */
LU_API void lu_world_ownership_report_release(lu_world_ownership_report* report);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_OWNERSHIP_VALIDATION_H */
