// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_bulk_record_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "assets/asset_animation_decode.h"
#include "assets/asset_wire_codecs.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include <libuasset/advanced/property/object_properties.h>

struct uasset_anim_compressed_data {
    std::vector<uasset_anim_track_skeleton_pair> track_pairs;
    std::vector<std::string> curve_strings;
    std::vector<uasset_name_ref> curve_name_refs;
    std::uint32_t curve_count = 0U;
    uasset_curve_name_storage curve_name_storage = UASSET_CURVE_NAME_STORAGE_DDC_FSTRING;
};

namespace {

using libuasset::AnimCompressedFraming;
using libuasset::AnimTrackSkeletonPair;
using libuasset::NameRef;
using libuasset::ValueResult;
using libuasset::c_api_detail::bulk_record_fits_public;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::public_bulk_record;
using libuasset::c_api_detail::set_bounded_error;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "asset-animation";
constexpr const char* GAnimSequenceClassPath = "/Script/Engine.AnimSequence";

/** Builds the owned semantic handle from decoded framing. */
std::unique_ptr<uasset_anim_compressed_data> build_handle(const AnimCompressedFraming& framing,
                                                          bool ddc_curve_names) {
    std::unique_ptr<uasset_anim_compressed_data> handle(new uasset_anim_compressed_data());
    handle->curve_name_storage = ddc_curve_names ? UASSET_CURVE_NAME_STORAGE_DDC_FSTRING
                                                 : UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME;
    handle->curve_count = framing.curve_count;
    handle->track_pairs.reserve(framing.track_pairs.size());
    for (const AnimTrackSkeletonPair& pair : framing.track_pairs) {
        uasset_anim_track_skeleton_pair output_pair;
        output_pair.track_index = pair.track_index;
        output_pair.bone_tree_index = pair.bone_tree_index;
        handle->track_pairs.push_back(output_pair);
    }
    if (ddc_curve_names) {
        handle->curve_strings = framing.curve_strings;
    } else {
        handle->curve_name_refs.reserve(framing.curve_name_refs.size());
        for (const NameRef& name : framing.curve_name_refs) {
            uasset_name_ref output_name;
            output_name.index = name.index;
            output_name.number = name.number;
            handle->curve_name_refs.push_back(output_name);
        }
    }
    return handle;
}

/** Copies internal framing fields into the public header structure. */
bool fill_header(const AnimCompressedFraming& framing, uasset_anim_compressed_header_info* out) {
    std::memset(out, 0, sizeof(*out));
    out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
    out->compressed_raw_data_size = framing.compressed_raw_data_size;
    out->track_map_count = framing.track_map_count;
    out->curve_count = framing.curve_count;
    out->curve_name_storage =
        framing.ddc_curve_names
            ? static_cast<std::uint32_t>(UASSET_CURVE_NAME_STORAGE_DDC_FSTRING)
            : static_cast<std::uint32_t>(UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME);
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
        if (!bulk_record_fits_public(framing.bulk_record)) {
            return false;
        }
        out->bulk_record = public_bulk_record(framing.bulk_record);
    }
    return true;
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

uasset_status uasset_anim_compressed_header_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uint8_t ddc_curve_names,
                                                   uint8_t has_bulk_flag_gate,
                                                   uasset_anim_compressed_header_info* out,
                                                   size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed header decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            const ValueResult<AnimCompressedFraming> framing =
                decode_input(swapped, data, size, ddc_curve_names, has_bulk_flag_gate);
            if (!framing) {
                return set_error(error, framing.error());
            }
            uasset_anim_compressed_header_info result;
            if (!fill_header(*framing, &result)) {
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Duplicate size exceeds int32 in animation bulk record",
                                         GSection);
            }
            *out = result;
            *out_consumed = static_cast<size_t>(framing->consumed);
            return UASSET_OK;
        });
}

uasset_status uasset_anim_compressed_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uint8_t ddc_curve_names,
                                                 uint8_t has_bulk_flag_gate,
                                                 uasset_anim_compressed_header_info* out_header,
                                                 uasset_anim_compressed_data** out_data,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed data decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_header == nullptr || out_data == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            ValueResult<AnimCompressedFraming> framing =
                decode_input(swapped, data, size, ddc_curve_names, has_bulk_flag_gate);
            if (!framing) {
                return set_error(error, framing.error());
            }
            std::unique_ptr<uasset_anim_compressed_data> handle =
                build_handle(*framing, ddc_curve_names != 0U);
            uasset_anim_compressed_header_info header;
            if (!fill_header(*framing, &header)) {
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Duplicate size exceeds int32 in animation bulk record",
                                         GSection);
            }
            *out_header = header;
            *out_data = handle.release();
            return UASSET_OK;
        });
}

uint32_t uasset_anim_compressed_data_track_count(const uasset_anim_compressed_data* data) {
    return data == nullptr ? 0U : static_cast<std::uint32_t>(data->track_pairs.size());
}

uasset_status uasset_anim_compressed_data_get_track(const uasset_anim_compressed_data* data,
                                                    uint32_t index,
                                                    uasset_anim_track_skeleton_pair* out_pair,
                                                    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation track pair read failure", [&]() -> uasset_status {
            if (data == nullptr || out_pair == nullptr || index >= data->track_pairs.size()) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Handle, track index and output are required", GSection);
            }
            *out_pair = data->track_pairs[index];
            return UASSET_OK;
        });
}

uint32_t uasset_anim_compressed_data_curve_count(const uasset_anim_compressed_data* data) {
    return data == nullptr ? 0U : data->curve_count;
}

uint32_t uasset_anim_compressed_data_curve_name_storage(const uasset_anim_compressed_data* data) {
    return data == nullptr ? 0U : static_cast<std::uint32_t>(data->curve_name_storage);
}

uasset_status uasset_anim_compressed_data_get_curve_string(const uasset_anim_compressed_data* data,
                                                           uint32_t index, uasset_string* out_name,
                                                           uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation curve string read failure", [&]() -> uasset_status {
            if (data == nullptr || out_name == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Handle and output are required", GSection);
            }
            if (data->curve_name_storage != UASSET_CURVE_NAME_STORAGE_DDC_FSTRING) {
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Curve names use indexed FName references", GSection);
            }
            if (index >= data->curve_strings.size()) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Curve name index is out of range", GSection);
            }
            return make_uasset_string(data->curve_strings[index], out_name, error);
        });
}

uasset_status
uasset_anim_compressed_data_get_curve_name_ref(const uasset_anim_compressed_data* data,
                                               uint32_t index, uasset_name_ref* out_name,
                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation curve name reference read failure",
        [&]() -> uasset_status {
            if (data == nullptr || out_name == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Handle and output are required", GSection);
            }
            if (data->curve_name_storage != UASSET_CURVE_NAME_STORAGE_INDEXED_FNAME) {
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Curve names use DDC FStrings", GSection);
            }
            if (index >= data->curve_name_refs.size()) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Curve name index is out of range", GSection);
            }
            *out_name = data->curve_name_refs[index];
            return UASSET_OK;
        });
}

void uasset_anim_compressed_data_release(uasset_anim_compressed_data* data) {
    delete data;
}

uasset_status uasset_package_decode_anim_sequence_compressed(
    const uasset_package* package, uint32_t export_index, uint8_t ddc_curve_names,
    uint8_t has_bulk_flag_gate, uasset_anim_sequence_compressed_info* out_info,
    uasset_anim_compressed_data** out_data, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected AnimSequence compressed-data decode failure",
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_data == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.size()) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (!libuasset::package_ascii_name_equal(*class_path, GAnimSequenceClassPath)) {
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Export class is not /Script/Engine.AnimSequence",
                                         GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            uasset_tagged_property_list_release(list);
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return set_bounded_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                         "Export payload is unavailable", GSection);
            }
            constexpr std::size_t kBoolBytes = 4U;
            if (frame.native_tail_offset > payload.size() ||
                payload.size() - frame.native_tail_offset < kBoolBytes) {
                return set_bounded_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                         "AnimSequence bSerializeCompressedData is truncated",
                                         GSection);
            }
            const ValueResult<bool> compressed_flag =
                libuasset::asset_wire::decode_anim_sequence_compressed_flag(
                    source.byte_swapped,
                    payload.subspan(static_cast<std::size_t>(frame.native_tail_offset)), GSection);
            if (!compressed_flag) {
                return set_bounded_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                         "AnimSequence bSerializeCompressedData is invalid",
                                         GSection);
            }
            const bool compressed = *compressed_flag;
            uasset_anim_sequence_compressed_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<uint32_t>(sizeof(result));
            result.has_compressed_data_flag = 1U;
            result.has_compressed_data = compressed ? 1U : 0U;
            result.flag_offset = frame.native_tail_offset;
            if (!compressed) {
                *out_info = result;
                *out_data = nullptr;
                return UASSET_OK;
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
            if (!fill_header(*framing, &result.header)) {
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Duplicate size exceeds int32 in animation bulk record",
                                         GSection);
            }
            std::unique_ptr<uasset_anim_compressed_data> handle =
                build_handle(*framing, ddc_curve_names != 0U);
            *out_info = result;
            *out_data = handle.release();
            return UASSET_OK;
        });
}
