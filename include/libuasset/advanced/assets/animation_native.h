// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_ANIMATION_NATIVE_H
#define LIBUASSET_ADVANCED_ASSETS_ANIMATION_NATIVE_H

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

/** AnimationKeyFormat enum values. */
typedef enum uasset_anim_key_format {
    /** AKF_ConstantKeyLerp. */
    UASSET_ANIM_KEY_FORMAT_CONSTANT_KEY_LERP = 0,
    /** AKF_VariableKeyLerp. */
    UASSET_ANIM_KEY_FORMAT_VARIABLE_KEY_LERP = 1,
    /** AKF_PerTrackCompression. */
    UASSET_ANIM_KEY_FORMAT_PER_TRACK_COMPRESSION = 2
} uasset_anim_key_format;

/** AnimationCompressionFormat enum values used by compressed animation headers. */
typedef enum uasset_anim_compression_format {
    UASSET_ANIM_COMPRESSION_FORMAT_NONE = 0,
    UASSET_ANIM_COMPRESSION_FORMAT_FLOAT96_NO_W = 1,
    UASSET_ANIM_COMPRESSION_FORMAT_FIXED48_NO_W = 2,
    UASSET_ANIM_COMPRESSION_FORMAT_INTERVAL_FIXED32_NO_W = 3,
    UASSET_ANIM_COMPRESSION_FORMAT_FIXED32_NO_W = 4,
    UASSET_ANIM_COMPRESSION_FORMAT_FLOAT32_NO_W = 5,
    UASSET_ANIM_COMPRESSION_FORMAT_IDENTITY = 6
} uasset_anim_compression_format;

/** Compressed-codec structure selected for FCompressedAnimSequence. */
typedef enum uasset_anim_codec_kind {
    /** No codec structure follows the curve bytes. */
    UASSET_ANIM_CODEC_NONE = 0,
    /** FUECompressedAnimData header follows. */
    UASSET_ANIM_CODEC_UE_COMPRESSED = 1,
    /** FACLCompressedAnimDataBase header follows. */
    UASSET_ANIM_CODEC_ACL_BASE = 2,
    /** FACLDatabaseCompressedAnimData header follows. */
    UASSET_ANIM_CODEC_ACL_DATABASE = 3
} uasset_anim_codec_kind;

/** UAnimSequence compressed-data branch selector. */
typedef enum uasset_anim_sequence_branch {
    /** Framework < MoveCompressedAnimDataToTheDDC legacy NumBytes blob. */
    UASSET_ANIM_SEQUENCE_BRANCH_LEGACY_FRAMEWORK_BLOB = 0,
    /** Editor single-target compressed block. */
    UASSET_ANIM_SEQUENCE_BRANCH_EDITOR_SINGLE = 1,
    /** Cooked/non-editor singular internal compressed block. */
    UASSET_ANIM_SEQUENCE_BRANCH_COOKED_SINGLE = 2,
    /** Duplication/counting platform map branch. */
    UASSET_ANIM_SEQUENCE_BRANCH_PLATFORM_MAP = 3,
    /** Transacting branch (no compressed payload). */
    UASSET_ANIM_SEQUENCE_BRANCH_TRANSACTING = 4
} uasset_anim_sequence_branch;

/** Compressed curve codec selector. */
typedef enum uasset_anim_curve_codec_kind {
    UASSET_ANIM_CURVE_CODEC_UNIFORM_INDEXABLE = 1,
    UASSET_ANIM_CURVE_CODEC_UNIFORMLY_SAMPLED = 2,
    UASSET_ANIM_CURVE_CODEC_COMPRESSED_RICH_CURVE = 3,
    UASSET_ANIM_CURVE_CODEC_ACL_CURVE = 4
} uasset_anim_curve_codec_kind;

/** Decoded FUECompressedAnimData header metadata. */
typedef struct uasset_anim_compressed_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** ICompressedAnimData CompressedNumberOfKeys. */
    int32_t compressed_number_of_keys;
    /** Editor-only BoneCompressionErrorStats count when decoded. */
    uint32_t error_stats_count;
    /** AnimationKeyFormat byte value. */
    uint8_t key_encoding_format;
    /** AnimationCompressionFormat for translation. */
    uint8_t translation_format;
    /** AnimationCompressionFormat for rotation. */
    uint8_t rotation_format;
    /** AnimationCompressionFormat for scale. */
    uint8_t scale_format;
    /** CompressedTrackOffsets entry count. */
    uint32_t track_offset_count;
    /** CompressedScaleOffsets OffsetData entry count. */
    uint32_t scale_offset_count;
    /** CompressedScaleOffsets StripSize. */
    int32_t scale_strip_size;
    /** CompressedByteStream byte length, opaque bytes follow in input. */
    uint32_t byte_stream_size;
    /** Bytes of input consumed through StripSize. */
    uint64_t consumed;
} uasset_anim_compressed_data_info;

/**
 * Decodes FUECompressedAnimData header fields in documented order.
 *
 * The key payload bitstream remains opaque; only its length and header
 * metadata are reported. A non-empty BoneCompressionErrorStats array fails
 * closed because its per-entry layout is not statically specified.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param editor_non_filtered Nonzero to decode the editor-only error stats count.
 * @param out Receives decoded header metadata.
 * @param out_consumed Receives bytes consumed through StripSize.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_anim_native_compressed_data_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t editor_non_filtered,
    uasset_anim_compressed_data_info* out, size_t* out_consumed, uasset_error* error);

/**
 * Validates decoded/encoded FUECompressedAnimData header classification.
 *
 * Checks scalar ranges (nonnegative key count, valid key/component format
 * enums, StripSize equal to two) and clamps no fields. Offsets are validated
 * during decode; this entry point supports caller-built info structures.
 *
 * @param info Caller-supplied header metadata to validate.
 * @param error Optional structured error output.
 * @return UASSET_OK or UASSET_ERROR_INVALID_ARGUMENT for out-of-range fields.
 */
UASSET_API uasset_status uasset_anim_native_compressed_data_validate(
    const uasset_anim_compressed_data_info* info, uasset_error* error);

/** Decoded ACL compressed animation data wrapper fields. */
typedef struct uasset_anim_acl_compressed_data_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** ICompressedAnimData CompressedNumberOfKeys. */
    int32_t compressed_number_of_keys;
    /** Editor-only BoneCompressionErrorStats count when decoded. */
    uint32_t error_stats_count;
    /** Database variant SequenceNameHash when database_variant is nonzero. */
    uint32_t sequence_name_hash;
    /** Nonzero when bCompressionFailed was true. */
    uint8_t b_compression_failed;
    /** Nonzero for the database variant header. */
    uint8_t database_variant;
    /** Nonzero when editor-only CompressedClip bytes were decoded. */
    uint8_t has_compressed_clip;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** CompressedClip byte count when has_compressed_clip is nonzero. */
    uint64_t compressed_clip_size;
    /** Bytes consumed through the wrapper fields (excludes CompressedClip on encode). */
    uint64_t consumed;
} uasset_anim_acl_compressed_data_info;

/**
 * Decodes FACLCompressedAnimDataBase / FACLDatabaseCompressedAnimData fields.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param database_variant Nonzero to decode the database variant header.
 * @param editor_non_filtered Nonzero to decode the editor-only clip size.
 * @param out Receives decoded wrapper metadata.
 * @param out_consumed Receives bytes consumed through the wrapper fields.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_anim_native_acl_compressed_data_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t database_variant,
    uint8_t editor_non_filtered, uasset_anim_acl_compressed_data_info* out, size_t* out_consumed,
    uasset_error* error);

/**
 * Encodes ACL compressed animation data wrapper fields and opaque clip bytes.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param info Wrapper metadata to encode.
 * @param database_variant Nonzero to encode the database variant header.
 * @param editor_non_filtered Nonzero to encode the editor-only clip.
 * @param clip_bytes Opaque clip bytes; may be NULL when clip_size is zero.
 * @param clip_size Clip byte count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_anim_native_acl_compressed_data_encode(
    uint8_t swapped, const uasset_anim_acl_compressed_data_info* info, uint8_t database_variant,
    uint8_t editor_non_filtered, const uint8_t* clip_bytes, size_t clip_size, uint8_t** out_data,
    size_t* out_size, uasset_error* error);

/** CompressedRichCurve decoded container. */
typedef struct uasset_anim_rich_curve_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Rich-curve compression format byte (0..5). */
    uint8_t compression_format;
    /** Rich-curve key time format byte (0..1). */
    uint8_t key_time_format;
    /** Pre-infinity extrapolation byte (0..5). */
    uint8_t pre_infinity_extrap;
    /** Post-infinity extrapolation byte (0..5). */
    uint8_t post_infinity_extrap;
    /** NumKeys, or the constant value for empty/constant curves. */
    int32_t num_keys_or_constant;
    /** Stored key byte count (zero for empty/constant curves). */
    uint32_t num_bytes;
    /** Bytes of input consumed by the container. */
    uint64_t consumed;
} uasset_anim_rich_curve_info;

/**
 * Decodes one FCompressedRichCurve container; key bytes remain opaque.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded container metadata.
 * @param out_consumed Receives bytes consumed by the container.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_anim_native_rich_curve_decode(uint8_t swapped, const uint8_t* data,
                                                              size_t size,
                                                              uasset_anim_rich_curve_info* out,
                                                              size_t* out_consumed,
                                                              uasset_error* error);

/**
 * Encodes one FCompressedRichCurve container from header fields plus opaque key bytes.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param info Container header fields to encode.
 * @param key_bytes Opaque key bytes; may be NULL when key_size is zero.
 * @param key_size Key byte count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_anim_native_rich_curve_encode(
    uint8_t swapped, const uasset_anim_rich_curve_info* info, const uint8_t* key_bytes,
    size_t key_size, uint8_t** out_data, size_t* out_size, uasset_error* error);

/** Decoded FCompressedAnimSequence outer fields. */
typedef struct uasset_anim_compressed_sequence_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** CompressedRawDataSize int32 field. */
    int32_t compressed_raw_data_size;
    /** Number of CompressedTrackToIndex entries. */
    uint32_t track_map_count;
    /** Number of curve names. */
    uint32_t curve_count;
    /** NumBytes field for the compressed data. */
    int32_t num_bytes;
    /** Nonzero when the bulk-data flag field was present. */
    uint8_t has_bulk_data_flag;
    /** Nonzero when the bulk-data load flag was set. */
    uint8_t uses_bulk_data_for_load;
    /** Nonzero when a serialized bulk record was decoded. */
    uint8_t has_bulk_record;
    /** Nonzero when a codec header section was decoded. */
    uint8_t has_codec_data;
    /** Decoded bulk record metadata when has_bulk_record is nonzero. */
    uasset_bulk_record_info bulk_record;
    /** Payload-relative offset of the track map entries. */
    uint64_t track_map_offset;
    /** Payload-relative offset of the curve names. */
    uint64_t curve_names_offset;
    /** Payload-relative offset of the CompressedByteStream bytes. */
    uint64_t byte_stream_offset;
    /** Byte count of CompressedByteStream. */
    uint64_t byte_stream_size;
    /** Payload-relative offset of the curve bytes. */
    uint64_t curve_bytes_offset;
    /** Byte count of the curve bytes. */
    uint64_t curve_bytes_size;
    /** Payload-relative offset of the codec header section. */
    uint64_t codec_offset;
    /** Byte count of the codec header section. */
    uint64_t codec_size;
    /** Payload-relative offset of the opaque tail. */
    uint64_t opaque_tail_offset;
    /** Byte count of the opaque tail. */
    uint64_t opaque_tail_size;
    /** Bytes of input consumed by the decoded framing. */
    uint64_t consumed;
} uasset_anim_compressed_sequence_info;

/**
 * Decodes FCompressedAnimSequence::SerializeCompressedData outer framing.
 *
 * Decodes CompressedRawDataSize, track map bone-tree indices, DDC FString or
 * indexed FName curve names, NumBytes, optional bulk flag/bulk record,
 * BoneCodecDDCHandle, CurveCodecPath, NumCurveBytes and curve bytes. With a
 * UE codec it also decodes the FUECompressedAnimData header; ACL codec headers
 * decode their wrapper only. All remaining codec/curve payload bytes are
 * reported opaque at opaque_tail_offset and preserved unexamined.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param ddc_curve_names Nonzero when curve names are DDC FStrings.
 * @param has_bulk_flag_gate Nonzero when the bulk-data flag gate applies.
 * @param editor_non_filtered Nonzero to decode editor-only codec fields.
 * @param codec_kind uasset_anim_codec_kind value.
 * @param out Receives decoded outer framing metadata.
 * @param out_consumed Receives bytes consumed by the decoded framing.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_anim_native_sequence_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uint8_t ddc_curve_names,
    uint8_t has_bulk_flag_gate, uint8_t editor_non_filtered, uint32_t codec_kind,
    uasset_anim_compressed_sequence_info* out, size_t* out_consumed, uasset_error* error);

/** Description of one FIoHash + FCompressedAnimSequence platform-map entry. */
typedef struct uasset_anim_platform_entry_desc {
    /** Size of this structure in bytes, set to sizeof. */
    uint32_t struct_size;
    /** 20-byte FIoHash key. */
    uint8_t platform_hash[20];
    /** FCompressedAnimSequence bytes for this platform. */
    const uint8_t* sequence_data;
    /** Byte count of sequence_data. */
    size_t sequence_size;
} uasset_anim_platform_entry_desc;

/**
 * Encodes one FCompressedAnimSequence record from its opaque components.
 *
 * Caller supplies already-serialized track map entries, curve names, stream or
 * bulk record, codec bytes and curve bytes; field order is written verbatim
 * without codec interpretation. Used for platform-map entry construction.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param info Outer framing header fields to write.
 * @param track_map_bytes Serialized track-map entries; may be NULL when size is zero.
 * @param track_map_size Track-map byte count.
 * @param curve_names_bytes Serialized curve-name bytes; may be NULL when size is zero.
 * @param curve_names_size Curve-name byte count.
 * @param stream_bytes Serialized stream or bulk-record bytes; may be NULL when size is zero.
 * @param stream_size Stream byte count.
 * @param handle_bytes Serialized BoneCodecDDCHandle bytes; may be NULL when size is zero.
 * @param handle_size Handle byte count.
 * @param curve_path_bytes Serialized CurveCodecPath bytes; may be NULL when size is zero.
 * @param curve_path_size Curve-path byte count.
 * @param curve_bytes Serialized curve bytes; may be NULL when size is zero.
 * @param curve_bytes_size Curve byte count.
 * @param codec_bytes Serialized codec bytes; may be NULL when size is zero.
 * @param codec_size Codec byte count.
 * @param opaque_tail_bytes Opaque trailing bytes; may be NULL when size is zero.
 * @param opaque_tail_size Opaque-tail byte count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_anim_native_sequence_encode(
    uint8_t swapped, const uasset_anim_compressed_sequence_info* info,
    const uint8_t* track_map_bytes, size_t track_map_size, const uint8_t* curve_names_bytes,
    size_t curve_names_size, const uint8_t* stream_bytes, size_t stream_size,
    const uint8_t* handle_bytes, size_t handle_size, const uint8_t* curve_path_bytes,
    size_t curve_path_size, const uint8_t* curve_bytes, size_t curve_bytes_size,
    const uint8_t* codec_bytes, size_t codec_size, const uint8_t* opaque_tail_bytes,
    size_t opaque_tail_size, uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Encodes the UAnimSequence compressed-data selection block and opaque payload.
 *
 * Writes the legacy framework blob or bSerializeCompressedData bool plus the
 * supplied compressed payload bytes verbatim; no codec normalisation occurs.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param branch uasset_anim_sequence_branch value.
 * @param legacy_raw_data_only_flag Nonzero for the legacy raw-data-only flag.
 * @param serialize_compressed_data Nonzero when compressed data is indicated.
 * @param payload_bytes Opaque payload bytes; may be NULL when size is zero.
 * @param payload_size Payload byte count.
 * @param out_data Receives malloc-owned output released with uasset_buffer_release.
 * @param out_size Receives output byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding/allocation error.
 */
UASSET_API uasset_status uasset_anim_native_sequence_tail_encode(
    uint8_t swapped, uint32_t branch, uint8_t legacy_raw_data_only_flag,
    uint8_t serialize_compressed_data, const uint8_t* payload_bytes, size_t payload_size,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Decodes the UAnimInstance remote-migration packed flag byte.
 *
 * @param data Input byte; must be non-NULL.
 * @param size Input byte count.
 * @param out_update_animation_enabled Receives non-normalized UpdateAnimationEnabled bit.
 * @param out_uninitialized Receives non-normalized Uninitialized bit.
 * @param out_anim_graph_notifies Receives non-normalized AnimGraph notifies bit.
 * @param out_montage_notifies Receives non-normalized Montage notifies bit.
 * @param out_unknown_bits Receives unknown high flag bits.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_anim_native_instance_flags_decode(
    const uint8_t* data, size_t size, uint8_t* out_update_animation_enabled,
    uint8_t* out_uninitialized, uint8_t* out_anim_graph_notifies, uint8_t* out_montage_notifies,
    uint8_t* out_unknown_bits, uasset_error* error);

/**
 * Encodes the UAnimInstance remote-migration packed flag byte.
 *
 * @param update_animation_enabled Nonzero sets UpdateAnimationEnabled.
 * @param uninitialized Nonzero sets Uninitialized.
 * @param anim_graph_notifies Nonzero sets AnimGraph notifies.
 * @param montage_notifies Nonzero sets Montage notifies.
 * @param unknown_bits High flag bits preserved in the upper nibble.
 * @param out_byte Receives the packed flag byte.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/encoding error.
 */
UASSET_API uasset_status uasset_anim_native_instance_flags_encode(
    uint8_t update_animation_enabled, uint8_t uninitialized, uint8_t anim_graph_notifies,
    uint8_t montage_notifies, uint8_t unknown_bits, uint8_t* out_byte, uasset_error* error);

/** Decoded compressed curve codec outer framing summary. */
typedef struct uasset_anim_curve_codec_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_anim_curve_codec_kind value decoded. */
    uint32_t codec_kind;
    /** NumCurves field. */
    int32_t num_curves;
    /** NumSamples field. */
    int32_t num_samples;
    /** SampleRate float field. */
    float sample_rate;
    /** NumConstantCurves field. */
    int32_t num_constant_curves;
    /** Nonzero when ACL failure padding bytes were present. */
    uint8_t has_acl_failure_padding;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Bytes of input consumed by the codec framing. */
    uint64_t consumed;
} uasset_anim_curve_codec_info;

/**
 * Decodes compressed curve codec outer framing summary; payloads stay opaque.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param codec_kind uasset_anim_curve_codec_kind value.
 * @param num_curves Number of curves expected by the codec framing.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded codec summary metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_anim_native_curve_codec_inspect(
    uint8_t swapped, uint32_t codec_kind, int32_t num_curves, const uint8_t* data, size_t size,
    uasset_anim_curve_codec_info* out, uasset_error* error);

/**
 * Copies an owned copy of the opaque FAnimDDCDebugData tail string fields.
 */
typedef struct uasset_anim_ddc_debug_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Owner name FName index value. */
    int32_t owner_name_index;
    /** Owner name FName number value. */
    int32_t owner_name_number;
    /** Number of track entries reported by the array count. */
    uint32_t track_count;
    /** Nonzero when a track array count field was decoded. */
    uint8_t has_track_array_count;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Bytes of input consumed by the decoded fields. */
    uint64_t consumed;
} uasset_anim_ddc_debug_info;

/**
 * Decodes legacy FAnimDDCDebugData fields; track bytes remain opaque.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out Receives decoded DDC debug metadata.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_anim_native_ddc_debug_decode(uint8_t swapped, const uint8_t* data,
                                                             size_t size,
                                                             uasset_anim_ddc_debug_info* out,
                                                             uasset_error* error);

/**
 * Decodes UAnimStreamable bCooked bool and reports whether opaque cooked data
 * remains.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Pointer to input bytes; may be NULL when size is zero.
 * @param size Input byte count.
 * @param out_cooked Receives nonzero when bCooked is set.
 * @param out_opaque_offset Receives opaque tail offset (4 when cooked, else 0).
 * @param out_opaque_size Receives opaque tail byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_anim_native_streamable_decode(uint8_t swapped, const uint8_t* data,
                                                              size_t size, uint8_t* out_cooked,
                                                              uint64_t* out_opaque_offset,
                                                              uint64_t* out_opaque_size,
                                                              uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_ANIMATION_NATIVE_H */
