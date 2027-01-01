// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_ADVANCED_ASSETS_AUDIO_ASSETS_H
#define LIBUASSET_ADVANCED_ASSETS_AUDIO_ASSETS_H

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoded USoundWave native serialization tail.
 *
 * The input is the derived USoundWave native tail after Super and follows the
 * documented order: Flags, optional legacy compression FName, optional cue
 * points, raw/cooked payload branch, CompressedDataGuid and optional cooked
 * streamed-platform block. Cue points, payload branches and streamed data are
 * validated; their boundaries are reported by scalar offsets and sizes.
 */
typedef struct uasset_sound_wave_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Stored USoundWave Flags word. */
    uint32_t flags;
    /** Flag bits outside the documented low 5 bits, preserved. */
    uint32_t unknown_flags;
    /** Nonzero when bit 0 CookedFlag is set. */
    uint8_t is_cooked;
    /** Nonzero when bit 1 HasOwnerLoadingBehaviorFlag is set. */
    uint8_t has_owner_loading_behavior;
    /** Raw 3-bit LoadingBehavior value from bits 2..4. */
    uint8_t loading_behavior;
    /** Nonzero when unknown high flag bits are present. */
    uint8_t has_unknown_flags;
    /** Nonzero when the optional legacy compression FName was decoded. */
    uint8_t has_legacy_compression_name;
    /** Nonzero when cue-points/payload bytes remain between the prefix and GUID. */
    uint8_t has_opaque_payload;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Legacy compression FName index when present. */
    int32_t legacy_compression_index;
    /** Legacy compression FName number when present. */
    int32_t legacy_compression_number;
    /** Trailing CompressedDataGuid words in logical A..D order. */
    uint32_t compressed_data_guid_words[4];
    /** Start of cue points/native payload relative to the input start. */
    uint64_t cue_points_offset;
    /** Byte length of the cue-points/payload region before CompressedDataGuid. */
    uint64_t opaque_payload_size;
    /** Start of the decoded CompressedDataGuid relative to input start. */
    uint64_t compressed_data_guid_offset;
} uasset_sound_wave_native_info;

/**
 * Decodes the legacy uncooked USoundWave native tail without allocation.
 *
 * Flags are decoded with bits 0 (cooked), 1 (owner loading behavior flag), and
 * 2..4 (raw loading behavior); higher bits are preserved in unknown_flags.
 * The optional legacy compression FName is read when
 * has_legacy_compression_name is nonzero. Cue points are parsed when cooked.
 * The uncooked raw branch uses the legacy FByteBulkData record and the cooked
 * non-streaming branch validates FFormatContainer; CompressedDataGuid is read
 * after the payload branch, not from the end of input. Use
 * uasset_sound_wave_sequence_decode for explicit version/streaming gates.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Native tail bytes.
 * @param size Native tail byte count.
 * @param has_legacy_compression_name Nonzero when the old-version FName gate applies.
 * @param out Output native information.
 * @param out_consumed Receives the number of bytes consumed (equal to size).
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_sound_wave_native_decode(uint8_t swapped, const uint8_t* data,
                                                         size_t size,
                                                         uint8_t has_legacy_compression_name,
                                                         uasset_sound_wave_native_info* out,
                                                         size_t* out_consumed, uasset_error* error);

/** Explicit gates for decoding one full USoundWave native sequence. */
typedef struct uasset_sound_wave_sequence_options {
    /** Size of this structure in bytes; set to sizeof(uasset_sound_wave_sequence_options). */
    uint32_t struct_size;
    /** Nonzero when the old legacy compression FName gate applies. */
    uint8_t has_legacy_compression_name;
    /** Nonzero when cooking or loading a cooked archive serializes cue points. */
    uint8_t serialize_cue_points;
    /** Nonzero for the FEditorBulkData raw branch; clear for legacy FByteBulkData. */
    uint8_t use_editor_bulk_data;
    /** Nonzero when cooked payload uses FFormatContainer instead of streaming. */
    uint8_t streaming_disabled;
    /** Nonzero when the target platform supports streaming. */
    uint8_t supports_streaming;
    /** Nonzero when an object-reference collector skips the raw payload branch. */
    uint8_t object_reference_collector;
    /** Nonzero when the stored SoundWave is flagged for streaming. */
    uint8_t is_streaming_sound;
    /** Nonzero when the sound should stream on save. */
    uint8_t should_stream_sound;
    /** Nonzero when decoding a cooking save. */
    uint8_t cooking_save;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
} uasset_sound_wave_sequence_options;

/** Decoded USoundWave sequence boundaries and validated counts. */
typedef struct uasset_sound_wave_sequence_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Decoded native-tail fields and boundaries. */
    uasset_sound_wave_native_info native;
    /** Nonzero when cue points were serialized in this sequence. */
    uint8_t has_cue_points;
    /** Nonzero when the cooked format container branch was decoded. */
    uint8_t has_cooked_format_container;
    /** Nonzero when the uncooked raw payload branch was decoded. */
    uint8_t has_raw_payload;
    /** Nonzero when the cooked streamed-platform block was decoded. */
    uint8_t has_streamed_platform_data;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
    /** Number of decoded cue points. */
    uint64_t cue_point_count;
    /** Byte length of the serialized cue-point array. */
    uint64_t cue_points_size;
    /** Number of decoded format-container entries. */
    uint64_t format_count;
    /** Byte length of the serialized format container. */
    uint64_t cooked_format_container_size;
    /** Byte length of the serialized raw editor payload branch. */
    uint64_t raw_payload_size;
    /** Number of decoded streamed-platform chunks. */
    uint64_t streamed_chunk_count;
    /** Offset of the streamed-platform block relative to input start. */
    uint64_t streamed_platform_data_offset;
    /** Byte length of the serialized streamed-platform block. */
    uint64_t streamed_platform_data_size;
    /** Total bytes consumed (equal to input size). */
    uint64_t consumed;
} uasset_sound_wave_sequence_info;

/**
 * Decodes and validates the full USoundWave native sequence with explicit gates.
 *
 * Accepts non-streaming raw/cooked layouts and the cooked streaming layout where
 * CompressedDataGuid precedes FStreamedAudioPlatformData. Trailing bytes after
 * the documented sequence are rejected.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Native sequence bytes.
 * @param size Native sequence byte count.
 * @param options Explicit version and streaming gates.
 * @param out Output sequence information.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status
uasset_sound_wave_sequence_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                  const uasset_sound_wave_sequence_options* options,
                                  uasset_sound_wave_sequence_info* out, uasset_error* error);

/**
 * Rejects a cooked USoundWave native record for uncooked-scope processing.
 *
 * @param info Decoded native information.
 * @param error Optional structured error output.
 * @return UASSET_OK when CookedFlag is clear, or UASSET_ERROR_UNSUPPORTED_COOKED.
 */
UASSET_API uasset_status
uasset_sound_wave_validate_uncooked(const uasset_sound_wave_native_info* info, uasset_error* error);

/**
 * Decoded USoundCue structured native prefix and opaque tail boundary.
 *
 * The optional prefix consists of FStripDataFlags and the editor-only
 * SoundCueGraph object reference when the caller's UE4 gate applies. The
 * remaining bytes are reported opaque; FirstNode and cue graph tagged
 * properties are not parsed here.
 */
typedef struct uasset_sound_cue_native_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when strip flags and the non-stripped SoundCueGraph reference were present. */
    uint8_t has_strip_and_graph;
    /** Stored GlobalStripFlags byte when present. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte when present. */
    uint8_t class_strip_flags;
    /** Nonzero when bytes remain after the structured prefix. */
    uint8_t has_opaque_tail;
    /** Reserved padding; zero. */
    uint8_t reserved[4];
    /** Editor-only SoundCueGraph object reference when present. */
    int32_t sound_cue_graph_ref;
    /** Offset where opaque trailing bytes begin. */
    uint64_t opaque_tail_offset;
    /** Byte count of opaque trailing bytes. */
    uint64_t opaque_tail_size;
} uasset_sound_cue_native_info;

/**
 * Decodes the USoundCue structured prefix and reports the opaque tail.
 *
 * When has_strip_and_graph_gate is zero, consumes no bytes and reports no
 * structured prefix. When nonzero, reads two strip-flag bytes and reads the
 * editor-only SoundCueGraph object reference only when GlobalStripFlags bit 0
 * (EditorOnly) is clear. Tagged properties and remaining bytes stay opaque.
 *
 * @param swapped Nonzero for byte-swapped fields.
 * @param data Input bytes.
 * @param size Input byte count.
 * @param has_strip_and_graph_gate Nonzero when the UE4 strip/graph gate applies.
 * @param out Output native composition.
 * @param out_consumed Receives the consumed prefix byte count.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed error.
 */
UASSET_API uasset_status uasset_sound_cue_native_decode(uint8_t swapped, const uint8_t* data,
                                                        size_t size,
                                                        uint8_t has_strip_and_graph_gate,
                                                        uasset_sound_cue_native_info* out,
                                                        size_t* out_consumed, uasset_error* error);

/** Documented audio asset composition for USoundWave/USoundCue/USoundBase. */
typedef struct uasset_audio_asset_composition {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (SOUND_WAVE, SOUND_CUE, or SOUND_BASE). */
    uint32_t family;
    /** Nonzero when the class writes documented derived native fields. */
    uint8_t has_native_prefix;
    /** Nonzero when the class carries reflected tagged properties. */
    uint8_t has_tagged_properties;
    /** Nonzero when cue-point framing follows the USoundWave prefix. */
    uint8_t has_cue_points_boundary;
    /** Nonzero when the uncooked USoundWave branch uses editor bulk payloads. */
    uint8_t has_editor_bulk_payload;
    /** Nonzero when USoundWave carries a trailing CompressedDataGuid. */
    uint8_t has_compressed_data_guid;
    /** Nonzero when USoundCue requires a caller-selected strip/graph gate. */
    uint8_t requires_sound_cue_gate;
    /** Nonzero when cooked waveform data is rejected for uncooked scope. */
    uint8_t reject_if_cooked;
    /** Reserved padding; zero. */
    uint8_t reserved;
} uasset_audio_asset_composition;

/**
 * Classifies one documented audio asset path and describes its composition.
 *
 * Only exact /Script/Engine.SoundWave, SoundCue and SoundBase paths are
 * accepted; other paths return UASSET_ERROR_UNSUPPORTED_OPERATION.
 *
 * @param class_path NUL-terminated class path.
 * @param out Output composition.
 * @param error Optional structured error output.
 * @return UASSET_OK, UASSET_ERROR_INVALID_ARGUMENT, or UASSET_ERROR_UNSUPPORTED_OPERATION.
 */
UASSET_API uasset_status uasset_audio_asset_classify(const char* class_path,
                                                     uasset_audio_asset_composition* out,
                                                     uasset_error* error);

/** Package-bound audio export inspection result. */
typedef struct uasset_audio_export_inspection {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_asset_family value (SOUND_WAVE, SOUND_CUE, or SOUND_BASE). */
    uint32_t family;
    /** Nonzero when the reflected property frame was parsed. */
    uint8_t has_tagged_properties;
    /** Nonzero when native bytes follow the property frame. */
    uint8_t has_native_tail;
    /** Nonzero when USoundWave native fields were decoded. */
    uint8_t has_sound_wave_native;
    /** Nonzero when USoundCue native fields were decoded. */
    uint8_t has_sound_cue_native;
    /** Nonzero when SoundBase has unexpected trailing native bytes. */
    uint8_t has_unexpected_native_tail;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Number of top-level tagged properties in the export stream. */
    uint32_t tagged_property_count;
    /** Export payload offset of the tagged property stream. */
    uint64_t tagged_stream_offset;
    /** Tagged property stream length including its terminator. */
    uint64_t tagged_stream_length;
    /** Export payload offset where the derived native tail starts. */
    uint64_t native_tail_offset;
    /** Byte length of the derived native tail. */
    uint64_t native_tail_size;
    /** Decoded USoundWave native fields when has_sound_wave_native is nonzero. */
    uasset_sound_wave_native_info sound_wave;
    /** Decoded USoundCue native fields when has_sound_cue_native is nonzero. */
    uasset_sound_cue_native_info sound_cue;
} uasset_audio_export_inspection;

/**
 * Inspects one package export whose class is USoundWave, USoundCue, or
 * USoundBase.
 *
 * The reflected property frame is parsed with existing bounded readers. The
 * native tail after the property frame/lazy-GUID marker is decoded according
 * to the audio class composition: USoundWave flags/legacy compression/opaque
 * cue-payload boundary/trailing CompressedDataGuid, USoundCue optional
 * strip+graph prefix, or USoundBase no-native composition. Unresolved cue
 * points, editor bulk payloads, streamed platform data and tagged property
 * values remain opaque and are not interpreted.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export index.
 * @param has_legacy_compression_name Nonzero for the old USoundWave FName gate.
 * @param has_sound_cue_strip_and_graph Nonzero for the UE4 SoundCue gate.
 * @param out Output inspection.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed/unsupported error.
 */
UASSET_API uasset_status uasset_package_inspect_audio_export(const uasset_package* package,
                                                             uint32_t export_index,
                                                             uint8_t has_legacy_compression_name,
                                                             uint8_t has_sound_cue_strip_and_graph,
                                                             uasset_audio_export_inspection* out,
                                                             uasset_error* error);

/**
 * Description of one uncooked USoundWave export payload to encode.
 *
 * Flags preserve the stored bits and may not set the CookedFlag bit. The
 * optional legacy compression FName is emitted only when the caller gate is
 * set. The editor-payload region is validated against the package version's
 * legacy FByteBulkData or FEditorBulkData branch and re-encoded in canonical
 * order; CompressedDataGuid is emitted after it. Streamed/cooked platform data
 * is refused.
 */
typedef struct uasset_sound_wave_export_write_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_sound_wave_export_write_desc). */
    uint32_t struct_size;
    /** Reflected top-level tagged property stream; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
    /** Stored USoundWave Flags word; CookedFlag must be clear. */
    uint32_t flags;
    /** Nonzero when the old legacy compression FName gate applies. */
    uint8_t has_legacy_compression_name;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Legacy compression FName when the gate is set. */
    uasset_name_ref legacy_compression_name;
    /** Trailing CompressedDataGuid words A..D in logical order. */
    uint32_t compressed_data_guid_words[4];
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
    /** Raw editor-payload branch bytes; may be NULL when size is zero. */
    const uint8_t* opaque_payload;
    /** Byte count of opaque_payload. */
    size_t opaque_payload_size;
} uasset_sound_wave_export_write_desc;

/**
 * Encodes one documented uncooked USoundWave export payload.
 *
 * Emits reflected tagged properties, the lazy marker and the documented
 * USoundWave native order: Flags, optional legacy compression FName, validated
 * raw editor payload branch and CompressedDataGuid. Nonzero CookedFlag or
 * cooked streamed-data scope is refused; unknown high flag bits are preserved
 * verbatim. Outputs remain unchanged on failure. Release out_data with
 * uasset_buffer_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_sound_wave_export_payload(
    const uasset_package* package, const uasset_sound_wave_export_write_desc* desc,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

/**
 * Description of one USoundCue export payload to encode.
 *
 * Under the caller-selected UE4 strip/graph gate the derived native prefix is
 * FStripDataFlags followed by the SoundCueGraph object reference; otherwise no
 * structured prefix is emitted. Any remaining bytes after the prefix are
 * opaque and preserved verbatim; FirstNode/cue graph tagged properties travel
 * in the reflected stream.
 */
typedef struct uasset_sound_cue_export_write_desc {
    /** Size of this structure in bytes; set to sizeof(uasset_sound_cue_export_write_desc). */
    uint32_t struct_size;
    /** Reflected top-level tagged property stream; NULL means an empty stream. */
    const uasset_property_stream_desc* stream;
    /** Stored GlobalStripFlags byte, preserved verbatim. */
    uint8_t global_strip_flags;
    /** Stored ClassStripFlags byte, preserved verbatim. */
    uint8_t class_strip_flags;
    /** Nonzero when the old UE4 strip/SoundCueGraph gate applies. */
    uint8_t has_strip_and_graph_gate;
    /** Nonzero when the export is a class default object (no lazy marker). */
    uint8_t is_class_default_object;
    /** Nonzero when the lazy-object marker carries a nonzero GUID. */
    uint8_t has_lazy_guid;
    /** Reserved padding; zero. */
    uint8_t reserved[3];
    /** Editor-only SoundCueGraph package index when the gate applies. */
    int32_t sound_cue_graph_ref;
    /** Lazy GUID words in native host order; all zero when has_lazy_guid is zero. */
    uint32_t lazy_guid_words[4];
    /** Opaque trailing native bytes; may be NULL when size is zero. */
    const uint8_t* opaque_tail;
    /** Byte count of opaque_tail. */
    size_t opaque_tail_size;
} uasset_sound_cue_export_write_desc;

/**
 * Encodes one USoundCue export payload with documented optional prefix.
 *
 * Rejects fields supplied while their strip/graph gate is clear, invalid flag
 * bytes, forbidden package states and malformed framing. Opaque trailing bytes
 * are copied unchanged. Outputs remain unchanged on failure; release out_data
 * with uasset_buffer_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_encode_sound_cue_export_payload(
    const uasset_package* package, const uasset_sound_cue_export_write_desc* desc,
    uint8_t** out_data, size_t* out_size, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_AUDIO_ASSETS_H */
