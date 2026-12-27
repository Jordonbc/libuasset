// SPDX-License-Identifier: MPL-2.0

#include "assets/asset_animation_decode.h"

#include <string>
#include <utility>

#include "core/parse_limits.h"
#include "format/binary_io.h"

namespace {

using libuasset::AnimCompressedFraming;
using libuasset::AnimTrackSkeletonPair;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::ValueResult;

constexpr const char* GSection = "asset-animation";
constexpr std::uint32_t GMaxListEntries = 1U << 20;
constexpr std::uint64_t GTrackMapEntryBytes = 8U;
constexpr std::uint64_t GNameRefWireBytes = 8U;
constexpr std::uint64_t GFStringMinimumWireBytes = 4U;

/** Builds one malformed-structure error attributed to this decoder. */
std::unexpected<Error> framing_error(const char* message, std::uint64_t offset, bool has_offset) {
    if (has_offset) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::malformed_structure, message, GSection, offset));
    }
    return std::unexpected(
        libuasset::make_error(ErrorCategory::malformed_structure, message, GSection));
}

} // namespace

ValueResult<AnimCompressedFraming>
libuasset::decode_anim_compressed_framing(bool swapped, std::span<const std::uint8_t> bytes,
                                          bool ddc_curve_names, bool has_bulk_flag_gate,
                                          const ParseLimits& limits) {
    BinaryReader reader(bytes, swapped);
    AnimCompressedFraming result;
    result.ddc_curve_names = ddc_curve_names;
    libuasset::Status status = reader.read_i32(result.compressed_raw_data_size);
    if (!status || result.compressed_raw_data_size < 0) {
        return framing_error("CompressedRawDataSize is invalid", 0U, false);
    }
    const std::size_t max_list_entries =
        bounded_limit(effective_max_entries(limits), GMaxListEntries);
    std::int32_t track_count = 0;
    status = reader.read_i32(track_count);
    if (!status || track_count < 0 || static_cast<std::uint32_t>(track_count) > max_list_entries) {
        return std::unexpected(libuasset::bounded_limit_error(
            ErrorCategory::malformed_structure, "Compressed track map count is invalid", GSection,
            reader.position(), "animation.framing", max_list_entries));
    }
    result.track_map_count = static_cast<std::uint32_t>(track_count);
    result.track_map_offset = reader.position();
    result.track_map_size =
        static_cast<std::uint64_t>(result.track_map_count) * GTrackMapEntryBytes;
    if (result.track_map_size > reader.remaining()) {
        return framing_error("Compressed track map is truncated", reader.position(), true);
    }
    result.track_pairs.reserve(static_cast<std::size_t>(result.track_map_count));
    for (std::int32_t index = 0; index < track_count; ++index) {
        AnimTrackSkeletonPair pair;
        status = reader.read_i32(pair.track_index);
        status = status ? reader.read_i32(pair.bone_tree_index) : status;
        if (!status) {
            return framing_error("Compressed track map entry is truncated", reader.position(),
                                 true);
        }
        result.track_pairs.push_back(pair);
    }

    result.curve_names_offset = reader.position();
    std::int32_t curve_count = 0;
    status = reader.read_i32(curve_count);
    if (!status || curve_count < 0 || static_cast<std::uint32_t>(curve_count) > max_list_entries) {
        return std::unexpected(libuasset::bounded_limit_error(
            ErrorCategory::malformed_structure, "Curve name count is invalid", GSection,
            reader.position(), "animation.framing", max_list_entries));
    }
    result.curve_count = static_cast<std::uint32_t>(curve_count);
    const std::uint64_t curve_name_entry_bytes =
        ddc_curve_names ? GFStringMinimumWireBytes : GNameRefWireBytes;
    const std::uint64_t curve_name_bytes =
        static_cast<std::uint64_t>(result.curve_count) * curve_name_entry_bytes;
    if (curve_name_bytes > reader.remaining()) {
        return framing_error("Curve name array is truncated", reader.position(), true);
    }
    if (ddc_curve_names) {
        result.curve_strings.reserve(static_cast<std::size_t>(result.curve_count));
        for (std::int32_t index = 0; index < curve_count; ++index) {
            ValueResult<libuasset::FString> curve_name = reader.read_fstring(limits);
            if (!curve_name) {
                return std::unexpected(curve_name.error());
            }
            result.curve_strings.push_back(curve_name->to_utf8());
        }
    } else {
        result.curve_name_refs.reserve(static_cast<std::size_t>(result.curve_count));
        for (std::int32_t index = 0; index < curve_count; ++index) {
            NameRef curve_name;
            status = reader.read_name_ref(curve_name);
            if (!status) {
                return framing_error("Curve name FName reference is truncated", reader.position(),
                                     true);
            }
            result.curve_name_refs.push_back(curve_name);
        }
    }
    result.curve_names_size = reader.position() - result.curve_names_offset;

    status = reader.read_i32(result.num_bytes);
    if (!status || result.num_bytes < 0) {
        return framing_error("Compressed NumBytes is invalid", reader.position(), true);
    }
    bool use_bulk = false;
    if (has_bulk_flag_gate) {
        result.has_bulk_data_flag = true;
        status = reader.read_bool32(use_bulk);
        if (!status) {
            return framing_error("bUseBulkDataForLoad bool is truncated or invalid",
                                 reader.position(), true);
        }
    }
    result.uses_bulk_data_for_load = use_bulk;
    result.header_end_offset = reader.position();
    result.consumed = result.header_end_offset;
    if (!use_bulk) {
        result.byte_stream_offset = reader.position();
        if (static_cast<std::uint64_t>(result.num_bytes) > reader.remaining()) {
            return framing_error("Inline compressed animation bytes are truncated",
                                 reader.position(), true);
        }
        return result;
    }
    result.byte_stream_offset = 0U;
    result.bulk_record_offset = result.header_end_offset;
    BulkRecordInfo record;
    ValueResult<std::size_t> record_size = decode_bulk_record(
        bytes.subspan(static_cast<std::size_t>(result.bulk_record_offset)), swapped, record);
    if (!record_size) {
        return std::unexpected(record_size.error());
    }
    result.has_bulk_record = true;
    result.bulk_record = record;
    result.bulk_record_size = *record_size;
    if (record.placement == BulkPlacement::inline_payload) {
        const std::uint64_t available =
            bytes.size() - result.bulk_record_offset - result.bulk_record_size;
        if (record.size_on_disk < 0 ||
            static_cast<std::uint64_t>(record.size_on_disk) > available) {
            return framing_error("Inline bulk payload size exceeds remaining data",
                                 result.bulk_record_offset + result.bulk_record_size, true);
        }
    }
    return result;
}
