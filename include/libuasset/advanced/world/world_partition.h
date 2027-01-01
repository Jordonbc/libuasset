// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_H
#define LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_H

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Actor packaging scheme persisted on ULevel (EActorPackagingScheme). */
typedef enum uasset_ofpa_packaging_scheme {
    /** Original split: 2-char folder, 2-char folder, 21-char filename. */
    UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL = 0,
    /** Reduced split: 1-char folder, 2-char folder, 22-char filename. */
    UASSET_OFPA_PACKAGING_SCHEME_REDUCED = 1
} uasset_ofpa_packaging_scheme;

/** Literal directory segments for OFPA package roots. */
#define UASSET_OFPA_EXTERNAL_ACTORS_DIR "__ExternalActors__"
#define UASSET_OFPA_EXTERNAL_OBJECTS_DIR "__ExternalObjects__"

/**
 * Derives the 25-character uppercase Base36 actor key from a canonical path.
 *
 * Performs ASCII lowercasing, serializes the path as an FString (positive
 * int32 length prefix over UTF-16 code units including the trailing NUL),
 * computes MD5, copies the digest bytes into FGuid words A..D in little-endian
 * order, and base-36 encodes the 128-bit value Hi=(A<<32)|B, Lo=(C<<32)|D
 * zero-padded to 25 characters. Non-ASCII characters are not case-folded.
 *
 * @param actor_path Non-empty canonical actor path UTF-8 text.
 * @param out_base36 Required buffer of at least 26 bytes receiving 25 chars and NUL.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for NULL/empty arguments.
 */
UASSET_API uasset_status uasset_ofpa_actor_key_base36(const char* actor_path, char* out_base36,
                                                      uasset_error* error);

/**
 * Derives the raw FGuid words for a canonical actor path.
 *
 * Lowercases ASCII letters, serializes the path as a UTF-16 FString including
 * the trailing NUL, computes MD5, and reads digest words A..D little-endian.
 * This is the intermediate GUID stage before Base36 formatting.
 *
 * @param actor_path Non-empty canonical actor path UTF-8 text.
 * @param out_guid_words Required four-word output in A, B, C, D order.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT / malformed encoding error.
 */
UASSET_API uasset_status uasset_ofpa_actor_path_guid(const char* actor_path,
                                                     uint32_t out_guid_words[4],
                                                     uasset_error* error);

/**
 * Formats four GUID words as the 25-character uppercase Base36 key.
 *
 * Treats words as the unsigned 128-bit value with Hi=(A<<32)|B and
 * Lo=(C<<32)|D, zero-padding the uppercase `0-9A-Z` output to 25 characters.
 *
 * @param guid_words Required four GUID words in A, B, C, D order.
 * @param out_base36 Required buffer of at least 26 bytes receiving 25 chars and NUL.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_world_partition_guid_base36(const uint32_t guid_words[4],
                                                            char* out_base36, uasset_error* error);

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
 * @param scheme Packaging scheme value (uasset_ofpa_packaging_scheme).
 * @param external_objects Nonzero selects `__ExternalObjects__` and Reduced.
 * @param out_package_path Required owned output string.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding error.
 */
UASSET_API uasset_status uasset_ofpa_actor_package_path(
    const char* actor_path, const char* mount_point, const char* package_path,
    const char* short_name, uint32_t scheme, uint8_t external_objects,
    uasset_string* out_package_path, uasset_error* error);

/**
 * Infers the packaging scheme from an external actor base filename.
 *
 * Base filename length 22 means Reduced; length 21 means Original. Other
 * lengths are rejected as malformed.
 *
 * @param base_filename UTF-8 filename without directory or extension.
 * @param out_scheme Receives uasset_ofpa_packaging_scheme value.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_MALFORMED_STRUCTURE.
 */
UASSET_API uasset_status uasset_ofpa_infer_packaging_scheme(const char* base_filename,
                                                            uint32_t* out_scheme,
                                                            uasset_error* error);

/**
 * Resolves the persisted EActorPackagingScheme policy from caller inputs.
 *
 * Conversion to external packaging forces Reduced. Otherwise a stored scheme
 * value is used when present. When no stored scheme is present, a present
 * FUE5ReleaseStreamObjectVersion value at least AddLevelActorPackagingScheme
 * (16) selects the default Reduced; an older or absent gate selects Original.
 * The FUE5ReleaseStreamObjectVersion GUID key is not enumerated by the
 * specifications, so the caller supplies presence and numeric value. The
 * exact ULevel UPROPERTY name for the persisted scheme is not specified, so
 * this resolves policy without guessing a property name. Output is unchanged
 * on error.
 */
UASSET_API uasset_status uasset_ofpa_resolve_packaging_scheme(
    uint8_t has_stored_scheme, uint32_t stored_scheme, uint8_t has_release_stream_version,
    int32_t release_stream_version, uint8_t converting_to_external, uint32_t* out_scheme,
    uasset_error* error);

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
UASSET_API uasset_status uasset_ofpa_content_bundle_prefix(const char* external_actors_root,
                                                           const char* container_guid_text,
                                                           const char* relative_path,
                                                           uasset_string* out_prefix,
                                                           uasset_error* error);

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
UASSET_API uasset_status uasset_ofpa_edl_prefix(const char* external_actors_root,
                                                const char* edl_guid_text,
                                                const char* object_path_root,
                                                const char* relative_path,
                                                uasset_string* out_prefix, uasset_error* error);

/**
 * Builds a content-bundle external actor package path.
 *
 * Result: `<external_actors_root>/ContentBundle/<container_guid>/<relative_path>/<key split>`
 * where the split follows the persisted packaging scheme.
 *
 * @param external_actors_root Root ending in `__ExternalActors__`.
 * @param container_guid_text Content-bundle GUID text.
 * @param relative_path Relative package sub-path (non-empty).
 * @param actor_path Canonical actor path used to derive the key.
 * @param scheme Packaging scheme value (uasset_ofpa_packaging_scheme).
 * @param out_path Required owned output string.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_ofpa_content_bundle_actor_path(
    const char* external_actors_root, const char* container_guid_text, const char* relative_path,
    const char* actor_path, uint32_t scheme, uasset_string* out_path, uasset_error* error);

/**
 * Builds an external-data-layer (EDL) actor package path.
 *
 * Result: `<external_actors_root>/EDL/<guid>/<object_path_root>/<relative_path>/<key split>`
 * where the split follows the persisted packaging scheme.
 *
 * @param external_actors_root Root ending in `__ExternalActors__`.
 * @param edl_guid_text External data-layer GUID text.
 * @param object_path_root Object path root component (non-empty).
 * @param relative_path Relative package sub-path (non-empty).
 * @param actor_path Canonical actor path used to derive the key.
 * @param scheme Packaging scheme value (uasset_ofpa_packaging_scheme).
 * @param out_path Required owned output string.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_ofpa_edl_actor_path(const char* external_actors_root,
                                                    const char* edl_guid_text,
                                                    const char* object_path_root,
                                                    const char* relative_path,
                                                    const char* actor_path, uint32_t scheme,
                                                    uasset_string* out_path, uasset_error* error);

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
UASSET_API uasset_status uasset_world_partition_format_cell_name(
    const char* world_short_name, const char* grid_name, int64_t x, int64_t y, int64_t z,
    uint8_t has_data_layer_hash, uint32_t data_layer_hash, uint8_t has_content_bundle_hash,
    uint32_t content_bundle_hash, uasset_string* out_name, uasset_error* error);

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
UASSET_API uasset_status uasset_world_partition_spatial_cell_guid(
    const char* grid_name, int64_t x, int64_t y, int64_t z, uint32_t data_layer_id,
    uint32_t content_bundle_hash, int32_t cell_size, uint32_t* out_guid_words, uasset_error* error);

/**
 * Computes CityHash64 over the 16 serialized FGuid bytes of a 4-word GUID.
 *
 * @param guid_words Required four GUID words in A, B, C, D order.
 * @param out_hash Receives the 64-bit CityHash64 value.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_world_partition_guid_cityhash64(const uint32_t* guid_words,
                                                                uint64_t* out_hash,
                                                                uasset_error* error);

/**
 * Computes GetTypeHash(FGuid): low 32 bits of CityHash64 over the GUID bytes.
 *
 * Returns 0 when the GUID is invalid (all four words zero).
 *
 * @param guid_words Required four GUID words in A, B, C, D order.
 * @param out_hash Receives the 32-bit hash value.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_world_partition_guid_type_hash(const uint32_t* guid_words,
                                                               uint32_t* out_hash,
                                                               uasset_error* error);

/**
 * Derives a runtime hash-set cell GUID (spec 20.1 section 1.5).
 *
 * MD5#1 covers CellNameID FString, uint32 data-layer hash and the content
 * bundle FGuid. MD5#2 covers that digest, partition Name FString, int32
 * HLOD index and int32 cell size. Output is unchanged on error.
 *
 * @param cell_name_id Runtime cell name ID text.
 * @param data_layer_id Chained CRC32 data-layer hash.
 * @param content_bundle_guid_words Content bundle GUID words A..D.
 * @param partition_name Runtime hash set / partition name.
 * @param hlod_index HLOD index.
 * @param cell_size Grid cell size.
 * @param out_guid_words Required four-word output in A, B, C, D order.
 * @param error Optional structured error output.
 */
UASSET_API uasset_status uasset_world_partition_runtime_cell_guid(
    const char* cell_name_id, uint32_t data_layer_id, const uint32_t content_bundle_guid_words[4],
    const char* partition_name, int32_t hlod_index, int32_t cell_size, uint32_t* out_guid_words,
    uasset_error* error);

/**
 * Computes CityHash64 (v1.1 pinned algorithm) over an arbitrary byte span.
 */
UASSET_API uasset_status uasset_world_partition_cityhash64(const uint8_t* data, size_t size,
                                                           uint64_t* out_hash, uasset_error* error);

/**
 * Computes CityHash64WithSeed (v1.1 pinned algorithm) over an arbitrary span.
 */
UASSET_API uasset_status uasset_world_partition_cityhash64_with_seed(const uint8_t* data,
                                                                     size_t size, uint64_t seed,
                                                                     uint64_t* out_hash,
                                                                     uasset_error* error);

/**
 * Computes CityHash64WithSeeds (v1.1 pinned algorithm) over an arbitrary span.
 */
UASSET_API uasset_status uasset_world_partition_cityhash64_with_seeds(const uint8_t* data,
                                                                      size_t size, uint64_t seed0,
                                                                      uint64_t seed1,
                                                                      uint64_t* out_hash,
                                                                      uasset_error* error);

/** Explicit archive branch used by UWorldPartition::Serialize. */
typedef enum uasset_wp_native_archive_mode {
    /** Ordinary save/load branch: bCooked bool + gated cooked StreamingPolicy. */
    UASSET_WP_NATIVE_ARCHIVE_NORMAL = 0,
    /** PIE-duplicate branch: ExternalDataLayerManager, StreamingPolicy, names, bIsPIE. */
    UASSET_WP_NATIVE_ARCHIVE_PIE_DUPLICATE = 1
} uasset_wp_native_archive_mode;

/** Decoded UWorldPartition native serializer prefix. */
typedef struct uasset_wp_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Archive mode used for decoding. */
    uint32_t archive_mode;
    /** Nonzero when ExternalDataLayerManager ref was read (PIE branch). */
    uint8_t has_external_data_layer_manager;
    /** Nonzero when StreamingPolicy ref was read. */
    uint8_t has_streaming_policy;
    /** Nonzero when GeneratedLevelStreamingPackageNames was read (PIE branch). */
    uint8_t has_generated_package_names;
    /** Nonzero when bIsPIE bool was read (PIE branch). */
    uint8_t has_is_pie;
    /** Decoded bIsPIE. */
    uint8_t is_pie;
    /** Nonzero when bCooked bool was read (normal branch). */
    uint8_t has_cooked;
    /** Decoded bCooked. */
    uint8_t is_cooked;
    /** Nonzero when cooked StreamingPolicy was decoded under its gate. */
    uint8_t has_cooked_streaming_policy;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** ExternalDataLayerManager package index. */
    int32_t external_data_layer_manager_ref;
    /** StreamingPolicy package index. */
    int32_t streaming_policy_ref;
    /** Number of generated streaming package name strings. */
    uint32_t generated_package_name_count;
    /** Export payload offset after the native prefix (tagged properties follow). */
    uint64_t native_end_offset;
} uasset_wp_native_info;

/** Opaque decoded UWorldPartition native prefix (owns package name strings). */
typedef struct uasset_wp_native_state uasset_wp_native_state;

/**
 * Decodes UWorldPartition::Serialize native fields for a caller-selected branch.
 *
 * Field wire types follow the generic archive operators: object references are
 * 32-bit package indices validated against the package tables; boolean flags
 * are 4-byte generic booleans; GeneratedLevelStreamingPackageNames is a
 * TArray<FString>. Normal branch reads bCooked and, when bCooked and
 * include_streaming_policy_on_cook_gate is nonzero
 * (WorldPartitionSerializeStreamingPolicyOnCook, FUE5MainStream 74), reads
 * StreamingPolicy. PIE-duplicate branch reads ExternalDataLayerManager,
 * StreamingPolicy, GeneratedLevelStreamingPackageNames and bIsPIE. All other
 * UWorldPartition fields are tagged properties at native_end_offset.
 * Release success with uasset_wp_native_state_release.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_native(
    const uasset_package* package, const uint8_t* data, size_t size, uint32_t archive_mode,
    uint8_t include_streaming_policy_on_cook_gate, uasset_wp_native_state** out_state,
    size_t* out_consumed, uasset_error* error);
/** Copies fixed native prefix metadata. */
UASSET_API uasset_status uasset_wp_native_state_get_info(const uasset_wp_native_state* state,
                                                         uasset_wp_native_info* out,
                                                         uasset_error* error);
/** Copies one generated streaming package name as UTF-8. */
UASSET_API uasset_status uasset_wp_native_state_get_generated_package_name(
    const uasset_wp_native_state* state, uint32_t index, uasset_string* out_name,
    uasset_error* error);
/** Releases UWorldPartition native state. NULL is accepted. */
UASSET_API void uasset_wp_native_state_release(uasset_wp_native_state* state);

/**
 * Encodes a UWorldPartition native serializer prefix for the selected branch.
 *
 * normal mode (0) emits bCooked and, when cooked and the caller gate is set,
 * StreamingPolicy reference. PIE-duplicate mode (1) emits
 * ExternalDataLayerManager, StreamingPolicy, GeneratedLevelStreamingPackageNames
 * FString array and bIsPIE. info must be a valid uasset_wp_native_info with
 * matching presence/count fields and generated_name_count matching the array.
 * Package references, counts and strings are validated; only the native prefix
 * is emitted, tagged properties and package layout stay caller/package-writer
 * responsibilities. Outputs unchanged on failure.
 */
UASSET_API uasset_status uasset_package_encode_world_partition_native(
    const uasset_package* package, const uasset_wp_native_info* info,
    uint8_t include_streaming_policy_on_cook_gate,
    const uasset_fstring_value* const* generated_names, size_t generated_name_count,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Export-relative boundary for one decoded UWorldPartition native prefix. */
typedef struct uasset_wp_native_export_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Source export index. */
    uint32_t export_index;
    /** Export-payload-relative offset where the native prefix begins. */
    uint64_t native_tail_offset;
    /** Export-payload byte count from native_tail_offset to payload end. */
    uint64_t native_tail_size;
    /** Bytes consumed by the selected native archive branch. */
    uint64_t consumed_size;
    /** Export-payload-relative offset immediately after consumed native bytes. */
    uint64_t opaque_tail_offset;
    /** Remaining export-payload bytes after the native prefix. */
    uint64_t opaque_tail_size;
} uasset_wp_native_export_info;

/**
 * Decodes a package export's UWorldPartition native serializer prefix.
 *
 * The export class must resolve to /Script/Engine.WorldPartition. The
 * documented UObject property frame locates the native tail after the script
 * stream and lazy GUID marker; the selected archive branch is then decoded with
 * the same rules as uasset_package_decode_world_partition_native. The returned
 * state owns decoded fields/names; export offsets remain relative to the
 * export payload and trailing bytes after the native prefix remain opaque.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_native_export(
    const uasset_package* package, uint32_t export_index, uint32_t archive_mode,
    uint8_t include_streaming_policy_on_cook_gate, uasset_wp_native_state** out_state,
    uasset_wp_native_export_info* out_info, uasset_error* error);

/** Decoded standalone UWorldPartition reflected tagged properties. */
typedef struct uasset_world_partition_reflected_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of unrecognized top-level tagged properties preserved opaque. */
    uint32_t unknown_property_count;
    /** Number of recognized-name properties whose value layout is unspecified. */
    uint32_t opaque_property_count;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Total declared value bytes of unrecognized top-level properties. */
    uint64_t unknown_value_size;
    /** Total declared value bytes of recognized-name opaque properties. */
    uint64_t opaque_value_size;
    /** Validated RuntimeHash object reference package index. */
    int32_t runtime_hash_ref;
    /** Stored DataLayersLogicOperator numeric value when stored numerically. */
    int64_t data_layers_logic_operator_numeric;
    /** Stored DataLayersLogicOperator FName/enum reference when stored by name. */
    uasset_name_ref data_layers_logic_operator_name;
    /** Nonzero when RuntimeHash was present. */
    uint8_t has_runtime_hash;
    /** Nonzero when bEnableStreaming was present. */
    uint8_t has_enable_streaming;
    /** Decoded bEnableStreaming. */
    uint8_t enable_streaming;
    /** Nonzero when DataLayersLogicOperator was present. */
    uint8_t has_data_layers_logic_operator;
    /** Nonzero when DataLayersLogicOperator was stored as FName/enum. */
    uint8_t has_data_layers_logic_operator_name;
    /** Nonzero when DataLayersLogicOperator was stored numerically. */
    uint8_t has_data_layers_logic_operator_numeric;
    /** Nonzero when bHasStandaloneHLOD was present. */
    uint8_t has_has_standalone_hlod;
    /** Decoded bHasStandaloneHLOD. */
    uint8_t has_standalone_hlod;
    /** Nonzero when bExternalizeHLODAssets was present. */
    uint8_t has_externalize_hlod_assets;
    /** Decoded bExternalizeHLODAssets. */
    uint8_t externalize_hlod_assets;
    /** Nonzero when bIsStandaloneHLODWorld was present. */
    uint8_t has_is_standalone_hlod_world;
    /** Decoded bIsStandaloneHLODWorld. */
    uint8_t is_standalone_hlod_world;
    /** Nonzero when bDisableContentBundles was present. */
    uint8_t has_disable_content_bundles;
    /** Decoded bDisableContentBundles. */
    uint8_t disable_content_bundles;
    /** Nonzero when RuntimeCellsTransformerStack was present (opaque). */
    uint8_t has_runtime_cells_transformer_stack;
    /** Nonzero when editor-only DefaultHLODLayer was present (opaque). */
    uint8_t has_default_hlod_layer;
    /** Nonzero when editor-only EditorHash was present (opaque). */
    uint8_t has_editor_hash;
    /** Reserved padding; zero. */
    uint8_t reserved2;
} uasset_world_partition_reflected_info;

/**
 * Decodes documented UWorldPartition reflected tagged properties.
 *
 * The export class must resolve to /Script/Engine.WorldPartition. Reads the
 * exact documented fields RuntimeHash (object reference), bEnableStreaming,
 * DataLayersLogicOperator (stored enum/FName or numeric scalar),
 * bHasStandaloneHLOD, bExternalizeHLODAssets, bIsStandaloneHLODWorld and
 * bDisableContentBundles. Names documented without a specified value type
 * (RuntimeCellsTransformerStack, DefaultHLODLayer, EditorHash) are reported by
 * presence only and counted as opaque; all other top-level names are counted
 * as unknown. The server streaming-mode/out-mode property names are not
 * enumerated by the specifications and are never guessed. Duplicate recognized
 * fields, malformed values and invalid RuntimeHash package indices fail with
 * outputs unchanged. No package bytes are modified.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_reflected(
    const uasset_package* package, uint32_t export_index,
    uasset_world_partition_reflected_info* out, uasset_error* error);

/**
 * Returns whether a level actor class retains a direct reference when external.
 *
 * Default false; AWorldDataLayers (/Script/Engine.WorldDataLayers) overrides
 * ShouldLevelKeepRefIfExternal() as documented in spec 20.1 §1.3. PIE
 * instancing/remapping context is not available in single-package reads.
 */
UASSET_API uasset_status uasset_ofpa_should_level_keep_ref_if_external(const char* class_path,
                                                                       uint8_t* out_keep,
                                                                       uasset_error* error);

/**
 * Evaluates AActor::IsMainPackageActor for one actor export.
 *
 * The predicate is true only for an actor stored in an external package with
 * no explicit parent component. is_external_package_actor is supplied by the
 * caller. ParentComponent state is decoded from the actor's tagged property
 * frame: absent or explicitly null (reference zero) counts as no explicit
 * parent; a non-null parent reference makes the predicate false. Malformed
 * parent values fail without changing outputs.
 */
UASSET_API uasset_status uasset_actor_is_main_package_actor(const uasset_package* package,
                                                            uint32_t export_index,
                                                            uint8_t is_external_package_actor,
                                                            uint8_t* out_is_main_package_actor,
                                                            uasset_error* error);

/** Classification of an OFPA package path root. */
typedef enum uasset_ofpa_package_kind {
    UASSET_OFPA_PACKAGE_NONE = 0,
    UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS = 1,
    UASSET_OFPA_PACKAGE_EXTERNAL_OBJECTS = 2,
    UASSET_OFPA_PACKAGE_CONTENT_BUNDLE = 3,
    UASSET_OFPA_PACKAGE_EDL = 4
} uasset_ofpa_package_kind;

/**
 * Classifies an external package path root and extracts scheme/filename.
 *
 * Finds the literal `__ExternalActors__`/`__ExternalObjects__` segment and
 * optional ContentBundle/EDL prefix; infers Original/Reduced scheme from the
 * base filename length when 21/22. out_prefix receives the directory prefix up
 * to the final slash; out_base_filename receives the key filename.
 */
UASSET_API uasset_status uasset_ofpa_classify_package_path(
    const char* package_path, uint32_t* out_kind, uint32_t* out_scheme, uint8_t* out_has_scheme,
    uasset_string* out_prefix, uasset_string* out_base_filename, uasset_error* error);

/**
 * Validates an external package path key against a canonical actor path.
 *
 * Derives the 25-char key from actor_path and checks that the package path ends
 * with the scheme-specific split suffix (modulo plugin/EDL prefix components).
 * External object packages must use Reduced; actor/content-bundle/EDL roots use
 * the inferred scheme.
 */
UASSET_API uasset_status uasset_ofpa_validate_external_package_name(const char* package_path,
                                                                    const char* actor_path,
                                                                    uint8_t* out_matches,
                                                                    uasset_error* error);

/**
 * Interprets documented OFPA load tags DontLoadExternalObjectsTag and
 * DontLoadExternalFoldersTag.
 *
 * Defaults both allow flags to 1; exact tag presence clears the corresponding
 * allowance. Array pointers must be valid when count is nonzero.
 */
UASSET_API uasset_status uasset_ofpa_loading_tags_allow_external(
    const char* const* tags, uint32_t count, uint8_t* out_allow_external_objects,
    uint8_t* out_allow_external_folders, uasset_error* error);

/** One custom-version entry in an ActorMetaData tagged container. */
typedef struct uasset_actor_metadata_version {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Reserved padding; zero. */
    uint32_t reserved;
    /** Custom-version key GUID words in A, B, C, D order. */
    uint32_t key_words[4];
    /** Stored numeric version value. */
    int32_t version;
} uasset_actor_metadata_version;

/** Opaque decoded ActorMetaData tag wrapper (version container + payload). */
typedef struct uasset_actor_metadata uasset_actor_metadata;

/**
 * Decodes the Base64 ActorMetaData tag wrapper.
 *
 * Base64 bytes contain an int32 custom-version count, that many 20-byte
 * `{FGuid key, int32 version}` entries, and the remaining bytes are the opaque
 * actor descriptor payload. Malformed Base64, negative/oversized counts,
 * truncation and trailing-entry mismatches fail without returning a handle.
 * Release success with uasset_actor_metadata_release.
 *
 * @param base64 NUL-terminated Base64 tag value.
 * @param out_metadata Receives the new handle on success.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_actor_metadata_parse(const char* base64,
                                                     uasset_actor_metadata** out_metadata,
                                                     uasset_error* error);

/**
 * Encodes an ActorMetaData custom-version container plus descriptor payload as
 * standard Base64 tag text.
 *
 * Writes int32 entry count, per-entry 16-byte FGuid key words A..D and int32
 * version in little-endian order, then descriptor bytes verbatim. Negative
 * versions, duplicate keys, malformed struct_size or counts above 1024 are
 * rejected. Unknown keys are preserved. out_base64 receives an owned string
 * (release with uasset_string_release) and is unchanged on failure.
 */
UASSET_API uasset_status uasset_actor_metadata_encode(const uint8_t* descriptor,
                                                      size_t descriptor_size,
                                                      const uasset_actor_metadata_version* versions,
                                                      uint32_t version_count,
                                                      uasset_string* out_base64,
                                                      uasset_error* error);

/** Returns the custom-version entry count, or 0 for NULL. */
UASSET_API uint32_t uasset_actor_metadata_version_count(const uasset_actor_metadata* metadata);

/**
 * Copies one custom-version entry. Out remains unchanged on error.
 */
UASSET_API uasset_status uasset_actor_metadata_get_version(const uasset_actor_metadata* metadata,
                                                           uint32_t index,
                                                           uasset_actor_metadata_version* out,
                                                           uasset_error* error);

/**
 * Borrows the opaque actor descriptor payload bytes from the metadata handle.
 *
 * The pointer is valid until the handle is released.
 */
UASSET_API uasset_status uasset_actor_metadata_get_descriptor(const uasset_actor_metadata* metadata,
                                                              const uint8_t** out_data,
                                                              size_t* out_size,
                                                              uasset_error* error);

/** Releases an ActorMetaData handle. NULL is accepted. */
UASSET_API void uasset_actor_metadata_release(uasset_actor_metadata* metadata);

/**
 * Validates ActorMetaData custom-version entries for descriptor reading.
 *
 * Known World Partition custom-version keys are checked against the maximum
 * numeric gate documented in Specifications/28 section 5; negative versions
 * and newer-than-supported or unknown keys fail with
 * UASSET_ERROR_UNSUPPORTED_VERSION. When the container is structurally valid this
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
 * @return UASSET_OK or UASSET_ERROR_UNSUPPORTED_VERSION/argument error.
 */
UASSET_API uasset_status uasset_world_partition_descriptor_classify(
    const uint8_t* descriptor_bytes, size_t descriptor_size,
    const uasset_actor_metadata_version* versions, uint32_t version_count,
    uint8_t* out_opaque_required, uasset_string* out_reason, uasset_error* error);

/**
 * Classifies the descriptor payload owned by one parsed ActorMetaData handle.
 *
 * Uses the handle's own stored custom-version entries and descriptor bytes with
 * the same validation/classification rules as
 * uasset_world_partition_descriptor_classify. Outputs are unchanged on error.
 */
UASSET_API uasset_status uasset_actor_metadata_classify_descriptor(
    const uasset_actor_metadata* metadata, uint8_t* out_opaque_required, uasset_string* out_reason,
    uasset_error* error);

/**
 * Decodes FWorldPartitionRuntimeCellStreamingData from a caller-verified range.
 *
 * Reads an FString PackageName followed by an FSoftObjectPath WorldAsset using
 * the package's stored versions and name table. Consumed bytes are reported on
 * success; trailing bytes after the record are allowed.
 */
UASSET_API uasset_status uasset_package_decode_world_partition_cell_streaming_data(
    const uasset_package* package, const uint8_t* data, size_t size,
    uasset_string* out_package_name, uasset_string* out_world_asset, size_t* out_consumed,
    uasset_error* error);

/**
 * Encodes FWorldPartitionRuntimeCellStreamingData (PackageName FString plus
 * FSoftObjectPath WorldAsset) using package byte order, versions, limits and
 * name table. Requires the modern UE5 1007+/FortniteMain 193+ soft-path form.
 * Outputs remain unchanged on failure.
 */
UASSET_API uasset_status uasset_package_encode_world_partition_cell_streaming_data(
    const uasset_package* package, const uasset_fstring_value* package_name,
    const uasset_soft_path_value* world_asset, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Reads ActorMetaDataClass and ActorMetaData registry tags from one object.
 *
 * Looks up exact tag keys `ActorMetaDataClass` and `ActorMetaData` on the
 * registry object at object_index. Missing tags fail with
 * UASSET_ERROR_INVALID_ARGUMENT. On success out_class_path and out_metadata are
 * owned outputs; trailing spaces from FName-style class strings are preserved.
 */
UASSET_API uasset_status uasset_package_get_actor_registry_metadata(
    const uasset_package* package, uint32_t object_index, uasset_string* out_class_path,
    uasset_actor_metadata** out_metadata, uasset_error* error);

/**
 * Selects the first asset-registry object carrying both actor metadata tags.
 *
 * Scans package asset-registry objects in stored order for the first object
 * with both exact ActorMetaDataClass and ActorMetaData tags. On success
 * out_found is 1, out_object_index receives that object's index, and
 * out_class_path/out_metadata receive the same outputs as
 * uasset_package_get_actor_registry_metadata. When no object matches, out_found is
 * 0 and the other outputs are unchanged. Malformed matching metadata fails
 * without changing outputs. Cross-package/World Partition project-wide
 * scanning is outside this single-package operation.
 */
UASSET_API uasset_status uasset_package_find_actor_registry_metadata(
    const uasset_package* package, uint8_t* out_found, uint32_t* out_object_index,
    uasset_string* out_class_path, uasset_actor_metadata** out_metadata, uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_WORLD_WORLD_PARTITION_H */
