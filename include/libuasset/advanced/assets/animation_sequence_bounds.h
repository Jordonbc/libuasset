#ifndef LIBUASSET_ADVANCED_ASSETS_ANIMATION_SEQUENCE_BOUNDS_H
#define LIBUASSET_ADVANCED_ASSETS_ANIMATION_SEQUENCE_BOUNDS_H

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Boundary flags for one compressed animation framing block. */
typedef enum uasset_anim_compressed_bounds_flag {
    /** Inline CompressedByteStream follows the framing header; byte_stream_size is its length. */
    UASSET_ANIM_COMPRESSED_BOUNDS_INLINE_STREAM = 1U << 0,
    /** A following FByteBulkData/FBulkData record was decoded on the bulk path. */
    UASSET_ANIM_COMPRESSED_BOUNDS_BULK_RECORD = 1U << 1,
    /** The decoded bulk record has an inline payload immediately after its header. */
    UASSET_ANIM_COMPRESSED_BOUNDS_BULK_INLINE_PAYLOAD = 1U << 2,
    /** Nonzero unparsed bytes follow the inline stream or bulk record/payload. */
    UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT = 1U << 3
} uasset_anim_compressed_bounds_flag;

/** Compressed-data framing metadata plus explicit opaque-tail boundaries. */
typedef struct uasset_anim_compressed_bounds_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_anim_compressed_bounds_flag bitmask. */
    uint32_t flags;
    /** Decoded existing framing-metadata header, with offsets relative to input start. */
    uasset_anim_compressed_header_info header;
    /** Inline CompressedByteStream byte length, or zero when the bulk path is used. */
    uint64_t byte_stream_size;
    /** Offset of the bulk record's inline payload when present, else zero. */
    uint64_t bulk_inline_payload_offset;
    /** Byte length of the bulk record's inline payload when present, else zero. */
    uint64_t bulk_inline_payload_size;
    /** Offset where unparsed codec/curve tail bytes begin. */
    uint64_t opaque_tail_offset;
    /** Unparsed tail byte count; codec-specific headers and curve payloads stay opaque. */
    uint64_t opaque_tail_size;
} uasset_anim_compressed_bounds_info;

/**
 * Decodes compressed animation framing and reports explicit opaque-tail bounds.
 *
 * Uses uasset_anim_compressed_header_decode for the documented FCompressedAnimSequence
 * framing (CompressedRawDataSize, track-map entries, DDC/indexed curve names,
 * NumBytes, optional bulk flag and FByteBulkData record). On the inline path,
 * opaque_tail_offset begins immediately after the NumBytes CompressedByteStream;
 * on a bulk path it begins after any inline bulk payload, or after the bulk
 * record for non-inline bulk placements. Those remaining bytes are the
 * codec-specific compressed-data-structure header and curve payload area, plus
 * any caller-supplied trailing bytes; they are never parsed, interpreted or
 * copied by this function. The platform-map branch is intentionally not
 * parsed because its per-entry opaque compressed-data boundaries are not
 * enumerated in the specifications.
 *
 * All offsets and sizes are relative to data start. On success out is
 * overwritten; on failure out remains unchanged. error may be NULL.
 *
 * @param swapped Nonzero when multi-byte fields use byte-swapped encoding.
 * @param data Input block bytes; may be NULL only when size is zero.
 * @param size Input byte count.
 * @param ddc_curve_names Nonzero for DDC FString curve names, zero for indexed FNames.
 * @param has_bulk_flag_gate Nonzero when bUseBulkDataForLoad follows NumBytes.
 * @param out Non-NULL destination bounds info.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/malformed-structure error.
 */
UASSET_API uasset_status uasset_anim_compressed_inspect_bounds(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uint8_t ddc_curve_names,
                                                   uint8_t has_bulk_flag_gate,
                                                   uasset_anim_compressed_bounds_info* out,
                                                   uasset_error* error);

/** UAnimSequence export compressed-data flag and framing boundaries. */
typedef struct uasset_anim_sequence_compressed_bounds_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** uasset_anim_compressed_bounds_flag bitmask from framing when present. */
    uint32_t flags;
    /** Nonzero when bSerializeCompressedData bool32 was present and decoded. */
    uint8_t has_compressed_data_flag;
    /** Decoded bSerializeCompressedData value. */
    uint8_t has_compressed_data;
    /** Nonzero when following compressed-data framing was decoded. */
    uint8_t has_framing;
    /** Reserved padding; zero. */
    uint8_t reserved;
    /** Export-payload offset of bSerializeCompressedData. */
    uint64_t flag_offset;
    /** Export-payload offset where the compressed framing block starts. */
    uint64_t compressed_data_offset;
    /** Framing and opaque-tail metadata relative to compressed_data_offset. */
    uasset_anim_compressed_bounds_info framing;
} uasset_anim_sequence_compressed_bounds_info;

/**
 * Inspects one UAnimSequence export's compressed-data gate and tail boundaries.
 *
 * Requires /Script/Engine.AnimSequence and the existing UObject property-frame
 * support. Reads bSerializeCompressedData at the native tail; when false,
 * reports the decoded flag and no framing. When true, delegates framing
 * validation to uasset_package_decode_anim_sequence_compressed and reports the
 * corresponding opaque-tail/bulk boundaries through uasset_anim_compressed_inspect_bounds.
 * Inline compressed bytes, codec headers and curve payloads remain untouched
 * and opaque. The platform-map branch is not interpreted: its entry layout and
 * opaque codec boundaries are not specified; callers must preserve/platform-map
 * bytes uninterpreted or reject schema-dependent work.
 *
 * On success out is overwritten; on failure out remains unchanged. error may
 * be NULL.
 *
 * @param package Non-NULL package handle.
 * @param export_index Export table index.
 * @param ddc_curve_names Nonzero for DDC FString curve names, zero for indexed FNames.
 * @param has_bulk_flag_gate Nonzero when bUseBulkDataForLoad follows NumBytes.
 * @param out Non-NULL destination bounds info.
 * @param error Optional structured error output.
 * @return UASSET_OK or an argument/unsupported/malformed error.
 */
UASSET_API uasset_status uasset_package_inspect_anim_sequence_compressed_bounds(
    const uasset_package* package, uint32_t export_index, uint8_t ddc_curve_names,
    uint8_t has_bulk_flag_gate, uasset_anim_sequence_compressed_bounds_info* out, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_ANIMATION_SEQUENCE_BOUNDS_H */
