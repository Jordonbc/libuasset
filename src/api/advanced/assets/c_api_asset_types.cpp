// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>

#include <algorithm>
#include <cstring>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_wire_codecs.h"
#include "assets/texture_native.h"

namespace {

using libuasset::asset_wire::AssetFamily;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "asset-types";

constexpr std::uint32_t to_public_family(AssetFamily family) noexcept {
    return static_cast<std::uint32_t>(family);
}

constexpr uasset_byte_range to_public_range(const libuasset::asset_wire::OpaqueRange& range) {
    return uasset_byte_range{range.offset, range.size};
}

std::span<const std::uint8_t> input_bytes(const uint8_t* data, size_t size) noexcept {
    return size != 0U ? std::span<const std::uint8_t>(data, size) : std::span<const std::uint8_t>{};
}

} // namespace

uasset_status uasset_asset_classify_class_path(const char* class_path, uasset_asset_class_info* out,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Class path and output are required", GSection);
            }
            const libuasset::asset_wire::AssetClassInfo classified =
                libuasset::asset_wire::classify_asset_class(class_path);
            uasset_asset_class_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.family = to_public_family(classified.family);
            result.has_tagged_properties = classified.has_tagged_properties ? 1U : 0U;
            result.has_native_prefix = classified.has_native_prefix ? 1U : 0U;
            result.has_opaque_native_block = classified.has_opaque_native_block ? 1U : 0U;
            result.requires_schema = classified.requires_schema ? 1U : 0U;
            result.reject_if_cooked = classified.reject_if_cooked ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected asset class classification failure");
}

uasset_status uasset_asset_import_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_json_blob, uasset_string* out_json,
                                              size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_json == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            std::size_t consumed = 0U;
            const libuasset::ValueResult<std::string> json =
                libuasset::asset_wire::decode_import_data_json(
                    swapped != 0U, input_bytes(data, size), has_json_blob != 0U, consumed,
                    GSection);
            if (!json) {
                return set_error(error, json.error());
            }
            const uasset_status string_status = make_uasset_string(*json, out_json, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out_consumed = consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected asset import data decode failure");
}

uasset_status uasset_material_shader_maps_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uasset_byte_range* out_blocks, uint32_t capacity,
                                                 uint32_t* out_count, uint64_t* out_consumed,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_count == nullptr ||
                out_consumed == nullptr || (out_blocks == nullptr && capacity != 0U)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::asset_wire::ShaderMapsDecodeResult> decoded =
                libuasset::asset_wire::decode_material_shader_maps(
                    swapped != 0U, input_bytes(data, size), libuasset::ParseLimits{}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            if (out_blocks != nullptr && capacity != 0U) {
                const std::size_t limit =
                    std::min(decoded->blocks.size(), static_cast<std::size_t>(capacity));
                for (std::size_t index = 0U; index < limit; ++index) {
                    out_blocks[index] = to_public_range(decoded->blocks[index]);
                }
            }
            *out_count = decoded->block_count;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected material shader maps decode failure");
}

uasset_status uasset_expression_input_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t pins_store_fname, uint8_t material_input,
                                             uasset_expression_input_info* out,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::asset_wire::ExpressionInputPrefix> decoded =
                libuasset::asset_wire::decode_expression_input_prefix(
                    swapped != 0U, input_bytes(data, size), pins_store_fname != 0U,
                    material_input != 0U, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_expression_input_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.expression_ref = decoded->expression_ref;
            result.output_index = decoded->output_index;
            if (decoded->has_input_name) {
                result.has_input_name = 1U;
                result.input_name_index = decoded->input_name.index;
                result.input_name_number = decoded->input_name.number;
            }
            result.mask = decoded->masks[0];
            result.mask_r = decoded->masks[1];
            result.mask_g = decoded->masks[2];
            result.mask_b = decoded->masks[3];
            result.mask_a = decoded->masks[4];
            if (decoded->has_use_constant) {
                result.has_use_constant = 1U;
                result.use_constant = decoded->use_constant ? 1U : 0U;
            }
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected expression input decode failure");
}

uasset_status uasset_texture2d_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uasset_texture2d_prefix_info* out,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::ValueResult<libuasset::Texture2DNativePrefix> decoded =
                libuasset::decode_texture2d_header_prefix(swapped != 0U, input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_texture2d_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.global_strip_flags = decoded->strip.global_flags;
            result.class_strip_flags = decoded->strip.class_flags;
            result.editor_only_strip_flag = decoded->strip.editor_only;
            result.audio_visual_strip_flag = decoded->strip.audio_visual;
            result.needed_for_cooking_strip_flag = decoded->strip.needed_for_cooking;
            result.unknown_global_bits = decoded->strip.unknown_global;
            result.has_unknown_global_bits = decoded->strip.has_unknown_global;
            result.b_cooked = decoded->b_cooked;
            result.has_cooked_platform_block = decoded->b_cooked;
            result.platform_block_offset = decoded->cooked_platform_block_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected texture header decode failure");
}

uasset_status uasset_texture2d_validate_uncooked(const uasset_texture2d_prefix_info* info,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (info == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Header info is required",
                                    GSection);
            }
            libuasset::Texture2DNativePrefix prefix;
            prefix.b_cooked = info->b_cooked;
            prefix.has_cooked_branch = info->has_cooked_platform_block;
            const libuasset::Status uncooked = libuasset::validate_texture2d_uncooked(prefix);
            if (!uncooked) {
                return set_error(error, uncooked.error());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected texture uncooked validation failure");
}

uasset_status uasset_sound_wave_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uint8_t has_legacy_compression_name,
                                              uasset_sound_wave_prefix_info* out,
                                              size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::asset_wire::SoundWavePrefix> decoded =
                libuasset::asset_wire::decode_sound_wave_prefix(
                    swapped != 0U, input_bytes(data, size), has_legacy_compression_name != 0U,
                    GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_sound_wave_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.flags = decoded->flags.flags;
            result.unknown_flags = decoded->flags.unknown_flags;
            result.has_unknown_flags = decoded->flags.has_unknown_flags ? 1U : 0U;
            result.is_cooked = decoded->flags.is_cooked ? 1U : 0U;
            result.has_owner_loading_behavior = decoded->flags.has_owner_loading_behavior ? 1U : 0U;
            result.loading_behavior = decoded->flags.loading_behavior;
            if (decoded->has_legacy_compression_name) {
                result.has_legacy_compression_name = 1U;
                result.legacy_compression_index = decoded->legacy_compression_name.index;
                result.legacy_compression_number = decoded->legacy_compression_name.number;
            }
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected sound wave prefix decode failure");
}

uasset_status uasset_material_interface_prefix_decode(uint8_t swapped, const uint8_t* data,
                                                      size_t size,
                                                      uint8_t has_saved_cached_data_gate,
                                                      uasset_material_interface_prefix_info* out,
                                                      size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::asset_wire::MaterialInterfacePrefix> decoded =
                libuasset::asset_wire::decode_material_interface_prefix(
                    swapped != 0U, input_bytes(data, size), has_saved_cached_data_gate != 0U,
                    GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_material_interface_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.has_saved_cached_expression_data =
                decoded->has_saved_cached_expression_data ? 1U : 0U;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected material interface prefix decode failure");
}

uasset_status uasset_static_mesh_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                               uint8_t has_nav_collision_ref,
                                               uasset_static_mesh_prefix_info* out,
                                               size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::asset_wire::StaticMeshPrefix> decoded =
                libuasset::asset_wire::decode_static_mesh_prefix(
                    swapped != 0U, input_bytes(data, size), has_nav_collision_ref != 0U, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_static_mesh_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.global_strip_flags = decoded->global_strip_flags;
            result.class_strip_flags = decoded->class_strip_flags;
            result.editor_only_strip_flag = decoded->editor_only_strip_flag;
            result.audio_visual_strip_flag = decoded->audio_visual_strip_flag;
            result.needed_for_cooking_strip_flag = decoded->needed_for_cooking_strip_flag;
            result.unknown_global_bits = decoded->unknown_global_bits;
            result.has_unknown_global_bits = decoded->has_unknown_global_bits;
            result.b_cooked = decoded->b_cooked ? 1U : 0U;
            result.has_nav_collision_ref = decoded->has_nav_collision_ref ? 1U : 0U;
            result.body_setup_ref = decoded->body_setup_ref;
            result.nav_collision_ref = decoded->nav_collision_ref;
            for (std::size_t word = 0U; word < 4U; ++word) {
                result.lighting_guid_words[word] = decoded->lighting_guid_words[word];
            }
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected static mesh prefix decode failure");
}

uasset_status uasset_sound_cue_prefix_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                             uint8_t has_strip_and_graph,
                                             uasset_sound_cue_prefix_info* out,
                                             size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::asset_wire::SoundCuePrefix> decoded =
                libuasset::asset_wire::decode_sound_cue_prefix(
                    swapped != 0U, input_bytes(data, size), has_strip_and_graph != 0U, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_sound_cue_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.global_strip_flags = decoded->global_strip_flags;
            result.class_strip_flags = decoded->class_strip_flags;
            result.editor_only_strip_flag = decoded->editor_only_strip_flag;
            result.audio_visual_strip_flag = decoded->audio_visual_strip_flag;
            result.needed_for_cooking_strip_flag = decoded->needed_for_cooking_strip_flag;
            result.unknown_global_bits = decoded->unknown_global_bits;
            result.has_unknown_global_bits = decoded->has_unknown_global_bits;
            result.has_strip_and_graph = decoded->has_strip_and_graph ? 1U : 0U;
            result.sound_cue_graph_ref = decoded->sound_cue_graph_ref;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GSection, "Unexpected sound cue prefix decode failure");
}
