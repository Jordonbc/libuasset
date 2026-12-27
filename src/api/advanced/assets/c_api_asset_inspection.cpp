// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>

#include <cstring>
#include <span>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_wire_codecs.h"
#include "assets/data_table_rows.h"
#include "assets/texture_native.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>

namespace {
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
constexpr const char* GSection = "asset-types";
constexpr const char* GLayoutSection = "asset-export-layout";

/** Returns true when [offset, offset+length) remains inside total. */
bool span_within(std::uint64_t offset, std::uint64_t length, std::uint64_t total) noexcept {
    return offset <= total && length <= total - offset;
}
} // namespace

uasset_status uasset_asset_export_validate_layout(const uasset_asset_export_inspection* inspection,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Inspection is required",
                                    GLayoutSection);
            }
            const auto malformed = [&](const char* message) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE, message,
                                    GLayoutSection);
            };
            const std::uint64_t payload_size = inspection->payload_size;
            if (inspection->has_property_frame != 0U) {
                if (inspection->tagged_stream_length == 0U ||
                    !span_within(inspection->tagged_stream_offset, inspection->tagged_stream_length,
                                 payload_size)) {
                    return malformed("Tagged property stream exceeds the export payload");
                }
                const std::uint64_t stream_end =
                    inspection->tagged_stream_offset + inspection->tagged_stream_length;
                if (inspection->native_tail_offset < stream_end ||
                    inspection->native_tail_offset > payload_size) {
                    return malformed("Native tail does not follow the tagged stream");
                }
                const bool has_prefix = inspection->tagged_stream_offset != 0U;
                if ((inspection->has_native_prefix != 0U) != has_prefix) {
                    return malformed("Native-prefix flag does not match tagged stream offset");
                }
                if (has_prefix) {
                    if (inspection->native_prefix_size != inspection->tagged_stream_offset) {
                        return malformed("Native prefix size does not match tagged stream offset");
                    }
                    if (inspection->has_opaque_native_prefix != 0U &&
                        inspection->native_prefix_size == 0U) {
                        return malformed("Opaque native prefix has zero length");
                    }
                } else if (inspection->native_prefix_size != 0U ||
                           inspection->has_opaque_native_prefix != 0U) {
                    return malformed("Unexpected native-prefix metadata before tagged stream");
                }
            } else {
                if (inspection->has_native_prefix != 0U ||
                    inspection->has_opaque_native_prefix != 0U ||
                    inspection->native_prefix_size != 0U ||
                    inspection->tagged_stream_offset != 0U ||
                    inspection->tagged_stream_length != 0U ||
                    inspection->native_tail_offset != 0U) {
                    return malformed("Unframed export reports framed property regions");
                }
                if (payload_size != 0U && (inspection->has_opaque_native_block == 0U ||
                                           inspection->opaque_native_offset != 0U ||
                                           inspection->opaque_native_size != payload_size)) {
                    return malformed("Unframed export must be covered by one opaque span");
                }
            }
            if (inspection->has_opaque_native_block != 0U) {
                if (inspection->opaque_native_size == 0U ||
                    !span_within(inspection->opaque_native_offset, inspection->opaque_native_size,
                                 payload_size)) {
                    return malformed("Opaque native span exceeds the export payload");
                }
                if (inspection->has_property_frame != 0U &&
                    inspection->opaque_native_offset < inspection->native_tail_offset) {
                    return malformed("Opaque native span overlaps the property frame");
                }
            }
            if (inspection->has_data_table_section != 0U) {
                if (inspection->has_property_frame == 0U ||
                    inspection->data_table_offset != inspection->native_tail_offset) {
                    return malformed("DataTable section is not anchored at the native tail");
                }
                if (inspection->data_table_size == 0U ||
                    !span_within(inspection->data_table_offset, inspection->data_table_size,
                                 payload_size) ||
                    inspection->data_table_offset + inspection->data_table_size != payload_size) {
                    return malformed("DataTable section does not cover the remaining native tail");
                }
            }
            return UASSET_OK;
        },
        GLayoutSection, "Unexpected asset export layout validation failure");
}

uasset_status uasset_package_inspect_asset_export(const uasset_package* package,
                                                  uint32_t export_index,
                                                  uasset_asset_export_inspection* out,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            uasset_asset_class_info classification;
            std::memset(&classification, 0, sizeof(classification));
            const uasset_status classify_status =
                uasset_asset_classify_class_path(class_path->c_str(), &classification, error);
            if (classify_status != UASSET_OK) {
                return classify_status;
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            uasset_asset_export_inspection result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.family = classification.family;
            result.payload_size = payload.size();

            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &list, error);
            result.tagged_property_count = uasset_tagged_property_list_count(list);
            uasset_tagged_property_list_release(list);
            std::size_t tail = 0U;
            if (discovery == UASSET_OK && frame.native_tail_offset <= payload.size()) {
                result.has_property_frame = 1U;
                result.native_tail_offset = frame.native_tail_offset;
                if (frame.stream.offset <= payload.size() &&
                    frame.stream.length <= payload.size() - frame.stream.offset) {
                    result.tagged_stream_offset = frame.stream.offset;
                    result.tagged_stream_length = frame.stream.length;
                    if (frame.stream.offset != 0U) {
                        result.has_native_prefix = 1U;
                        result.has_opaque_native_prefix = 1U;
                        result.native_prefix_size = frame.stream.offset;
                    }
                }
                tail = static_cast<std::size_t>(frame.native_tail_offset);
            } else {
                result.native_tail_offset = 0U;
                if (payload.size() != 0U) {
                    result.has_opaque_native_block = 1U;
                    result.opaque_native_offset = 0U;
                    result.opaque_native_size = payload.size();
                }
                result.opaque_is_cooked_only = classification.reject_if_cooked;
                const uasset_status layout_status =
                    uasset_asset_export_validate_layout(&result, error);
                if (layout_status != UASSET_OK) {
                    return layout_status;
                }
                *out = result;
                return UASSET_OK;
            }
            const std::size_t tail_size = payload.size() - tail;
            const std::uint8_t* tail_data = payload.data() + tail;
            auto mark_tail_opaque = [&](bool cooked_only) {
                if (tail_size == 0U) {
                    return;
                }
                result.has_opaque_native_block = 1U;
                result.opaque_native_offset = tail;
                result.opaque_native_size = tail_size;
                result.opaque_is_cooked_only = cooked_only ? 1U : 0U;
            };
            switch (classification.family) {
            case UASSET_ASSET_FAMILY_DATA_TABLE: {
                const ValueResult<libuasset::DataTableHeaderData> header =
                    libuasset::decode_data_table_header(source, export_index, GSection);
                if (header) {
                    result.has_data_table_section = 1U;
                    result.data_table_row_count = header->num_rows;
                    result.data_table_offset = header->data_offset;
                    result.data_table_size = header->data_size;
                    result.has_opaque_native_block = 1U;
                    result.opaque_native_offset = header->data_offset;
                    result.opaque_native_size = header->data_size;
                    result.opaque_is_cooked_only = 0U;
                }
                if (!result.has_opaque_native_block) {
                    mark_tail_opaque(false);
                }
                break;
            }
            case UASSET_ASSET_FAMILY_TEXTURE:
            case UASSET_ASSET_FAMILY_TEXTURE2D: {
                const ValueResult<libuasset::Texture2DNativePrefix> decoded =
                    libuasset::decode_texture2d_header_prefix(
                        source.byte_swapped, std::span<const std::uint8_t>(tail_data, tail_size));
                if (decoded) {
                    result.has_strip_flags = 1U;
                    result.global_strip_flags = decoded->strip.global_flags;
                    result.class_strip_flags = decoded->strip.class_flags;
                    result.has_cooked_flag = 1U;
                    result.is_cooked = decoded->b_cooked;
                    mark_tail_opaque(decoded->b_cooked != 0U);
                    result.opaque_is_cooked_only = decoded->b_cooked;
                } else {
                    mark_tail_opaque(classification.reject_if_cooked != 0U);
                }
                break;
            }
            case UASSET_ASSET_FAMILY_STATIC_MESH: {
                const ValueResult<libuasset::asset_wire::StaticMeshPrefix> decoded =
                    libuasset::asset_wire::decode_static_mesh_header_prefix(
                        source.byte_swapped, std::span<const std::uint8_t>(tail_data, tail_size),
                        GSection);
                if (decoded) {
                    result.has_strip_flags = 1U;
                    result.global_strip_flags = decoded->global_strip_flags;
                    result.class_strip_flags = decoded->class_strip_flags;
                    result.has_cooked_flag = 1U;
                    result.is_cooked = decoded->b_cooked ? 1U : 0U;
                    mark_tail_opaque(decoded->b_cooked);
                    result.opaque_is_cooked_only = decoded->b_cooked ? 1U : 0U;
                } else {
                    mark_tail_opaque(classification.reject_if_cooked != 0U);
                }
                break;
            }
            case UASSET_ASSET_FAMILY_MATERIAL: {
                std::uint32_t count = 0U;
                std::uint64_t consumed = 0U;
                const uasset_status maps_status = uasset_material_shader_maps_decode(
                    source.byte_swapped ? 1U : 0U, tail_data, tail_size, nullptr, 0U, &count,
                    &consumed, nullptr);
                if (maps_status == UASSET_OK) {
                    result.has_shader_map_blocks = 1U;
                    result.shader_map_block_count = count;
                    const std::size_t opaque_offset = tail + static_cast<std::size_t>(consumed);
                    if (payload.size() > opaque_offset) {
                        result.has_opaque_native_block = 1U;
                        result.opaque_native_offset = opaque_offset;
                        result.opaque_native_size = payload.size() - opaque_offset;
                    }
                } else {
                    mark_tail_opaque(false);
                }
                break;
            }
            case UASSET_ASSET_FAMILY_ANIM_SEQUENCE: {
                const ValueResult<bool> compressed =
                    libuasset::asset_wire::decode_anim_sequence_compressed_flag(
                        source.byte_swapped, std::span<const std::uint8_t>(tail_data, tail_size),
                        GSection);
                if (compressed) {
                    result.has_anim_compressed_flag = 1U;
                    result.anim_compressed = *compressed ? 1U : 0U;
                    const std::size_t opaque_offset = tail + 4U;
                    if (payload.size() > opaque_offset) {
                        result.has_opaque_native_block = 1U;
                        result.opaque_native_offset = opaque_offset;
                        result.opaque_native_size = payload.size() - opaque_offset;
                    }
                } else {
                    mark_tail_opaque(false);
                }
                break;
            }
            case UASSET_ASSET_FAMILY_SOUND_WAVE: {
                const ValueResult<libuasset::asset_wire::SoundWavePrefix> decoded =
                    libuasset::asset_wire::decode_sound_wave_prefix(
                        source.byte_swapped, std::span<const std::uint8_t>(tail_data, tail_size),
                        false, GSection);
                if (decoded) {
                    result.has_sound_wave_flags = 1U;
                    result.sound_wave_flags = decoded->flags.flags;
                    result.has_cooked_flag = 1U;
                    result.is_cooked = decoded->flags.is_cooked ? 1U : 0U;
                    mark_tail_opaque(result.is_cooked != 0U);
                } else {
                    mark_tail_opaque(classification.reject_if_cooked != 0U);
                }
                break;
            }
            case UASSET_ASSET_FAMILY_MATERIAL_INSTANCE:
            case UASSET_ASSET_FAMILY_SKELETON:
            case UASSET_ASSET_FAMILY_SKELETAL_MESH:
            case UASSET_ASSET_FAMILY_ANIM_SEQUENCE_BASE:
            case UASSET_ASSET_FAMILY_SOUND_CUE:
            case UASSET_ASSET_FAMILY_WIDGET_BG_CLASS:
            case UASSET_ASSET_FAMILY_WORLD:
            case UASSET_ASSET_FAMILY_LEVEL:
            case UASSET_ASSET_FAMILY_WORLD_COMPOSITION:
            case UASSET_ASSET_FAMILY_LEVEL_SEQUENCE:
            case UASSET_ASSET_FAMILY_CONTROL_RIG:
            case UASSET_ASSET_FAMILY_NIAGARA: {
                mark_tail_opaque(classification.reject_if_cooked != 0U);
                break;
            }
            default: {
                mark_tail_opaque(false);
                break;
            }
            }
            const uasset_status layout_status = uasset_asset_export_validate_layout(&result, error);
            if (layout_status != UASSET_OK) {
                return layout_status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected asset export inspection failure");
}

uasset_status
uasset_asset_export_validate_uncooked(const uasset_asset_export_inspection* inspection,
                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (inspection == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Inspection is required",
                                    GSection);
            }
            const bool cooked_flag =
                inspection->has_cooked_flag != 0U && inspection->is_cooked != 0U;
            const bool cooked_opaque = inspection->has_opaque_native_block != 0U &&
                                       inspection->opaque_is_cooked_only != 0U;
            if (cooked_flag || cooked_opaque) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_COOKED,
                                    "Asset contains cooked-only data outside uncooked scope",
                                    GSection);
            }
            return UASSET_OK;
        },
        GSection, "Unexpected asset uncooked validation failure");
}
