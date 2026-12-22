#ifndef LIBUASSET_LIBUASSET_WORLD_PARTITION_H
#define LIBUASSET_LIBUASSET_WORLD_PARTITION_H

#include "libuasset.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Actor packaging scheme persisted on ULevel (EActorPackagingScheme). */
typedef enum lu_ofpa_packaging_scheme {
    /** Original split: 2-char folder, 2-char folder, 21-char filename. */
    LU_OFPA_PACKAGING_SCHEME_ORIGINAL = 0,
    /** Reduced split: 1-char folder, 2-char folder, 22-char filename. */
    LU_OFPA_PACKAGING_SCHEME_REDUCED = 1
} lu_ofpa_packaging_scheme;

/** Literal directory segments for OFPA package roots. */
#define LU_OFPA_EXTERNAL_ACTORS_DIR "__ExternalActors__"
#define LU_OFPA_EXTERNAL_OBJECTS_DIR "__ExternalObjects__"

/**
 * Derives the 25-character uppercase Base36 actor key from a canonical path.
 *
 * Performs ASCII lowercasing, serializes the path as an FString (negative
 * int32 length prefix over UTF-16 code units including the trailing NUL),
 * computes MD5, copies the digest bytes into FGuid words A..D in little-endian
 * order, and base-36 encodes the 128-bit value Hi=(A<<32)|B, Lo=(C<<32)|D
 * zero-padded to 25 characters. Non-ASCII characters are not case-folded.
 *
 * @param actor_path Non-empty canonical actor path UTF-8 text.
 * @param out_base36 Required buffer of at least 26 bytes receiving 25 chars and NUL.
 * @param error Optional structured error output.
 * @return LU_OK or LU_ERROR_INVALID_ARGUMENT for NULL/empty arguments.
 */
LU_API lu_status lu_ofpa_actor_key_base36(const char* actor_path, char* out_base36,
                                          lu_error* error);

/**
 * Builds an external actor or external object package path.
 *
 * The result is `<mount_point><__ExternalActors__ or __ExternalObjects__>/`
 * `<package_path><short_name>/` followed by the Original or Reduced split of
 * the derived 25-character key. External object packages require the Reduced
 * scheme. Caller supplies split long-package-name components with trailing
 * slashes where required.
 *
 * @param actor_path Non-empty canonical actor path UTF-8 text.
 * @param mount_point Mount point including trailing slash (for example `/Game/`).
 * @param package_path Package path including trailing slash when non-empty.
 * @param short_name Short package name overriding the split name.
 * @param scheme Packaging scheme value (lu_ofpa_packaging_scheme).
 * @param external_objects Nonzero selects `__ExternalObjects__` and Reduced.
 * @param out_package_path Required owned output string.
 * @param error Optional structured error output.
 * @return LU_OK or an argument/encoding error.
 */
LU_API lu_status lu_ofpa_actor_package_path(const char* actor_path, const char* mount_point,
                                            const char* package_path, const char* short_name,
                                            uint32_t scheme, uint8_t external_objects,
                                            lu_string* out_package_path, lu_error* error);

/**
 * Infers the packaging scheme from an external actor base filename.
 *
 * Base filename length 22 means Reduced; length 21 means Original. Other
 * lengths are rejected as malformed.
 *
 * @param base_filename UTF-8 filename without directory or extension.
 * @param out_scheme Receives lu_ofpa_packaging_scheme value.
 * @param error Optional structured error output.
 * @return LU_OK, LU_ERROR_INVALID_ARGUMENT, or LU_ERROR_MALFORMED_STRUCTURE.
 */
LU_API lu_status lu_ofpa_infer_packaging_scheme(const char* base_filename, uint32_t* out_scheme,
                                                lu_error* error);

/**
 * Builds a content-bundle external actor directory prefix.
 *
 * Result: `<external_actors_root>/ContentBundle/<container_guid>/<relative_path>`.
 *
 * @param external_actors_root Root ending in `__ExternalActors__`.
 * @param container_guid_text Content-bundle GUID text.
 * @param relative_path Relative sub-path.
 * @param out_prefix Required owned output string.
 * @param error Optional structured error output.
 */
LU_API lu_status lu_ofpa_content_bundle_prefix(const char* external_actors_root,
                                               const char* container_guid_text,
                                               const char* relative_path, lu_string* out_prefix,
                                               lu_error* error);

/**
 * Builds an external-data-layer actor directory prefix.
 *
 * Result: `<external_actors_root>/EDL/<guid>/<object_path_root>/<relative_path>`.
 *
 * @param external_actors_root Root ending in `__ExternalActors__`.
 * @param edl_guid_text External data-layer GUID text.
 * @param object_path_root Object path root component.
 * @param relative_path Relative sub-path.
 * @param out_prefix Required owned output string.
 * @param error Optional structured error output.
 */
LU_API lu_status lu_ofpa_edl_prefix(const char* external_actors_root, const char* edl_guid_text,
                                    const char* object_path_root, const char* relative_path,
                                    lu_string* out_prefix, lu_error* error);

/**
 * Formats a World Partition spatial-hash cell name.
 *
 * Result: `<world_short_name>_<grid_name>_L<z>_X<x>_Y<y>` followed by
 * optional `_DL<UPPERHEX>` and `_CB<UPPERHEX>` suffixes when enabled.
 *
 * @param world_short_name World short name.
 * @param grid_name Grid name.
 * @param x Cell X coordinate.
 * @param y Cell Y coordinate.
 * @param z Cell Z/level coordinate.
 * @param has_data_layer_hash Nonzero includes `_DL%X`.
 * @param data_layer_hash Data-layer ID hash value.
 * @param has_content_bundle_hash Nonzero includes `_CB%X`.
 * @param content_bundle_hash Content-bundle 32-bit hash value.
 * @param out_name Required owned output string.
 * @param error Optional structured error output.
 */
LU_API lu_status lu_world_partition_format_cell_name(
    const char* world_short_name, const char* grid_name, int64_t x, int64_t y, int64_t z,
    uint8_t has_data_layer_hash, uint32_t data_layer_hash, uint8_t has_content_bundle_hash,
    uint32_t content_bundle_hash, lu_string* out_name, lu_error* error);

/**
 * Derives a spatial-hash cell GUID.
 *
 * The first MD5 input is the serialized lowercased GridName FString, the three
 * little-endian int64 coordinates X/Y/Z, the 32-bit DataLayerID and the 32-bit
 * ContentBundleHash. The intermediate digest forms an FGuid whose serialized
 * 16 bytes are hashed with the little-endian int32 CellSize to produce the
 * final 4-word GUID. These byte layouts implement the documented field order
 * and remain modelled vectors (no engine runtime fixture available).
 *
 * @param grid_name Grid name UTF-8 text.
 * @param x Cell X coordinate.
 * @param y Cell Y coordinate.
 * @param z Cell Z coordinate.
 * @param data_layer_id Chained CRC32 data-layer ID.
 * @param content_bundle_hash Content-bundle 32-bit hash or zero.
 * @param cell_size Grid cell size.
 * @param out_guid_words Required four-word output in A, B, C, D order.
 * @param error Optional structured error output.
 */
LU_API lu_status lu_world_partition_spatial_cell_guid(
    const char* grid_name, int64_t x, int64_t y, int64_t z, uint32_t data_layer_id,
    uint32_t content_bundle_hash, int32_t cell_size, uint32_t* out_guid_words, lu_error* error);

/**
 * Computes CityHash64 over the 16 serialized FGuid bytes of a 4-word GUID.
 *
 * @param guid_words Required four GUID words in A, B, C, D order.
 * @param out_hash Receives the 64-bit CityHash64 value.
 * @param error Optional structured error output.
 */
LU_API lu_status lu_world_partition_guid_cityhash64(const uint32_t* guid_words, uint64_t* out_hash,
                                                    lu_error* error);

/**
 * Computes CityHash64 (v1.1 pinned algorithm) over an arbitrary byte span.
 */
LU_API lu_status lu_world_partition_cityhash64(const uint8_t* data, size_t size,
                                               uint64_t* out_hash, lu_error* error);

/**
 * Computes CityHash64WithSeed (v1.1 pinned algorithm) over an arbitrary span.
 */
LU_API lu_status lu_world_partition_cityhash64_with_seed(const uint8_t* data, size_t size,
                                                         uint64_t seed, uint64_t* out_hash,
                                                         lu_error* error);

/**
 * Computes CityHash64WithSeeds (v1.1 pinned algorithm) over an arbitrary span.
 */
LU_API lu_status lu_world_partition_cityhash64_with_seeds(const uint8_t* data, size_t size,
                                                          uint64_t seed0, uint64_t seed1,
                                                          uint64_t* out_hash, lu_error* error);

/** One custom-version entry in an ActorMetaData tagged container. */
typedef struct lu_actor_metadata_version {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Custom-version key GUID words in A, B, C, D order. */
    uint32_t key_words[4];
    /** Stored numeric version value. */
    int32_t version;
} lu_actor_metadata_version;

/** Opaque decoded ActorMetaData tag wrapper (version container + payload). */
typedef struct lu_actor_metadata lu_actor_metadata;

/**
 * Decodes the Base64 ActorMetaData tag wrapper.
 *
 * Base64 bytes contain an int32 custom-version count, that many 20-byte
 * `{FGuid key, int32 version}` entries, and the remaining bytes are the opaque
 * actor descriptor payload. Malformed Base64, negative/oversized counts,
 * truncation and trailing-entry mismatches fail without returning a handle.
 * Release success with lu_actor_metadata_release.
 *
 * @param base64 NUL-terminated Base64 tag value.
 * @param out_metadata Receives the new handle on success.
 * @param error Optional structured error output.
 * @return LU_OK or an argument/malformed error.
 */
LU_API lu_status lu_actor_metadata_parse(const char* base64, lu_actor_metadata** out_metadata,
                                         lu_error* error);

/** Returns the custom-version entry count, or 0 for NULL. */
LU_API uint32_t lu_actor_metadata_version_count(const lu_actor_metadata* metadata);

/**
 * Copies one custom-version entry. Out remains unchanged on error.
 */
LU_API lu_status lu_actor_metadata_get_version(const lu_actor_metadata* metadata, uint32_t index,
                                               lu_actor_metadata_version* out, lu_error* error);

/**
 * Borrows the opaque actor descriptor payload bytes from the metadata handle.
 *
 * The pointer is valid until the handle is released.
 */
LU_API lu_status lu_actor_metadata_get_descriptor(const lu_actor_metadata* metadata,
                                                  const uint8_t** out_data, size_t* out_size,
                                                  lu_error* error);

/** Releases an ActorMetaData handle. NULL is accepted. */
LU_API void lu_actor_metadata_release(lu_actor_metadata* metadata);

/**
 * Validates ActorMetaData custom-version entries for descriptor reading.
 *
 * Known World Partition custom-version keys are checked against the maximum
 * numeric gate documented in Specifications/28 section 5; negative versions
 * and newer-than-supported or unknown keys fail with
 * LU_ERROR_UNSUPPORTED_VERSION. When the container is structurally valid this
 * function reports that the descriptor payload must be preserved opaque
 * because historical gate layouts are not completely covered.
 *
 * @param descriptor_bytes Descriptor payload bytes (may be NULL when size 0).
 * @param descriptor_size Descriptor payload byte count.
 * @param versions Optional version entry array.
 * @param version_count Number of version entries.
 * @param out_opaque_required Receives 1 when the payload is preserved opaque.
 * @param out_reason Optional owned reason string explaining the classification.
 * @param error Optional structured error output.
 * @return LU_OK or LU_ERROR_UNSUPPORTED_VERSION/argument error.
 */
LU_API lu_status lu_world_partition_descriptor_classify(
    const uint8_t* descriptor_bytes, size_t descriptor_size,
    const lu_actor_metadata_version* versions, uint32_t version_count,
    uint8_t* out_opaque_required, lu_string* out_reason, lu_error* error);

/**
 * Decodes FWorldPartitionRuntimeCellStreamingData from a caller-verified range.
 *
 * Reads an FString PackageName followed by an FSoftObjectPath WorldAsset using
 * the package's stored versions and name table. Consumed bytes are reported on
 * success; trailing bytes after the record are allowed.
 */
LU_API lu_status lu_package_decode_world_partition_cell_streaming_data(
    const lu_package* package, const uint8_t* data, size_t size, lu_string* out_package_name,
    lu_string* out_world_asset, size_t* out_consumed, lu_error* error);

/**
 * Reads ActorMetaDataClass and ActorMetaData registry tags from one object.
 *
 * Looks up exact tag keys `ActorMetaDataClass` and `ActorMetaData` on the
 * registry object at object_index. Missing tags fail with
 * LU_ERROR_INVALID_ARGUMENT. On success out_class_path and out_metadata are
 * owned outputs; trailing spaces from FName-style class strings are preserved.
 */
LU_API lu_status lu_package_get_actor_registry_metadata(const lu_package* package,
                                                        uint32_t object_index,
                                                        lu_string* out_class_path,
                                                        lu_actor_metadata** out_metadata,
                                                        lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_WORLD_PARTITION_H */
