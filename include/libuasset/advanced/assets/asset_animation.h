#ifndef LIBUASSET_ADVANCED_ASSETS_ASSET_ANIMATION_H
#define LIBUASSET_ADVANCED_ASSETS_ASSET_ANIMATION_H

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Curve-name wire storage form used by compressed animation data. */
typedef enum uasset_curve_name_storage {
    /** DDC data path: int32 count plus lowercased FStrings. */
    UASSET_CURVE_NAME_STORAGE_DDC_FSTRING = 1,
    /** Non-DDC path: int32 count plus indexed FName references. */
    UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME = 2
} uasset_curve_name_storage;

/** Decoded UAnimSequence compressed-data framing header. */
typedef struct uasset_anim_compressed_header_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** CompressedRawDataSize int32. */
    int32_t compressed_raw_data_size;
    /** Number of CompressedTrackToSkeletonMap entries. */
    uint32_t track_map_count;
    /** Number of curve name entries. */
    uint32_t curve_count;
    /** Curve-name wire storage form (uasset_curve_name_storage). */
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
    /** Nonzero when the following FByteBulkData record was decoded on the bulk path. */
    uint8_t has_bulk_record;
    /** Reserved padding; zero. */
    uint8_t reserved_bulk[7];
    /** Offset of the FByteBulkData record when has_bulk_record is nonzero. */
    uint64_t bulk_record_offset;
    /** Serialized byte length of the FByteBulkData record. */
    uint64_t bulk_record_size;
    /** Decoded FByteBulkData/FBulkData metadata record when has_bulk_record is nonzero. */
    uasset_bulk_record_info bulk_record;
} uasset_anim_compressed_header_info;

/**
 * Decodes UAnimSequence compressed-data framing prefix.
 *
 * Reads CompressedRawDataSize, raw track map entries, curve names, NumBytes
 * and the optional load-only bUseBulkDataForLoad bool32 when
 * has_bulk_flag_gate is set. When ddc_curve_names is nonzero, curve names are
 * an int32 count plus lowercased FStrings; otherwise they are an int32 count
 * plus indexed FName references. When bUseBulkDataForLoad is true, decodes the
 * following FByteBulkData record with the shared FBulkData decoder and reports
 * its offsets and metadata; the record is not reinterpreted and unsupported
 * compressed codec bytes are not guessed. Inline paths validate NumBytes
 * against remaining data before accepting; inline bulk payload adjacency is
 * similarly bounds-checked. The track map is reported as a raw wire range and
 * is not interpreted; use uasset_anim_compressed_data_decode when semantic track
 * pairs and curve names are needed. Inline byte stream bytes, codec headers and
 * type-dependent curve payloads remain opaque; consumed reports header bytes
 * before the byte stream/bulk record.
 */
UASSET_API uasset_status uasset_anim_compressed_header_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                  uint8_t ddc_curve_names,
                                                  uint8_t has_bulk_flag_gate,
                                                  uasset_anim_compressed_header_info* out,
                                                  size_t* out_consumed, uasset_error* error);

/** One decoded CompressedTrackToSkeletonMap entry. */
typedef struct uasset_anim_track_skeleton_pair {
    /** Compressed track index. */
    int32_t track_index;
    /** Skeleton bone-tree index targeted by the track. */
    int32_t bone_tree_index;
} uasset_anim_track_skeleton_pair;

/** Owned decoded animation compressed-data framing and semantic entries. */
typedef struct uasset_anim_compressed_data uasset_anim_compressed_data;

/**
 * Decodes animation compressed-data framing and semantic entries in one pass.
 *
 * Uses the same framing rules as uasset_anim_compressed_header_decode and fills
 * out_header plus an independent owned handle. The handle retains decoded
 * track pairs and either DDC FString curve names or indexed FName curve
 * references, so accessors do not rescan the input. Input bytes need not
 * outlive the handle. Inline stream bytes, codec headers and type-dependent
 * curve payloads remain opaque. On success the caller owns *out_data and must
 * release it with uasset_anim_compressed_data_release; out_header and out_data are
 * unchanged on failure. This decode entry point and its accessors are
 * ABI-affecting additions.
 */
UASSET_API uasset_status uasset_anim_compressed_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uint8_t ddc_curve_names, uint8_t has_bulk_flag_gate,
                                                uasset_anim_compressed_header_info* out_header,
                                                uasset_anim_compressed_data** out_data,
                                                uasset_error* error);

/** Returns the decoded track-pair count, or 0 for NULL. */
UASSET_API uint32_t uasset_anim_compressed_data_track_count(const uasset_anim_compressed_data* data);

/**
 * Copies one decoded CompressedTrackToSkeletonMap pair.
 *
 * Returns UASSET_ERROR_INVALID_ARGUMENT for NULL handle/output, out-of-range
 * index, or use after release. out_pair is unchanged on failure.
 */
UASSET_API uasset_status uasset_anim_compressed_data_get_track(const uasset_anim_compressed_data* data,
                                                   uint32_t index,
                                                   uasset_anim_track_skeleton_pair* out_pair,
                                                   uasset_error* error);

/** Returns the decoded curve-name count, or 0 for NULL. */
UASSET_API uint32_t uasset_anim_compressed_data_curve_count(const uasset_anim_compressed_data* data);

/**
 * Returns the decoded curve-name storage form (uasset_curve_name_storage), or 0
 * for NULL.
 */
UASSET_API uint32_t uasset_anim_compressed_data_curve_name_storage(const uasset_anim_compressed_data* data);

/**
 * Copies one DDC curve name as an owned UTF-8 string.
 *
 * Valid only when decoded storage is UASSET_CURVE_NAME_STORAGE_DDC_FSTRING; other
 * storage forms return UASSET_ERROR_UNSUPPORTED_OPERATION. On success out_name is
 * an independent library-owned string released with uasset_string_release and is
 * unaffected by releasing the handle. Invalid handle/index or wrong storage
 * leaves out_name unchanged.
 */
UASSET_API uasset_status uasset_anim_compressed_data_get_curve_string(const uasset_anim_compressed_data* data,
                                                          uint32_t index, uasset_string* out_name,
                                                          uasset_error* error);

/**
 * Copies one non-DDC indexed FName curve-name reference.
 *
 * Valid only when decoded storage is UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME;
 * other storage forms return UASSET_ERROR_UNSUPPORTED_OPERATION. Invalid
 * handle/output, out-of-range index or wrong storage leaves out_name
 * unchanged.
 */
UASSET_API uasset_status uasset_anim_compressed_data_get_curve_name_ref(const uasset_anim_compressed_data* data,
                                                            uint32_t index, uasset_name_ref* out_name,
                                                            uasset_error* error);

/**
 * Releases a decoded animation handle and all data it owns.
 *
 * NULL is accepted. Copies already returned by accessors remain valid until
 * released by their own owner contracts.
 */
UASSET_API void uasset_anim_compressed_data_release(uasset_anim_compressed_data* data);

/** Decoded UAnimSequence compressed-data selection and framing offsets. */
typedef struct uasset_anim_sequence_compressed_info {
    /** Size of this structure in bytes, set by the library. */
    uint32_t struct_size;
    /** Nonzero when bSerializeCompressedData bool was read from the native tail. */
    uint8_t has_compressed_data_flag;
    /** Decoded bSerializeCompressedData value. */
    uint8_t has_compressed_data;
    /** Reserved padding; zero. */
    uint8_t reserved[2];
    /** Export-payload offset of the bSerializeCompressedData bool32. */
    uint64_t flag_offset;
    /** Export-payload offset of the compressed block when has_compressed_data is set. */
    uint64_t compressed_data_offset;
    /** Decoded compressed framing header relative to compressed_data_offset. */
    uasset_anim_compressed_header_info header;
} uasset_anim_sequence_compressed_info;

/**
 * Decodes a UAnimSequence export's compressed-data gate and framing.
 *
 * Requires an export whose resolved class is /Script/Engine.AnimSequence and a
 * supported UObject property frame. Reads the post-super bSerializeCompressedData
 * bool32 at the frame's native tail offset. When false, reports the gated flag
 * and returns a null data handle with no further bytes read. When true, decodes
 * the following FCompressedAnimSequence compressed-data framing through NumBytes
 * with the caller-supplied DDC curve-name and FortniteMainBranch bulk-flag gates,
 * returning an owned semantic handle and export-relative block offset. Inline
 * compressed bytes and codec tails remain opaque and unexamined. Outputs are
 * unchanged on failure.
 */
UASSET_API uasset_status uasset_package_decode_anim_sequence_compressed(
    const uasset_package* package, uint32_t export_index, uint8_t ddc_curve_names,
    uint8_t has_bulk_flag_gate, uasset_anim_sequence_compressed_info* out_info,
    uasset_anim_compressed_data** out_data, uasset_error* error);

#ifdef __cplusplus
}
#endif

#endif /* LIBUASSET_ADVANCED_ASSETS_ASSET_ANIMATION_H */
