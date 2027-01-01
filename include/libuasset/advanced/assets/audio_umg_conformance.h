// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_AUDIO_UMG_CONFORMANCE_H
#define LIBUASSET_ADVANCED_ASSETS_AUDIO_UMG_CONFORMANCE_H

#include <libuasset/advanced/package/bulk_data.h>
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

/** Classified USoundWave Flags word (bits 0..4 documented; higher bits preserved). */
typedef struct uasset_audio_flags_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored Flags word. */
    uint32_t flags;
    /** Flag bits outside the documented low five bits. */
    uint32_t unknown_flags;
    /** Nonzero when bit 0 CookedFlag is set. */
    uint8_t is_cooked;
    /** Nonzero when bit 1 HasOwnerLoadingBehaviorFlag is set. */
    uint8_t has_owner_loading_behavior;
    /** Raw three-bit LoadingBehavior value from bits 2..4. */
    uint8_t loading_behavior;
    /** Nonzero when unknown high flag bits are present. */
    uint8_t has_unknown_flags;
} uasset_audio_flags_info;

/**
 * Classifies one USoundWave Flags word without allocating.
 *
 * @param flags Stored Flags word.
 * @param out Output classification.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_classify_audio_flags(uint32_t flags,
                                                                 uasset_audio_flags_info* out,
                                                                 uasset_error* error);

/** Fixed fields of one FSoundWaveCuePoint. */
typedef struct uasset_audio_cue_point_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** CuePointID field. */
    int32_t cue_point_id;
    /** FramePosition field. */
    int64_t frame_position;
    /** FrameLength field. */
    int64_t frame_length;
    /** Nonzero when bIsLoopRegion is set. */
    uint8_t is_loop_region;
    /** Reserved padding; zero. */
    uint8_t reserved[7];
} uasset_audio_cue_point_info;

/** Opaque decoded FSoundWaveCuePoint array. */
typedef struct uasset_audio_cue_points uasset_audio_cue_points;

/**
 * Decodes a count-framed FSoundWaveCuePoint array.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives a newly allocated handle.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_conformance_decode_cue_points(uint8_t swapped, const uint8_t* data,
                                                              size_t size,
                                                              uasset_audio_cue_points** out,
                                                              uasset_error* error);

/**
 * Copies the decoded cue-point count.
 *
 * @param points Decoded cue-point handle.
 * @param out_count Receives the cue-point count.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_cue_points_count(const uasset_audio_cue_points* points,
                                                             uint32_t* out_count,
                                                             uasset_error* error);

/**
 * Copies one decoded cue point and optionally its label string.
 *
 * When out_label is non-NULL the library allocates the UTF-8 label; release
 * it with uasset_string_release. Outputs are unchanged on failure.
 *
 * @param points Decoded cue-point handle.
 * @param index Zero-based cue-point index.
 * @param out_info Receives copied cue-point metadata.
 * @param out_label Optional receives the allocated UTF-8 label.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/allocation error.
 */
UASSET_API uasset_status uasset_conformance_cue_points_get(const uasset_audio_cue_points* points,
                                                           uint32_t index,
                                                           uasset_audio_cue_point_info* out_info,
                                                           uasset_string* out_label,
                                                           uasset_error* error);

/**
 * Releases a decoded cue-point handle.
 *
 * @param points Handle to release; NULL is accepted.
 */
UASSET_API void uasset_conformance_cue_points_release(uasset_audio_cue_points* points);

/** Description of one FSoundWaveCuePoint to encode. */
typedef struct uasset_audio_cue_point_desc {
    /** Size of this structure in bytes; zero or at least sizeof. */
    uint32_t struct_size;
    /** CuePointID field. */
    int32_t cue_point_id;
    /** FramePosition field. */
    int64_t frame_position;
    /** FrameLength field. */
    int64_t frame_length;
    /** Nonzero when bIsLoopRegion is set. */
    uint8_t is_loop_region;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** UTF-8 label bytes; may be NULL when label_size is zero. */
    const char* label;
    /** Label byte count excluding any terminator. */
    size_t label_size;
} uasset_audio_cue_point_desc;

/**
 * Encodes a count-framed FSoundWaveCuePoint array.
 *
 * On success out_data owns bytes released with uasset_buffer_release; outputs
 * remain unchanged on failure.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param points Cue-point descriptors; may be NULL when point_count is zero.
 * @param point_count Descriptor count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_conformance_encode_cue_points(
    uint8_t swapped, const uasset_audio_cue_point_desc* points, size_t point_count,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Decoded FStreamedAudioChunk metadata; inline payload bytes stay in the input. */
typedef struct uasset_streamed_audio_chunk_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored packed flags. */
    uint32_t packed_flags;
    /** Flag bits outside kCooked|kHasSeekOffset|kInlined. */
    uint32_t unknown_flags;
    /** Decoded bulk-data metadata record. */
    uasset_bulk_record_info bulk;
    /** Offset of adjacent inline payload bytes from input start. */
    uint64_t inline_payload_offset;
    /** Size of adjacent inline payload bytes. */
    uint64_t inline_payload_size;
    /** DataSize field. */
    int32_t data_size;
    /** AudioDataSize field. */
    int32_t audio_data_size;
    /** SeekOffsetInAudioFrames when has_seek_offset is nonzero. */
    int32_t seek_offset_in_audio_frames;
    /** Nonzero when an adjacent inline bulk payload is present. */
    uint8_t has_inline_payload;
    /** Nonzero when the packed seek-offset flag is set. */
    uint8_t has_seek_offset;
    /** Nonzero when DerivedDataKey was decoded (uncooked chunks). */
    uint8_t has_derived_data_key;
    /** Nonzero when packed CookedFlag bit is set. */
    uint8_t cooked;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
    /** Total bytes consumed by the chunk record. */
    uint64_t encoded_size;
} uasset_streamed_audio_chunk_info;

/**
 * Decodes one FStreamedAudioChunk record.
 *
 * Inline bulk payload bytes are reported by offset/size and left unparsed.
 * DerivedDataKey is returned through out_derived_key when non-NULL and present.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded chunk metadata.
 * @param out_derived_key Optional receives the allocated DerivedDataKey string.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_conformance_decode_streamed_audio_chunk(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_streamed_audio_chunk_info* out,
    uasset_string* out_derived_key, uasset_error* error);

/** Description of one FStreamedAudioChunk to encode. */
typedef struct uasset_streamed_audio_chunk_desc {
    /** Size of this structure in bytes; zero or at least sizeof. */
    uint32_t struct_size;
    /** Stored packed flags. */
    uint32_t packed_flags;
    /** Bulk-data metadata record. */
    const uasset_bulk_record_info* bulk;
    /** Inline payload bytes required when the bulk record is inline. */
    const uint8_t* inline_payload;
    /** Inline payload byte count. */
    size_t inline_payload_size;
    /** DataSize field. */
    int32_t data_size;
    /** AudioDataSize field. */
    int32_t audio_data_size;
    /** Nonzero when a seek offset follows. */
    uint8_t has_seek_offset;
    /** Nonzero when DerivedDataKey is present (required when uncooked). */
    uint8_t has_derived_data_key;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** SeekOffsetInAudioFrames field. */
    int32_t seek_offset_in_audio_frames;
    /** UTF-8 DerivedDataKey bytes; may be NULL when size is zero. */
    const char* derived_data_key;
    /** DerivedDataKey byte count. */
    size_t derived_data_key_size;
} uasset_streamed_audio_chunk_desc;

/**
 * Encodes one FStreamedAudioChunk record. Release out_data with uasset_buffer_release.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param desc Chunk descriptor to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_conformance_encode_streamed_audio_chunk(
    uint8_t swapped, const uasset_streamed_audio_chunk_desc* desc, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** EChunkSeekTableMode values. */
typedef enum uasset_chunk_seek_table_mode {
    UASSET_CHUNK_SEEK_CONSTANT = 0,
    UASSET_CHUNK_SEEK_VARIABLE = 1
} uasset_chunk_seek_table_mode;

/** Fixed metadata for a decoded FStreamedAudioChunkSeekTable. */
typedef struct uasset_chunk_seek_table_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_chunk_seek_table_mode value. */
    uint32_t mode;
    /** Constant-mode AudioFramesPerEntry. */
    uint16_t audio_frames_per_entry;
    /** Reserved padding; zero. */
    uint16_t reserved0;
    /** Constant-mode StartTimeOffset. */
    uint32_t start_time_offset;
    /** Variable-mode FirstTimeItem. */
    uint32_t first_time_item;
    /** Constant-mode decoded cumulative value count. */
    uint32_t constant_value_count;
    /** Variable-mode decoded cumulative offset count. */
    uint32_t offset_value_count;
    /** Variable-mode decoded cumulative time count. */
    uint32_t time_value_count;
    /** Nonzero for an empty zero-byte table. */
    uint8_t empty;
    /** Reserved padding; zero. */
    uint8_t reserved1[3];
    /** Total bytes consumed by the table. */
    uint64_t encoded_size;
} uasset_chunk_seek_table_info;

/** Opaque decoded FStreamedAudioChunkSeekTable. */
typedef struct uasset_chunk_seek_table uasset_chunk_seek_table;

/**
 * Decodes one FStreamedAudioChunkSeekTable (zero bytes means empty).
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives the newly owned seek-table handle.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_conformance_decode_chunk_seek_table(uint8_t swapped,
                                                                    const uint8_t* data,
                                                                    size_t size,
                                                                    uasset_chunk_seek_table** out,
                                                                    uasset_error* error);

/**
 * Copies fixed seek-table metadata.
 *
 * @param table Decoded seek-table handle.
 * @param out Receives fixed metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_chunk_seek_table_get_info(
    const uasset_chunk_seek_table* table, uasset_chunk_seek_table_info* out, uasset_error* error);

/**
 * Copies one constant-mode cumulative value.
 *
 * @param table Decoded seek-table handle.
 * @param index Zero-based value index.
 * @param out_value Receives the cumulative value.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_chunk_seek_table_get_constant(
    const uasset_chunk_seek_table* table, uint32_t index, uint16_t* out_value, uasset_error* error);

/**
 * Copies one variable-mode cumulative offset value.
 *
 * @param table Decoded seek-table handle.
 * @param index Zero-based offset index.
 * @param out_value Receives the cumulative offset value.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_chunk_seek_table_get_offset(
    const uasset_chunk_seek_table* table, uint32_t index, uint16_t* out_value, uasset_error* error);

/**
 * Copies one variable-mode cumulative time value.
 *
 * @param table Decoded seek-table handle.
 * @param index Zero-based time index.
 * @param out_value Receives the cumulative time value.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_chunk_seek_table_get_time(
    const uasset_chunk_seek_table* table, uint32_t index, uint16_t* out_value, uasset_error* error);

/**
 * Releases a decoded seek-table handle.
 *
 * @param table Handle to release; NULL is accepted.
 */
UASSET_API void uasset_conformance_chunk_seek_table_release(uasset_chunk_seek_table* table);

/** Description of one FStreamedAudioChunkSeekTable to encode. */
typedef struct uasset_chunk_seek_table_desc {
    /** Size of this structure in bytes; zero or at least sizeof. */
    uint32_t struct_size;
    /** Nonzero for an empty zero-byte table. */
    uint8_t empty;
    /** uasset_chunk_seek_table_mode value. */
    uint8_t mode;
    /** Constant-mode AudioFramesPerEntry. */
    uint16_t audio_frames_per_entry;
    /** Constant-mode StartTimeOffset. */
    uint32_t start_time_offset;
    /** Variable-mode FirstTimeItem. */
    uint32_t first_time_item;
    /** Constant-mode cumulative values. */
    const uint16_t* constant_values;
    /** Constant-mode value count. */
    uint32_t constant_value_count;
    /** Variable-mode cumulative offset values. */
    const uint16_t* offset_values;
    /** Variable-mode offset count. */
    uint32_t offset_value_count;
    /** Variable-mode cumulative time values. */
    const uint16_t* time_values;
    /** Variable-mode time count. */
    uint32_t time_value_count;
} uasset_chunk_seek_table_desc;

/**
 * Encodes one FStreamedAudioChunkSeekTable. Release out_data with uasset_buffer_release.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param desc Seek-table descriptor to encode.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_conformance_encode_chunk_seek_table(
    uint8_t swapped, const uasset_chunk_seek_table_desc* desc, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/** Version inputs for 21.2 legacy native gate derivation (-1 marks absent custom version). */
typedef struct uasset_conformance_version_inputs {
    /** Size of this structure in bytes; zero or at least sizeof. */
    uint32_t struct_size;
    /** UE4 object version. */
    int32_t ue4_version;
    /** UE5 object version. */
    int32_t ue5_version;
    /** FrameworkObjectVersion, or -1 when absent. */
    int32_t framework_version;
    /** FortniteMainBranchObjectVersion, or -1 when absent. */
    int32_t fortnite_main_version;
    /** FortniteSeasonBranchObjectVersion, or -1 when absent. */
    int32_t fortnite_season_version;
    /** FortniteReleaseBranchCustomObjectVersion, or -1 when absent. */
    int32_t fortnite_release_version;
    /** UE5MainStreamObjectVersion, or -1 when absent. */
    int32_t ue5_main_stream_version;
    /** UE5SpecialProjectStreamObjectVersion, or -1 when absent. */
    int32_t ue5_special_project_version;
    /** UE5ReleaseStreamObjectVersion, or -1 when absent. */
    int32_t ue5_release_version;
    /** EditorObjectVersion, or -1 when absent. */
    int32_t editor_version;
    /** RenderingObjectVersion, or -1 when absent. */
    int32_t rendering_version;
} uasset_conformance_version_inputs;

/** Derived native legacy branch gates for 21.2 §4–§7. */
typedef struct uasset_conformance_gates {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** UE4 >= SOUND_COMPRESSION_TYPE_ADDED and Framework < RemoveSoundWaveCompressionName. */
    uint8_t sound_wave_legacy_compression_name;
    /** UE5Main >= SoundWaveVirtualizationUpdate (66). */
    uint8_t sound_wave_editor_bulk_data;
    /** FortniteMain < WidgetInheritedNamedSlots (70). */
    uint8_t widget_bgc_legacy_named_slots;
    /** FortniteSeason < EnhancedInputMappingContextProfileMappingsUpdate (14). */
    uint8_t input_mapping_context_legacy_mappings;
    /** FortniteMain >= AddDevNotesToFText (260). */
    uint8_t string_table_read_dev_notes;
    /** UE4 >= VER_UE4_COOKED_ASSETS_IN_EDITOR_SUPPORT (485). */
    uint8_t sound_node_cooked_assets_in_editor;
    /** UE5SpecialProject >= SerializeActorLabelInCookedBuilds (4). */
    uint8_t actor_serialize_label_in_cooked_builds;
    /** UE5Release >= ActorGridPlacementDeprecateDefaultValueFixup (19). */
    uint8_t actor_grid_placement_fixup;
    /** FortniteRelease >= ActorComponentUCSModifiedPropertiesSparseStorage (4). */
    uint8_t actor_component_ucs_sparse_storage;
    /** Editor >= UPropertryForMeshSectionSerialize (15). */
    uint8_t editor_static_mesh_section_info_modern;
    /** Rendering >= VolumetricLightmaps (48). */
    uint8_t rendering_volumetric_lightmaps;
    /** Rendering >= SkyAtmosphereStaticLightingVersioning (77). */
    uint8_t rendering_sky_atmosphere_static_lighting_versioning;
    /** Reserved padding; zero. */
    uint8_t reserved;
} uasset_conformance_gates;

/**
 * Derives the documented 21.2 legacy native gates from explicit version values.
 *
 * Custom version fields below zero are treated as absent.
 *
 * @param inputs Caller-supplied version values.
 * @param out Receives derived gate booleans.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status
uasset_conformance_derive_gates(const uasset_conformance_version_inputs* inputs,
                                uasset_conformance_gates* out, uasset_error* error);

/** Fixed metadata for a decoded UNNEModelData record. */
typedef struct uasset_nne_model_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Decoded custom version V0..V5. */
    int32_t version;
    /** Nonzero when the cooked flag was supplied. */
    uint8_t cooked;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** TargetRuntimes string count. */
    uint32_t target_runtime_count;
    /** FileType UTF-8 byte count. */
    uint64_t file_type_size;
    /** FileData byte count. */
    uint64_t file_data_size;
    /** AdditionalFileData map entry count. */
    uint32_t additional_file_data_count;
    /** RuntimeSettings map entry count. */
    uint32_t runtime_settings_count;
    /** ModelData item count. */
    uint32_t model_data_count;
    /** Nonzero when a V1 non-cooked UAssetImportData reference was present. */
    uint8_t has_import_data_ref;
    /** Reserved padding; zero. */
    uint8_t reserved2[3];
    /** UAssetImportData package index when has_import_data_ref is nonzero. */
    int32_t import_data_ref;
    /** FileId GUID words A..D. */
    uint32_t file_id_words[4];
    /** Total bytes consumed. */
    uint64_t encoded_size;
} uasset_nne_model_data_info;

/** Opaque decoded UNNEModelData record. */
typedef struct uasset_nne_model_data uasset_nne_model_data;

/**
 * Decodes UNNEModelData V0..V5; unknown versions return UASSET_ERROR_UNSUPPORTED_VERSION.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param version Custom version V0..V5 to decode.
 * @param cooked Nonzero when decoding the cooked layout.
 * @param from_cooked_package Nonzero when the source package is cooked.
 * @param out Receives the newly owned model-data handle.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported-version/allocation error.
 */
UASSET_API uasset_status uasset_conformance_decode_nne_model_data(
    uint8_t swapped, const uint8_t* data, size_t size, int32_t version, uint8_t cooked,
    uint8_t from_cooked_package, uasset_nne_model_data** out, uasset_error* error);

/**
 * Copies decoded UNNEModelData metadata.
 *
 * @param model Decoded model-data handle.
 * @param out Receives copied metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_conformance_nne_model_data_get_info(
    const uasset_nne_model_data* model, uasset_nne_model_data_info* out, uasset_error* error);

/**
 * Releases a decoded UNNEModelData handle.
 *
 * @param model Handle to release; NULL is accepted.
 */
UASSET_API void uasset_conformance_nne_model_data_release(uasset_nne_model_data* model);

/**
 * Encodes UNNEModelData in canonical V5 layout.
 *
 * Cooked encodes emit placeholder source fields plus model data; non-cooked
 * encodes emit source fields plus a zero model-data count.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param model Decoded model-data handle to encode.
 * @param cooked Nonzero to encode the cooked layout.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_conformance_encode_nne_model_data(
    uint8_t swapped, const uasset_nne_model_data* model, uint8_t cooked, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** Decoded UCurveTable prefix (NumRows and optional CurveTableMode; rows stay opaque). */
typedef struct uasset_curve_table_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** NumRows field. */
    int32_t num_rows;
    /** ECurveTableMode wire value (0 empty, 1 simple, 2 rich). */
    uint8_t mode;
    /** Nonzero when a mode byte was stored on the wire. */
    uint8_t mode_byte_present;
    /** Nonzero when pre-ShrinkCurveTableSize mode was inferred from NumRows. */
    uint8_t legacy_mode_inferred;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Offset of opaque row payload bytes from input start. */
    uint64_t rows_offset;
    /** Size of opaque row payload bytes. */
    uint64_t rows_size;
    /** Structured prefix bytes consumed (before opaque rows). */
    uint64_t consumed;
} uasset_curve_table_prefix_info;

/**
 * Decodes UCurveTable NumRows and optional CurveTableMode byte.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param shrink_curve_table_size_gate Nonzero when the mode byte is present.
 * @param out Receives decoded prefix metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_conformance_decode_curve_table_prefix(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t shrink_curve_table_size_gate,
    uasset_curve_table_prefix_info* out, uasset_error* error);

/**
 * Encodes UCurveTable NumRows and optional CurveTableMode byte.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param prefix Prefix metadata to encode.
 * @param shrink_curve_table_size_gate Nonzero to emit the mode byte.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_conformance_encode_curve_table_prefix(
    uint8_t swapped, const uasset_curve_table_prefix_info* prefix,
    uint8_t shrink_curve_table_size_gate, uint8_t** out_data, size_t* out_size,
    uasset_error* error);

/**
 * Validates SaveVersion against a caller-supplied current version.
 *
 * @param save_version Stored save version; must be nonnegative.
 * @param current_save_version Current supported save version; must be nonnegative.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_UNSUPPORTED_VERSION.
 */
UASSET_API uasset_status uasset_conformance_validate_enhanced_input_save_version(
    int32_t save_version, int32_t current_save_version, uasset_error* error);

/**
 * Validates one UFbxSceneImportData JSON text without allocating.
 *
 * @param json UTF-8 JSON bytes; may be NULL when size is zero.
 * @param size JSON byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_conformance_validate_fbx_scene_json(const char* json, size_t size,
                                                                    uasset_error* error);

/**
 * Parses and re-emits one UFbxSceneImportData JSON text in canonical writer order.
 *
 * @param json UTF-8 JSON bytes; may be NULL when size is zero.
 * @param size JSON byte count.
 * @param out_json Receives the allocated canonical JSON string.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/allocation error.
 */
UASSET_API uasset_status uasset_conformance_normalize_fbx_scene_json(const char* json, size_t size,
                                                                     uasset_string* out_json,
                                                                     uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_AUDIO_UMG_CONFORMANCE_H */
