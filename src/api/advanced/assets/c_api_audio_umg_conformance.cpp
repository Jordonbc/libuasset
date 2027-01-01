// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/audio_umg_conformance.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_bulk_record_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "assets/audio_umg_input_conformance.h"
#include "core/versioning.h"
#include "package/bulk_data.h"

struct uasset_audio_cue_points {
    std::vector<libuasset::SoundWaveCuePoint> points;
};

struct uasset_chunk_seek_table {
    libuasset::StreamedAudioChunkSeekTable table;
};

struct uasset_nne_model_data {
    libuasset::NneModelData data;
};

namespace {

using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::ValueResult;
using libuasset::c_api_detail::bulk_record_from_public;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::public_bulk_record;
using libuasset::c_api_detail::publish_uasset_bytes;
using libuasset::c_api_detail::set_bounded_error;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "audio-umg-conformance";
constexpr std::uint32_t GChunkFlagCooked = 0x1U;
constexpr std::uint32_t GChunkFlagHasSeekOffset = 0x2U;
constexpr std::uint32_t GChunkFlagInlined = 0x4U;

std::span<const std::uint8_t> input_bytes(const std::uint8_t* data, std::size_t size) {
    return std::span<std::uint8_t>(const_cast<std::uint8_t*>(data), size);
}

bool valid_struct_size(std::uint32_t struct_size, std::size_t expected) noexcept {
    return struct_size == 0U || struct_size >= expected;
}

ValueResult<libuasset::FString> fstring_from_desc(const char* data, std::size_t size,
                                                  const char* field) {
    if (data == nullptr && size != 0U) {
        return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                     std::string(field) + " pointer is required",
                                                     GSection));
    }
    const std::string_view text(data == nullptr ? std::string_view()
                                                : std::string_view(data, size));
    ValueResult<libuasset::FString> value = libuasset::FString::from_utf8(text);
    if (!value) {
        return std::unexpected(
            libuasset::make_error(value.error().category, value.error().message, GSection));
    }
    return value;
}

} // namespace

uasset_status uasset_conformance_classify_audio_flags(uint32_t flags, uasset_audio_flags_info* out,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected audio flags classification failure", [&]() -> uasset_status {
            if (out == nullptr || !valid_struct_size(out->struct_size, sizeof(*out))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Audio flags output is required", GSection);
            }
            uasset_audio_flags_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.flags = flags;
            result.is_cooked = (flags & 0x1U) != 0U ? 1U : 0U;
            result.has_owner_loading_behavior = (flags & 0x2U) != 0U ? 1U : 0U;
            result.loading_behavior = static_cast<std::uint8_t>((flags >> 2U) & 0x7U);
            result.unknown_flags = flags & ~0x1FU;
            result.has_unknown_flags = result.unknown_flags != 0U ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_decode_cue_points(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uasset_audio_cue_points** out,
                                                   uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected cue-point decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Cue-point inputs and output are required", GSection);
            }
            ValueResult<libuasset::SoundWaveCuePointsInfo> decoded =
                libuasset::decode_sound_wave_cue_points(swapped != 0U, input_bytes(data, size), {},
                                                        GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_audio_cue_points> handle =
                std::make_unique<uasset_audio_cue_points>();
            handle->points = std::move(decoded->points);
            *out = handle.release();
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_cue_points_count(const uasset_audio_cue_points* points,
                                                  uint32_t* out_count, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected cue-point count failure", [&]() -> uasset_status {
            if (points == nullptr || out_count == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Cue-point handle and output are required", GSection);
            }
            if (!libuasset::c_api_detail::supported_u32_count(points->points.size())) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Cue-point count exceeds uint32", GSection);
            }
            *out_count = static_cast<std::uint32_t>(points->points.size());
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_cue_points_get(const uasset_audio_cue_points* points,
                                                uint32_t index,
                                                uasset_audio_cue_point_info* out_info,
                                                uasset_string* out_label, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected cue-point get failure", [&]() -> uasset_status {
            if (points == nullptr || out_info == nullptr ||
                !valid_struct_size(out_info->struct_size, sizeof(*out_info)) ||
                index >= points->points.size()) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Cue-point index or output is invalid", GSection);
            }
            const libuasset::SoundWaveCuePoint& point = points->points[index];
            uasset_audio_cue_point_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.cue_point_id = point.cue_point_id;
            result.frame_position = point.frame_position;
            result.frame_length = point.frame_length;
            result.is_loop_region = point.is_loop_region ? 1U : 0U;
            if (out_label != nullptr) {
                const uasset_status status =
                    make_uasset_string(point.label.to_utf8(), out_label, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            *out_info = result;
            return UASSET_OK;
        });
}

void uasset_conformance_cue_points_release(uasset_audio_cue_points* points) {
    delete points;
}

uasset_status uasset_conformance_encode_cue_points(uint8_t swapped,
                                                   const uasset_audio_cue_point_desc* points,
                                                   size_t point_count, uint8_t** out_data,
                                                   size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected cue-point encode failure", [&]() -> uasset_status {
            if ((points == nullptr && point_count != 0U) || out_data == nullptr ||
                out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Cue-point descriptors and outputs are required",
                                         GSection);
            }
            std::vector<libuasset::SoundWaveCuePoint> internal;
            internal.reserve(point_count);
            for (std::size_t index = 0U; index < point_count; ++index) {
                const uasset_audio_cue_point_desc& desc = points[index];
                if (!valid_struct_size(desc.struct_size, sizeof(desc))) {
                    return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                             "Cue-point descriptor size is invalid", GSection);
                }
                ValueResult<libuasset::FString> label =
                    fstring_from_desc(desc.label, desc.label_size, "label");
                if (!label) {
                    return set_error(error, label.error());
                }
                libuasset::SoundWaveCuePoint point;
                point.cue_point_id = desc.cue_point_id;
                point.label = std::move(*label);
                point.frame_position = desc.frame_position;
                point.frame_length = desc.frame_length;
                point.is_loop_region = desc.is_loop_region != 0U;
                internal.push_back(std::move(point));
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_sound_wave_cue_points(swapped != 0U, internal, {}, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "Cue-point output allocation failed", GSection, error);
        });
}

uasset_status uasset_conformance_decode_streamed_audio_chunk(uint8_t swapped, const uint8_t* data,
                                                             size_t size,
                                                             uasset_streamed_audio_chunk_info* out,
                                                             uasset_string* out_derived_key,
                                                             uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected streamed chunk decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr ||
                !valid_struct_size(out->struct_size, sizeof(*out))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Streamed chunk inputs and output are required", GSection);
            }
            ValueResult<libuasset::StreamedAudioChunk> decoded =
                libuasset::decode_streamed_audio_chunk(swapped != 0U, input_bytes(data, size), {},
                                                       GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_streamed_audio_chunk_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.packed_flags = decoded->packed_flags;
            result.unknown_flags = decoded->unknown_flags;
            result.bulk = public_bulk_record(decoded->bulk);
            result.inline_payload_offset = decoded->inline_payload_offset;
            result.inline_payload_size = decoded->inline_payload_size;
            result.data_size = decoded->data_size;
            result.audio_data_size = decoded->audio_data_size;
            result.seek_offset_in_audio_frames = decoded->seek_offset_in_audio_frames;
            result.has_inline_payload = decoded->has_inline_payload ? 1U : 0U;
            result.has_seek_offset = decoded->has_seek_offset ? 1U : 0U;
            result.has_derived_data_key = decoded->has_derived_data_key ? 1U : 0U;
            result.cooked = (decoded->packed_flags & GChunkFlagCooked) != 0U ? 1U : 0U;
            result.encoded_size = decoded->consumed;
            if (out_derived_key != nullptr) {
                const uasset_status status =
                    make_uasset_string(decoded->derived_data_key.to_utf8(), out_derived_key, error);
                if (status != UASSET_OK) {
                    return status;
                }
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_encode_streamed_audio_chunk(
    uint8_t swapped, const uasset_streamed_audio_chunk_desc* desc, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected streamed chunk encode failure", [&]() -> uasset_status {
            if (desc == nullptr || desc->bulk == nullptr || out_data == nullptr ||
                out_size == nullptr || !valid_struct_size(desc->struct_size, sizeof(*desc))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Streamed chunk descriptor is invalid", GSection);
            }
            if (desc->inline_payload == nullptr && desc->inline_payload_size != 0U) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Inline payload pointer is required", GSection);
            }
            if (!valid_struct_size(desc->bulk->struct_size, sizeof(*desc->bulk))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Bulk record descriptor size is invalid", GSection);
            }
            libuasset::StreamedAudioChunkWrite write;
            write.packed_flags = desc->packed_flags;
            write.bulk = bulk_record_from_public(*desc->bulk);
            write.inline_payload = input_bytes(desc->inline_payload, desc->inline_payload_size);
            write.data_size = desc->data_size;
            write.audio_data_size = desc->audio_data_size;
            write.has_seek_offset = desc->has_seek_offset != 0U;
            write.seek_offset_in_audio_frames = desc->seek_offset_in_audio_frames;
            write.has_derived_data_key = desc->has_derived_data_key != 0U;
            ValueResult<libuasset::FString> key = fstring_from_desc(
                desc->derived_data_key, desc->derived_data_key_size, "derived_data_key");
            if (!key) {
                return set_error(error, key.error());
            }
            write.derived_data_key = std::move(*key);
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_streamed_audio_chunk(swapped != 0U, write, {}, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "Streamed chunk output allocation failed", GSection, error);
        });
}

uasset_status uasset_conformance_decode_chunk_seek_table(uint8_t swapped, const uint8_t* data,
                                                         size_t size, uasset_chunk_seek_table** out,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected seek-table decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table inputs and output are required", GSection);
            }
            ValueResult<libuasset::StreamedAudioChunkSeekTable> decoded =
                libuasset::decode_streamed_audio_chunk_seek_table(
                    swapped != 0U, input_bytes(data, size), {}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_chunk_seek_table> handle =
                std::make_unique<uasset_chunk_seek_table>();
            handle->table = std::move(*decoded);
            *out = handle.release();
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_chunk_seek_table_get_info(const uasset_chunk_seek_table* table,
                                                           uasset_chunk_seek_table_info* out,
                                                           uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected seek-table info failure", [&]() -> uasset_status {
            if (table == nullptr || out == nullptr ||
                !valid_struct_size(out->struct_size, sizeof(*out))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table handle and output are required", GSection);
            }
            const libuasset::StreamedAudioChunkSeekTable& value = table->table;
            if (!libuasset::c_api_detail::supported_u32_count(value.values.size()) ||
                !libuasset::c_api_detail::supported_u32_count(value.offset_values.size()) ||
                !libuasset::c_api_detail::supported_u32_count(value.time_values.size())) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Seek-table entry count exceeds uint32", GSection);
            }
            uasset_chunk_seek_table_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.mode = static_cast<std::uint32_t>(value.mode);
            result.audio_frames_per_entry = value.audio_frames_per_entry;
            result.start_time_offset = value.start_time_offset;
            result.first_time_item = value.first_time_item;
            result.constant_value_count = static_cast<std::uint32_t>(value.values.size());
            result.offset_value_count = static_cast<std::uint32_t>(value.offset_values.size());
            result.time_value_count = static_cast<std::uint32_t>(value.time_values.size());
            result.empty = value.empty ? 1U : 0U;
            result.encoded_size = value.consumed;
            *out = result;
            return UASSET_OK;
        });
}

namespace {

template <typename Vector>
uasset_status copy_u16_at(const Vector& values, std::uint32_t index, std::uint16_t* out_value,
                          uasset_error* error) {
    if (out_value == nullptr || index >= values.size()) {
        return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 "Seek-table index or output is invalid", GSection);
    }
    *out_value = values[index];
    return UASSET_OK;
}

} // namespace

uasset_status uasset_conformance_chunk_seek_table_get_constant(const uasset_chunk_seek_table* table,
                                                               uint32_t index, uint16_t* out_value,
                                                               uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected seek-table getter failure", [&]() -> uasset_status {
            if (table == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table handle is required", GSection);
            }
            return copy_u16_at(table->table.values, index, out_value, error);
        });
}

uasset_status uasset_conformance_chunk_seek_table_get_offset(const uasset_chunk_seek_table* table,
                                                             uint32_t index, uint16_t* out_value,
                                                             uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected seek-table getter failure", [&]() -> uasset_status {
            if (table == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table handle is required", GSection);
            }
            return copy_u16_at(table->table.offset_values, index, out_value, error);
        });
}

uasset_status uasset_conformance_chunk_seek_table_get_time(const uasset_chunk_seek_table* table,
                                                           uint32_t index, uint16_t* out_value,
                                                           uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected seek-table getter failure", [&]() -> uasset_status {
            if (table == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table handle is required", GSection);
            }
            return copy_u16_at(table->table.time_values, index, out_value, error);
        });
}

void uasset_conformance_chunk_seek_table_release(uasset_chunk_seek_table* table) {
    delete table;
}

uasset_status uasset_conformance_encode_chunk_seek_table(uint8_t swapped,
                                                         const uasset_chunk_seek_table_desc* desc,
                                                         uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected seek-table encode failure", [&]() -> uasset_status {
            if (desc == nullptr || out_data == nullptr || out_size == nullptr ||
                !valid_struct_size(desc->struct_size, sizeof(*desc)) ||
                (desc->mode != UASSET_CHUNK_SEEK_CONSTANT &&
                 desc->mode != UASSET_CHUNK_SEEK_VARIABLE)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table descriptor is invalid", GSection);
            }
            if ((desc->constant_values == nullptr && desc->constant_value_count != 0U) ||
                (desc->offset_values == nullptr && desc->offset_value_count != 0U) ||
                (desc->time_values == nullptr && desc->time_value_count != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Seek-table value pointers are required", GSection);
            }
            libuasset::StreamedAudioChunkSeekTable table;
            table.empty = desc->empty != 0U;
            table.mode = static_cast<libuasset::ChunkSeekTableMode>(desc->mode);
            table.audio_frames_per_entry = desc->audio_frames_per_entry;
            table.start_time_offset = desc->start_time_offset;
            table.first_time_item = desc->first_time_item;
            if (desc->constant_values != nullptr) {
                table.values.assign(desc->constant_values,
                                    desc->constant_values + desc->constant_value_count);
            }
            if (desc->offset_values != nullptr) {
                table.offset_values.assign(desc->offset_values,
                                           desc->offset_values + desc->offset_value_count);
            }
            if (desc->time_values != nullptr) {
                table.time_values.assign(desc->time_values,
                                         desc->time_values + desc->time_value_count);
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_streamed_audio_chunk_seek_table(swapped != 0U, table, {},
                                                                  GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "Seek-table output allocation failed", GSection, error);
        });
}

uasset_status uasset_conformance_derive_gates(const uasset_conformance_version_inputs* inputs,
                                              uasset_conformance_gates* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected gate derivation failure", [&]() -> uasset_status {
            if (inputs == nullptr || out == nullptr ||
                !valid_struct_size(inputs->struct_size, sizeof(*inputs)) ||
                !valid_struct_size(out->struct_size, sizeof(*out))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Gate version inputs and output are required", GSection);
            }
            libuasset::PackageFileVersion file;
            file.ue4 = inputs->ue4_version;
            file.ue5 = inputs->ue5_version;
            libuasset::CustomVersionContainer custom;
            const auto add = [&custom](const libuasset::Guid& key, std::int32_t version) {
                if (version >= 0) {
                    custom.set(key, version);
                }
            };
            add(libuasset::kFrameworkObjectVersionKey, inputs->framework_version);
            add(libuasset::kFortniteMainBranchObjectVersionKey, inputs->fortnite_main_version);
            add(libuasset::kFortniteSeasonBranchObjectVersionKey, inputs->fortnite_season_version);
            add(libuasset::kFortniteReleaseBranchCustomObjectVersionKey,
                inputs->fortnite_release_version);
            add(libuasset::kUe5MainStreamObjectVersionKey, inputs->ue5_main_stream_version);
            add(libuasset::kUe5SpecialProjectStreamObjectVersionKey,
                inputs->ue5_special_project_version);
            add(libuasset::kUe5ReleaseStreamObjectVersionKey, inputs->ue5_release_version);
            add(libuasset::kEditorObjectVersionKey, inputs->editor_version);
            add(libuasset::kRenderingObjectVersionKey, inputs->rendering_version);
            const libuasset::VersionView versions(file, custom);
            const libuasset::AudioUmgInputGates gates =
                libuasset::audio_umg_input_gates_from_versions(versions);
            uasset_conformance_gates result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.sound_wave_legacy_compression_name =
                gates.sound_wave_legacy_compression_name ? 1U : 0U;
            result.sound_wave_editor_bulk_data = gates.sound_wave_editor_bulk_data ? 1U : 0U;
            result.widget_bgc_legacy_named_slots = gates.widget_bgc_legacy_named_slots ? 1U : 0U;
            result.input_mapping_context_legacy_mappings =
                gates.input_mapping_context_legacy_mappings ? 1U : 0U;
            result.string_table_read_dev_notes = gates.string_table_read_dev_notes ? 1U : 0U;
            result.sound_node_cooked_assets_in_editor =
                gates.sound_node_cooked_assets_in_editor ? 1U : 0U;
            result.actor_serialize_label_in_cooked_builds =
                inputs->ue5_special_project_version >= 4 ? 1U : 0U;
            result.actor_grid_placement_fixup = inputs->ue5_release_version >= 19 ? 1U : 0U;
            result.actor_component_ucs_sparse_storage =
                inputs->fortnite_release_version >= 4 ? 1U : 0U;
            result.editor_static_mesh_section_info_modern = inputs->editor_version >= 15 ? 1U : 0U;
            result.rendering_volumetric_lightmaps = inputs->rendering_version >= 48 ? 1U : 0U;
            result.rendering_sky_atmosphere_static_lighting_versioning =
                inputs->rendering_version >= 77 ? 1U : 0U;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_decode_nne_model_data(uint8_t swapped, const uint8_t* data,
                                                       size_t size, int32_t version, uint8_t cooked,
                                                       uint8_t from_cooked_package,
                                                       uasset_nne_model_data** out,
                                                       uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected NNE model-data decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "NNE inputs and output are required", GSection);
            }
            ValueResult<libuasset::NneModelData> decoded = libuasset::decode_nne_model_data(
                swapped != 0U, input_bytes(data, size), version, cooked != 0U,
                from_cooked_package != 0U, {}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_nne_model_data> handle =
                std::make_unique<uasset_nne_model_data>();
            handle->data = std::move(*decoded);
            *out = handle.release();
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_nne_model_data_get_info(const uasset_nne_model_data* model,
                                                         uasset_nne_model_data_info* out,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected NNE model-data info failure", [&]() -> uasset_status {
            if (model == nullptr || out == nullptr ||
                !valid_struct_size(out->struct_size, sizeof(*out))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "NNE handle and output are required", GSection);
            }
            const libuasset::NneModelData& data = model->data;
            if (!libuasset::c_api_detail::supported_u32_count(data.target_runtimes.size()) ||
                !libuasset::c_api_detail::supported_u32_count(data.additional_file_data.size()) ||
                !libuasset::c_api_detail::supported_u32_count(data.runtime_settings.size()) ||
                !libuasset::c_api_detail::supported_u32_count(data.model_data.size())) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "NNE collection count exceeds uint32", GSection);
            }
            uasset_nne_model_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.version = data.version;
            result.cooked = data.cooked ? 1U : 0U;
            result.target_runtime_count = static_cast<std::uint32_t>(data.target_runtimes.size());
            result.file_type_size = data.file_type.size();
            result.file_data_size = data.file_data.size();
            result.additional_file_data_count =
                static_cast<std::uint32_t>(data.additional_file_data.size());
            result.runtime_settings_count =
                static_cast<std::uint32_t>(data.runtime_settings.size());
            result.model_data_count = static_cast<std::uint32_t>(data.model_data.size());
            result.has_import_data_ref = data.has_import_data_ref ? 1U : 0U;
            result.import_data_ref = data.import_data_ref;
            result.file_id_words[0] = data.file_id.a;
            result.file_id_words[1] = data.file_id.b;
            result.file_id_words[2] = data.file_id.c;
            result.file_id_words[3] = data.file_id.d;
            result.encoded_size = data.consumed;
            *out = result;
            return UASSET_OK;
        });
}

void uasset_conformance_nne_model_data_release(uasset_nne_model_data* model) {
    delete model;
}

uasset_status uasset_conformance_encode_nne_model_data(uint8_t swapped,
                                                       const uasset_nne_model_data* model,
                                                       uint8_t cooked, uint8_t** out_data,
                                                       size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected NNE model-data encode failure", [&]() -> uasset_status {
            if (model == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "NNE handle and outputs are required", GSection);
            }
            ValueResult<std::vector<std::uint8_t>> encoded = libuasset::encode_nne_model_data(
                swapped != 0U, model->data, cooked != 0U, {}, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "NNE output allocation failed", GSection, error);
        });
}

uasset_status uasset_conformance_decode_curve_table_prefix(uint8_t swapped, const uint8_t* data,
                                                           size_t size,
                                                           uint8_t shrink_curve_table_size_gate,
                                                           uasset_curve_table_prefix_info* out,
                                                           uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected CurveTable prefix decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr ||
                !valid_struct_size(out->struct_size, sizeof(*out))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "CurveTable prefix inputs and output are required",
                                         GSection);
            }
            ValueResult<libuasset::CurveTablePrefix> decoded = libuasset::decode_curve_table_prefix(
                swapped != 0U, input_bytes(data, size), shrink_curve_table_size_gate != 0U, {},
                GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_curve_table_prefix_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.num_rows = decoded->num_rows;
            result.mode = static_cast<std::uint8_t>(decoded->mode);
            result.mode_byte_present = decoded->mode_byte_present ? 1U : 0U;
            result.legacy_mode_inferred = decoded->legacy_mode_inferred ? 1U : 0U;
            result.rows_offset = decoded->rows_offset;
            result.rows_size = decoded->rows_size;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_encode_curve_table_prefix(
    uint8_t swapped, const uasset_curve_table_prefix_info* prefix,
    uint8_t shrink_curve_table_size_gate, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected CurveTable prefix encode failure", [&]() -> uasset_status {
            if (prefix == nullptr || out_data == nullptr || out_size == nullptr ||
                !valid_struct_size(prefix->struct_size, sizeof(*prefix))) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "CurveTable prefix inputs and outputs are required",
                                         GSection);
            }
            libuasset::CurveTablePrefix internal;
            internal.num_rows = prefix->num_rows;
            internal.mode = static_cast<libuasset::CurveTableMode>(prefix->mode);
            internal.mode_byte_present = prefix->mode_byte_present != 0U;
            internal.legacy_mode_inferred = prefix->legacy_mode_inferred != 0U;
            ValueResult<std::vector<std::uint8_t>> encoded = libuasset::encode_curve_table_prefix(
                swapped != 0U, internal, shrink_curve_table_size_gate != 0U, GSection);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "CurveTable prefix output allocation failed", GSection,
                                        error);
        });
}

uasset_status uasset_conformance_validate_enhanced_input_save_version(int32_t save_version,
                                                                      int32_t current_save_version,
                                                                      uasset_error* error) {
    if (current_save_version < 0 || save_version < 0) {
        return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                 "Enhanced Input save versions must be nonnegative", GSection);
    }
    if (save_version > current_save_version) {
        return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_VERSION,
                                 "Enhanced Input SaveVersion exceeds current", GSection);
    }
    if (error != nullptr)
        uasset_error_clear(error);
    return UASSET_OK;
}

uasset_status uasset_conformance_validate_fbx_scene_json(const char* json, size_t size,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FBX JSON validation failure", [&]() -> uasset_status {
            if (json == nullptr && size != 0U) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "FBX JSON pointer is required", GSection);
            }
            const ValueResult<libuasset::FbxSceneImportData> decoded =
                libuasset::decode_fbx_scene_import_json(
                    std::string_view(json == nullptr ? "" : json, size), {}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            return UASSET_OK;
        });
}

uasset_status uasset_conformance_normalize_fbx_scene_json(const char* json, size_t size,
                                                          uasset_string* out_json,
                                                          uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FBX JSON normalization failure", [&]() -> uasset_status {
            if ((json == nullptr && size != 0U) || out_json == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "FBX JSON input and output are required", GSection);
            }
            const ValueResult<libuasset::FbxSceneImportData> decoded =
                libuasset::decode_fbx_scene_import_json(
                    std::string_view(json == nullptr ? "" : json, size), {}, GSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            return make_uasset_string(libuasset::encode_fbx_scene_import_json(*decoded), out_json,
                                      error);
        });
}
