// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_PLUGIN_ASSET_PART_B_H
#define LIBUASSET_ADVANCED_ASSETS_PLUGIN_ASSET_PART_B_H

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

/*
 * Structures with a `uint32_t struct_size` field are extensible records:
 * initialize them with struct_size = sizeof(struct), or 0 where the function
 * documents defaults; the library sets struct_size on structures it fills.
 * Structures without struct_size are fixed ABI layout and are not extensible.
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Plugin Asset Serializers spec 21.3 Part B (sections 23-36).
 *
 * Classification covers every documented family in Part B. Executable codecs
 * are provided only for layouts whose wire field order and gates are
 * statically exact: URigVMLink, UGeometryCacheTrack,
 * UGeometryCacheTrackStreamable, UGroomCache, UDestructibleMesh /
 * UDestructibleFractureSettings outer framing, and ControlRig compact
 * transform/limit/settings/metadata header helpers. Opaque nested blocks,
 * external codecs and fixup-only classes remain classification-only and fail
 * closed with UASSET_ERROR_UNSUPPORTED_OPERATION when decoded.
 */

/** Serialization capability kind (matches internal plugin_part_b::Kind). */
typedef enum uasset_plugin_part_b_kind {
    UASSET_PLUGIN_PART_B_KIND_UNKNOWN = 0,
    /** Documented package-native payload with an executable codec. */
    UASSET_PLUGIN_PART_B_KIND_NATIVE_PAYLOAD = 1,
    /** FStructuredArchive serializer. */
    UASSET_PLUGIN_PART_B_KIND_STRUCTURED_ARCHIVE = 2,
    /** Super/version stamp plus load fixup or migration only. */
    UASSET_PLUGIN_PART_B_KIND_MIGRATION_FIXUP = 3,
    /** Counting-memory/registry bookkeeping only; no package bytes. */
    UASSET_PLUGIN_PART_B_KIND_REGISTRY_ONLY = 4,
    /** Classification-only documented contract. */
    UASSET_PLUGIN_PART_B_KIND_CLASSIFICATION_ONLY = 5,
    /** Payload frames an external/third-party codec. */
    UASSET_PLUGIN_PART_B_KIND_EXTERNAL_CODEC = 6,
    /** Historical branch only. */
    UASSET_PLUGIN_PART_B_KIND_HISTORICAL_ONLY = 7,
    /** Native payload with an opaque nested block boundary. */
    UASSET_PLUGIN_PART_B_KIND_OPAQUE_NATIVE = 8
} uasset_plugin_part_b_kind;

/** Executable codec identifiers. */
typedef enum uasset_plugin_part_b_codec {
    UASSET_PLUGIN_PART_B_CODEC_NONE = 0,
    UASSET_PLUGIN_PART_B_CODEC_RIGVM_LINK = 1,
    UASSET_PLUGIN_PART_B_CODEC_GEOMETRY_CACHE_TRACK = 2,
    UASSET_PLUGIN_PART_B_CODEC_GEOMETRY_CACHE_TRACK_STREAMABLE = 3,
    UASSET_PLUGIN_PART_B_CODEC_GROOM_CACHE = 4,
    UASSET_PLUGIN_PART_B_CODEC_DESTRUCTIBLE_MESH = 5,
    UASSET_PLUGIN_PART_B_CODEC_DESTRUCTIBLE_FRACTURE_SETTINGS = 6,
    UASSET_PLUGIN_PART_B_CODEC_CONTROL_RIG_COMPACT_TRANSFORM = 7,
    UASSET_PLUGIN_PART_B_CODEC_CONTROL_RIG_LIMIT_ENABLED = 8,
    UASSET_PLUGIN_PART_B_CODEC_CONTROL_RIG_HIERARCHY_SETTINGS = 9,
    UASSET_PLUGIN_PART_B_CODEC_CONTROL_RIG_METADATA_HEADER = 10,
    UASSET_PLUGIN_PART_B_CODEC_HIERARCHY_ELEMENTS_INFO = 11,
    UASSET_PLUGIN_PART_B_CODEC_PREFERRED_EULER_ANGLES = 12,
    UASSET_PLUGIN_PART_B_CODEC_CONTROL_RIG_METADATA_SCALAR = 13,
    UASSET_PLUGIN_PART_B_CODEC_SCRIPT_PROPERTIES = 14,
    UASSET_PLUGIN_PART_B_CODEC_MUTABLE_STREAMABLE_BLOCK = 15,
    UASSET_PLUGIN_PART_B_CODEC_MUTABLE_BULK_DATA = 16,
    UASSET_PLUGIN_PART_B_CODEC_FTG_MATERIAL_SOFT_PATH = 17,
    UASSET_PLUGIN_PART_B_CODEC_POSE_SEARCH_INDEX_BASE = 18,
    UASSET_PLUGIN_PART_B_CODEC_ACL_DATABASE_FRAMING = 19,
    UASSET_PLUGIN_PART_B_CODEC_USD_CACHE_VERSION = 20,
    UASSET_PLUGIN_PART_B_CODEC_COMPUTE_GRAPH_HEADER = 21,
    UASSET_PLUGIN_PART_B_CODEC_DEFORMER_LEGACY_KERNELS = 22
} uasset_plugin_part_b_codec;

/** Capability flag bits in uasset_plugin_part_b_class_info::capabilities. */
typedef enum uasset_plugin_part_b_capability {
    UASSET_PLUGIN_PART_B_CAP_NONE = 0,
    UASSET_PLUGIN_PART_B_CAP_NATIVE_PAYLOAD = 1U << 0U,
    UASSET_PLUGIN_PART_B_CAP_TAGGED_PROPERTIES = 1U << 1U,
    UASSET_PLUGIN_PART_B_CAP_FIXUP = 1U << 2U,
    UASSET_PLUGIN_PART_B_CAP_OPAQUE_BLOCK = 1U << 3U,
    UASSET_PLUGIN_PART_B_CAP_EXTERNAL_CODEC = 1U << 4U,
    UASSET_PLUGIN_PART_B_CAP_STRUCTURED_ARCHIVE = 1U << 5U,
    UASSET_PLUGIN_PART_B_CAP_REGISTRY_ONLY = 1U << 6U,
    UASSET_PLUGIN_PART_B_CAP_EXECUTABLE_CODEC = 1U << 7U,
    UASSET_PLUGIN_PART_B_CAP_COOK_PAYLOAD = 1U << 8U
} uasset_plugin_part_b_capability;

/** Gate flag bits accepted by uasset_plugin_part_b_validate. */
typedef enum uasset_plugin_part_b_gate_flags {
    UASSET_PLUGIN_PART_B_GATE_NONE = 0,
    UASSET_PLUGIN_PART_B_GATE_COLLISION_OVERLAPS = 1U << 0U,
    UASSET_PLUGIN_PART_B_GATE_STORE_COMPACT_TRANSFORMS = 1U << 1U,
    UASSET_PLUGIN_PART_B_GATE_LEGACY_FULL_TRANSFORM = 1U << 2U,
    /** Select legacy pre-LWC 32-bit core-struct fields instead of doubles. */
    UASSET_PLUGIN_PART_B_GATE_PRE_LWC = 1U << 3U,
    /** Include the editor-only FSearchIndex Stats four-float tail. */
    UASSET_PLUGIN_PART_B_GATE_EDITOR_STATS = 1U << 4U,
    /** Include the FFieldPath owner package index gate field. */
    UASSET_PLUGIN_PART_B_GATE_FIELD_PATH_OWNER = 1U << 5U,
    /** Cooked gate for FModelStreamableBulkData / ACL framing. */
    UASSET_PLUGIN_PART_B_GATE_COOKED = 1U << 6U
} uasset_plugin_part_b_gate_flags;

/** Classification of one Part B class or supporting type. */
typedef struct uasset_plugin_part_b_class_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Owning specification section (23-36), 0 when unknown. */
    uint32_t section;
    /** uasset_plugin_part_b_kind value. */
    uint32_t kind;
    /** uasset_plugin_part_b_codec value. */
    uint32_t codec;
    /** uasset_plugin_part_b_capability bit mask. */
    uint32_t capabilities;
    /** Nonzero when the class has an executable native codec. */
    uint8_t has_executable_codec;
    /** Nonzero when decoded payload contains an opaque block boundary. */
    uint8_t has_opaque_block;
    /** Nonzero when payload is owned by an external/third-party codec. */
    uint8_t has_external_codec;
    /** Nonzero when the contract is fixup/migration only. */
    uint8_t is_fixup_only;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
} uasset_plugin_part_b_class_info;

/**
 * Classifies a Part B class path.
 *
 * Unknown classes succeed with section 0 and kind unknown (all capabilities
 * zero), matching the generic classification contract.
 *
 * @param class_path Dotted, package-qualified, or bare class path.
 * @param out Receives the classification summary.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_plugin_part_b_classify(const char* class_path,
                                                       uasset_plugin_part_b_class_info* out,
                                                       uasset_error* error);

/**
 * Validates a raw payload for the class's executable codec.
 *
 * Runs the documented decode with caller-supplied gate flags and reports the
 * consumed byte count. Classes without an executable codec fail closed with
 * UASSET_ERROR_UNSUPPORTED_OPERATION; unknown classes fail with
 * UASSET_ERROR_INVALID_ARGUMENT. Unknown gate flag bits are rejected.
 *
 * @param class_path Dotted, package-qualified, or bare class path.
 * @param swapped Nonzero for byte-swapped fields.
 * @param gate_flags UASSET_PLUGIN_PART_B_GATE_* flag mask.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_consumed Receives bytes consumed by the codec.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_part_b_validate(const char* class_path, uint8_t swapped,
                                                       uint32_t gate_flags, const uint8_t* data,
                                                       size_t size, size_t* out_consumed,
                                                       uasset_error* error);

/** Decoded URigVMLink SourcePinPath and TargetPinPath. */
typedef struct uasset_plugin_part_b_rigvm_link {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** SourcePinPath UTF-8 string; release with release(). */
    uasset_string source_pin_path;
    /** TargetPinPath UTF-8 string; release with release(). */
    uasset_string target_pin_path;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_rigvm_link;

/**
 * Decodes URigVMLink's two FStrings.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned UTF-8 pin path strings.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status
uasset_plugin_part_b_rigvm_link_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                       uasset_plugin_part_b_rigvm_link* out, uasset_error* error);

/**
 * Encodes URigVMLink's two FStrings.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param link RigVMLink fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status
uasset_plugin_part_b_rigvm_link_encode(uint8_t swapped, const uasset_plugin_part_b_rigvm_link* link,
                                       uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Releases decoded RigVMLink string storage.
 *
 * @param link Decoded link to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_rigvm_link_release(uasset_plugin_part_b_rigvm_link* link);

/** Decoded UGeometryCacheTrack new-path payload (owned arrays). */
typedef struct uasset_plugin_part_b_geometry_track {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of 16-float matrix samples. */
    uint32_t matrix_sample_count;
    /** Number of float sample times. */
    uint32_t matrix_sample_time_count;
    /** Trailing uint32 material count. */
    uint32_t material_count;
    /** matrix_sample_count * 16 floats; owned. */
    float* matrix_samples;
    /** matrix_sample_count; owned float array. */
    float* matrix_sample_times;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_geometry_track;

/**
 * Decodes UGeometryCacheTrack matrix samples, times and material count.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned sample, time and material fields.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_geometry_track_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_geometry_track* out,
    uasset_error* error);

/**
 * Encodes UGeometryCacheTrack from the same fields.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param track Track fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_geometry_track_encode(
    uint8_t swapped, const uasset_plugin_part_b_geometry_track* track, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Releases geometry track owned arrays.
 *
 * @param track Decoded track to release; NULL is ignored.
 */
UASSET_API void
uasset_plugin_part_b_geometry_track_release(uasset_plugin_part_b_geometry_track* track);

/**
 * One FStreamedGeometryCacheChunk header plus bulk metadata.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_track_chunk {
    /** Decoded bulk record metadata (shared FBulkData/FBulkMetaResource info). */
    uasset_bulk_record_info bulk;
    /** Per-chunk DataSize. */
    int32_t data_size;
    /** FirstFrame. */
    float first_frame;
    /** LastFrame. */
    float last_frame;
} uasset_plugin_part_b_track_chunk;

/**
 * One FGeometryCacheTrackSample.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_track_sample {
    /** SampleTime float. */
    float sample_time;
    /** FBox as MinX, MinY, MinZ, MaxX, MaxY, MaxZ. */
    float bounding_box[6];
    /** NumVertices int32. */
    int32_t num_vertices;
    /** NumIndices int32. */
    int32_t num_indices;
} uasset_plugin_part_b_track_sample;

/**
 * One FGeometryCacheTrackVisibilitySample.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_visibility_sample {
    /** Range minimum. */
    float range_min;
    /** Range maximum. */
    float range_max;
    /** Visibility state bool32. */
    uint8_t visible;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_plugin_part_b_visibility_sample;

/** Decoded UGeometryCacheTrackStreamable outer framing (bulk payload external). */
typedef struct uasset_plugin_part_b_geometry_track_streamable {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of chunk records. */
    uint32_t chunk_count;
    /** Number of samples. */
    uint32_t sample_count;
    /** Number of visibility samples. */
    uint32_t visibility_sample_count;
    /** Owned chunk array (chunk_count entries). */
    uasset_plugin_part_b_track_chunk* chunks;
    /** Owned sample array (sample_count entries). */
    uasset_plugin_part_b_track_sample* samples;
    /** Owned visibility array (visibility_sample_count entries). */
    uasset_plugin_part_b_visibility_sample* visibility_samples;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_geometry_track_streamable;

/**
 * Decodes UGeometryCacheTrackStreamable framing.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned chunk, sample and visibility arrays.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_geometry_track_streamable_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_geometry_track_streamable* out, uasset_error* error);

/**
 * Encodes UGeometryCacheTrackStreamable framing from supplied fields.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param track Streamable track fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_geometry_track_streamable_encode(
    uint8_t swapped, const uasset_plugin_part_b_geometry_track_streamable* track,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Releases streamable track owned arrays.
 *
 * @param track Decoded track to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_geometry_track_streamable_release(
    uasset_plugin_part_b_geometry_track_streamable* track);

/**
 * One UGroomCache chunk record.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_groom_chunk {
    /** DataSize int32. */
    int32_t data_size;
    /** FrameIndex int32. */
    int32_t frame_index;
    /** Forced non-inline bulk record metadata. */
    uasset_bulk_record_info bulk;
} uasset_plugin_part_b_groom_chunk;

/** Decoded UGroomCache payload. */
typedef struct uasset_plugin_part_b_groom_cache {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of chunk records. */
    uint32_t chunk_count;
    /** Owned chunk array; release with release(). */
    uasset_plugin_part_b_groom_chunk* chunks;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_groom_cache;

/**
 * Decodes UGroomCache chunks.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned chunk records.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status
uasset_plugin_part_b_groom_cache_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                        uasset_plugin_part_b_groom_cache* out, uasset_error* error);

/**
 * Encodes UGroomCache chunks.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param cache Groom cache fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_groom_cache_encode(
    uint8_t swapped, const uasset_plugin_part_b_groom_cache* cache, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Releases groom cache owned array.
 *
 * @param cache Decoded cache to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_groom_cache_release(uasset_plugin_part_b_groom_cache* cache);

/**
 * Decoded uint32-length-prefixed raw blob range.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_blob_range {
    /** Stored uint32 length. */
    uint32_t size;
    /** Offset of raw bytes relative to input start. */
    uint64_t offset;
} uasset_plugin_part_b_blob_range;

/** Decoded UDestructibleMesh load framing (name, asset, optional collision). */
typedef struct uasset_plugin_part_b_destructible_mesh {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** NameBuffer uint32 blob range. */
    uasset_plugin_part_b_blob_range name_blob;
    /** Destructible asset uint32 blob range (opaque). */
    uasset_plugin_part_b_blob_range asset_blob;
    /** Collision buffer blob range when collision_overlaps is nonzero. */
    uasset_plugin_part_b_blob_range collision_blob;
    /** Nonzero when collision blob was decoded. */
    uint8_t has_collision_blob;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_destructible_mesh;

/**
 * Decodes UDestructibleMesh load framing.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param has_collision_overlaps Nonzero when the collision blob gate applies.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded blob ranges and framing flags.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_destructible_mesh_decode(
    uint8_t swapped, uint8_t has_collision_overlaps, const uint8_t* data, size_t size,
    uasset_plugin_part_b_destructible_mesh* out, uasset_error* error);

/**
 * Encodes canonical UDestructibleMesh save framing (NO_APEX + empty blobs).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param has_collision_overlaps Nonzero to apply the collision blob gate.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_destructible_mesh_encode_save(
    uint8_t swapped, uint8_t has_collision_overlaps, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Decodes UDestructibleFractureSettings uint32 blob framing.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_blob Receives the opaque blob range.
 * @param out_consumed Receives bytes consumed by the framing.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_destructible_fracture_settings_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_blob_range* out_blob,
    size_t* out_consumed, uasset_error* error);

/**
 * Encodes UDestructibleFractureSettings with one raw opaque blob.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param raw Opaque blob bytes; may be NULL when raw_size is zero.
 * @param raw_size Blob byte count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_destructible_fracture_settings_encode(
    uint8_t swapped, const uint8_t* raw, size_t raw_size, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Decoded FRigCompactTransform. */
typedef struct uasset_plugin_part_b_compact_transform {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Compact state 0..11 (12 is gated full FTransform and rejected). */
    uint8_t state;
    /** Nonzero when position is present (state >= 6). */
    uint8_t has_position;
    /** Nonzero when rotation is present. */
    uint8_t has_rotation;
    /** Nonzero when a scale payload is present. */
    uint8_t has_scale;
    /** Nonzero when scale uses single ScaleX representation. */
    uint8_t single_scale_x;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** FVector3f Position. */
    float position[3];
    /** FQuat4f Rotation X, Y, Z, W. */
    float rotation[4];
    /** Scale values (uniform repeated or full vector). */
    float scale[3];
    /** Nonzero when state 12 / legacy full FTransform fields are populated. */
    uint8_t full_transform;
    /** Reserved padding; zero. */
    uint8_t reserved_full[7];
    /** Full FTransform rotation Quat (X, Y, Z, W) with LWC width. */
    double full_rotation[4];
    /** Full FTransform translation Vector (X, Y, Z) with LWC width. */
    double full_translation[3];
    /** Full FTransform Scale3D Vector (X, Y, Z) with LWC width. */
    double full_scale[3];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_compact_transform;

/**
 * Decodes FRigCompactTransform with compact/legacy gates (current double FTransform).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param store_compact_transforms Nonzero when compact transforms are stored.
 * @param legacy_full_transform Nonzero to accept the legacy full FTransform state.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded compact transform fields.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_compact_transform_decode(
    uint8_t swapped, uint8_t store_compact_transforms, uint8_t legacy_full_transform,
    const uint8_t* data, size_t size, uasset_plugin_part_b_compact_transform* out,
    uasset_error* error);

/**
 * Decodes FRigCompactTransform with explicit LWC precision for the full
 * FTransform states (state 12 or legacy no-state mode).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param store_compact_transforms Nonzero when compact transforms are stored.
 * @param legacy_full_transform Nonzero to accept the legacy full FTransform state.
 * @param double_precision Nonzero for 64-bit full FTransform fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded compact transform fields.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_compact_transform_decode_ex(
    uint8_t swapped, uint8_t store_compact_transforms, uint8_t legacy_full_transform,
    uint8_t double_precision, const uint8_t* data, size_t size,
    uasset_plugin_part_b_compact_transform* out, uasset_error* error);

/**
 * Encodes FRigCompactTransform selecting the canonical compact state.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param store_compact_transforms Nonzero when compact transforms are stored.
 * @param transform Transform fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_compact_transform_encode(
    uint8_t swapped, uint8_t store_compact_transforms,
    const uasset_plugin_part_b_compact_transform* transform, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Encodes FRigCompactTransform with explicit LWC precision for full transforms.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param store_compact_transforms Nonzero when compact transforms are stored.
 * @param double_precision Nonzero for 64-bit full FTransform fields.
 * @param transform Transform fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_compact_transform_encode_ex(
    uint8_t swapped, uint8_t store_compact_transforms, uint8_t double_precision,
    const uasset_plugin_part_b_compact_transform* transform, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Decoded FRigControlLimitEnabled. */
typedef struct uasset_plugin_part_b_control_limit_enabled {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** bMinimum bool32. */
    uint8_t minimum;
    /** bMaximum bool32. */
    uint8_t maximum;
    /** Reserved padding; zero. */
    uint8_t reserved[6];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_control_limit_enabled;

/**
 * Decodes FRigControlLimitEnabled (two generic bools).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded minimum/maximum flags.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_limit_enabled_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_control_limit_enabled* out, uasset_error* error);

/**
 * Encodes FRigControlLimitEnabled.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param limit Limit flags to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_limit_enabled_encode(
    uint8_t swapped, const uasset_plugin_part_b_control_limit_enabled* limit, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** Decoded FRigHierarchySerializationSettings (nine fields). */
typedef struct uasset_plugin_part_b_control_rig_hierarchy_settings {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** ControlRigVersionInt int32. */
    int32_t control_rig_version;
    /** Nonzero for bIsSerializingToPackage. */
    uint8_t is_serializing_to_package;
    /** Nonzero for bUseCompressedArchive. */
    uint8_t use_compressed_archive;
    /** Nonzero for bStoreCompactTransforms. */
    uint8_t store_compact_transforms;
    /** Nonzero for bSerializeLocalTransform. */
    uint8_t serialize_local_transform;
    /** Nonzero for bSerializeGlobalTransform. */
    uint8_t serialize_global_transform;
    /** Nonzero for bSerializeInitialTransform. */
    uint8_t serialize_initial_transform;
    /** Nonzero for bSerializeCurrentTransform. */
    uint8_t serialize_current_transform;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** SerializationPhaseInt int32 (0 StaticData, 1 InterElementData). */
    int32_t serialization_phase;
    /** Reserved padding; zero. */
    uint32_t reserved2;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_control_rig_hierarchy_settings;

/**
 * Decodes the nine-field hierarchy serialization settings.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded settings fields.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_hierarchy_settings_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_control_rig_hierarchy_settings* out, uasset_error* error);

/**
 * Encodes the nine-field hierarchy serialization settings.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param settings Settings fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_hierarchy_settings_encode(
    uint8_t swapped, const uasset_plugin_part_b_control_rig_hierarchy_settings* settings,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Decoded FRigBaseMetadata header; typed payload stays opaque. */
typedef struct uasset_plugin_part_b_control_rig_metadata_header {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Metadata FName reference. */
    uasset_name_ref name;
    /** ERigMetadataType int32 enum value. */
    int32_t type;
    /** Offset where the typed metadata payload begins. */
    uint64_t opaque_offset;
    /** Byte count of trailing typed payload. */
    uint64_t opaque_size;
    /** Header bytes consumed. */
    size_t consumed;
} uasset_plugin_part_b_control_rig_metadata_header;

/**
 * Decodes metadata header Name + int32 type, reporting opaque payload bounds.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives header metadata and opaque payload bounds.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_metadata_header_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_control_rig_metadata_header* out, uasset_error* error);

/**
 * Encodes metadata header Name + int32 type only.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param header Header fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_metadata_header_encode(
    uint8_t swapped, const uasset_plugin_part_b_control_rig_metadata_header* header,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Decoded FRigHierarchyElementsInfo (seven element counts + NumComponents). */
typedef struct uasset_plugin_part_b_hierarchy_elements_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Counts in order Bone, Reference, Socket, Null, Control, Curve, Connector. */
    uint32_t counts[7];
    /** Instanced component count. */
    uint32_t num_components;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_hierarchy_elements_info;

/**
 * Decodes the eight-uint32 FRigHierarchyElementsInfo record.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded element counts.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_hierarchy_elements_info_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_hierarchy_elements_info* out, uasset_error* error);

/**
 * Encodes the eight-uint32 FRigHierarchyElementsInfo record.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param info Element counts to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_hierarchy_elements_info_encode(
    uint8_t swapped, const uasset_plugin_part_b_hierarchy_elements_info* info, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** Decoded FRigPreferredEulerAngles (LWC-gated FVector width). */
typedef struct uasset_plugin_part_b_preferred_euler_angles {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** EEulerRotationOrder enum name reference. */
    uasset_name_ref rotation_order;
    /** Current vector (X, Y, Z). */
    double current[3];
    /** Initial vector (X, Y, Z). */
    double initial[3];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_preferred_euler_angles;

/**
 * Decodes FRigPreferredEulerAngles with explicit FVector precision.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param double_precision Nonzero for 64-bit FVector components.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded euler angles and rotation order.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_preferred_euler_angles_decode(
    uint8_t swapped, uint8_t double_precision, const uint8_t* data, size_t size,
    uasset_plugin_part_b_preferred_euler_angles* out, uasset_error* error);

/**
 * Encodes FRigPreferredEulerAngles with explicit FVector precision.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param double_precision Nonzero for 64-bit FVector components.
 * @param angles Euler angle fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_preferred_euler_angles_encode(
    uint8_t swapped, uint8_t double_precision,
    const uasset_plugin_part_b_preferred_euler_angles* angles, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Documented ERigMetadataType ordinal (scalar variants even, array variants odd). */
typedef enum uasset_plugin_part_b_rig_metadata_type {
    UASSET_PLUGIN_PART_B_RIG_METADATA_BOOL = 0,
    UASSET_PLUGIN_PART_B_RIG_METADATA_BOOL_ARRAY = 1,
    UASSET_PLUGIN_PART_B_RIG_METADATA_FLOAT = 2,
    UASSET_PLUGIN_PART_B_RIG_METADATA_FLOAT_ARRAY = 3,
    UASSET_PLUGIN_PART_B_RIG_METADATA_INT32 = 4,
    UASSET_PLUGIN_PART_B_RIG_METADATA_INT32_ARRAY = 5,
    UASSET_PLUGIN_PART_B_RIG_METADATA_NAME = 6,
    UASSET_PLUGIN_PART_B_RIG_METADATA_NAME_ARRAY = 7,
    UASSET_PLUGIN_PART_B_RIG_METADATA_VECTOR = 8,
    UASSET_PLUGIN_PART_B_RIG_METADATA_VECTOR_ARRAY = 9,
    UASSET_PLUGIN_PART_B_RIG_METADATA_ROTATOR = 10,
    UASSET_PLUGIN_PART_B_RIG_METADATA_ROTATOR_ARRAY = 11,
    UASSET_PLUGIN_PART_B_RIG_METADATA_QUAT = 12,
    UASSET_PLUGIN_PART_B_RIG_METADATA_QUAT_ARRAY = 13,
    UASSET_PLUGIN_PART_B_RIG_METADATA_TRANSFORM = 14,
    UASSET_PLUGIN_PART_B_RIG_METADATA_TRANSFORM_ARRAY = 15,
    UASSET_PLUGIN_PART_B_RIG_METADATA_LINEAR_COLOR = 16,
    UASSET_PLUGIN_PART_B_RIG_METADATA_LINEAR_COLOR_ARRAY = 17,
    UASSET_PLUGIN_PART_B_RIG_METADATA_ELEMENT_KEY = 18,
    UASSET_PLUGIN_PART_B_RIG_METADATA_ELEMENT_KEY_ARRAY = 19
} uasset_plugin_part_b_rig_metadata_type;

/** One decoded scalar metadata value (typed by the ERigMetadataType ordinal). */
typedef struct uasset_plugin_part_b_rig_metadata_value {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Bool scalar value (generic bool32). */
    uint8_t boolean;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
    /** Float scalar value. */
    float float32_value;
    /** Int32 scalar value. */
    int32_t int32_value;
    /** FName scalar reference. */
    uasset_name_ref name;
    /** Vector components (X, Y, Z). */
    double vector[3];
    /** Rotator components (Pitch, Yaw, Roll). */
    double rotator[3];
    /** Quat components (X, Y, Z, W). */
    double quat[4];
    /** FTransform archive fields: Quat(4), Translation(3), Scale3D(3). */
    double transform[10];
    /** FLinearColor components (R, G, B, A). */
    float linear_color[4];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_rig_metadata_value;

/**
 * Decodes one scalar FRigBaseMetadata typed payload (excludes ElementKey).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param metadata_type Even uasset_plugin_part_b_rig_metadata_type ordinal.
 * @param double_precision Nonzero for 64-bit vector/transform components.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded scalar metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_metadata_scalar_decode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision, const uint8_t* data,
    size_t size, uasset_plugin_part_b_rig_metadata_value* out, uasset_error* error);

/**
 * Encodes one scalar FRigBaseMetadata typed payload (excludes ElementKey).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param metadata_type Even uasset_plugin_part_b_rig_metadata_type ordinal.
 * @param double_precision Nonzero for 64-bit vector/transform components.
 * @param value Scalar metadata value to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_metadata_scalar_encode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision,
    const uasset_plugin_part_b_rig_metadata_value* value, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Decoded array of scalar metadata values (owned). */
typedef struct uasset_plugin_part_b_rig_metadata_array {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of scalar elements. */
    uint32_t count;
    /** Owned scalar element array; release with release(). */
    uasset_plugin_part_b_rig_metadata_value* elements;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_rig_metadata_array;

/**
 * Decodes one array FRigBaseMetadata typed payload (int32 count + elements).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param metadata_type Odd uasset_plugin_part_b_rig_metadata_type ordinal.
 * @param double_precision Nonzero for 64-bit vector/transform components.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned scalar elements.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_metadata_array_decode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision, const uint8_t* data,
    size_t size, uasset_plugin_part_b_rig_metadata_array* out, uasset_error* error);

/**
 * Encodes one array FRigBaseMetadata typed payload.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param metadata_type Odd uasset_plugin_part_b_rig_metadata_type ordinal.
 * @param double_precision Nonzero for 64-bit vector/transform components.
 * @param value Array metadata value to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_control_rig_metadata_array_encode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision,
    const uasset_plugin_part_b_rig_metadata_array* value, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Releases metadata array owned storage.
 *
 * @param value Decoded array to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_control_rig_metadata_array_release(
    uasset_plugin_part_b_rig_metadata_array* value);

/** Decoded FFieldPath (TArray<FName> path + optional owner package index). */
typedef struct uasset_plugin_part_b_field_path {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of path segments. */
    uint32_t segment_count;
    /** Owned FName segment array; release with script_properties_release(). */
    uasset_name_ref* segments;
    /** Owner package index when owner gate is set. */
    int32_t owner_index;
    /** Nonzero when owner field was decoded. */
    uint8_t has_owner;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_field_path;

/**
 * Decodes one FFieldPath with the optional owner gate.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param has_owner_gate Nonzero when the owner package index field is present.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned path segments and owner metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_field_path_decode(
    uint8_t swapped, uint8_t has_owner_gate, const uint8_t* data, size_t size,
    uasset_plugin_part_b_field_path* out, uasset_error* error);

/**
 * Releases FFieldPath owned segments.
 *
 * @param field Decoded field path to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_field_path_release(uasset_plugin_part_b_field_path* field);

/** Decoded UScriptBlueprintGeneratedClass ScriptProperties array (owned). */
typedef struct uasset_plugin_part_b_script_properties {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of FFieldPath entries. */
    uint32_t count;
    /** Owned field-path array; release with release(). */
    uasset_plugin_part_b_field_path* entries;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_script_properties;

/**
 * Decodes TArray<TFieldPath<FProperty>> for ScriptProperties.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param has_owner_gate Nonzero when owner package index fields are present.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned field-path entries.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_script_properties_decode(
    uint8_t swapped, uint8_t has_owner_gate, const uint8_t* data, size_t size,
    uasset_plugin_part_b_script_properties* out, uasset_error* error);

/**
 * Encodes TArray<TFieldPath<FProperty>> for ScriptProperties.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param has_owner_gate Nonzero when owner package index fields are present.
 * @param properties Field-path entries to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_script_properties_encode(
    uint8_t swapped, uint8_t has_owner_gate,
    const uasset_plugin_part_b_script_properties* properties, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Releases ScriptProperties owned arrays.
 *
 * @param properties Decoded properties to release; NULL is ignored.
 */
UASSET_API void
uasset_plugin_part_b_script_properties_release(uasset_plugin_part_b_script_properties* properties);

/** Decoded FMutableStreamableBlock (16-byte packed record). */
typedef struct uasset_plugin_part_b_mutable_block {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** FileId uint32. */
    uint32_t file_id;
    /** Flags uint16. */
    uint16_t flags;
    /** Alignment padding uint16. */
    uint16_t reserved_padding;
    /** Offset uint64. */
    uint64_t offset;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_mutable_block;

/**
 * Decodes one 16-byte FMutableStreamableBlock record.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives the decoded block record.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_mutable_streamable_block_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_mutable_block* out,
    uasset_error* error);

/**
 * Encodes one 16-byte FMutableStreamableBlock record.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param block Block fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_mutable_streamable_block_encode(
    uint8_t swapped, const uasset_plugin_part_b_mutable_block* block, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * One key + block entry of ModelStreamables.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_mutable_streamable_entry {
    /** TMap key uint32. */
    uint32_t key;
    /** Block payload. */
    uasset_plugin_part_b_mutable_block block;
} uasset_plugin_part_b_mutable_streamable_entry;

/** Decoded FModelStreamableBulkData framing (owned arrays). */
typedef struct uasset_plugin_part_b_mutable_bulk_data {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of ModelStreamables entries. */
    uint32_t streamable_count;
    /** Number of cooked bulk records. */
    uint32_t bulk_data_count;
    /** Owned streamable entries. */
    uasset_plugin_part_b_mutable_streamable_entry* streamables;
    /** Owned bulk record metadata. */
    uasset_bulk_record_info* bulk_datas;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_mutable_bulk_data;

/**
 * Decodes FModelStreamableBulkData framing with the caller's cooked gate.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param cooked Nonzero when the cooked bulk-record layout applies.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned streamable entries and bulk records.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_mutable_bulk_data_decode(
    uint8_t swapped, uint8_t cooked, const uint8_t* data, size_t size,
    uasset_plugin_part_b_mutable_bulk_data* out, uasset_error* error);

/**
 * Encodes FModelStreamableBulkData framing from supplied arrays.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param cooked Nonzero when the cooked bulk-record layout applies.
 * @param data Streamable entries and bulk records to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_mutable_bulk_data_encode(
    uint8_t swapped, uint8_t cooked, const uasset_plugin_part_b_mutable_bulk_data* data,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Releases FModelStreamableBulkData owned arrays.
 *
 * @param data Decoded data to release; NULL is ignored.
 */
UASSET_API void
uasset_plugin_part_b_mutable_bulk_data_release(uasset_plugin_part_b_mutable_bulk_data* data);

/** Decoded current direct FSoftObjectPath (FTopLevelAssetPath + subpath). */
typedef struct uasset_plugin_part_b_soft_object_path {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** PackageName FName. */
    uasset_name_ref package_name;
    /** AssetName FName. */
    uasset_name_ref asset_name;
    /** Owned UTF-8 SubPathString; release with release(). */
    uasset_string sub_path;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_soft_object_path;

/**
 * Decodes direct current FSoftObjectPath (no historical table gates).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded package/asset names and owned subpath string.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_direct_soft_object_path_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_soft_object_path* out,
    uasset_error* error);

/**
 * Encodes direct current FSoftObjectPath.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param path Soft object path fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_direct_soft_object_path_encode(
    uint8_t swapped, const uasset_plugin_part_b_soft_object_path* path, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Releases FSoftObjectPath subpath string.
 *
 * @param path Decoded path to release; NULL is ignored.
 */
UASSET_API void
uasset_plugin_part_b_soft_object_path_release(uasset_plugin_part_b_soft_object_path* path);

/**
 * Decodes FTG_Material's FSoftObjectPath AssetPath.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded package/asset names and owned subpath string.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_ftg_material_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_soft_object_path* out,
    uasset_error* error);

/**
 * Encodes FTG_Material's FSoftObjectPath AssetPath.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param path Soft object path fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_ftg_material_encode(
    uint8_t swapped, const uasset_plugin_part_b_soft_object_path* path, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Decoded sparse int32 map framing.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_sparse_int_map {
    /** MaxKey int32. */
    int32_t max_key;
    /** MaxValue int32. */
    int32_t max_value;
    /** DeltaKeyValue int32. */
    int32_t delta_key_value;
    /** Number of DataValues entries. */
    uint32_t value_count;
    /** Owned DataValues int32 array. */
    int32_t* values;
} uasset_plugin_part_b_sparse_int_map;

/**
 * 14-byte FPoseMetadata wire record.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_pose_metadata {
    /** ValueOffset uint32. */
    uint32_t value_offset;
    /** AssetIndex uint32. */
    uint32_t asset_index;
    /** bInBlockTransition bool32. */
    uint8_t in_block_transition;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Raw FFloat16 CostAddend bits. */
    uint16_t cost_addend;
} uasset_plugin_part_b_pose_metadata;

/**
 * 44-byte FSearchIndexAsset wire record.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_search_index_asset {
    /** SourceAssetIdx int32. */
    int32_t source_asset_idx;
    /** bMirrored bool32. */
    uint8_t mirrored;
    /** bLooping bool32. */
    uint8_t looping;
    /** bDisableReselection bool32. */
    uint8_t disable_reselection;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** PermutationIdx int32. */
    int32_t permutation_idx;
    /** BlendParameterX float. */
    float blend_parameter_x;
    /** BlendParameterY float. */
    float blend_parameter_y;
    /** FirstPoseIdx int32. */
    int32_t first_pose_idx;
    /** FirstSampleIdx int32. */
    int32_t first_sample_idx;
    /** LastSampleIdx int32. */
    int32_t last_sample_idx;
    /** ToRealTimeFactor float. */
    float to_real_time_factor;
} uasset_plugin_part_b_search_index_asset;

/**
 * One FSearchIndex EventData entry.
 *
 * Fixed layout; not extensible by trailing fields.
 */
typedef struct uasset_plugin_part_b_search_index_event {
    /** FGameplayTag FName. */
    uasset_name_ref tag;
    /** Number of pose indices. */
    uint32_t pose_count;
    /** Owned int32 pose-index array. */
    int32_t* pose_indices;
} uasset_plugin_part_b_search_index_event;

/** Decoded FSearchIndex base framing (extension/KDTree remain opaque trailing bytes). */
typedef struct uasset_plugin_part_b_pose_search_index_base {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Values float count. */
    uint32_t values_count;
    /** Owned Values float array. */
    float* values;
    /** ValuesVectorToPoseIndexes sparse map (owns values array). */
    uasset_plugin_part_b_sparse_int_map values_to_pose_indexes;
    /** PoseMetadata count. */
    uint32_t pose_metadata_count;
    /** Owned PoseMetadata array. */
    uasset_plugin_part_b_pose_metadata* pose_metadata;
    /** bAnyBlockTransition bool32. */
    uint8_t any_block_transition;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
    /** Assets count. */
    uint32_t asset_count;
    /** Owned FSearchIndexAsset array. */
    uasset_plugin_part_b_search_index_asset* assets;
    /** EventData count. */
    uint32_t event_count;
    /** Owned EventData array (each owns pose_indices). */
    uasset_plugin_part_b_search_index_event* events;
    /** MinCostAddend float. */
    float min_cost_addend;
    /** Nonzero when editor-only Stats were decoded. */
    uint8_t has_editor_stats;
    /** Reserved padding; zero. */
    uint8_t reserved_stats[3];
    /** Editor-only Stats four floats. */
    float editor_stats[4];
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_pose_search_index_base;

/**
 * Decodes FSearchIndex base framing with optional editor-only Stats.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param include_editor_stats Nonzero when the editor-only Stats tail is present.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives owned arrays and framing metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_pose_search_index_base_decode(
    uint8_t swapped, uint8_t include_editor_stats, const uint8_t* data, size_t size,
    uasset_plugin_part_b_pose_search_index_base* out, uasset_error* error);

/**
 * Encodes FSearchIndex base framing from supplied arrays.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param index Search index fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_pose_search_index_base_encode(
    uint8_t swapped, const uasset_plugin_part_b_pose_search_index_base* index, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Releases FSearchIndex base owned arrays.
 *
 * @param index Decoded index to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_pose_search_index_base_release(
    uasset_plugin_part_b_pose_search_index_base* index);

/** Decoded UAnimationCompressionLibraryDatabase framing (ACL clip bytes external). */
typedef struct uasset_plugin_part_b_acl_database_framing {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored bCooked bool32. */
    uint8_t cooked;
    /** Nonzero when cooked bulk metadata was decoded. */
    uint8_t has_bulk_record;
    /** Reserved padding; zero. */
    uint8_t reserved[6];
    /** Cooked bulk metadata (forced non-inline). */
    uasset_bulk_record_info bulk;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_acl_database_framing;

/**
 * Decodes ACL database bool + optional cooked bulk metadata.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded cooked/bulk framing fields.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_acl_database_framing_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_acl_database_framing* out, uasset_error* error);

/**
 * Encodes ACL database bool + optional cooked bulk metadata.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param framing ACL database framing fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_acl_database_framing_encode(
    uint8_t swapped, const uasset_plugin_part_b_acl_database_framing* framing, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** Decoded UUsdAssetCache2 version prefix. */
typedef struct uasset_plugin_part_b_usd_cache_version {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored cache version (must be <= 1). */
    int32_t version;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_usd_cache_version;

/**
 * Decodes the int32 USD cache version prefix.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives the decoded version prefix.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_plugin_part_b_usd_cache_version_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_usd_cache_version* out,
    uasset_error* error);

/**
 * Encodes the current USD cache version prefix (1).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_usd_cache_version_encode(uint8_t swapped,
                                                                       uint8_t** out_data,
                                                                       size_t* out_size,
                                                                       uasset_error* error);

/** Decoded UComputeGraph kernel-resource count framing. */
typedef struct uasset_plugin_part_b_compute_graph_header {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** int32 kernel-resource count (resources themselves are opaque). */
    int32_t kernel_resource_count;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_compute_graph_header;

/**
 * Decodes int32 UComputeGraph kernel-resource count.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives the decoded kernel-resource count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_compute_graph_header_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_compute_graph_header* out, uasset_error* error);

/**
 * Encodes int32 UComputeGraph kernel-resource count.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param header Header fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_compute_graph_header_encode(
    uint8_t swapped, const uasset_plugin_part_b_compute_graph_header* header, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** Decoded UOptimusDeformer legacy kernel payload. */
typedef struct uasset_plugin_part_b_deformer_legacy_kernels {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Number of legacy kernels. */
    uint32_t num_kernels;
    /** Owned per-kernel NumResources array (all zero). */
    int32_t* resources_per_kernel;
    /** Bytes consumed from input. */
    size_t consumed;
} uasset_plugin_part_b_deformer_legacy_kernels;

/**
 * Decodes legacy UOptimusDeformer NumKernels + NumResources (all must be zero).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded kernel framing.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_plugin_part_b_deformer_legacy_kernels_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_deformer_legacy_kernels* out, uasset_error* error);

/**
 * Encodes legacy UOptimusDeformer NumKernels + NumResources (all must be zero).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param kernels Legacy kernel fields to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_plugin_part_b_deformer_legacy_kernels_encode(
    uint8_t swapped, const uasset_plugin_part_b_deformer_legacy_kernels* kernels,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Releases legacy deformer kernel owned array.
 *
 * @param kernels Decoded kernels to release; NULL is ignored.
 */
UASSET_API void uasset_plugin_part_b_deformer_legacy_kernels_release(
    uasset_plugin_part_b_deformer_legacy_kernels* kernels);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_PLUGIN_ASSET_PART_B_H */
