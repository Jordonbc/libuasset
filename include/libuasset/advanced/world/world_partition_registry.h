#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_REGISTRY_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_REGISTRY_H

#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Owned read-only discovery snapshot of package-local actor registry metadata.
 *
 * Only asset-registry objects already present in the supplied package are
 * inspected in stored object order. No external package, directory, mount or
 * project-wide asset registry is opened or scanned. Every object carrying at
 * least one exact ActorMetaDataClass/ActorMetaData tag is exposed as a match
 * entry; incomplete or duplicated tag pairs and malformed Base64/custom-version
 * wrappers are reported as structured per-entry errors rather than aborting
 * discovery of the remaining objects.
 */
typedef struct lu_actor_registry_discovery lu_actor_registry_discovery;

/** Summary of one package-local actor registry discovery pass. */
typedef struct lu_actor_registry_discovery_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Total asset-registry objects inspected in the package. */
    uint32_t registry_object_count;
    /** Objects with neither actor metadata tag (not exposed as matches). */
    uint32_t ignored_object_count;
    /** Entries exposed by the snapshot, valid and invalid together. */
    uint32_t match_count;
    /** Entries whose tag pair and metadata wrapper parsed successfully. */
    uint32_t valid_match_count;
    /** Entries with incomplete/duplicate tags or malformed metadata. */
    uint32_t error_count;
} lu_actor_registry_discovery_info;

/** Per-object structured result inside one discovery snapshot. */
typedef struct lu_actor_registry_match_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored package-local asset-registry object index. */
    uint32_t object_index;
    /** LU_OK for a valid match, otherwise the structured match error code. */
    lu_status status;
    /** Parsed ActorMetaData custom-version entry count when has_metadata is set. */
    uint32_t version_count;
    /** Parsed descriptor payload byte count when has_metadata is set. */
    uint64_t descriptor_size;
    /** Nonzero when an exact ActorMetaDataClass tag was present. */
    uint8_t has_class_tag;
    /** Nonzero when an exact ActorMetaData tag was present. */
    uint8_t has_metadata_tag;
    /** Nonzero when an unambiguous ActorMetaDataClass text is available. */
    uint8_t has_class_path;
    /** Nonzero when parsed metadata is available for retrieval. */
    uint8_t has_metadata;
    /** Nonzero when status is not LU_OK. */
    uint8_t has_error;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_actor_registry_match_info;

/**
 * Discovers all package-local asset-registry objects carrying actor metadata.
 *
 * Scans object tags in stored order without crossing package boundaries.
 * Incomplete tag pairs, duplicate exact tag keys and malformed
 * ActorMetaData Base64/version containers are recorded as per-entry errors
 * while remaining objects are still discovered. On success *out_discovery owns
 * the snapshot and is released with lu_actor_registry_discovery_release;
 * outputs are unchanged on failure. error may be NULL.
 *
 * @param package Non-NULL package handle.
 * @param out_discovery Non-NULL discovery output pointer.
 * @param error Optional argument/allocation error output.
 * @return LU_OK, or LU_ERROR_INVALID_ARGUMENT/LU_ERROR_INTERNAL.
 */
LU_API lu_status lu_package_discover_actor_registry_metadata(
    const lu_package* package, lu_actor_registry_discovery** out_discovery, lu_error* error);

/** Copies discovery summary counts. Out is unchanged on error. */
LU_API lu_status lu_actor_registry_discovery_get_info(const lu_actor_registry_discovery* discovery,
                                                      lu_actor_registry_discovery_info* out_info,
                                                      lu_error* error);

/** Returns the number of exposed matches (valid plus error entries), or 0 for NULL. */
LU_API uint32_t
lu_actor_registry_discovery_match_count(const lu_actor_registry_discovery* discovery);

/**
 * Copies one match's info and optional structured outputs.
 *
 * out_info is required. out_class_path, out_metadata and out_match_error may be
 * NULL to omit that output. When provided:
 * - out_class_path receives the stored resolved class text (owned; empty when
 *   no unambiguous class tag text exists).
 * - out_metadata receives a new owned lu_actor_metadata handle for a valid
 *   match, or NULL when has_metadata is zero.
 * - out_match_error receives a cleared LU_OK error for a valid match or the
 *   stored structured error for an error entry.
 *
 * Retrieving an existing entry returns LU_OK even when that entry records a
 * metadata error; only invalid arguments/allocation fail with unchanged
 * outputs. error may be NULL.
 */
LU_API lu_status lu_actor_registry_discovery_get_match(const lu_actor_registry_discovery* discovery,
                                                       uint32_t match_index,
                                                       lu_actor_registry_match_info* out_info,
                                                       lu_string* out_class_path,
                                                       lu_actor_metadata** out_metadata,
                                                       lu_error* out_match_error, lu_error* error);

/** Releases a discovery snapshot. NULL is accepted. */
LU_API void lu_actor_registry_discovery_release(lu_actor_registry_discovery* discovery);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_REGISTRY_H */
