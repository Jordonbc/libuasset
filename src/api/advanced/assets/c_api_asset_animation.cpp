#include <libuasset/advanced/assets/asset_animation.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_animation_decode.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include <libuasset/advanced/property/object_properties.h>

struct lu_anim_compressed_data {
    std::vector<lu_anim_track_skeleton_pair> track_pairs;
    std::vector<std::string> curve_strings;
    std::vector<lu_name_ref> curve_name_refs;
    std::uint32_t curve_count = 0U;
    lu_curve_name_storage curve_name_storage = LU_CURVE_NAME_STORAGE_DDC_FSTRING;
};

namespace {

using libuasset::AnimCompressedFraming;
using libuasset::AnimTrackSkeletonPair;
using libuasset::NameRef;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-animation";
constexpr const char* GAnimSequenceClassPath = "/Script/Engine.AnimSequence";

/** Builds the owned semantic handle from decoded framing. */
std::unique_ptr<lu_anim_compressed_data> build_handle(const AnimCompressedFraming& framing,
                                                      bool ddc_curve_names) {
    std::unique_ptr<lu_anim_compressed_data> handle(new lu_anim_compressed_data());
    handle->curve_name_storage =
        ddc_curve_names ? LU_CURVE_NAME_STORAGE_DDC_FSTRING : LU_CURVE_NAME_STORAGE_INDEXED_FNAME;
    handle->curve_count = framing.curve_count;
    handle->track_pairs.reserve(framing.track_pairs.size());
    for (const AnimTrackSkeletonPair& pair : framing.track_pairs) {
        lu_anim_track_skeleton_pair output_pair;
        output_pair.track_index = pair.track_index;
        output_pair.bone_tree_index = pair.bone_tree_index;
        handle->track_pairs.push_back(output_pair);
    }
    if (ddc_curve_names) {
        handle->curve_strings = framing.curve_strings;
    } else {
        handle->curve_name_refs.reserve(framing.curve_name_refs.size());
        for (const NameRef& name : framing.curve_name_refs) {
            lu_name_ref output_name;
            output_name.index = name.index;
            output_name.number = name.number;
            handle->curve_name_refs.push_back(output_name);
        }
    }
    return handle;
}

/** Maps internal bulk placement to its public enum value. */
std::uint32_t public_bulk_placement(libuasset::BulkPlacement placement) noexcept {
    switch (placement) {
    case libuasset::BulkPlacement::none:
        return LU_BULK_PLACEMENT_NONE;
    case libuasset::BulkPlacement::inline_payload:
        return LU_BULK_PLACEMENT_INLINE;
    case libuasset::BulkPlacement::end_of_package:
        return LU_BULK_PLACEMENT_END_OF_PACKAGE;
    case libuasset::BulkPlacement::separate_file:
        return LU_BULK_PLACEMENT_SEPARATE_FILE;
    case libuasset::BulkPlacement::workspace_domain:
        return LU_BULK_PLACEMENT_WORKSPACE_DOMAIN;
    case libuasset::BulkPlacement::unknown:
        return LU_BULK_PLACEMENT_UNKNOWN;
    }
    return LU_BULK_PLACEMENT_UNKNOWN;
}

/** Copies internal framing fields into the public header structure. */
void fill_header(const AnimCompressedFraming& framing, lu_anim_compressed_header_info* out) {
    std::memset(out, 0, sizeof(*out));
    out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
    out->compressed_raw_data_size = framing.compressed_raw_data_size;
    out->track_map_count = framing.track_map_count;
    out->curve_count = framing.curve_count;
    out->curve_name_storage = framing.ddc_curve_names
                                  ? static_cast<std::uint32_t>(LU_CURVE_NAME_STORAGE_DDC_FSTRING)
                                  : static_cast<std::uint32_t>(LU_CURVE_NAME_STORAGE_INDEXED_FNAME);
    out->num_bytes = framing.num_bytes;
    out->has_bulk_data_flag = framing.has_bulk_data_flag ? 1U : 0U;
    out->uses_bulk_data_for_load = framing.uses_bulk_data_for_load ? 1U : 0U;
    out->track_map_offset = framing.track_map_offset;
    out->track_map_size = framing.track_map_size;
    out->curve_names_offset = framing.curve_names_offset;
    out->curve_names_size = framing.curve_names_size;
    out->byte_stream_offset = framing.byte_stream_offset;
    out->header_end_offset = framing.header_end_offset;
    out->has_bulk_record = framing.has_bulk_record ? 1U : 0U;
    out->bulk_record_offset = framing.bulk_record_offset;
    out->bulk_record_size = framing.bulk_record_size;
    if (framing.has_bulk_record) {
        out->bulk_record.struct_size = static_cast<std::uint32_t>(sizeof(out->bulk_record));
        out->bulk_record.flags = framing.bulk_record.flags;
        out->bulk_record.element_count = framing.bulk_record.element_count;
        out->bulk_record.size_on_disk = framing.bulk_record.size_on_disk;
        out->bulk_record.offset = framing.bulk_record.offset;
        out->bulk_record.has_bad_data_version = framing.bulk_record.has_bad_data_version ? 1U : 0U;
        out->bulk_record.bad_data_version = framing.bulk_record.bad_data_version;
        out->bulk_record.has_duplicate = framing.bulk_record.has_duplicate ? 1U : 0U;
        out->bulk_record.duplicate_flags = framing.bulk_record.duplicate_flags;
        out->bulk_record.duplicate_size_on_disk = framing.bulk_record.duplicate_size_on_disk;
        out->bulk_record.duplicate_offset = framing.bulk_record.duplicate_offset;
        out->bulk_record.placement = public_bulk_placement(framing.bulk_record.placement);
        out->bulk_record.is_compressed = framing.bulk_record.is_compressed ? 1U : 0U;
        out->bulk_record.has_unknown_flags = framing.bulk_record.has_unknown_flags ? 1U : 0U;
    }
}

/** Decodes shared input after public argument validation. */
ValueResult<AnimCompressedFraming>
decode_input(uint8_t swapped, const uint8_t* data, size_t size, uint8_t ddc_curve_names,
             uint8_t has_bulk_flag_gate,
             const libuasset::ParseLimits& limits = libuasset::ParseLimits{}) {
    return libuasset::decode_anim_compressed_framing(
        swapped != 0U, std::span<const std::uint8_t>(data, static_cast<std::size_t>(size)),
        ddc_curve_names != 0U, has_bulk_flag_gate != 0U, limits);
}

} // namespace

lu_status lu_anim_compressed_header_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                           uint8_t ddc_curve_names, uint8_t has_bulk_flag_gate,
                                           lu_anim_compressed_header_info* out,
                                           size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const ValueResult<AnimCompressedFraming> framing =
                decode_input(swapped, data, size, ddc_curve_names, has_bulk_flag_gate);
            if (!framing) {
                return set_error(error, framing.error());
            }
            lu_anim_compressed_header_info result;
            fill_header(*framing, &result);
            *out = result;
            *out_consumed = static_cast<size_t>(framing->consumed);
            return LU_OK;
        },
        GSection, "Unexpected animation compressed header decode failure");
}

lu_status lu_anim_compressed_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                         uint8_t ddc_curve_names, uint8_t has_bulk_flag_gate,
                                         lu_anim_compressed_header_info* out_header,
                                         lu_anim_compressed_data** out_data, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_header == nullptr || out_data == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            ValueResult<AnimCompressedFraming> framing =
                decode_input(swapped, data, size, ddc_curve_names, has_bulk_flag_gate);
            if (!framing) {
                return set_error(error, framing.error());
            }
            std::unique_ptr<lu_anim_compressed_data> handle =
                build_handle(*framing, ddc_curve_names != 0U);
            lu_anim_compressed_header_info header;
            fill_header(*framing, &header);
            *out_header = header;
            *out_data = handle.release();
            return LU_OK;
        },
        GSection, "Unexpected animation compressed data decode failure");
}

uint32_t lu_anim_compressed_data_track_count(const lu_anim_compressed_data* data) {
    return data == nullptr ? 0U : static_cast<std::uint32_t>(data->track_pairs.size());
}

lu_status lu_anim_compressed_data_get_track(const lu_anim_compressed_data* data, uint32_t index,
                                            lu_anim_track_skeleton_pair* out_pair,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (data == nullptr || out_pair == nullptr || index >= data->track_pairs.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle, track index and output are required", GSection);
            }
            *out_pair = data->track_pairs[index];
            return LU_OK;
        },
        GSection, "Unexpected animation track pair read failure");
}

uint32_t lu_anim_compressed_data_curve_count(const lu_anim_compressed_data* data) {
    return data == nullptr ? 0U : data->curve_count;
}

uint32_t lu_anim_compressed_data_curve_name_storage(const lu_anim_compressed_data* data) {
    return data == nullptr ? 0U : static_cast<std::uint32_t>(data->curve_name_storage);
}

lu_status lu_anim_compressed_data_get_curve_string(const lu_anim_compressed_data* data,
                                                   uint32_t index, lu_string* out_name,
                                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (data == nullptr || out_name == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            if (data->curve_name_storage != LU_CURVE_NAME_STORAGE_DDC_FSTRING) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Curve names use indexed FName references", GSection);
            }
            if (index >= data->curve_strings.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Curve name index is out of range", GSection);
            }
            return make_lu_string(data->curve_strings[index], out_name, error);
        },
        GSection, "Unexpected animation curve string read failure");
}

lu_status lu_anim_compressed_data_get_curve_name_ref(const lu_anim_compressed_data* data,
                                                     uint32_t index, lu_name_ref* out_name,
                                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (data == nullptr || out_name == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            if (data->curve_name_storage != LU_CURVE_NAME_STORAGE_INDEXED_FNAME) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Curve names use DDC FStrings", GSection);
            }
            if (index >= data->curve_name_refs.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Curve name index is out of range", GSection);
            }
            *out_name = data->curve_name_refs[index];
            return LU_OK;
        },
        GSection, "Unexpected animation curve name reference read failure");
}

void lu_anim_compressed_data_release(lu_anim_compressed_data* data) {
    delete data;
}

lu_status lu_package_decode_anim_sequence_compressed(const lu_package* package,
                                                     uint32_t export_index, uint8_t ddc_curve_names,
                                                     uint8_t has_bulk_flag_gate,
                                                     lu_anim_sequence_compressed_info* out_info,
                                                     lu_anim_compressed_data** out_data,
                                                     lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr || out_data == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (!libuasset::package_ascii_name_equal(*class_path, GAnimSequenceClassPath)) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.AnimSequence", GSection);
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            lu_tagged_property_list* list = nullptr;
            const lu_status discovery = lu_package_read_export_properties(
                const_cast<lu_package*>(package), export_index, &frame, &list, error);
            if (discovery != LU_OK) {
                return discovery;
            }
            lu_tagged_property_list_release(list);
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            constexpr std::size_t kBoolBytes = 4U;
            if (frame.native_tail_offset > payload.size() ||
                payload.size() - frame.native_tail_offset < kBoolBytes) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "AnimSequence bSerializeCompressedData is truncated", GSection);
            }
            libuasset::BinaryReader reader(
                payload.subspan(static_cast<std::size_t>(frame.native_tail_offset)),
                source.byte_swapped);
            bool compressed = false;
            if (!reader.read_bool32(compressed)) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "AnimSequence bSerializeCompressedData is invalid", GSection);
            }
            lu_anim_sequence_compressed_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.has_compressed_data_flag = 1U;
            result.has_compressed_data = compressed ? 1U : 0U;
            result.flag_offset = frame.native_tail_offset;
            if (!compressed) {
                *out_info = result;
                *out_data = nullptr;
                return LU_OK;
            }
            const uint64_t data_offset = frame.native_tail_offset + kBoolBytes;
            const std::uint8_t* data = payload.data() + static_cast<std::size_t>(data_offset);
            const size_t data_size = payload.size() - static_cast<std::size_t>(data_offset);
            ValueResult<AnimCompressedFraming> framing =
                decode_input(source.byte_swapped ? 1U : 0U, data, data_size, ddc_curve_names,
                             has_bulk_flag_gate, source.limits);
            if (!framing) {
                return set_error(error, framing.error());
            }
            result.compressed_data_offset = data_offset;
            fill_header(*framing, &result.header);
            std::unique_ptr<lu_anim_compressed_data> handle =
                build_handle(*framing, ddc_curve_names != 0U);
            *out_info = result;
            *out_data = handle.release();
            return LU_OK;
        },
        GSection, "Unexpected AnimSequence compressed-data decode failure");
}
