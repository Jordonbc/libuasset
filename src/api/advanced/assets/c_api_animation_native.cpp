// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_native.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_bulk_record_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "assets/animation_native_conformance.h"
#include "format/binary_io.h"

namespace {

using libuasset::AnimAclCompressedData;
using libuasset::AnimCodecKind;
using libuasset::AnimCompressedDataHeader;
using libuasset::AnimCompressedDataOptions;
using libuasset::AnimCompressedRichCurve;
using libuasset::AnimCompressedSequence;
using libuasset::AnimCompressedSequenceOptions;
using libuasset::AnimCompressionFormat;
using libuasset::AnimCurveCodecKind;
using libuasset::AnimCurveCodecOptions;
using libuasset::AnimCurveCodecStream;
using libuasset::AnimDdcDebugTail;
using libuasset::AnimInstanceRemoteFlags;
using libuasset::AnimKeyFormat;
using libuasset::AnimSequenceBranch;
using libuasset::AnimSequenceCompressedTail;
using libuasset::AnimSequenceCompressedTailOptions;
using libuasset::AnimStreamableTail;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::public_bulk_record;
using libuasset::c_api_detail::publish_uasset_bytes;
using libuasset::c_api_detail::set_bounded_error;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "animation-native";

std::span<const std::uint8_t> span_of(const uint8_t* data, size_t size) {
    return data == nullptr ? std::span<const std::uint8_t>()
                           : std::span<const std::uint8_t>(data, size);
}

} // namespace

uasset_status uasset_anim_native_compressed_data_decode(uint8_t swapped, const uint8_t* data,
                                                        size_t size, uint8_t editor_non_filtered,
                                                        uasset_anim_compressed_data_info* out,
                                                        size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed data decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            AnimCompressedDataOptions options;
            options.editor_non_filtered = editor_non_filtered != 0U;
            const ValueResult<AnimCompressedDataHeader> decoded =
                libuasset::decode_anim_compressed_data_header(swapped != 0U, span_of(data, size),
                                                              options, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_anim_compressed_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.compressed_number_of_keys = decoded->compressed_number_of_keys;
            result.error_stats_count = decoded->error_stats_count;
            result.key_encoding_format = static_cast<std::uint8_t>(decoded->key_encoding_format);
            result.translation_format = static_cast<std::uint8_t>(decoded->translation_format);
            result.rotation_format = static_cast<std::uint8_t>(decoded->rotation_format);
            result.scale_format = static_cast<std::uint8_t>(decoded->scale_format);
            result.track_offset_count =
                static_cast<std::uint32_t>(decoded->compressed_track_offsets.size());
            result.scale_offset_count =
                static_cast<std::uint32_t>(decoded->compressed_scale_offsets.size());
            result.scale_strip_size = decoded->scale_strip_size;
            result.byte_stream_size =
                static_cast<std::uint32_t>(decoded->compressed_byte_stream.size());
            result.consumed = decoded->consumed;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        });
}

uasset_status
uasset_anim_native_compressed_data_validate(const uasset_anim_compressed_data_info* info,
                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed data validate failure",
        [&]() -> uasset_status {
            if (info == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Info is required",
                                         GSection);
            }
            if (info->compressed_number_of_keys < 0 || info->key_encoding_format > 2U ||
                info->translation_format > 6U || info->rotation_format > 6U ||
                info->scale_format > 6U || info->scale_strip_size != 2) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Compressed data header fields are out of range",
                                         GSection);
            }
            return UASSET_OK;
        });
}

uasset_status
uasset_anim_native_acl_compressed_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t database_variant, uint8_t editor_non_filtered,
                                              uasset_anim_acl_compressed_data_info* out,
                                              size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ACL animation compressed data decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            AnimCompressedDataOptions options;
            options.editor_non_filtered = editor_non_filtered != 0U;
            const ValueResult<AnimAclCompressedData> decoded =
                libuasset::decode_anim_acl_compressed_data(
                    swapped != 0U, span_of(data, size), database_variant != 0U, options, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_anim_acl_compressed_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.compressed_number_of_keys = decoded->compressed_number_of_keys;
            result.error_stats_count = decoded->error_stats_count;
            result.sequence_name_hash = decoded->sequence_name_hash;
            result.b_compression_failed = decoded->b_compression_failed ? 1U : 0U;
            result.database_variant = database_variant != 0U ? 1U : 0U;
            result.has_compressed_clip = decoded->has_compressed_clip ? 1U : 0U;
            result.compressed_clip_size = decoded->compressed_clip.size();
            result.consumed = decoded->consumed;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_acl_compressed_data_encode(
    uint8_t swapped, const uasset_anim_acl_compressed_data_info* info, uint8_t database_variant,
    uint8_t editor_non_filtered, const uint8_t* clip_bytes, size_t clip_size, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ACL animation compressed data encode failure",
        [&]() -> uasset_status {
            if (info == nullptr || out_data == nullptr || out_size == nullptr ||
                (clip_bytes == nullptr && clip_size != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Info, outputs and clip bytes are required", GSection);
            }
            AnimAclCompressedData data;
            data.compressed_number_of_keys = info->compressed_number_of_keys;
            data.error_stats_count = info->error_stats_count;
            data.b_compression_failed = info->b_compression_failed != 0U;
            data.sequence_name_hash = info->sequence_name_hash;
            data.has_compressed_clip = editor_non_filtered != 0U && clip_bytes != nullptr;
            const std::span<const std::uint8_t> clip = span_of(clip_bytes, clip_size);
            data.compressed_clip.assign(clip.begin(), clip.end());
            AnimCompressedDataOptions options;
            options.editor_non_filtered = editor_non_filtered != 0U;
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_anim_acl_compressed_data(
                    swapped != 0U, data, database_variant != 0U, options, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "Buffer allocation failed",
                                        GSection, error);
        });
}

uasset_status uasset_anim_native_rich_curve_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uasset_anim_rich_curve_info* out,
                                                   size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed rich curve decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            const ValueResult<AnimCompressedRichCurve> decoded =
                libuasset::decode_anim_compressed_rich_curve(swapped != 0U, span_of(data, size),
                                                             libuasset::ParseLimits{}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_anim_rich_curve_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.compression_format = decoded->compression_format;
            result.key_time_format = decoded->key_time_format;
            result.pre_infinity_extrap = decoded->pre_infinity_extrap;
            result.post_infinity_extrap = decoded->post_infinity_extrap;
            result.num_keys_or_constant = decoded->num_keys_or_constant;
            result.num_bytes = static_cast<std::uint32_t>(decoded->compressed_keys.size());
            result.consumed = decoded->consumed;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_rich_curve_encode(uint8_t swapped,
                                                   const uasset_anim_rich_curve_info* info,
                                                   const uint8_t* key_bytes, size_t key_size,
                                                   uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed rich curve encode failure",
        [&]() -> uasset_status {
            if (info == nullptr || out_data == nullptr || out_size == nullptr ||
                (key_bytes == nullptr && key_size != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Info, outputs and key bytes are required", GSection);
            }
            AnimCompressedRichCurve curve;
            curve.compression_format = info->compression_format;
            curve.key_time_format = info->key_time_format;
            curve.pre_infinity_extrap = info->pre_infinity_extrap;
            curve.post_infinity_extrap = info->post_infinity_extrap;
            curve.num_keys_or_constant = info->num_keys_or_constant;
            curve.compressed_keys.assign(key_bytes, key_bytes + key_size);
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_anim_compressed_rich_curve(swapped != 0U, curve,
                                                             libuasset::ParseLimits{}, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "Buffer allocation failed",
                                        GSection, error);
        });
}

uasset_status uasset_anim_native_sequence_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uint8_t ddc_curve_names,
                                                 uint8_t has_bulk_flag_gate,
                                                 uint8_t editor_non_filtered, uint32_t codec_kind,
                                                 uasset_anim_compressed_sequence_info* out,
                                                 size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed sequence decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            if (codec_kind > UASSET_ANIM_CODEC_ACL_DATABASE) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Codec kind is invalid", GSection);
            }
            AnimCompressedSequenceOptions options;
            options.swapped = swapped != 0U;
            options.ddc_curve_names = ddc_curve_names != 0U;
            options.has_bulk_flag_gate = has_bulk_flag_gate != 0U;
            options.editor_non_filtered = editor_non_filtered != 0U;
            options.codec_kind = static_cast<AnimCodecKind>(codec_kind);
            const std::span<const std::uint8_t> bytes = span_of(data, size);
            const ValueResult<AnimCompressedSequence> decoded =
                libuasset::decode_anim_compressed_sequence(bytes, options, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_anim_compressed_sequence_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.compressed_raw_data_size = decoded->compressed_raw_data_size;
            result.track_map_count =
                static_cast<std::uint32_t>(decoded->track_map_bone_tree_indices.size());
            result.curve_count = static_cast<std::uint32_t>(options.ddc_curve_names
                                                                ? decoded->curve_strings.size()
                                                                : decoded->curve_name_refs.size());
            result.num_bytes = decoded->num_bytes;
            result.has_bulk_data_flag = decoded->has_bulk_flag_gate ? 1U : 0U;
            result.uses_bulk_data_for_load = decoded->uses_bulk_data ? 1U : 0U;
            result.has_bulk_record = decoded->has_bulk_record ? 1U : 0U;
            result.has_codec_data = decoded->has_codec_data ? 1U : 0U;
            if (decoded->has_bulk_record) {
                result.bulk_record = public_bulk_record(decoded->bulk_record);
            }
            result.track_map_offset = decoded->track_map_offset;
            result.curve_names_offset = decoded->curve_names_offset;
            result.byte_stream_offset = decoded->byte_stream_offset;
            result.byte_stream_size = decoded->byte_stream_size;
            result.curve_bytes_offset = decoded->curve_bytes_offset;
            result.curve_bytes_size = decoded->curve_bytes_size;
            result.codec_offset = decoded->codec_offset;
            result.codec_size = decoded->codec_size;
            result.opaque_tail_offset = decoded->codec_offset + decoded->codec_size;
            result.opaque_tail_size = decoded->opaque_codec_tail.size();
            result.consumed = decoded->consumed;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_sequence_encode(
    uint8_t swapped, const uasset_anim_compressed_sequence_info* info,
    const uint8_t* track_map_bytes, size_t track_map_size, const uint8_t* curve_names_bytes,
    size_t curve_names_size, const uint8_t* stream_bytes, size_t stream_size,
    const uint8_t* handle_bytes, size_t handle_size, const uint8_t* curve_path_bytes,
    size_t curve_path_size, const uint8_t* curve_bytes, size_t curve_bytes_size,
    const uint8_t* codec_bytes, size_t codec_size, const uint8_t* opaque_tail_bytes,
    size_t opaque_tail_size, uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation compressed sequence encode failure",
        [&]() -> uasset_status {
            if (info == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Info and outputs are required", GSection);
            }
            libuasset::BinaryWriter writer(swapped != 0U);
            writer.write_i32(info->compressed_raw_data_size);
            writer.write_bytes(span_of(track_map_bytes, track_map_size));
            writer.write_bytes(span_of(curve_names_bytes, curve_names_size));
            writer.write_i32(info->num_bytes);
            if (info->has_bulk_data_flag != 0U) {
                writer.write_bool32(info->uses_bulk_data_for_load != 0U);
            }
            writer.write_bytes(span_of(stream_bytes, stream_size));
            writer.write_bytes(span_of(handle_bytes, handle_size));
            writer.write_bytes(span_of(curve_path_bytes, curve_path_size));
            writer.write_i32(static_cast<std::int32_t>(curve_bytes_size));
            writer.write_bytes(span_of(curve_bytes, curve_bytes_size));
            writer.write_bytes(span_of(codec_bytes, codec_size));
            writer.write_bytes(span_of(opaque_tail_bytes, opaque_tail_size));
            const std::vector<std::uint8_t> encoded_bytes = writer.take_bytes();
            return publish_uasset_bytes(encoded_bytes, out_data, out_size,
                                        "Buffer allocation failed", GSection, error);
        });
}

uasset_status uasset_anim_native_sequence_tail_encode(uint8_t swapped, uint32_t branch,
                                                      uint8_t legacy_raw_data_only_flag,
                                                      uint8_t serialize_compressed_data,
                                                      const uint8_t* payload_bytes,
                                                      size_t payload_size, uint8_t** out_data,
                                                      size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation sequence tail encode failure",
        [&]() -> uasset_status {
            if (out_data == nullptr || out_size == nullptr ||
                (payload_bytes == nullptr && payload_size != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Outputs and payload are required", GSection);
            }
            if (branch > UASSET_ANIM_SEQUENCE_BRANCH_TRANSACTING) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Sequence branch is invalid", GSection);
            }
            AnimSequenceCompressedTail tail;
            tail.serialize_compressed_data = serialize_compressed_data != 0U;
            AnimSequenceCompressedTailOptions options;
            options.swapped = swapped != 0U;
            options.branch = static_cast<AnimSequenceBranch>(branch);
            options.legacy_raw_data_only_flag = legacy_raw_data_only_flag != 0U;
            if (options.branch == AnimSequenceBranch::legacy_framework_blob) {
                tail.legacy_num_bytes = static_cast<std::int32_t>(payload_size);
                const std::span<const std::uint8_t> legacy = span_of(payload_bytes, payload_size);
                tail.legacy_bytes.assign(legacy.begin(), legacy.end());
                const ValueResult<std::vector<std::uint8_t>> encoded =
                    libuasset::encode_anim_sequence_compressed_tail(tail, options, GSection);
                if (!encoded) {
                    return set_error(error, encoded.error());
                }
                return publish_uasset_bytes(*encoded, out_data, out_size,
                                            "Buffer allocation failed", GSection, error);
            }
            libuasset::BinaryWriter writer(swapped != 0U);
            const bool writes_payload =
                options.branch != AnimSequenceBranch::transacting && tail.serialize_compressed_data;
            writer.write_bool32(writes_payload);
            if (writes_payload) {
                writer.write_bytes(span_of(payload_bytes, payload_size));
            }
            const std::vector<std::uint8_t> encoded_bytes = writer.take_bytes();
            return publish_uasset_bytes(encoded_bytes, out_data, out_size,
                                        "Buffer allocation failed", GSection, error);
        });
}

uasset_status uasset_anim_native_instance_flags_decode(
    const uint8_t* data, size_t size, uint8_t* out_update_animation_enabled,
    uint8_t* out_uninitialized, uint8_t* out_anim_graph_notifies, uint8_t* out_montage_notifies,
    uint8_t* out_unknown_bits, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation instance flags decode failure",
        [&]() -> uasset_status {
            if (data == nullptr || out_update_animation_enabled == nullptr ||
                out_uninitialized == nullptr || out_anim_graph_notifies == nullptr ||
                out_montage_notifies == nullptr || out_unknown_bits == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            const ValueResult<AnimInstanceRemoteFlags> flags =
                libuasset::decode_anim_instance_remote_flags(false, span_of(data, size), GSection);
            if (!flags) {
                return set_error(error, flags.error());
            }
            *out_update_animation_enabled = flags->update_animation_enabled ? 1U : 0U;
            *out_uninitialized = flags->uninitialized ? 1U : 0U;
            *out_anim_graph_notifies = flags->dispatched_anim_graph_notifies ? 1U : 0U;
            *out_montage_notifies = flags->dispatched_montage_notifies ? 1U : 0U;
            *out_unknown_bits = flags->unknown_bits;
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_instance_flags_encode(
    uint8_t update_animation_enabled, uint8_t uninitialized, uint8_t anim_graph_notifies,
    uint8_t montage_notifies, uint8_t unknown_bits, uint8_t* out_byte, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation instance flags encode failure",
        [&]() -> uasset_status {
            if (out_byte == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Output is required",
                                         GSection);
            }
            AnimInstanceRemoteFlags flags;
            flags.update_animation_enabled = update_animation_enabled != 0U;
            flags.uninitialized = uninitialized != 0U;
            flags.dispatched_anim_graph_notifies = anim_graph_notifies != 0U;
            flags.dispatched_montage_notifies = montage_notifies != 0U;
            flags.unknown_bits = static_cast<std::uint8_t>(unknown_bits & 0xF0U);
            const ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_anim_instance_remote_flags(flags, GSection);
            if (!encoded || encoded->empty()) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Flag encode failed",
                                         GSection);
            }
            *out_byte = (*encoded)[0];
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_curve_codec_inspect(uint8_t swapped, uint32_t codec_kind,
                                                     int32_t num_curves, const uint8_t* data,
                                                     size_t size, uasset_anim_curve_codec_info* out,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation curve codec inspect failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr ||
                codec_kind < UASSET_ANIM_CURVE_CODEC_UNIFORM_INDEXABLE ||
                codec_kind > UASSET_ANIM_CURVE_CODEC_ACL_CURVE) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input, output and codec kind are required", GSection);
            }
            AnimCurveCodecOptions options;
            options.swapped = swapped != 0U;
            options.num_curves = num_curves;
            const ValueResult<AnimCurveCodecStream> decoded =
                libuasset::decode_anim_curve_codec_stream(
                    static_cast<AnimCurveCodecKind>(codec_kind), span_of(data, size), options,
                    GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_anim_curve_codec_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.codec_kind = codec_kind;
            result.num_curves = decoded->num_curves;
            result.num_samples = decoded->num_samples;
            result.sample_rate = decoded->sample_rate;
            result.num_constant_curves = decoded->num_constant_curves;
            result.has_acl_failure_padding = decoded->has_acl_failure_padding ? 1U : 0U;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_ddc_debug_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                  uasset_anim_ddc_debug_info* out,
                                                  uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation DDC debug decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and output are required", GSection);
            }
            const ValueResult<AnimDdcDebugTail> decoded = libuasset::decode_anim_ddc_debug_tail(
                swapped != 0U, span_of(data, size), libuasset::ParseLimits{}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_anim_ddc_debug_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.owner_name_index = decoded->owner_name.index;
            result.owner_name_number = decoded->owner_name.number;
            result.track_count = decoded->track_count;
            result.has_track_array_count = decoded->has_track_array_count ? 1U : 0U;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_anim_native_streamable_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uint8_t* out_cooked,
                                                   uint64_t* out_opaque_offset,
                                                   uint64_t* out_opaque_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected animation streamable decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_cooked == nullptr ||
                out_opaque_offset == nullptr || out_opaque_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input and outputs are required", GSection);
            }
            const ValueResult<AnimStreamableTail> decoded = libuasset::decode_anim_streamable_tail(
                swapped != 0U, span_of(data, size), false, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            *out_cooked = decoded->b_cooked ? 1U : 0U;
            *out_opaque_offset = 4U;
            *out_opaque_size = decoded->b_cooked ? static_cast<std::uint64_t>(size) - 4U : 0U;
            return UASSET_OK;
        });
}
