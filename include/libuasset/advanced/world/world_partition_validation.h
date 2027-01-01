// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_VALIDATION_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_VALIDATION_H

#include <libuasset/libuasset.h>

#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Read-side consistency findings for one package's OFPA metadata. */
#define UASSET_OFPA_VALIDATION_ISSUE_MAP_FLAG_WITHOUT_WORLD_EXPORT 0x00000001U
#define UASSET_OFPA_VALIDATION_ISSUE_WORLD_EXPORT_WITHOUT_MAP_FLAG 0x00000002U
#define UASSET_OFPA_VALIDATION_ISSUE_WORLD_TILE_WITHOUT_MAP_FLAG 0x00000004U
#define UASSET_OFPA_VALIDATION_ISSUE_WORLD_PARTITION_WITHOUT_MAP_FLAG 0x00000008U
#define UASSET_OFPA_VALIDATION_ISSUE_ACTOR_REGISTRY_NOT_ON_OFPA_PACKAGE 0x00000010U
#define UASSET_OFPA_VALIDATION_ISSUE_OFPA_PACKAGE_WITHOUT_ACTOR_REGISTRY 0x00000020U
#define UASSET_OFPA_VALIDATION_ISSUE_ACTOR_CLASS_PATH_MISMATCH 0x00000040U
#define UASSET_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH 0x00000080U

/**
 * Read-only OFPA content and registry metadata consistency report.
 *
 * The validator inspects package flags, export classes, package name and
 * ActorMetaData/ActorMetaDataClass tags through existing public readers. It
 * does not rewrite registry tags, descriptor bytes, package paths, GUIDs or
 * opaque custom-version data. External package files are never opened, so
 * external reference existence is reported as unverified rather than guessed.
 */
typedef struct uasset_ofpa_package_validation {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bitwise union of UASSET_OFPA_VALIDATION_ISSUE_* values. */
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
    /** uasset_ofpa_package_kind for the package summary name. */
    uint32_t package_path_kind;
    /** uasset_ofpa_packaging_scheme inferred from the external filename. */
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
} uasset_ofpa_package_validation;

/**
 * Validates OFPA metadata and content-marker consistency for one package.
 *
 * Reads package details, exports, the summary package name and optional actor
 * registry metadata. Reported findings cover map/world/partition marker
 * consistency, OFPA package-path classification, and registry tag validation
 * through uasset_package_validate_actor_registry_metadata. Unknown descriptor
 * versions, historical gates and opaque tails are preserved and reported; no
 * descriptor bytes are re-encoded. Malformed or duplicate registry metadata
 * and unsupported version values fail closed with outputs unchanged.
 */
UASSET_API uasset_status uasset_package_validate_ofpa_package_metadata(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_ofpa_package_validation* out, uasset_error* error);

/**
 * Callback probing whether one discovered OFPA package path exists.
 *
 * The library invokes the callback at most once for each unique classified
 * OFPA external actor, content-bundle or EDL package path found in the
 * package. package_path is a NUL-terminated UTF-8 package path owned by the
 * library for the duration of the call. On success the callback must set
 * *out_exists to 0 (missing) or 1 (exists). A non-UASSET_OK return aborts
 * validation and propagates the callback error without committing report
 * outputs; error may be NULL. The callback must not throw. The library never
 * opens package files or filesystem paths itself.
 */
typedef uasset_status (*uasset_ofpa_external_package_exists_fn)(void* user_data,
                                                                const char* package_path,
                                                                uint8_t* out_exists,
                                                                uasset_error* error);

/** Package-local origin of one discovered OFPA external package reference. */
typedef enum uasset_ofpa_external_reference_source_kind {
    /** Import table entry resolved to its containing package. */
    UASSET_OFPA_EXTERNAL_REFERENCE_IMPORT_TABLE = 1,
    /** Soft package reference list entry. */
    UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_PACKAGE_REFERENCE = 2,
    /** Soft object path table entry package component. */
    UASSET_OFPA_EXTERNAL_REFERENCE_SOFT_OBJECT_PATH = 3,
    /** ActorMetaData descriptor name or soft-object-path package field. */
    UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR = 4
} uasset_ofpa_external_reference_source_kind;

/**
 * Summary counts from one OFPA external package validation pass.
 *
 * A reference occurrence is one classified OFPA external actor package path
 * found in a source field. Non-OFPA, malformed and external-object paths are
 * not counted. Unique paths are deduplicated using ASCII case-insensitive
 * object-path equality and resolved once; existing and missing counts are
 * unique package path counts covering both callback probe and registered
 * external-schema-context resolution. callback_invoked is nonzero only for the
 * callback entry point and only when the probe ran for at least one unique
 * path; the registered-context entry point always reports zero.
 */
typedef struct uasset_ofpa_external_package_validation_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Total classified reference occurrences, including duplicates. */
    uint32_t total_reference_count;
    /** Unique classified OFPA external actor package paths checked. */
    uint32_t unique_package_count;
    /** Unique package paths resolved as existing by the callback probe or context registration. */
    uint32_t existing_package_count;
    /** Unique package paths resolved as missing by the callback probe or context registration. */
    uint32_t missing_package_count;
    /** Nonzero when at least one unique package path callback probe ran. */
    uint8_t callback_invoked;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_ofpa_external_package_validation_info;

/**
 * One deduplicated missing OFPA external package dependency.
 *
 * source_kind is a uasset_ofpa_external_reference_source_kind value identifying
 * the first occurrence's source category. source_index is the zero-based
 * import index, soft package reference index, soft object path index, or
 * package-local asset-registry object index (for actor descriptors) of that
 * first occurrence. reference_count is the number of occurrences of this
 * package path across all scanned sources, including case-variant duplicates.
 * The canonical path string and source metadata are those of the first
 * occurrence.
 */
typedef struct uasset_ofpa_external_package_missing_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** First occurrence source kind (uasset_ofpa_external_reference_source_kind). */
    uint32_t source_kind;
    /** First occurrence source index within the source category. */
    uint32_t source_index;
    /** Total occurrences of this missing package path. */
    uint32_t reference_count;
} uasset_ofpa_external_package_missing_info;

/** Owned read-only report of OFPA external package validation results. */
typedef struct uasset_ofpa_external_package_report uasset_ofpa_external_package_report;

/**
 * Validates OFPA external actor package references through a caller probe.
 *
 * Discovers package-local references from: import table entries resolved to
 * their containing package (using stored package names, outer import chains,
 * and package-only object names; imports nested under local exports have no
 * external dependency); soft package reference entries; the package component
 * of soft object path table entries; and, where descriptor gates permit
 * decoding, ActorPackage, ActorPath, HLODLayer and ExternalDataLayerAsset
 * fields of ActorMetaData descriptors discovered from package-local
 * asset-registry objects. Hard-FName object paths are reduced to their package
 * component before the object separator '.' or ':'. Malformed or cyclic import
 * outer chains fail closed with structured errors. Each candidate is classified
 * with uasset_ofpa_classify_package_path. Only UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS,
 * UASSET_OFPA_PACKAGE_CONTENT_BUNDLE and UASSET_OFPA_PACKAGE_EDL references are
 * validated; ordinary non-OFPA and UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS paths are
 * ignored, while malformed OFPA-like paths fail closed with a
 * malformed_structure error. No external package file, directory or asset
 * registry is opened or scanned.
 *
 * References are deduplicated using ASCII case-insensitive object-path equality
 * for callback invocation and missing dependency reporting while original
 * occurrence counts and the first canonical path/source kind/index are
 * retained. The callback receives only unique discovered paths; errors
 * propagate with *out_report unchanged and probe failures keep returned status
 * and error->code consistent. Missing paths are reported as dependencies and no
 * payload is fabricated.
 *
 * When versions is NULL, uasset_actor_metadata_resolve_wp_versions is attempted per
 * descriptor. Because the format specifications do not enumerate every
 * required descriptor gate GUID, descriptor reference extraction runs only
 * when all four required descriptor gate streams are populated in the
 * resolved struct; otherwise that descriptor is skipped rather than guessed.
 * When versions is supplied, descriptor decoding failures propagate as errors.
 *
 * On success caller owns *out_report and releases it with
 * uasset_ofpa_external_package_report_release. On failure *out_report is unchanged
 * and error, when non-NULL, describes the failure.
 *
 * @param package Non-NULL read-only package handle.
 * @param versions Optional explicit World Partition gate values.
 * @param exists Non-NULL external package existence probe callback.
 * @param user_data Opaque pointer passed unchanged to exists.
 * @param out_report Non-NULL owned report output.
 * @param error Optional error output.
 * @return UASSET_OK or an argument/probe/decode/allocation error status.
 */
UASSET_API uasset_status uasset_package_validate_ofpa_external_packages(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_ofpa_external_package_exists_fn exists, void* user_data,
    uasset_ofpa_external_package_report** out_report, uasset_error* error);

/**
 * Validates OFPA external actor package references against registered packages.
 *
 * Callback-free variant of uasset_package_validate_ofpa_external_packages with
 * identical reference discovery, classification, deduplication, descriptor gate
 * handling, diagnostics and report contents. Existence is resolved by ASCII
 * case-insensitive object-path lookup of each unique package path against the
 * borrowed uasset_external_schema_context registration table; a registered
 * path is reported existing and an unregistered path is reported missing.
 * Registered package contents and metadata are never opened, parsed,
 * inspected, validated or modified, and no external package file, directory
 * or asset registry is opened or scanned.
 *
 * context is optional and borrowed. A NULL context behaves as an empty
 * registration table, so every discovered reference is reported missing. The
 * caller keeps context and every registered package handle alive and immutable
 * during the call; validation never retains, releases or modifies them. The
 * returned report owns copies of missing paths and remains valid after context
 * or registered packages are released. report info.callback_invoked is always
 * zero because no callback runs; all other info counts and missing entries
 * match the callback entry point given an equivalent probe.
 *
 * On success caller owns *out_report and releases it with
 * uasset_ofpa_external_package_report_release. On failure *out_report is
 * unchanged and error, when non-NULL, describes the failure.
 *
 * @param package Non-NULL read-only package handle.
 * @param versions Optional explicit World Partition gate values.
 * @param context Optional borrowed external schema context registry.
 * @param out_report Non-NULL owned report output.
 * @param error Optional error output.
 * @return UASSET_OK or an argument/decode/allocation error status.
 */
UASSET_API uasset_status uasset_package_validate_ofpa_external_packages_with_context(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_external_schema_context* context, uasset_ofpa_external_package_report** out_report,
    uasset_error* error);

/**
 * Copies summary counts from one external package validation report.
 *
 * Out is unchanged on error.
 *
 * @param report Non-NULL report handle.
 * @param out_info Non-NULL summary output.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_ofpa_external_package_report_get_info(
    const uasset_ofpa_external_package_report* report,
    uasset_ofpa_external_package_validation_info* out_info, uasset_error* error);

/** Returns the number of unique missing package dependencies, or 0 for NULL. */
UASSET_API uint32_t uasset_ofpa_external_package_report_missing_count(
    const uasset_ofpa_external_package_report* report);

/**
 * Copies one unique missing dependency entry and its package path.
 *
 * out_info and out_package_path are required and must not alias or overlap.
 * out_package_path receives an owned UTF-8 package path released with
 * uasset_string_release. Both outputs are unchanged on error.
 *
 * @param report Non-NULL report handle.
 * @param index Zero-based missing dependency index.
 * @param out_info Non-NULL missing entry output.
 * @param out_package_path Non-NULL owned path output.
 * @param error Optional error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT/index error.
 */
UASSET_API uasset_status uasset_ofpa_external_package_report_get_missing(
    const uasset_ofpa_external_package_report* report, uint32_t index,
    uasset_ofpa_external_package_missing_info* out_info, uasset_string* out_package_path,
    uasset_error* error);

/** Releases an external package validation report. NULL is accepted. */
UASSET_API void
uasset_ofpa_external_package_report_release(uasset_ofpa_external_package_report* report);

#ifdef __cplusplus
}
#endif
#endif
