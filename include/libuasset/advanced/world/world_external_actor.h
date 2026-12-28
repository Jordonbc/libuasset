// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_EXTERNAL_ACTOR_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_EXTERNAL_ACTOR_H

#include <libuasset/advanced/schema/external_schema.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Classification of one standalone package inspected as an OFPA external
 * actor/object package.
 *
 * EXTERNAL_ACTOR_PACKAGE is reported for an external actors, content bundle
 * or EDL package path with exactly one proved Actor export; unresolved
 * subobject candidates are preserved separately and never fabricated into
 * non-actor or actor classifications. EXTERNAL_OBJECT_PACKAGE is reported for
 * an external objects path with no proved Actor exports and no unresolved or
 * unsupported candidates. NOT_EXTERNAL_PACKAGE is reported when the package
 * path has no OFPA external root. CONTRADICTORY is reported for an external
 * actors path with multiple proved Actor exports or complete non-actor
 * content, and for an external objects path containing any proved Actor
 * export. UNRESOLVED is reported when path classification fails, no Actor is
 * proved while unresolved candidates remain, or the package has no exports on
 * an actor-only path.
 */
typedef enum uasset_external_actor_package_state {
    /** Classification could not be established from the available evidence. */
    UASSET_EXTERNAL_ACTOR_PACKAGE_UNRESOLVED = 0,
    /** External actor package path with one proved Actor export. */
    UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_ACTOR_PACKAGE = 1,
    /** External objects package path with no proved Actor export. */
    UASSET_EXTERNAL_ACTOR_PACKAGE_EXTERNAL_OBJECT_PACKAGE = 2,
    /** Package path has no OFPA external actors/objects root. */
    UASSET_EXTERNAL_ACTOR_PACKAGE_NOT_EXTERNAL_PACKAGE = 3,
    /** Path/content evidence contradicts the expected external layout. */
    UASSET_EXTERNAL_ACTOR_PACKAGE_CONTRADICTORY = 4
} uasset_external_actor_package_state;

/** Availability of the package-local ActorMetaData descriptor. */
typedef enum uasset_external_actor_descriptor_state {
    /** No exact ActorMetaDataClass/ActorMetaData registry tags are present. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_ABSENT = 0,
    /** Exact tags are present but required descriptor gate streams are unavailable. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_UNAVAILABLE = 1,
    /** Tag pairing, Base64, container, gate or descriptor payload is malformed. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_MALFORMED = 2,
    /** Descriptor payload decoded and is available through the borrowed handle. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_DECODED = 3
} uasset_external_actor_descriptor_state;

/** Bitmask describing why the ActorMetaData descriptor is not DECODED. */
typedef enum uasset_external_actor_descriptor_blocker {
    /** No descriptor blocker recorded. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_NONE = 0,
    /** Neither exact tag key was present. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_TAGS = 1,
    /** One exact tag key was present without its pair. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_UNPAIRED_TAGS = 2,
    /** An exact tag key or registry match was duplicated. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DUPLICATE_TAGS = 4,
    /** Base64, custom-version container or tag content was malformed. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MALFORMED_METADATA = 8,
    /** Required descriptor gate streams were absent or incomplete. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_MISSING_GATES = 16,
    /** A stored or caller gate value was negative or newer than supported. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_UNSUPPORTED_GATES = 32,
    /** A complete gate set was present but descriptor payload decoding failed. */
    UASSET_EXTERNAL_ACTOR_DESCRIPTOR_BLOCKER_DESCRIPTOR_DECODE_FAILURE = 64
} uasset_external_actor_descriptor_blocker;

/** Agreement classification between reflected and descriptor GUID evidence. */
typedef enum uasset_external_actor_guid_agreement {
    /** Both reflected and descriptor GUIDs are absent. */
    UASSET_EXTERNAL_ACTOR_GUID_ABSENT = 0,
    /** Both GUIDs are present with identical words. */
    UASSET_EXTERNAL_ACTOR_GUID_BOTH_AGREE = 1,
    /** Both GUIDs are present with different words. */
    UASSET_EXTERNAL_ACTOR_GUID_CONFLICT = 2,
    /** Only the reflected GUID is present. */
    UASSET_EXTERNAL_ACTOR_GUID_REFLECTED_ONLY = 3,
    /** Only the descriptor GUID is present. */
    UASSET_EXTERNAL_ACTOR_GUID_DESCRIPTOR_ONLY = 4
} uasset_external_actor_guid_agreement;

/**
 * Owning-level association evidence for an external actor package.
 *
 * The owning level/package association is not stored in the external package
 * itself and is never guessed from package paths, names or hashes.
 */
typedef enum uasset_external_actor_level_association {
    /** The package does not store an owning level/package association. */
    UASSET_EXTERNAL_ACTOR_LEVEL_ASSOCIATION_NOT_STORED = 0
} uasset_external_actor_level_association;

/**
 * Fixed inspection summary for one standalone package.
 *
 * Callers may pass struct_size zero or a value of at least sizeof(this
 * structure); a nonzero smaller size is rejected with
 * UASSET_ERROR_INVALID_ARGUMENT and outputs remain unchanged.
 *
 * Class evidence fields keep distinct roles without precedence:
 * has_ancestry_class_path/ancestry class path is the concrete instance class
 * of the unique Actor export; ActorMetaDataClass has the parent native class
 * role; descriptor BaseClass has the base-class role; descriptor NativeClass
 * has the native-class role. Conflict flags are set only for same-role values
 * or when authoritative instance class ancestry proves incompatibility.
 */
typedef struct uasset_external_actor_inspection_info {
    /** Size of this structure in bytes, set by the library on success. */
    uint32_t struct_size;
    /** uasset_external_actor_package_state value. */
    uint32_t package_state;
    /** uasset_ofpa_package_kind value for the package path, or NONE. */
    uint32_t path_kind;
    /** Inferred EActorPackagingScheme value when has_path_scheme is nonzero. */
    uint32_t path_scheme;
    /** Total package-local exports inspected. */
    uint32_t export_count;
    /** Exports whose class ancestry proves /Script/Engine.Actor compatibility. */
    uint32_t proved_actor_count;
    /** Exports whose class ancestry proves Actor incompatibility. */
    uint32_t proved_non_actor_count;
    /** Exports with unresolved or unsupported Actor class ancestry. */
    uint32_t unresolved_candidate_count;
    /** Subset of unresolved candidates whose ancestry state is UNSUPPORTED. */
    uint32_t unsupported_candidate_count;
    /** Unique proved Actor export index when proved_actor_count is one, else UINT32_MAX. */
    uint32_t unique_actor_export_index;
    /** uasset_external_actor_descriptor_state value. */
    uint32_t descriptor_state;
    /** Bitwise OR of uasset_external_actor_descriptor_blocker values. */
    uint32_t descriptor_blockers;
    /** uasset_external_actor_guid_agreement for reflected/descriptor ActorGuid. */
    uint32_t actor_guid_agreement;
    /** uasset_external_actor_guid_agreement for ContentBundleGuid evidence. */
    uint32_t content_bundle_guid_agreement;
    /** uasset_external_actor_level_association value. */
    uint32_t level_association;
    /** Nonzero when path_scheme was inferred from the base filename. */
    uint8_t has_path_scheme;
    /** Nonzero when a unique Actor export identity is available. */
    uint8_t has_actor_identity;
    /** Nonzero when an ancestry-proved Actor class path is available. */
    uint8_t has_ancestry_class_path;
    /** Nonzero when a single exact ActorMetaDataClass tag value is available. */
    uint8_t has_metadata_class_text;
    /** Nonzero when the decoded descriptor carried BaseClass. */
    uint8_t has_descriptor_base_class;
    /** Nonzero when the decoded descriptor carried NativeClass. */
    uint8_t has_descriptor_native_class;
    /**
     * Nonzero when authoritative instance-class ancestry proves the concrete
     * Actor class incompatible with the ActorMetaDataClass parent-class text.
     */
    uint8_t ancestry_class_conflicts_metadata_class;
    /**
     * Nonzero when authoritative instance-class ancestry proves the concrete
     * Actor class incompatible with descriptor BaseClass.
     */
    uint8_t ancestry_class_conflicts_descriptor_base_class;
    /**
     * Nonzero when authoritative instance-class ancestry proves the concrete
     * Actor class incompatible with descriptor NativeClass.
     */
    uint8_t ancestry_class_conflicts_descriptor_native_class;
    /**
     * Nonzero when ActorMetaDataClass parent-native text and descriptor
     * NativeClass text disagree (same native-class evidence role).
     */
    uint8_t metadata_class_conflicts_descriptor_native_class;
    /** Nonzero when reflected actor fields decoded from the unique Actor export. */
    uint8_t has_reflected_actor_fields;
    /** Nonzero when reflected ActorGuid is present. */
    uint8_t has_reflected_actor_guid;
    /** Nonzero when reflected ContentBundleGuid is present. */
    uint8_t has_reflected_content_bundle_guid;
    /** Nonzero when decoded descriptor ActorLabel was present. */
    uint8_t has_actor_label;
    /** Nonzero when decoded descriptor Guid is present. */
    uint8_t has_descriptor_guid;
    /** Nonzero when decoded descriptor stored ContentBundleGuid is present. */
    uint8_t has_descriptor_content_bundle_guid;
    /** Nonzero when decoded descriptor derives ContentBundleGuid from package path. */
    uint8_t descriptor_content_bundle_guid_derived;
    /** Explicit padding; all bytes must be zero. */
    uint8_t reserved[3];
    /** Reflected ActorGuid words A..D when has_reflected_actor_guid is nonzero. */
    uint32_t reflected_actor_guid_words[4];
    /** Reflected ContentBundleGuid words A..D when present. */
    uint32_t reflected_content_bundle_guid_words[4];
} uasset_external_actor_inspection_info;

/**
 * Fixed description of one unresolved or unsupported Actor candidate export.
 *
 * Callers may pass struct_size zero or a value of at least sizeof(this
 * structure); a nonzero smaller size is rejected with
 * UASSET_ERROR_INVALID_ARGUMENT and outputs remain unchanged.
 */
typedef struct uasset_external_actor_candidate_info {
    /** Size of this structure in bytes, set by the library on success. */
    uint32_t struct_size;
    /** Package-local export index of the candidate. */
    uint32_t export_index;
    /** uasset_class_ancestry_state value for the candidate class ancestry. */
    uint32_t ancestry_state;
    /** uasset_class_ancestry_reason value for the candidate class ancestry. */
    uint32_t ancestry_reason;
} uasset_external_actor_candidate_info;

/** Opaque owned external actor package inspection. */
typedef struct uasset_external_actor_inspection uasset_external_actor_inspection;

/**
 * Inspects one standalone package as a possible external actor/object package.
 *
 * Classification uses only the package summary path through the existing OFPA
 * path classifier and exports proved by the authoritative class ancestry
 * engine. No local UWorld/ULevel export is required, no filesystem traversal,
 * package opening or directory scanning occurs, and only packages already
 * registered in context are consulted for imported class ancestry. Suffixes,
 * object names and outer containment are never used as classification
 * evidence.
 *
 * versions supplies explicit complete World Partition gate values for decoding
 * the package ActorMetaData descriptor. A NULL versions uses the package
 * ActorMetaData custom-version resolver; because descriptor-required stream
 * GUID keys are not enumerated by the specifications, that resolver normally
 * leaves required streams absent and the descriptor is reported UNAVAILABLE
 * rather than guessing. Non-NULL versions are validated against the documented
 * gate bounds and descriptor stream requirements; invalid versions return a
 * structured error and leave *out unchanged.
 *
 * Descriptor registry tags are located with exact ActorMetaDataClass and
 * ActorMetaData tag pairing. Absent tags, unpaired/duplicate tags, malformed
 * Base64 or containers, missing or unsupported gates, and descriptor decode
 * failures are reported through the descriptor state and blocker mask rather
 * than fabricating a descriptor. On DECODED the inspection owns the decoded
 * descriptor resource and exposes it as a borrowed handle valid until release.
 * ActorLabel evidence
 * is reported only when the decoded descriptor gate emitted ActorLabel; export
 * names, folders, paths and tags are never substituted for a label.
 *
 * Reflected actor fields are decoded from the unique proved Actor export
 * through the existing actor fields API; the inspection owns that decoded
 * resource and exposes it as a borrowed handle. GUID and class evidence are
 * reported separately without choosing a winning source. Descriptor BaseClass
 * is not compared textually with the concrete instance class; concrete class
 * compatibility with BaseClass, NativeClass and ActorMetaDataClass is checked
 * through authoritative instance ancestry where determinable, while
 * ActorMetaDataClass and descriptor NativeClass compare as the same parent /
 * native class role. Owning level/package association is always NOT_STORED
 * because it is not present in the external package. Unresolved imports and
 * references are preserved as candidate evidence and are never resolved by
 * guessing.
 *
 * On success *out receives an owned inspection released with
 * uasset_external_actor_inspection_release. Outputs are unchanged on failure.
 * error may be NULL.
 *
 * @param package Non-NULL local package handle.
 * @param versions Optional explicit complete descriptor gate versions.
 * @param context Optional borrowed external schema context; NULL is local-only.
 * @param out Non-NULL output receiving the new owned inspection handle.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_package_inspect_external_actor_package(
    const uasset_package* package, const uasset_world_partition_versions* versions,
    uasset_external_schema_context* context, uasset_external_actor_inspection** out,
    uasset_error* error);

/**
 * Releases an external actor inspection handle. NULL is accepted.
 *
 * The inspection owns the descriptor and reflected actor fields resources
 * exposed as borrowed handles by the inspection getters; release invalidates
 * those borrowed handles.
 *
 * @param inspection Inspection to release; NULL is ignored.
 */
UASSET_API void
uasset_external_actor_inspection_release(uasset_external_actor_inspection* inspection);

/**
 * Copies the fixed inspection summary.
 *
 * struct_size may be zero or at least sizeof(uasset_external_actor_inspection_info);
 * a nonzero smaller size fails with UASSET_ERROR_INVALID_ARGUMENT and leaves
 * *out unchanged.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out Non-NULL output receiving the fixed summary.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_info(
    const uasset_external_actor_inspection* inspection, uasset_external_actor_inspection_info* out,
    uasset_error* error);

/**
 * Returns the unresolved candidate count, or zero for NULL inspection.
 *
 * @param inspection Inspection handle, or NULL.
 * @return Number of unresolved and unsupported Actor candidates.
 */
UASSET_API uint32_t uasset_external_actor_inspection_unresolved_candidate_count(
    const uasset_external_actor_inspection* inspection);

/**
 * Copies one unresolved or unsupported Actor candidate record.
 *
 * out->struct_size may be zero or at least
 * sizeof(uasset_external_actor_candidate_info); a nonzero smaller size fails
 * with UASSET_ERROR_INVALID_ARGUMENT and leaves *out unchanged. Out is
 * unchanged on any error.
 *
 * @param inspection Non-NULL inspection handle.
 * @param index Zero-based candidate index.
 * @param out Non-NULL candidate output.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_unresolved_candidate(
    const uasset_external_actor_inspection* inspection, uint32_t index,
    uasset_external_actor_candidate_info* out, uasset_error* error);

/**
 * Copies the package summary name as an owned UTF-8 string.
 *
 * out is unchanged on failure; release success with uasset_string_release.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out Non-NULL output string.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_package_name(
    const uasset_external_actor_inspection* inspection, uasset_string* out, uasset_error* error);

/**
 * Copies canonical identity text for the unique proved Actor export.
 *
 * Outputs are optional individually; at least one output must be non-NULL and
 * all non-NULL outputs must be distinct destinations; aliased destinations are
 * rejected with UASSET_ERROR_INVALID_ARGUMENT before any allocation. Outputs
 * remain unchanged on failure. out_object_path and out_object_name are the
 * stored canonical export path and export object name. out_class_path is the
 * concrete instance class canonical path resolved through the supplied context
 * when available. Release successful strings with uasset_string_release.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out_object_path Optional canonical export object path output.
 * @param out_object_name Optional export object name output.
 * @param out_class_path Optional ancestry-proved canonical class path output.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_actor_identity(
    const uasset_external_actor_inspection* inspection, uasset_string* out_object_path,
    uasset_string* out_object_name, uasset_string* out_class_path, uasset_error* error);

/**
 * Copies separate class evidence texts without applying precedence.
 *
 * Outputs are optional individually; at least one output must be non-NULL and
 * all non-NULL outputs must be distinct destinations; aliased destinations are
 * rejected with UASSET_ERROR_INVALID_ARGUMENT before any allocation. Outputs
 * remain unchanged on failure. out_metadata_class_text is the exact
 * ActorMetaDataClass parent-native class tag value when a single unambiguous
 * tag exists. out_descriptor_base_class and out_descriptor_native_class are
 * resolved descriptor BaseClass and NativeClass paths when the descriptor
 * decoded and carried them. All raw evidence remains separately available
 * without precedence; presence and conflict flags live in the fixed summary.
 * The concrete instance class path is available from
 * uasset_external_actor_inspection_get_actor_identity. Release successful
 * strings with uasset_string_release.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out_metadata_class_text Optional ActorMetaDataClass tag text output.
 * @param out_descriptor_base_class Optional descriptor BaseClass text output.
 * @param out_descriptor_native_class Optional descriptor NativeClass text output.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_class_evidence(
    const uasset_external_actor_inspection* inspection, uasset_string* out_metadata_class_text,
    uasset_string* out_descriptor_base_class, uasset_string* out_descriptor_native_class,
    uasset_error* error);

/**
 * Copies the decoded descriptor ActorLabel text.
 *
 * Returns an empty string unless the decoded descriptor explicitly emitted
 * ActorLabel. Never derives a label from export names, folder paths or tags.
 * out is unchanged on failure; release success with uasset_string_release.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out Non-NULL output string.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_actor_label(
    const uasset_external_actor_inspection* inspection, uasset_string* out, uasset_error* error);

/**
 * Borrows the inspection-owned decoded descriptor handle, or NULL.
 *
 * The inspection owns the descriptor handle and the caller borrows it while
 * the inspection remains alive. When descriptor_state is DECODED, *out points
 * to that borrowed uasset_wp_actor_descriptor; all existing descriptor getters
 * remain authoritative for label name references, GUIDs, class references,
 * arrays, component init data and opaque tails. For all other descriptor states
 * *out is set to NULL. The caller must not release the borrowed descriptor.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out Non-NULL output receiving the borrowed descriptor or NULL.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_descriptor(
    const uasset_external_actor_inspection* inspection, const uasset_wp_actor_descriptor** out,
    uasset_error* error);

/**
 * Borrows the inspection-owned reflected actor fields handle, or NULL.
 *
 * The inspection owns the actor fields handle and the caller borrows it while
 * the inspection remains alive. When reflected fields were decoded for the
 * unique Actor export, *out points to that borrowed uasset_actor_fields; it is
 * NULL otherwise. Existing actor fields getters remain authoritative for
 * RootComponent, ParentComponent, FolderPath, ActorGuid, ContentBundleGuid and
 * Tags. The caller must not release the borrowed handle.
 *
 * @param inspection Non-NULL inspection handle.
 * @param out Non-NULL output receiving the borrowed fields handle or NULL.
 * @param error Optional structured error output.
 * @return UASSET_OK or a structured failure status.
 */
UASSET_API uasset_status uasset_external_actor_inspection_get_actor_fields(
    const uasset_external_actor_inspection* inspection, const uasset_actor_fields** out,
    uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_EXTERNAL_ACTOR_H */
