#ifndef LIBUASSET_ADVANCED_ASSETS_ASSET_TYPES_H
#define LIBUASSET_ADVANCED_ASSETS_ASSET_TYPES_H

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Documented asset class family classification. */
typedef enum uasset_asset_family {
    UASSET_ASSET_FAMILY_UNKNOWN = 0,
    UASSET_ASSET_FAMILY_DATA_ASSET = 1,
    UASSET_ASSET_FAMILY_PRIMARY_DATA_ASSET = 2,
    UASSET_ASSET_FAMILY_DATA_TABLE = 3,
    UASSET_ASSET_FAMILY_MATERIAL_INTERFACE = 4,
    UASSET_ASSET_FAMILY_MATERIAL = 5,
    UASSET_ASSET_FAMILY_MATERIAL_FUNCTION = 6,
    UASSET_ASSET_FAMILY_MATERIAL_INSTANCE = 7,
    UASSET_ASSET_FAMILY_MATERIAL_EXPRESSION = 8,
    UASSET_ASSET_FAMILY_ASSET_USER_DATA = 9,
    UASSET_ASSET_FAMILY_ASSET_IMPORT_DATA = 10,
    UASSET_ASSET_FAMILY_TEXTURE = 11,
    UASSET_ASSET_FAMILY_TEXTURE2D = 12,
    UASSET_ASSET_FAMILY_STATIC_MESH = 13,
    UASSET_ASSET_FAMILY_SKELETON = 14,
    UASSET_ASSET_FAMILY_SKELETAL_MESH = 15,
    UASSET_ASSET_FAMILY_ANIM_SEQUENCE_BASE = 16,
    UASSET_ASSET_FAMILY_ANIM_SEQUENCE = 17,
    UASSET_ASSET_FAMILY_SOUND_WAVE = 18,
    UASSET_ASSET_FAMILY_SOUND_CUE = 19,
    UASSET_ASSET_FAMILY_SOUND_BASE = 20,
    UASSET_ASSET_FAMILY_WIDGET_BG_CLASS = 21,
    UASSET_ASSET_FAMILY_WIDGET_TREE = 22,
    UASSET_ASSET_FAMILY_USER_WIDGET = 23,
    UASSET_ASSET_FAMILY_BEHAVIOR_TREE = 24,
    UASSET_ASSET_FAMILY_BLACKBOARD_DATA = 25,
    UASSET_ASSET_FAMILY_INPUT_MAPPING_CONTEXT = 26,
    UASSET_ASSET_FAMILY_INPUT_ACTION = 27,
    UASSET_ASSET_FAMILY_WORLD = 28,
    UASSET_ASSET_FAMILY_LEVEL = 29,
    UASSET_ASSET_FAMILY_WORLD_PARTITION = 30,
    UASSET_ASSET_FAMILY_ACTOR = 31,
    UASSET_ASSET_FAMILY_ACTOR_COMPONENT = 32,
    UASSET_ASSET_FAMILY_LEVEL_INSTANCE = 33,
    UASSET_ASSET_FAMILY_WORLD_DATA_LAYERS = 34,
    UASSET_ASSET_FAMILY_DATA_LAYER_INSTANCE = 35,
    UASSET_ASSET_FAMILY_WORLD_SETTINGS = 36,
    UASSET_ASSET_FAMILY_WORLD_COMPOSITION = 37,
    UASSET_ASSET_FAMILY_LEVEL_SEQUENCE = 38,
    UASSET_ASSET_FAMILY_CONTROL_RIG = 39,
    UASSET_ASSET_FAMILY_NIAGARA = 40
} uasset_asset_family;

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
typedef struct uasset_asset_class_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Family value (uasset_asset_family). */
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
} uasset_asset_class_info;

/**
 * Classifies a dotted/package class path into a documented asset family.
 *
 * Unknown classes succeed with UASSET_ASSET_FAMILY_UNKNOWN and all flags zero; the
 * caller must use the generic package/property contract and preserve bytes.
 */
UASSET_API uasset_status uasset_asset_classify_class_path(const char* class_path, uasset_asset_class_info* out,
                                              uasset_error* error);

/**
 * Decodes UAssetImportData's JSON FString blob prefix.
 *
 * When has_json_blob is nonzero reads one serialized FString from data and
 * converts it to UTF-8; when zero consumes no bytes and returns an empty
 * string. The bytes of the JSON string are otherwise opaque and never
 * normalized. Trailing reflected tagged property bytes are left untouched.
 */
UASSET_API uasset_status uasset_asset_import_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t has_json_blob, uasset_string* out_json,
                                             size_t* out_consumed, uasset_error* error);

/** Byte offset/size range for an opaque length-delimited block. */
typedef struct uasset_byte_range {
    /** Offset relative to the decoded input start. */
    uint64_t offset;
    /** Byte length of the opaque block. */
    uint64_t size;
} uasset_byte_range;

/**
 * Decodes UMaterial inline shader-map length-delimited blocks.
 *
 * Reads int32 NumResourcesToSave followed by that many int32 byte lengths and
 * opaque shader-map bytes. out_count always receives the total block count on
 * success; up to capacity ranges are written to out_blocks (out_blocks may be
 * NULL only when capacity is zero). out_consumed receives bytes through the
 * last opaque block. No shader-map codec exists; block bytes remain opaque.
 */
UASSET_API uasset_status uasset_material_shader_maps_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uasset_byte_range* out_blocks, uint32_t capacity,
                                                uint32_t* out_count, uint64_t* out_consumed,
                                                uasset_error* error);

/**
 * Encodes UMaterial inline shader-map framing and opaque resource blocks.
 *
 * Writes int32 NumResourcesToSave, then for each resource an int32 byte length
 * followed by the caller-supplied opaque shader-map bytes verbatim. Block
 * contents are never parsed or normalized; count, lengths and buffers must be
 * self-consistent, every resource length must fit a signed int32, and block
 * count is bounded by the default container-entry limit. Output is allocated
 * using the supplied byte order and is unchanged on failure. Release out_data with
 * uasset_buffer_release. error may be NULL.
 */
UASSET_API uasset_status uasset_material_shader_maps_encode(uint8_t swapped, const uint8_t* const* blocks,
                                                const size_t* block_sizes, uint32_t block_count,
                                                uint8_t** out_data, size_t* out_size,
                                                uasset_error* error);

/** Decoded FExpressionInput native prefix fields. */
typedef struct uasset_expression_input_info {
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
} uasset_expression_input_info;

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
UASSET_API uasset_status uasset_expression_input_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uint8_t pins_store_fname, uint8_t material_input,
                                            uasset_expression_input_info* out, size_t* out_consumed,
                                            uasset_error* error);

/**
 * Description of one FExpressionInput native prefix to encode.
 *
 * The documented prefix is expression reference, OutputIndex, optional
 * InputName FName when pins_store_fname is set, Mask/MaskR/MaskG/MaskB/MaskA,
 * and for material inputs a 4-byte UseConstant bool. Per-input-type constant
 * tails remain specification-blocked and are appended only as caller-owned
 * opaque bytes (material_input nonzero only); non-material inputs forbid a
 * tail and UseConstant. No name or package-index normalization is performed.
 */
typedef struct uasset_expression_input_write_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_expression_input_write_desc). */
    uint32_t struct_size;
    /** Expression object package index. */
    int32_t expression_ref;
    /** Output index. */
    int32_t output_index;
    /** Stored InputName FName when pins_store_fname is nonzero. */
    uasset_name_ref input_name;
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
    /** Nonzero to serialize input_name under the PinsStoreFName gate. */
    uint8_t pins_store_fname;
    /** Nonzero for material inputs (adds UseConstant and permits opaque tail). */
    uint8_t material_input;
    /** UseConstant value when material_input is nonzero. */
    uint8_t use_constant;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Opaque specification-blocked constant tail bytes (material inputs only). */
    const uint8_t* opaque_tail;
    /** Byte count of opaque_tail. */
    size_t opaque_tail_size;
} uasset_expression_input_write_desc;

/**
 * Encodes the documented FExpressionInput native prefix plus any opaque tail.
 *
 * Uses the supplied byte order and strictly validates flag bytes, the absence
 * of non-material tails/UseConstant, pointer consistency and the opaque tail
 * size bound. Unsupported constant-tail semantics are never interpreted. On
 * success allocate out_data with malloc-compatible storage; release with
 * uasset_buffer_release. Outputs remain unchanged on failure. error may be NULL.
 */
UASSET_API uasset_status uasset_expression_input_prefix_encode(uint8_t swapped,
                                                   const uasset_expression_input_write_desc* desc,
                                                   uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error);

/** Decoded UTexture2D header before the cooked/uncooked branch. */
typedef struct uasset_texture2d_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Nonzero when global bit 0 (editor-only) is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when global bit 1 (audio visual) is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when global bit 2 (needed for cooking) is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** Global strip bits outside the documented low three bits. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
    /** Decoded 4-byte generic boolean bCooked. */
    uint8_t b_cooked;
    /** Nonzero when a cooked platform block follows (cooked-only scope). */
    uint8_t has_cooked_platform_block;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Offset where the platform block starts (6). */
    uint64_t platform_block_offset;
} uasset_texture2d_prefix_info;

/**
 * Decodes UTexture2D FStripDataFlags and bCooked header fields.
 *
 * The uncooked editor path continues with editor-only Source data; cooked
 * platform data begins at platform_block_offset and is not decoded.
 */
UASSET_API uasset_status uasset_texture2d_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uasset_texture2d_prefix_info* out, size_t* out_consumed,
                                            uasset_error* error);

/**
 * Rejects a cooked UTexture2D header in uncooked-scope processing.
 *
 * Returns UASSET_ERROR_UNSUPPORTED_COOKED when b_cooked is nonzero; otherwise OK.
 */
UASSET_API uasset_status uasset_texture2d_validate_uncooked(const uasset_texture2d_prefix_info* info,
                                                uasset_error* error);

/** Decoded USoundWave native prefix fields. */
typedef struct uasset_sound_wave_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored USoundWave Flags word. */
    uint32_t flags;
    /** Flag bits outside the documented low five bits, raw. */
    uint32_t unknown_flags;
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
    /** Nonzero when unknown_flags is nonzero. */
    uint8_t has_unknown_flags;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_sound_wave_prefix_info;

/**
 * Decodes USoundWave Flags and optional legacy compression FName.
 *
 * Legacy compression FName is read only when has_legacy_compression_name is
 * nonzero (old-version load path). Cue points, streamed platform data and the
 * FEditorBulkData payload are not decoded here; opaque_tail_offset marks their
 * start.
 */
UASSET_API uasset_status uasset_sound_wave_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t has_legacy_compression_name,
                                             uasset_sound_wave_prefix_info* out, size_t* out_consumed,
                                             uasset_error* error);

/** Decoded UMaterialInterface cached-data prefix. */
typedef struct uasset_material_interface_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bSavedCachedExpressionData is true. */
    uint8_t has_saved_cached_expression_data;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Offset where opaque cached expression data/tagged struct begins. */
    uint64_t opaque_tail_offset;
} uasset_material_interface_prefix_info;

/**
 * Decodes UMaterialInterface bSavedCachedExpressionData when the gate applies.
 *
 * When has_saved_cached_data_gate is zero consumes zero bytes and reports
 * opaque_tail_offset 0. When nonzero reads a 4-byte generic bool; true means
 * a serialized FMaterialCachedExpressionData struct follows opaque at
 * opaque_tail_offset (decodable only through the tagged/schema mechanisms).
 */
UASSET_API uasset_status uasset_material_interface_prefix_decode(uint8_t swapped, const uint8_t* data,
                                                     size_t size,
                                                     uint8_t has_saved_cached_data_gate,
                                                     uasset_material_interface_prefix_info* out,
                                                     size_t* out_consumed, uasset_error* error);

/** Decoded UStaticMesh native prefix through LightingGuid. */
typedef struct uasset_static_mesh_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte. */
    uint8_t class_strip_flags;
    /** Nonzero when global bit 0 (editor-only) is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when global bit 1 (audio visual) is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when global bit 2 (needed for cooking) is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** Global strip bits outside the documented low three bits. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
    /** Decoded 4-byte generic boolean bCooked. */
    uint8_t b_cooked;
    /** Nonzero when NavCollision reference was read for the older gate. */
    uint8_t has_nav_collision_ref;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** BodySetup object reference. */
    int32_t body_setup_ref;
    /** NavCollision object reference when has_nav_collision_ref is nonzero. */
    int32_t nav_collision_ref;
    /** LightingGuid words A..D. */
    uint32_t lighting_guid_words[4];
    /** Offset where Sockets/editor bulk/section data begins opaque. */
    uint64_t opaque_tail_offset;
} uasset_static_mesh_prefix_info;

/**
 * Decodes UStaticMesh native prefix: strip flags, bCooked, BodySetup,
 * optional NavCollision reference, LightingGuid.
 *
 * Sockets, source-model bulk data, section-info map, materials and cooked
 * render data are not decoded; opaque_tail_offset marks their start. Cooked
 * render-data internals remain opaque and the cooked path is rejected for
 * uncooked scope by policy.
 */
UASSET_API uasset_status uasset_static_mesh_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_nav_collision_ref,
                                              uasset_static_mesh_prefix_info* out, size_t* out_consumed,
                                              uasset_error* error);

/** Decoded USoundCue structured prefix. */
typedef struct uasset_sound_cue_prefix_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored GlobalStripFlags byte (0 when gate absent). */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte (0 when gate absent). */
    uint8_t class_strip_flags;
    /** Nonzero when global bit 0 (editor-only) is set. */
    uint8_t editor_only_strip_flag;
    /** Nonzero when global bit 1 (audio visual) is set. */
    uint8_t audio_visual_strip_flag;
    /** Nonzero when global bit 2 (needed for cooking) is set. */
    uint8_t needed_for_cooking_strip_flag;
    /** Global strip bits outside the documented low three bits. */
    uint8_t unknown_global_bits;
    /** Nonzero when unknown_global_bits is nonzero. */
    uint8_t has_unknown_global_bits;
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
} uasset_sound_cue_prefix_info;

/**
 * Decodes USoundCue's UE4-gated FStripDataFlags and SoundCueGraph reference.
 *
 * Caller selects whether the UE4 gate applies. Tagged FirstNode/cue graph
 * properties follow at opaque_tail_offset.
 */
UASSET_API uasset_status uasset_sound_cue_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uint8_t has_strip_and_graph,
                                            uasset_sound_cue_prefix_info* out, size_t* out_consumed,
                                            uasset_error* error);

/**
 * Decodes the UDataTable custom Data section header after reflected properties.
 *
 * Requires an export whose class resolves to /Script/Engine.DataTable and uses
 * the supported UObject property frame. Reads NumRows (>=0) at the frame's
 * native_tail_offset and reports the complete Data section offset/size. Row
 * values require the RowStruct schema and have no per-row length prefix, so
 * the section is reported opaque and is not decoded into rows.
 */
UASSET_API uasset_status uasset_package_decode_data_table_header(const uasset_package* package,
                                                     uint32_t export_index, int32_t* out_num_rows,
                                                     uint64_t* out_data_offset,
                                                     uint64_t* out_data_size,
                                                     uint8_t* out_is_opaque, uasset_error* error);

/** Asset export inspection report (classification, native blocks, opaque spans). */
typedef struct uasset_asset_export_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Asset family (uasset_asset_family). */
    uint32_t family;
    /** Nonzero when reflected tagged properties were framed. */
    uint8_t has_property_frame;
    /** Nonzero when native bytes precede the tagged property stream. */
    uint8_t has_native_prefix;
    /** Nonzero when the native prefix is unresolved and must be preserved opaque. */
    uint8_t has_opaque_native_prefix;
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
    uint8_t reserved;
    /** Material inline shader-map block count. */
    uint32_t shader_map_block_count;
    /** Number of top-level tagged properties in the export stream. */
    uint32_t tagged_property_count;
    /** DataTable NumRows when has_data_table_section is nonzero. */
    int32_t data_table_row_count;
    /** USoundWave native Flags word when has_sound_wave_flags is nonzero. */
    uint32_t sound_wave_flags;
    /** Complete export payload byte length. */
    uint64_t payload_size;
    /** Export payload offset of the tagged property stream. */
    uint64_t tagged_stream_offset;
    /** Tagged property stream length including its None terminator. */
    uint64_t tagged_stream_length;
    /** Export payload byte count of the native prefix before the tagged stream. */
    uint64_t native_prefix_size;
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
} uasset_asset_export_inspection;

/** Decoded UMaterialInstance native cached-data prefix. */
typedef struct uasset_material_instance_prefix_info {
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
} uasset_material_instance_prefix_info;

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
UASSET_API uasset_status uasset_material_instance_prefix_decode(uint8_t swapped, const uint8_t* data,
                                                    size_t size, uint8_t has_saved_cached_data_gate,
                                                    uasset_material_instance_prefix_info* out,
                                                    size_t* out_consumed, uasset_error* error);

/** Decoded material cached-data tagged struct stream range. */
typedef struct uasset_material_cached_stream_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when the saved-cached-data bool was read for the active gate. */
    uint8_t has_saved_cached_data;
    /** Decoded saved-cached-data bool value. */
    uint8_t saved_cached_data;
    /** Nonzero when a tagged struct stream follows the decoded bool. */
    uint8_t has_cached_stream;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Offset of the tagged struct stream relative to the input data start. */
    uint64_t cached_stream_offset;
    /** Byte length of the tagged struct stream including its None terminator. */
    uint64_t cached_stream_length;
} uasset_material_cached_stream_info;

/**
 * Decodes UMaterialInterface/UMaterialFunction cached-expression stream bounds.
 *
 * Input data starts at the native post-super position where the gated
 * bSavedCachedExpressionData bool32 is serialized. With a zero gate zero bytes
 * are consumed. Otherwise the strict bool32 is read; when true, the following
 * FMaterialCachedExpressionData SerializeItem tagged struct stream is parsed
 * with the package's tag versions and names to recover its exact self-delimiting
 * range. Trailing bytes after that stream are left unexamined. Outputs are
 * unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_material_interface_cached_stream(
    const uasset_package* package, const uint8_t* data, size_t size, uint8_t has_saved_cached_data_gate,
    uasset_material_cached_stream_info* out, size_t* out_consumed, uasset_error* error);

/**
 * Decodes UMaterialInstance cached-data stream bounds.
 *
 * Reads the gated bSavedCachedData bool32 and, when true, the following tagged
 * FMaterialInstanceCachedData SerializeItem stream. Static-permutation shader
 * resources and BasePropertyOverrides remain opaque/unspecified after the
 * stream and are left unexamined. Outputs are unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_material_instance_cached_stream(
    const uasset_package* package, const uint8_t* data, size_t size, uint8_t has_saved_cached_data_gate,
    uasset_material_cached_stream_info* out, size_t* out_consumed, uasset_error* error);

/**
 * Encodes the gated material saved-cached-data bool and optional cached stream.
 *
 * Inputs mirror the UMaterialInterface/Function and UMaterialInstance
 * cached-data native prefix layout. When the gate is clear no bytes are
 * serialized; the saved flag, stream bytes and size must then be zero/NULL.
 * When the gate applies a strict 4-byte generic bool is emitted; if true, the
 * caller-supplied serialized FMaterialCachedExpressionData/
 * FMaterialInstanceCachedData tagged struct stream must be nonempty, validate
 * as one exact nested tagged stream for the stored package versions/names and
 * is copied verbatim. When false no stream bytes may be supplied. Static
 * permutation resources and BasePropertyOverrides remain outside this record.
 * Outputs are unchanged on error; release out_data with uasset_buffer_release.
 */
UASSET_API uasset_status uasset_package_encode_material_cached_stream(
    const uasset_package* package, uint8_t has_saved_cached_data_gate, uint8_t saved_cached_data,
    const uint8_t* cached_struct_stream, size_t cached_struct_stream_size, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/**
 * Finds a material's named EditorOnlyData subobject export.
 *
 * The owning export must classify as UMaterialInterface, UMaterial, or
 * UMaterialFunction. A matching sibling export has the owner as its outer and
 * the ASCII case-insensitive object name `<OwnerName>EditorOnlyData`; the
 * matched export index is reported independently of the tagged Instanced
 * reference. Missing subobjects succeed with out_present == 0.
 */
UASSET_API uasset_status uasset_package_find_material_editor_only_data_export(const uasset_package* package,
                                                                  uint32_t material_export_index,
                                                                  uint8_t* out_present,
                                                                  uint32_t* out_export_index,
                                                                  uasset_error* error);

/**
 * Finds a named top-level reflected tagged property in an export.
 *
 * Matches the resolved property name (including any numeric suffix). On
 * success out_present is 1, out_ordinal receives the tag ordinal accepted by
 * uasset_package_decode_export_property_value, and out_info receives tag metadata.
 * Missing properties set out_present to 0 and leave other outputs unchanged.
 * This works for documented tagged fields across asset families (for example
 * AssetBundleData, WidgetTree/RootWidget/AllWidgets, BehaviorTree RootNode/
 * BlackboardAsset, BlackboardData Parent/Keys, InputAction Triggers/Modifiers,
 * InputMappingContext Mappings/DefaultKeyMappings).
 */
UASSET_API uasset_status uasset_package_find_asset_tagged_property(const uasset_package* package,
                                                       uint32_t export_index,
                                                       const char* property_name,
                                                       uint8_t* out_present, uint32_t* out_ordinal,
                                                       uasset_tagged_property_info* out_info,
                                                       uasset_error* error);

/** Opaque decoded UDataTable row framing. */
typedef struct uasset_data_table_rows uasset_data_table_rows;

/**
 * Decodes UDataTable rows (NumRows, row names, and exact tagged row-stream
 * boundaries) from a verified export payload.
 *
 * Each row is serialized as an FName followed by the RowStruct tagged struct
 * property stream (including its None terminator). The tagged stream is
 * self-delimiting and is parsed with the package's stored tag version rules,
 * so exact row boundaries are recovered without a schema; callers decode row
 * field values with uasset_package_decode_property_value on the returned stream
 * range or match a supplied struct schema with uasset_package_match_schema_properties.
 * Malformed counts, names or streams fail without returning a partial handle.
 */
UASSET_API uasset_status uasset_package_decode_data_table_rows(const uasset_package* package, uint32_t export_index,
                                                   uasset_data_table_rows** out_rows, uasset_error* error);

/** Returns the number of decoded rows, or 0 for NULL. */
UASSET_API uint32_t uasset_data_table_rows_count(const uasset_data_table_rows* rows);

/**
 * Copies one row's FName and export-payload-relative tagged stream range.
 *
 * The returned offset/length can be used directly in uasset_tagged_stream_range
 * with export_index and class_stream=0.
 */
UASSET_API uasset_status uasset_data_table_rows_get(const uasset_data_table_rows* rows, uint32_t index,
                                        uasset_name_ref* out_name, uint64_t* out_stream_offset,
                                        uint64_t* out_stream_length, uasset_error* error);

/** Releases a decoded row table. NULL is accepted. */
UASSET_API void uasset_data_table_rows_release(uasset_data_table_rows* rows);

/** Decoded UDataTable RowStruct tagged property identity. */
typedef struct uasset_data_table_row_struct_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Decoded RowStruct package index when has_property is nonzero and is_null is zero. */
    int32_t package_index;
    /** Zero-based ordinal of the RowStruct tag in the export's tagged stream. */
    uint32_t property_ordinal;
    /** Nonzero when a top-level RowStruct tagged property was present. */
    uint8_t has_property;
    /** Nonzero when RowStruct was the null object reference. */
    uint8_t is_null;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
} uasset_data_table_row_struct_info;

/**
 * Copies the decoded UDataTable RowStruct tagged property identity.
 *
 * RowStruct is a top-level object-reference property on UDataTable. Missing
 * RowStruct yields has_property == 0; a non-object-reference RowStruct fails
 * row decoding with UASSET_ERROR_UNSUPPORTED_OPERATION. Invalid arguments leave
 * out unchanged.
 */
UASSET_API uasset_status uasset_data_table_rows_get_row_struct(const uasset_data_table_rows* rows,
                                                   uasset_data_table_row_struct_info* out,
                                                   uasset_error* error);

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
UASSET_API uasset_status uasset_package_inspect_asset_export(const uasset_package* package, uint32_t export_index,
                                                 uasset_asset_export_inspection* out, uasset_error* error);

/**
 * Validates internal common export-region ordering and bounds of an inspection.
 *
 * Checks that a framed export has non-overlapping native-prefix, tagged-stream
 * and native-tail regions within payload_size, that reported opaque/DataTable
 * spans remain inside the payload, and that an unframed export is represented
 * as one complete opaque payload span. Returns UASSET_OK for a consistent report,
 * UASSET_ERROR_INVALID_ARGUMENT for NULL inspection, or
 * UASSET_ERROR_MALFORMED_STRUCTURE for inconsistent bounds/ordering.
 */
UASSET_API uasset_status uasset_asset_export_validate_layout(const uasset_asset_export_inspection* inspection,
                                                 uasset_error* error);

/**
 * Rejects cooked asset inspection results for uncooked-scope processing.
 *
 * Returns UASSET_ERROR_UNSUPPORTED_COOKED when a decoded cooked indicator is set
 * or a reported opaque native block is cooked-only; otherwise UASSET_OK. NULL
 * inspection returns UASSET_ERROR_INVALID_ARGUMENT.
 */
UASSET_API uasset_status uasset_asset_export_validate_uncooked(const uasset_asset_export_inspection* inspection,
                                                   uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_ASSETS_ASSET_TYPES_H */
