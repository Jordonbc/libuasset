// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_types.h"
#include "package/bulk_data.h"

namespace libuasset {

/** Semantic CompressedTrackToSkeletonMap entry decoded from the wire. */
struct AnimTrackSkeletonPair {
    /** Compressed track index. */
    std::int32_t track_index = 0;
    /** Skeleton bone-tree index targeted by the track. */
    std::int32_t bone_tree_index = 0;
};

/** Decoded UAnimSequence compressed-data framing and semantic entries. */
struct AnimCompressedFraming {
    /** CompressedRawDataSize header field. */
    std::int32_t compressed_raw_data_size = 0;
    /** Number of CompressedTrackToSkeletonMap entries. */
    std::uint32_t track_map_count = 0;
    /** Number of curve name entries. */
    std::uint32_t curve_count = 0;
    /** True when curve names use lowercased FStrings; false for indexed FNames. */
    bool ddc_curve_names = false;
    /** NumBytes inline compressed byte-stream length. */
    std::int32_t num_bytes = 0;
    /** True when a bulk-data flag gate was present. */
    bool has_bulk_data_flag = false;
    /** True when bUseBulkDataForLoad selected the bulk record path. */
    bool uses_bulk_data_for_load = false;
    /** True when the following FByteBulkData record was decoded. */
    bool has_bulk_record = false;
    /** Decoded FByteBulkData/FBulkData metadata record on the bulk path. */
    BulkRecordInfo bulk_record;
    /** Offset of the FByteBulkData record when has_bulk_record is true. */
    std::uint64_t bulk_record_offset = 0;
    /** Serialized byte length of the FByteBulkData record. */
    std::uint64_t bulk_record_size = 0;
    /** Offset of the raw CompressedTrackToSkeletonMap entry bytes. */
    std::uint64_t track_map_offset = 0;
    /** Byte length of the raw CompressedTrackToSkeletonMap entries. */
    std::uint64_t track_map_size = 0;
    /** Offset of the curve-name count. */
    std::uint64_t curve_names_offset = 0;
    /** Byte length of the curve-name count and entries. */
    std::uint64_t curve_names_size = 0;
    /** Offset where the inline byte stream begins, or 0 for the bulk path. */
    std::uint64_t byte_stream_offset = 0;
    /** Offset immediately after the decoded framing header. */
    std::uint64_t header_end_offset = 0;
    /** Number of input bytes consumed by the framing header. */
    std::uint64_t consumed = 0;
    /** Decoded semantic track-map pairs. */
    std::vector<AnimTrackSkeletonPair> track_pairs;
    /** Decoded DDC curve names converted to UTF-8. */
    std::vector<std::string> curve_strings;
    /** Decoded non-DDC curve-name FName references. */
    std::vector<NameRef> curve_name_refs;
};

/**
 * Decodes UAnimSequence compressed-data framing in a single pass.
 *
 * Reads CompressedRawDataSize, every CompressedTrackToSkeletonMap pair, curve
 * names in either supported storage form, NumBytes and the optional bulk flag.
 * Inline stream bytes and codec payloads are validated only for presence of
 * NumBytes and remain opaque; consumed reports header bytes before the stream.
 *
 * @param swapped True when multi-byte header fields are byte-swapped.
 * @param bytes Caller-owned input buffer.
 * @param ddc_curve_names True for lowercased FString names, false for indexed FNames.
 * @param has_bulk_flag_gate True when bUseBulkDataForLoad follows NumBytes.
 * @param limits Configured parsing limits for list counts and FString values.
 * @return Decoded framing and owned semantic entries, or a parse error.
 */
ValueResult<AnimCompressedFraming>
decode_anim_compressed_framing(bool swapped, std::span<const std::uint8_t> bytes,
                               bool ddc_curve_names, bool has_bulk_flag_gate,
                               const ParseLimits& limits = ParseLimits{});

} // namespace libuasset
