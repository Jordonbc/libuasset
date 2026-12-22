#ifndef LIBUASSET_LIBUASSET_ASSET_TYPES_H
#define LIBUASSET_LIBUASSET_ASSET_TYPES_H

#include "libuasset.h"
#include "libuasset_tagged.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Documented asset class family classification. */
typedef enum lu_asset_family {
    LU_ASSET_FAMILY_UNKNOWN = 0,
    LU_ASSET_FAMILY_DATA_ASSET = 1,
    LU_ASSET_FAMILY_PRIMARY_DATA_ASSET = 2,
    LU_ASSET_FAMILY_DATA_TABLE = 3,
    LU_ASSET_FAMILY_MATERIAL_INTERFACE = 4,
    LU_ASSET_FAMILY_MATERIAL = 5,
    LU_ASSET_FAMILY_MATERIAL_FUNCTION = 6,
    LU_ASSET_FAMILY_MATERIAL_INSTANCE = 7,
    LU_ASSET_FAMILY_MATERIAL_EXPRESSION = 8,
    LU_ASSET_FAMILY_ASSET_USER_DATA = 9,
    LU_ASSET_FAMILY_ASSET_IMPORT_DATA = 10,
    LU_ASSET_FAMILY_TEXTURE = 11,
    LU_ASSET_FAMILY_TEXTURE2D = 12,
    LU_ASSET_FAMILY_STATIC_MESH = 13,
    LU_ASSET_FAMILY_SKELETON = 14,
    LU_ASSET_FAMILY_SKELETAL_MESH = 15,
    LU_ASSET_FAMILY_ANIM_SEQUENCE_BASE = 16,
    LU_ASSET_FAMILY_ANIM_SEQUENCE = 17,
    LU_ASSET_FAMILY_SOUND_WAVE = 18,
    LU_ASSET_FAMILY_SOUND_CUE = 19,
    LU_ASSET_FAMILY_SOUND_BASE = 20,
    LU_ASSET_FAMILY_WIDGET_BG_CLASS = 21,
    LU_ASSET_FAMILY_WIDGET_TREE = 22,
    LU_ASSET_FAMILY_USER_WIDGET = 23,
    LU_ASSET_FAMILY_BEHAVIOR_TREE = 24,
    LU_ASSET_FAMILY_BLACKBOARD_DATA = 25,
    LU_ASSET_FAMILY_INPUT_MAPPING_CONTEXT = 26,
    LU_ASSET_FAMILY_INPUT_ACTION = 27,
    LU_ASSET_FAMILY_WORLD = 28,
    LU_ASSET_FAMILY_LEVEL = 29,
    LU_ASSET_FAMILY_WORLD_PARTITION = 30,
    LU_ASSET_FAMILY_ACTOR = 31,
    LU_ASSET_FAMILY_ACTOR_COMPONENT = 32,
    LU_ASSET_FAMILY_LEVEL_INSTANCE = 33,
    LU_ASSET_FAMILY_WORLD_DATA_LAYERS = 34,
    LU_ASSET_FAMILY_DATA_LAYER_INSTANCE = 35,
    LU_ASSET_FAMILY_WORLD_SETTINGS = 36,
    LU_ASSET_FAMILY_WORLD_COMPOSITION = 37,
    LU_ASSET_FAMILY_LEVEL_SEQUENCE = 38,
    LU_ASSET_FAMILY_CONTROL_RIG = 39,
    LU_ASSET_FAMILY_NIAGARA = 40
} lu_asset_family;

/**
 * Classification flags for one asset class path.
 *
 * has_tagged_properties: content is reflected tagged properties (with optional
 * schema). has_native_prefix: documented derived native fields follow/around
 * Super. has_opaque_native_block: some native block has no documented layout
 * and must be preserved opaque. requires_schema: semantic decoding requires an
 * external schema (for example DataTable RowStruct). reject_if_cooked: cooked
 * content blocks are rejected for uncooked scope.
 */
typedef struct lu_asset_class_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Family value (lu_asset_family). */
    uint32_t family;
    /** Nonzero when content uses reflected tagged properties. */
    uint8_t has_tagged_properties;
    /** Nonzero when documented derived native fields exist. */
    uint8_t has_native_prefix;
    /** Nonzero when an undocumented/opaque native block exists. */
    uint8_t has_opaque_native_block;
    /** Nonzero when semantic value decoding requires a supplied schema. */
    uint8_t requires_schema;
    /** Nonzero when cooked content blocks are rejected by policy. */
    uint8_t reject_if_cooked;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} lu_asset_class_info;

/**
 * Classifies a dotted/package class path into a documented asset family.
 *
 * Unknown classes succeed with LU_ASSET_FAMILY_UNKNOWN and all flags zero; the
 * caller must use the generic package/property contract and preserve bytes.
 */
LU_API lu_status lu_asset_classify_class_path(const char* class_path,
                                              lu_asset_class_info* out, lu_error* error);

/**
 * Decodes UAssetImportData's JSON FString blob prefix.
 *
 * When has_json_blob is nonzero reads one serialized FString from data and
 * converts it to UTF-8; when zero consumes no bytes and returns an empty
 * string. The bytes of the JSON string are otherwise opaque and never
 * normalized. Trailing reflected tagged property bytes are left untouched.
 */
LU_API lu_status lu_asset_import_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t has_json_blob, lu_string* out_json,
                                             size_t* out_consumed, lu_error* error);

/** Byte offset/size range for an opaque length-delimited block. */
typedef struct lu_byte_range {
    /** Offset relative to the decoded input start. */
    uint64_t offset;
    /** Byte length of the opaque block. */
    uint64_t size;
} lu_byte_range;

/**
 * Decodes UMaterial inline shader-map length-delimited blocks.
 *
 * Reads int32 NumResourcesToSave followed by that many int32 byte lengths and
 * opaque shader-map bytes. out_count always receives the total block count on
 * success; up to capacity ranges are written to out_blocks (out_blocks may be
 * NULL only when capacity is zero). out_consumed receives bytes through the
 * last opaque block. No shader-map codec exists; block bytes remain opaque.
 */
LU_API lu_status lu_material_shader_maps_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                lu_byte_range* out_blocks, uint32_t capacity,
                                                uint32_t* out_count, uint64_t* out_consumed,
                                                lu_error* error);

/** Decoded FExpressionInput native prefix fields. */
typedef struct lu_expression_input_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Expression object package index. */
    int32_t expression_ref;
    /** Output index. */
    int32_t output_index;
    /** InputName FName index when has_input_name is nonzero. */
    int32_t input_name_index;
    /** InputName FName number when has_input_name is nonzero. */
    int32_t input_name_number;
    /** Mask bitfield. */
    int32_t mask;
    /** Red channel mask. */
    int32_t mask_r;
    /** Green channel mask. */
    int32_t mask_g;
    /** Blue channel mask. */
    int32_t mask_b;
    /** Alpha channel mask. */
    int32_t mask_a;
    /** Nonzero when InputName FName was read for PinsStoreFName gate. */
    uint8_t has_input_name;
    /** Nonzero when material-input UseConstant bool32 was decoded. */
    uint8_t has_use_constant;
    /** Decoded material-input UseConstant; valid when has_use_constant is nonzero. */
    uint8_t use_constant;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Offset after the decoded prefix where material-input constant payload begins. */
    uint64_t opaque_tail_offset;
} lu_expression_input_info;

/**
 * Decodes the documented FExpressionInput native prefix.
 *
 * Reads expression reference, OutputIndex, optional InputName FName when
 * pins_store_fname is nonzero, then Mask, MaskR, MaskG, MaskB and MaskA. When
 * material_input is nonzero, a 4-byte generic bool UseConstant is also read.
 * Per-input-type constant payloads are not decoded; opaque_tail_offset marks
 * their start (immediately after UseConstant for material inputs). consumed
 * reports prefix bytes. The added material_input parameter and the
 * has_use_constant/use_constant fields (reusing reserved padding) are
 * ABI-affecting changes.
 */
LU_API lu_status lu_expression_input_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uint8_t pins_store_fname, uint8_t material_input,
                                            lu_expression_input_info* out, size_t* out_consumed,
                                            lu_error* error);

/** Decoded UTexture2D header before the cooked/uncooked branch. */
typedef struct lu_texture2d_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Decoded 4-byte generic boolean bCooked. */
    uint8_t b_cooked;
    /** Nonzero when a cooked platform block follows (cooked-only scope). */
    uint8_t has_cooked_platform_block;
    /** Offset where the platform block starts (6). */
    uint64_t platform_block_offset;
} lu_texture2d_prefix_info;

/**
 * Decodes UTexture2D FStripDataFlags and bCooked header fields.
 *
 * The uncooked editor path continues with editor-only Source data; cooked
 * platform data begins at platform_block_offset and is not decoded.
 */
LU_API lu_status lu_texture2d_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            lu_texture2d_prefix_info* out, size_t* out_consumed,
                                            lu_error* error);

/**
 * Rejects a cooked UTexture2D header in uncooked-scope processing.
 *
 * Returns LU_ERROR_UNSUPPORTED_COOKED when b_cooked is nonzero; otherwise OK.
 */
LU_API lu_status lu_texture2d_validate_uncooked(const lu_texture2d_prefix_info* info,
                                                lu_error* error);

/** Decoded USoundWave native prefix fields. */
typedef struct lu_sound_wave_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored USoundWave Flags word. */
    uint32_t flags;
    /** Legacy compression FName index when has_legacy_compression_name nonzero. */
    int32_t legacy_compression_index;
    /** Legacy compression FName number. */
    int32_t legacy_compression_number;
    /** Offset where cue-point/payload framing begins. */
    uint64_t opaque_tail_offset;
    /** Nonzero when bit 0 CookedFlag is set. */
    uint8_t is_cooked;
    /** Nonzero when bit 1 HasOwnerLoadingBehaviorFlag is set. */
    uint8_t has_owner_loading_behavior;
    /** Extracted 3-bit LoadingBehavior field (bits 2..4). */
    uint8_t loading_behavior;
    /** Nonzero when legacy compression FName was read. */
    uint8_t has_legacy_compression_name;
} lu_sound_wave_prefix_info;

/**
 * Decodes USoundWave Flags and optional legacy compression FName.
 *
 * Legacy compression FName is read only when has_legacy_compression_name is
 * nonzero (old-version load path). Cue points, streamed platform data and the
 * FEditorBulkData payload are not decoded here; opaque_tail_offset marks their
 * start.
 */
LU_API lu_status lu_sound_wave_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t has_legacy_compression_name,
                                             lu_sound_wave_prefix_info* out, size_t* out_consumed,
                                             lu_error* error);

/** Curve-name wire storage form used by compressed animation data. */
typedef enum lu_curve_name_storage {
    /** DDC data path: int32 count plus lowercased FStrings. */
    LU_CURVE_NAME_STORAGE_DDC_FSTRING = 1,
    /** Non-DDC path: int32 count plus indexed FName references. */
    LU_CURVE_NAME_STORAGE_INDEXED_FNAME = 2
} lu_curve_name_storage;

/** Decoded UAnimSequence compressed-data framing header. */
typedef struct lu_anim_compressed_header_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** CompressedRawDataSize int32. */
    int32_t compressed_raw_data_size;
    /** Number of CompressedTrackToSkeletonMap entries. */
    uint32_t track_map_count;
    /** Number of curve name entries. */
    uint32_t curve_count;
    /** Curve-name wire storage form (lu_curve_name_storage). */
    uint32_t curve_name_storage;
    /** NumBytes inline compressed byte-stream length. */
    int32_t num_bytes;
    /** Nonzero when FortniteMainBranch >= FortMappedCookedAnimation flag was read. */
    uint8_t has_bulk_data_flag;
    /** Nonzero when bUseBulkDataForLoad was true (bulk record follows). */
    uint8_t uses_bulk_data_for_load;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Offset of the raw CompressedTrackToSkeletonMap entries. */
    uint64_t track_map_offset;
    /** Byte length of the raw CompressedTrackToSkeletonMap entries. */
    uint64_t track_map_size;
    /** Offset of the curve-name count (start of the curve-name section). */
    uint64_t curve_names_offset;
    /** Byte length of the curve-name count and entries. */
    uint64_t curve_names_size;
    /** Offset where inline compressed byte stream starts (0 when bulk path). */
    uint64_t byte_stream_offset;
    /** Offset immediately after the decoded header fields (before stream/record). */
    uint64_t header_end_offset;
} lu_anim_compressed_header_info;

/**
 * Decodes UAnimSequence compressed-data framing prefix.
 *
 * Reads CompressedRawDataSize, raw track map entries, curve names, NumBytes
 * and the optional load-only bUseBulkDataForLoad bool32 when
 * has_bulk_flag_gate is set. When ddc_curve_names is nonzero, curve names are
 * an int32 count plus lowercased FStrings; otherwise they are an int32 count
 * plus indexed FName references. The track map is reported as a raw wire range
 * and is not interpreted; use lu_anim_compressed_data_decode when semantic
 * track pairs and curve names are needed. Inline byte stream bytes, codec
 * headers and type-dependent curve payloads remain opaque; consumed reports
 * header bytes before the byte stream/bulk record. The added curve_name_storage
 * and wire range fields are ABI-affecting layout changes.
 */
LU_API lu_status lu_anim_compressed_header_decode(uint8_t swapped, const uint8_t* data,
                                                  size_t size, uint8_t ddc_curve_names,
                                                  uint8_t has_bulk_flag_gate,
                                                  lu_anim_compressed_header_info* out,
                                                  size_t* out_consumed, lu_error* error);

/** One decoded CompressedTrackToSkeletonMap entry. */
typedef struct lu_anim_track_skeleton_pair {
    /** Compressed track index. */
    int32_t track_index;
    /** Skeleton bone-tree index targeted by the track. */
    int32_t bone_tree_index;
} lu_anim_track_skeleton_pair;

/** Owned decoded animation compressed-data framing and semantic entries. */
typedef struct lu_anim_compressed_data lu_anim_compressed_data;

/**
 * Decodes animation compressed-data framing and semantic entries in one pass.
 *
 * Uses the same framing rules as lu_anim_compressed_header_decode and fills
 * out_header plus an independent owned handle. The handle retains decoded
 * track pairs and either DDC FString curve names or indexed FName curve
 * references, so accessors do not rescan the input. Input bytes need not
 * outlive the handle. Inline stream bytes, codec headers and type-dependent
 * curve payloads remain opaque. On success the caller owns *out_data and must
 * release it with lu_anim_compressed_data_release; out_header and out_data are
 * unchanged on failure. This decode entry point and its accessors are
 * ABI-affecting additions.
 */
LU_API lu_status lu_anim_compressed_data_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t ddc_curve_names,
    uint8_t has_bulk_flag_gate, lu_anim_compressed_header_info* out_header,
    lu_anim_compressed_data** out_data, lu_error* error);

/** Returns the decoded track-pair count, or 0 for NULL. */
LU_API uint32_t lu_anim_compressed_data_track_count(const lu_anim_compressed_data* data);

/**
 * Copies one decoded CompressedTrackToSkeletonMap pair.
 *
 * Returns LU_ERROR_INVALID_ARGUMENT for NULL handle/output, out-of-range
 * index, or use after release. out_pair is unchanged on failure.
 */
LU_API lu_status lu_anim_compressed_data_get_track(const lu_anim_compressed_data* data,
                                                    uint32_t index,
                                                    lu_anim_track_skeleton_pair* out_pair,
                                                    lu_error* error);

/** Returns the decoded curve-name count, or 0 for NULL. */
LU_API uint32_t lu_anim_compressed_data_curve_count(const lu_anim_compressed_data* data);

/**
 * Returns the decoded curve-name storage form (lu_curve_name_storage), or 0
 * for NULL.
 */
LU_API uint32_t lu_anim_compressed_data_curve_name_storage(
    const lu_anim_compressed_data* data);

/**
 * Copies one DDC curve name as an owned UTF-8 string.
 *
 * Valid only when decoded storage is LU_CURVE_NAME_STORAGE_DDC_FSTRING; other
 * storage forms return LU_ERROR_UNSUPPORTED_OPERATION. On success out_name is
 * an independent library-owned string released with lu_string_release and is
 * unaffected by releasing the handle. Invalid handle/index or wrong storage
 * leaves out_name unchanged.
 */
LU_API lu_status lu_anim_compressed_data_get_curve_string(
    const lu_anim_compressed_data* data, uint32_t index, lu_string* out_name, lu_error* error);

/**
 * Copies one non-DDC indexed FName curve-name reference.
 *
 * Valid only when decoded storage is LU_CURVE_NAME_STORAGE_INDEXED_FNAME;
 * other storage forms return LU_ERROR_UNSUPPORTED_OPERATION. Invalid
 * handle/output, out-of-range index or wrong storage leaves out_name
 * unchanged.
 */
LU_API lu_status lu_anim_compressed_data_get_curve_name_ref(
    const lu_anim_compressed_data* data, uint32_t index, lu_name_ref* out_name,
    lu_error* error);

/**
 * Releases a decoded animation handle and all data it owns.
 *
 * NULL is accepted. Copies already returned by accessors remain valid until
 * released by their own owner contracts.
 */
LU_API void lu_anim_compressed_data_release(lu_anim_compressed_data* data);

/** Decoded UMaterialInterface cached-data prefix. */
typedef struct lu_material_interface_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bSavedCachedExpressionData is true. */
    uint8_t has_saved_cached_expression_data;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Offset where opaque cached expression data/tagged struct begins. */
    uint64_t opaque_tail_offset;
} lu_material_interface_prefix_info;

/**
 * Decodes UMaterialInterface bSavedCachedExpressionData when the gate applies.
 *
 * When has_saved_cached_data_gate is zero consumes zero bytes and reports
 * opaque_tail_offset 0. When nonzero reads a 4-byte generic bool; true means
 * a serialized FMaterialCachedExpressionData struct follows opaque at
 * opaque_tail_offset (decodable only through the tagged/schema mechanisms).
 */
LU_API lu_status lu_material_interface_prefix_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t has_saved_cached_data_gate,
    lu_material_interface_prefix_info* out, size_t* out_consumed, lu_error* error);

/** Decoded UStaticMesh native prefix through LightingGuid. */
typedef struct lu_static_mesh_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Decoded 4-byte generic boolean bCooked. */
    uint8_t b_cooked;
    /** Nonzero when NavCollision reference was read for the older gate. */
    uint8_t has_nav_collision_ref;
    /** BodySetup object reference. */
    int32_t body_setup_ref;
    /** NavCollision object reference when has_nav_collision_ref is nonzero. */
    int32_t nav_collision_ref;
    /** LightingGuid words A..D. */
    uint32_t lighting_guid_words[4];
    /** Offset where Sockets/editor bulk/section data begins opaque. */
    uint64_t opaque_tail_offset;
} lu_static_mesh_prefix_info;

/**
 * Decodes UStaticMesh native prefix: strip flags, bCooked, BodySetup,
 * optional NavCollision reference, LightingGuid.
 *
 * Sockets, source-model bulk data, section-info map, materials and cooked
 * render data are not decoded; opaque_tail_offset marks their start. Cooked
 * render-data internals remain opaque and the cooked path is rejected for
 * uncooked scope by policy.
 */
LU_API lu_status lu_static_mesh_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_nav_collision_ref,
                                              lu_static_mesh_prefix_info* out,
                                              size_t* out_consumed, lu_error* error);

/** Decoded USoundCue structured prefix. */
typedef struct lu_sound_cue_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte (0 when gate absent). */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte (0 when gate absent). */
    uint8_t class_strip_flags;
    /** Nonzero when strip flags and editor-only SoundCueGraph ref were present. */
    uint8_t has_strip_and_graph;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** SoundCueGraph object reference when has_strip_and_graph is nonzero. */
    int32_t sound_cue_graph_ref;
    /** Reserved padding; zero. */
    uint32_t reserved2;
    /** Offset where tagged properties begin. */
    uint64_t opaque_tail_offset;
} lu_sound_cue_prefix_info;

/**
 * Decodes USoundCue's UE4-gated FStripDataFlags and SoundCueGraph reference.
 *
 * Caller selects whether the UE4 gate applies. Tagged FirstNode/cue graph
 * properties follow at opaque_tail_offset.
 */
LU_API lu_status lu_sound_cue_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uint8_t has_strip_and_graph,
                                            lu_sound_cue_prefix_info* out, size_t* out_consumed,
                                            lu_error* error);

/**
 * Decodes the UDataTable custom Data section header after reflected properties.
 *
 * Requires an export whose class resolves to /Script/Engine.DataTable and uses
 * the supported UObject property frame. Reads NumRows (>=0) at the frame's
 * native_tail_offset and reports the complete Data section offset/size. Row
 * values require the RowStruct schema and have no per-row length prefix, so
 * the section is reported opaque and is not decoded into rows.
 */
LU_API lu_status lu_package_decode_data_table_header(const lu_package* package,
                                                     uint32_t export_index, int32_t* out_num_rows,
                                                     uint64_t* out_data_offset,
                                                     uint64_t* out_data_size,
                                                     uint8_t* out_is_opaque, lu_error* error);

/** Asset export inspection report (classification, native blocks, opaque spans). */
typedef struct lu_asset_export_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Asset family (lu_asset_family). */
    uint32_t family;
    /** Nonzero when reflected tagged properties were framed. */
    uint8_t has_property_frame;
    /** Nonzero when FStripDataFlags was decoded from the native tail. */
    uint8_t has_strip_flags;
    /** GlobalStripFlags byte when has_strip_flags is nonzero. */
    uint8_t global_strip_flags;
    /** ClassStripFlags byte when has_strip_flags is nonzero. */
    uint8_t class_strip_flags;
    /** Nonzero when a class bCooked boolean/flag was decoded. */
    uint8_t has_cooked_flag;
    /** Decoded cooked state (bCooked or swept flag bit). */
    uint8_t is_cooked;
    /** Nonzero when a documented opaque native block was identified. */
    uint8_t has_opaque_native_block;
    /** Nonzero when the reported opaque block is cooked-only scope. */
    uint8_t opaque_is_cooked_only;
    /** Nonzero when inline material shader-map blocks were decoded. */
    uint8_t has_shader_map_blocks;
    /** Nonzero when a DataTable custom Data section was identified. */
    uint8_t has_data_table_section;
    /** Nonzero when UAnimSequence bSerializeCompressedData was decoded. */
    uint8_t has_anim_compressed_flag;
    /** Decoded bSerializeCompressedData. */
    uint8_t anim_compressed;
    /** Nonzero when USoundWave native Flags word was decoded. */
    uint8_t has_sound_wave_flags;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Material inline shader-map block count. */
    uint32_t shader_map_block_count;
    /** Number of top-level tagged properties in the export stream. */
    uint32_t tagged_property_count;
    /** DataTable NumRows when has_data_table_section is nonzero. */
    int32_t data_table_row_count;
    /** USoundWave native Flags word when has_sound_wave_flags is nonzero. */
    uint32_t sound_wave_flags;
    /** Export payload offset of native bytes after property frame/lazy GUID. */
    uint64_t native_tail_offset;
    /** Export payload offset of reported opaque native block. */
    uint64_t opaque_native_offset;
    /** Length of reported opaque native block. */
    uint64_t opaque_native_size;
    /** Export payload offset of DataTable Data section when present. */
    uint64_t data_table_offset;
    /** Export payload length of DataTable Data section when present. */
    uint64_t data_table_size;
    /** Reserved padding; zero. */
    uint64_t reserved2;
} lu_asset_export_inspection;

/** Decoded UMaterialInstance native cached-data prefix. */
typedef struct lu_material_instance_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bSavedCachedData bool was read. */
    uint8_t has_saved_cached_data;
    /** Decoded bSavedCachedData. */
    uint8_t saved_cached_data;
    /** Nonzero when cached expression data follows opaque. */
    uint8_t has_opaque_cached_data;
    /** Reserved padding; zero. */
    uint8_t reserved[5];
    /** Offset where cached data/static permutation/BasePropertyOverrides begins opaque. */
    uint64_t opaque_tail_offset;
} lu_material_instance_prefix_info;

/**
 * Decodes UMaterialInstance bSavedCachedData when the stored gate applies.
 *
 * When has_saved_cached_data_gate is zero consumes zero bytes. When nonzero
 * reads a 4-byte generic bool. If true, the following tagged
 * FMaterialInstanceCachedData and eventual static-permutation shader resource /
 * BasePropertyOverrides block are preserved opaque (BasePropertyOverrides bit
 * order is unresolved); opaque_tail_offset marks their start. Parameters are
 * ordinary tagged properties reachable through the property APIs.
 */
LU_API lu_status lu_material_instance_prefix_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t has_saved_cached_data_gate,
    lu_material_instance_prefix_info* out, size_t* out_consumed, lu_error* error);

/**
 * Finds a named top-level reflected tagged property in an export.
 *
 * Matches the resolved property name (including any numeric suffix). On
 * success out_present is 1, out_ordinal receives the tag ordinal accepted by
 * lu_package_decode_export_property_value, and out_info receives tag metadata.
 * Missing properties set out_present to 0 and leave other outputs unchanged.
 * This works for documented tagged fields across asset families (for example
 * AssetBundleData, WidgetTree/RootWidget/AllWidgets, BehaviorTree RootNode/
 * BlackboardAsset, BlackboardData Parent/Keys, InputAction Triggers/Modifiers,
 * InputMappingContext Mappings/DefaultKeyMappings).
 */
LU_API lu_status lu_package_find_asset_tagged_property(
    const lu_package* package, uint32_t export_index, const char* property_name,
    uint8_t* out_present, uint32_t* out_ordinal, lu_tagged_property_info* out_info,
    lu_error* error);

/** Opaque decoded UDataTable row framing. */
typedef struct lu_data_table_rows lu_data_table_rows;

/**
 * Decodes UDataTable rows (NumRows, row names, and exact tagged row-stream
 * boundaries) from a verified export payload.
 *
 * Each row is serialized as an FName followed by the RowStruct tagged struct
 * property stream (including its None terminator). The tagged stream is
 * self-delimiting and is parsed with the package's stored tag version rules,
 * so exact row boundaries are recovered without a schema; callers decode row
 * field values with lu_package_decode_property_value on the returned stream
 * range or match a supplied struct schema with lu_package_match_schema_properties.
 * Malformed counts, names or streams fail without returning a partial handle.
 */
LU_API lu_status lu_package_decode_data_table_rows(const lu_package* package,
                                                   uint32_t export_index,
                                                   lu_data_table_rows** out_rows,
                                                   lu_error* error);

/** Returns the number of decoded rows, or 0 for NULL. */
LU_API uint32_t lu_data_table_rows_count(const lu_data_table_rows* rows);

/**
 * Copies one row's FName and export-payload-relative tagged stream range.
 *
 * The returned offset/length can be used directly in lu_tagged_stream_range
 * with export_index and class_stream=0.
 */
LU_API lu_status lu_data_table_rows_get(const lu_data_table_rows* rows, uint32_t index,
                                        lu_name_ref* out_name, uint64_t* out_stream_offset,
                                        uint64_t* out_stream_length, lu_error* error);

/** Releases a decoded row table. NULL is accepted. */
LU_API void lu_data_table_rows_release(lu_data_table_rows* rows);

/**
 * Inspects one asset export without rendering or rewriting.
 *
 * Reports class family/classification, whether a reflected property frame was
 * discovered, decoded strip flags/cooked indicators/prefix fields where their
 * order is documented, and the exact export-relative span of documented
 * opaque/cooked native blocks (shader maps, texture static/static-mesh render
 * data, MaterialInstance overrides, animation/audio codec blocks, etc.).
 * Unknown or schema-dependent regions are reported as opaque spans, never
 * guessed. Outputs are unchanged on failure.
 */
LU_API lu_status lu_package_inspect_asset_export(const lu_package* package, uint32_t export_index,
                                                 lu_asset_export_inspection* out,
                                                 lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_LIBUASSET_ASSET_TYPES_H */
