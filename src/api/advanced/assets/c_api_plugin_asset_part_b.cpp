// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/plugin_asset_part_b.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_bulk_record_internal.h"
#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "assets/plugin_asset_serializers_part_b.h"

namespace {

using libuasset::Error;
using libuasset::c_api_detail::bulk_record_from_public;
using libuasset::c_api_detail::guard_c_api_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::make_uasset_strings;
using libuasset::c_api_detail::public_bulk_record;
using libuasset::c_api_detail::publish_uasset_bytes;
using libuasset::c_api_detail::set_bounded_error;
using libuasset::c_api_detail::set_error;
using libuasset::plugin_part_b::ClassEntry;
using libuasset::plugin_part_b::Codec;
using libuasset::plugin_part_b::Kind;

constexpr const char* GSection = "plugin-assets-part-b";
constexpr std::uint32_t GKnownGateFlags =
    UASSET_PLUGIN_PART_B_GATE_COLLISION_OVERLAPS |
    UASSET_PLUGIN_PART_B_GATE_STORE_COMPACT_TRANSFORMS |
    UASSET_PLUGIN_PART_B_GATE_LEGACY_FULL_TRANSFORM | UASSET_PLUGIN_PART_B_GATE_PRE_LWC |
    UASSET_PLUGIN_PART_B_GATE_EDITOR_STATS | UASSET_PLUGIN_PART_B_GATE_FIELD_PATH_OWNER |
    UASSET_PLUGIN_PART_B_GATE_COOKED;

std::span<const std::uint8_t> input_bytes(const std::uint8_t* data, size_t size) noexcept {
    return size != 0U ? std::span<const std::uint8_t>(data, size) : std::span<const std::uint8_t>{};
}

std::uint32_t to_public_kind(Kind kind) noexcept {
    return static_cast<std::uint32_t>(kind);
}

std::uint32_t to_public_codec(Codec codec) noexcept {
    return static_cast<std::uint32_t>(codec);
}

template <typename T>
uasset_status allocate_array(std::size_t count, T*& out, uasset_error* error) {
    if (count == 0U) {
        out = nullptr;
        return UASSET_OK;
    }
    if (count > static_cast<std::size_t>(std::numeric_limits<std::size_t>::max()) / sizeof(T)) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Array allocation size overflow",
                                 GSection);
    }
    out = static_cast<T*>(std::calloc(count, sizeof(T)));
    if (out == nullptr) {
        return set_bounded_error(error, UASSET_ERROR_INTERNAL, "Array allocation failed", GSection);
    }
    return UASSET_OK;
}

template <typename T> void free_array(T*& array) noexcept {
    std::free(array);
    array = nullptr;
}

uasset_status fill_class_info(const ClassEntry* entry, uasset_plugin_part_b_class_info* out) {
    uasset_plugin_part_b_class_info result;
    std::memset(&result, 0, sizeof(result));
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    if (entry != nullptr) {
        result.section = entry->section;
        result.kind = to_public_kind(entry->kind);
        result.codec = to_public_codec(entry->codec);
        result.capabilities = entry->capabilities;
        const bool executable =
            (entry->capabilities & UASSET_PLUGIN_PART_B_CAP_EXECUTABLE_CODEC) != 0;
        const bool opaque = (entry->capabilities & UASSET_PLUGIN_PART_B_CAP_OPAQUE_BLOCK) != 0;
        const bool external = (entry->capabilities & UASSET_PLUGIN_PART_B_CAP_EXTERNAL_CODEC) != 0;
        result.has_executable_codec = executable ? 1U : 0U;
        result.has_opaque_block = opaque ? 1U : 0U;
        result.has_external_codec = external ? 1U : 0U;
        result.is_fixup_only =
            entry->kind == Kind::migration_fixup &&
                    (entry->capabilities & UASSET_PLUGIN_PART_B_CAP_TAGGED_PROPERTIES) == 0
                ? 1U
                : 0U;
    }
    *out = result;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_plugin_part_b_classify(const char* class_path,
                                            uasset_plugin_part_b_class_info* out,
                                            uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected Part B classification failure", [&]() -> uasset_status {
            if (class_path == nullptr || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Class path and output are required", GSection);
            }
            return fill_class_info(libuasset::plugin_part_b::lookup_class(class_path), out);
        });
}

uasset_status uasset_plugin_part_b_validate(const char* class_path, uint8_t swapped,
                                            uint32_t gate_flags, const uint8_t* data, size_t size,
                                            size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected Part B payload validation failure", [&]() -> uasset_status {
            if (class_path == nullptr || out_consumed == nullptr ||
                (data == nullptr && size != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Class path, input bytes and consumed output are required",
                                         GSection);
            }
            if ((gate_flags & ~GKnownGateFlags) != 0U) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Unknown Part B gate flag bits", GSection);
            }
            const ClassEntry* entry = libuasset::plugin_part_b::lookup_class(class_path);
            if (entry == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Unknown Part B class path", GSection);
            }
            const bool swapped_flag = swapped != 0U;
            const std::span<const std::uint8_t> bytes = input_bytes(data, size);
            size_t consumed = 0U;
            switch (entry->codec) {
            case Codec::rigvm_link: {
                const libuasset::ValueResult<libuasset::plugin_part_b::RigVMLink> decoded =
                    libuasset::plugin_part_b::decode_rigvm_link(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::geometry_cache_track: {
                const libuasset::ValueResult<libuasset::plugin_part_b::GeometryCacheTrack> decoded =
                    libuasset::plugin_part_b::decode_geometry_cache_track(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::geometry_cache_track_streamable: {
                const libuasset::ValueResult<libuasset::plugin_part_b::GeometryCacheTrackStreamable>
                    decoded = libuasset::plugin_part_b::decode_geometry_cache_track_streamable(
                        swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::groom_cache: {
                const libuasset::ValueResult<libuasset::plugin_part_b::GroomCache> decoded =
                    libuasset::plugin_part_b::decode_groom_cache(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::destructible_mesh: {
                const libuasset::ValueResult<libuasset::plugin_part_b::DestructibleMeshFraming>
                    decoded = libuasset::plugin_part_b::decode_destructible_mesh(
                        swapped_flag, bytes,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_COLLISION_OVERLAPS) != 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::destructible_fracture_settings: {
                const libuasset::ValueResult<libuasset::plugin_part_b::BlobWrapper> decoded =
                    libuasset::plugin_part_b::decode_destructible_fracture_settings(swapped_flag,
                                                                                    bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::control_rig_compact_transform: {
                const libuasset::ValueResult<libuasset::plugin_part_b::CompactTransform> decoded =
                    libuasset::plugin_part_b::decode_control_rig_compact_transform(
                        swapped_flag, bytes,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_STORE_COMPACT_TRANSFORMS) != 0U,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_LEGACY_FULL_TRANSFORM) != 0U,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_PRE_LWC) == 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::control_rig_limit_enabled: {
                const libuasset::ValueResult<libuasset::plugin_part_b::ControlLimitEnabled>
                    decoded = libuasset::plugin_part_b::decode_control_rig_limit_enabled(
                        swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::control_rig_hierarchy_settings: {
                const libuasset::ValueResult<libuasset::plugin_part_b::RigHierarchySettings>
                    decoded = libuasset::plugin_part_b::decode_control_rig_hierarchy_settings(
                        swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::control_rig_metadata_header: {
                const libuasset::ValueResult<libuasset::plugin_part_b::ControlMetadataHeader>
                    decoded = libuasset::plugin_part_b::decode_control_rig_metadata_header(
                        swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::hierarchy_elements_info: {
                const libuasset::ValueResult<libuasset::plugin_part_b::HierarchyElementsInfo>
                    decoded = libuasset::plugin_part_b::decode_hierarchy_elements_info(swapped_flag,
                                                                                       bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::preferred_euler_angles: {
                const libuasset::ValueResult<libuasset::plugin_part_b::PreferredEulerAngles>
                    decoded = libuasset::plugin_part_b::decode_preferred_euler_angles(
                        swapped_flag, bytes,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_PRE_LWC) == 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::script_properties: {
                const libuasset::ValueResult<libuasset::plugin_part_b::ScriptProperties> decoded =
                    libuasset::plugin_part_b::decode_script_properties(
                        swapped_flag, bytes,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_FIELD_PATH_OWNER) != 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::mutable_streamable_block: {
                const libuasset::ValueResult<libuasset::plugin_part_b::MutableStreamableBlock>
                    decoded = libuasset::plugin_part_b::decode_mutable_streamable_block(
                        swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::mutable_bulk_data: {
                const libuasset::ValueResult<libuasset::plugin_part_b::MutableStreamableBulkData>
                    decoded = libuasset::plugin_part_b::decode_mutable_streamable_bulk_data(
                        swapped_flag, bytes, (gate_flags & UASSET_PLUGIN_PART_B_GATE_COOKED) != 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::ftg_material_soft_path: {
                const libuasset::ValueResult<libuasset::plugin_part_b::DirectSoftObjectPath>
                    decoded = libuasset::plugin_part_b::decode_ftg_material(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::pose_search_index_base: {
                const libuasset::ValueResult<libuasset::plugin_part_b::PoseSearchIndexBase>
                    decoded = libuasset::plugin_part_b::decode_pose_search_index_base(
                        swapped_flag, bytes,
                        (gate_flags & UASSET_PLUGIN_PART_B_GATE_EDITOR_STATS) != 0U);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::acl_database_framing: {
                const libuasset::ValueResult<libuasset::plugin_part_b::AclDatabaseFraming> decoded =
                    libuasset::plugin_part_b::decode_acl_database_framing(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::usd_cache_version: {
                const libuasset::ValueResult<libuasset::plugin_part_b::UsdCacheVersion> decoded =
                    libuasset::plugin_part_b::decode_usd_cache_version(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::compute_graph_header: {
                const libuasset::ValueResult<libuasset::plugin_part_b::ComputeGraphHeader> decoded =
                    libuasset::plugin_part_b::decode_compute_graph_header(swapped_flag, bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::deformer_legacy_kernels: {
                const libuasset::ValueResult<libuasset::plugin_part_b::DeformerLegacyKernels>
                    decoded = libuasset::plugin_part_b::decode_deformer_legacy_kernels(swapped_flag,
                                                                                       bytes);
                if (!decoded) {
                    return set_error(error, decoded.error());
                }
                consumed = decoded->consumed;
                break;
            }
            case Codec::none:
            default:
                return set_bounded_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                         "Part B class has no executable payload codec", GSection);
            }
            *out_consumed = consumed;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_rigvm_link_decode(uint8_t swapped, const uint8_t* data,
                                                     size_t size,
                                                     uasset_plugin_part_b_rigvm_link* out,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected URigVMLink decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::RigVMLink> decoded =
                libuasset::plugin_part_b::decode_rigvm_link(swapped != 0U, input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_rigvm_link result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.consumed = decoded->consumed;
            const std::string source = decoded->source_pin_path.to_utf8();
            const std::string target = decoded->target_pin_path.to_utf8();
            const uasset_status strings = make_uasset_strings(
                {{&source, &result.source_pin_path}, {&target, &result.target_pin_path}}, error);
            if (strings != UASSET_OK) {
                return strings;
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_rigvm_link_encode(uint8_t swapped,
                                                     const uasset_plugin_part_b_rigvm_link* link,
                                                     uint8_t** out_data, size_t* out_size,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected URigVMLink encode failure", [&]() -> uasset_status {
            if (link == nullptr || out_data == nullptr || out_size == nullptr ||
                (link->source_pin_path.data == nullptr && link->source_pin_path.length != 0U) ||
                (link->target_pin_path.data == nullptr && link->target_pin_path.length != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "RigVMLink strings and outputs are required", GSection);
            }
            libuasset::plugin_part_b::RigVMLink native;
            const libuasset::ValueResult<libuasset::FString> source =
                libuasset::FString::from_utf8(std::string_view(
                    link->source_pin_path.data != nullptr ? link->source_pin_path.data : "",
                    link->source_pin_path.length));
            const libuasset::ValueResult<libuasset::FString> target =
                libuasset::FString::from_utf8(std::string_view(
                    link->target_pin_path.data != nullptr ? link->target_pin_path.data : "",
                    link->target_pin_path.length));
            if (!source || !target) {
                return set_bounded_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                         "RigVMLink pin path is not valid UTF-8", GSection);
            }
            native.source_pin_path = std::move(*source);
            native.target_pin_path = std::move(*target);
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_rigvm_link(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "URigVMLink encode", GSection,
                                        error);
        });
}

void uasset_plugin_part_b_rigvm_link_release(uasset_plugin_part_b_rigvm_link* link) {
    if (link == nullptr) {
        return;
    }
    uasset_string_release(&link->source_pin_path);
    uasset_string_release(&link->target_pin_path);
    link->consumed = 0U;
}

uasset_status uasset_plugin_part_b_geometry_track_decode(uint8_t swapped, const uint8_t* data,
                                                         size_t size,
                                                         uasset_plugin_part_b_geometry_track* out,
                                                         uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected geometry track decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::GeometryCacheTrack> decoded =
                libuasset::plugin_part_b::decode_geometry_cache_track(swapped != 0U,
                                                                      input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_geometry_track result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.matrix_sample_count = static_cast<std::uint32_t>(decoded->matrix_samples.size());
            result.matrix_sample_time_count =
                static_cast<std::uint32_t>(decoded->matrix_sample_times.size());
            result.material_count = decoded->num_materials;
            result.consumed = decoded->consumed;
            if (allocate_array(result.matrix_sample_count * 16U, result.matrix_samples, error) !=
                    UASSET_OK ||
                allocate_array(result.matrix_sample_time_count, result.matrix_sample_times,
                               error) != UASSET_OK) {
                free_array(result.matrix_samples);
                free_array(result.matrix_sample_times);
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Geometry track array allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->matrix_samples.size(); ++i) {
                std::memcpy(result.matrix_samples + i * 16U,
                            decoded->matrix_samples[i].values.data(), 16U * sizeof(float));
            }
            if (!decoded->matrix_sample_times.empty()) {
                std::memcpy(result.matrix_sample_times, decoded->matrix_sample_times.data(),
                            decoded->matrix_sample_times.size() * sizeof(float));
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_geometry_track_encode(
    uint8_t swapped, const uasset_plugin_part_b_geometry_track* track, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected geometry track encode failure", [&]() -> uasset_status {
            if (track == nullptr || out_data == nullptr || out_size == nullptr ||
                (track->matrix_sample_count > 0U && track->matrix_samples == nullptr) ||
                (track->matrix_sample_time_count > 0U && track->matrix_sample_times == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Geometry track arrays and outputs are required",
                                         GSection);
            }
            libuasset::plugin_part_b::GeometryCacheTrack native;
            native.num_materials = track->material_count;
            native.matrix_samples.reserve(track->matrix_sample_count);
            for (std::uint32_t i = 0; i < track->matrix_sample_count; ++i) {
                libuasset::plugin_part_b::MatrixSample sample;
                std::memcpy(sample.values.data(), track->matrix_samples + i * 16U,
                            16U * sizeof(float));
                native.matrix_samples.push_back(sample);
            }
            if (track->matrix_sample_time_count > 0U) {
                native.matrix_sample_times.assign(track->matrix_sample_times,
                                                  track->matrix_sample_times +
                                                      track->matrix_sample_time_count);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_geometry_cache_track(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "UGeometryCacheTrack encode",
                                        GSection, error);
        });
}

void uasset_plugin_part_b_geometry_track_release(uasset_plugin_part_b_geometry_track* track) {
    if (track == nullptr) {
        return;
    }
    free_array(track->matrix_samples);
    free_array(track->matrix_sample_times);
    track->matrix_sample_count = 0U;
    track->matrix_sample_time_count = 0U;
    track->consumed = 0U;
}

uasset_status uasset_plugin_part_b_geometry_track_streamable_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_geometry_track_streamable* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected streamable track decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::GeometryCacheTrackStreamable>
                decoded = libuasset::plugin_part_b::decode_geometry_cache_track_streamable(
                    swapped != 0U, input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_geometry_track_streamable result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.chunk_count = static_cast<std::uint32_t>(decoded->chunks.size());
            result.sample_count = static_cast<std::uint32_t>(decoded->samples.size());
            result.visibility_sample_count =
                static_cast<std::uint32_t>(decoded->visibility_samples.size());
            result.consumed = decoded->consumed;
            if (allocate_array(result.chunk_count, result.chunks, error) != UASSET_OK ||
                allocate_array(result.sample_count, result.samples, error) != UASSET_OK ||
                allocate_array(result.visibility_sample_count, result.visibility_samples, error) !=
                    UASSET_OK) {
                free_array(result.chunks);
                free_array(result.samples);
                free_array(result.visibility_samples);
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Streamable track array allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->chunks.size(); ++i) {
                result.chunks[i].bulk = public_bulk_record(decoded->chunks[i].bulk);
                result.chunks[i].data_size = decoded->chunks[i].data_size;
                result.chunks[i].first_frame = decoded->chunks[i].first_frame;
                result.chunks[i].last_frame = decoded->chunks[i].last_frame;
            }
            for (std::size_t i = 0; i < decoded->samples.size(); ++i) {
                result.samples[i].sample_time = decoded->samples[i].sample_time;
                std::memcpy(result.samples[i].bounding_box, decoded->samples[i].bounding_box.data(),
                            6U * sizeof(float));
                result.samples[i].num_vertices = decoded->samples[i].num_vertices;
                result.samples[i].num_indices = decoded->samples[i].num_indices;
            }
            for (std::size_t i = 0; i < decoded->visibility_samples.size(); ++i) {
                result.visibility_samples[i].range_min = decoded->visibility_samples[i].range_min;
                result.visibility_samples[i].range_max = decoded->visibility_samples[i].range_max;
                result.visibility_samples[i].visible =
                    decoded->visibility_samples[i].visible ? 1U : 0U;
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_geometry_track_streamable_encode(
    uint8_t swapped, const uasset_plugin_part_b_geometry_track_streamable* track,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected streamable track encode failure", [&]() -> uasset_status {
            if (track == nullptr || out_data == nullptr || out_size == nullptr ||
                (track->chunk_count > 0U && track->chunks == nullptr) ||
                (track->sample_count > 0U && track->samples == nullptr) ||
                (track->visibility_sample_count > 0U && track->visibility_samples == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Streamable track arrays and outputs are required",
                                         GSection);
            }
            libuasset::plugin_part_b::GeometryCacheTrackStreamable native;
            native.chunks.reserve(track->chunk_count);
            for (std::uint32_t i = 0; i < track->chunk_count; ++i) {
                libuasset::plugin_part_b::GeometryTrackChunk chunk;
                chunk.bulk = bulk_record_from_public(track->chunks[i].bulk);
                chunk.data_size = track->chunks[i].data_size;
                chunk.first_frame = track->chunks[i].first_frame;
                chunk.last_frame = track->chunks[i].last_frame;
                native.chunks.push_back(chunk);
            }
            native.samples.reserve(track->sample_count);
            for (std::uint32_t i = 0; i < track->sample_count; ++i) {
                libuasset::plugin_part_b::GeometryTrackSample sample;
                sample.sample_time = track->samples[i].sample_time;
                std::memcpy(sample.bounding_box.data(), track->samples[i].bounding_box,
                            6U * sizeof(float));
                sample.num_vertices = track->samples[i].num_vertices;
                sample.num_indices = track->samples[i].num_indices;
                native.samples.push_back(sample);
            }
            native.visibility_samples.reserve(track->visibility_sample_count);
            for (std::uint32_t i = 0; i < track->visibility_sample_count; ++i) {
                libuasset::plugin_part_b::GeometryTrackVisibilitySample sample;
                sample.range_min = track->visibility_samples[i].range_min;
                sample.range_max = track->visibility_samples[i].range_max;
                sample.visible = track->visibility_samples[i].visible != 0U;
                native.visibility_samples.push_back(sample);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_geometry_cache_track_streamable(swapped != 0U,
                                                                                 native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "UGeometryCacheTrackStreamable encode", GSection, error);
        });
}

void uasset_plugin_part_b_geometry_track_streamable_release(
    uasset_plugin_part_b_geometry_track_streamable* track) {
    if (track == nullptr) {
        return;
    }
    free_array(track->chunks);
    free_array(track->samples);
    free_array(track->visibility_samples);
    track->chunk_count = 0U;
    track->sample_count = 0U;
    track->visibility_sample_count = 0U;
    track->consumed = 0U;
}

uasset_status uasset_plugin_part_b_groom_cache_decode(uint8_t swapped, const uint8_t* data,
                                                      size_t size,
                                                      uasset_plugin_part_b_groom_cache* out,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UGroomCache decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::GroomCache> decoded =
                libuasset::plugin_part_b::decode_groom_cache(swapped != 0U,
                                                             input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_groom_cache result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.chunk_count = static_cast<std::uint32_t>(decoded->chunks.size());
            result.consumed = decoded->consumed;
            if (allocate_array(result.chunk_count, result.chunks, error) != UASSET_OK) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Groom cache array allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->chunks.size(); ++i) {
                result.chunks[i].data_size = decoded->chunks[i].data_size;
                result.chunks[i].frame_index = decoded->chunks[i].frame_index;
                result.chunks[i].bulk = public_bulk_record(decoded->chunks[i].bulk);
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_groom_cache_encode(uint8_t swapped,
                                                      const uasset_plugin_part_b_groom_cache* cache,
                                                      uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UGroomCache encode failure", [&]() -> uasset_status {
            if (cache == nullptr || out_data == nullptr || out_size == nullptr ||
                (cache->chunk_count > 0U && cache->chunks == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Groom cache chunks and outputs are required", GSection);
            }
            libuasset::plugin_part_b::GroomCache native;
            native.chunks.reserve(cache->chunk_count);
            for (std::uint32_t i = 0; i < cache->chunk_count; ++i) {
                libuasset::plugin_part_b::GroomCacheChunk chunk;
                chunk.data_size = cache->chunks[i].data_size;
                chunk.frame_index = cache->chunks[i].frame_index;
                chunk.bulk = bulk_record_from_public(cache->chunks[i].bulk);
                native.chunks.push_back(chunk);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_groom_cache(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "UGroomCache encode",
                                        GSection, error);
        });
}

void uasset_plugin_part_b_groom_cache_release(uasset_plugin_part_b_groom_cache* cache) {
    if (cache == nullptr) {
        return;
    }
    free_array(cache->chunks);
    cache->chunk_count = 0U;
    cache->consumed = 0U;
}

uasset_status uasset_plugin_part_b_destructible_mesh_decode(
    uint8_t swapped, uint8_t has_collision_overlaps, const uint8_t* data, size_t size,
    uasset_plugin_part_b_destructible_mesh* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UDestructibleMesh decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::DestructibleMeshFraming>
                decoded = libuasset::plugin_part_b::decode_destructible_mesh(
                    swapped != 0U, input_bytes(data, size), has_collision_overlaps != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_destructible_mesh result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name_blob = {decoded->name_blob.size, decoded->name_blob.offset};
            result.asset_blob = {decoded->asset_blob.size, decoded->asset_blob.offset};
            if (decoded->has_collision_blob) {
                result.collision_blob = {decoded->collision_blob.size,
                                         decoded->collision_blob.offset};
                result.has_collision_blob = 1U;
            }
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_destructible_mesh_encode_save(uint8_t swapped,
                                                                 uint8_t has_collision_overlaps,
                                                                 uint8_t** out_data,
                                                                 size_t* out_size,
                                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UDestructibleMesh encode failure", [&]() -> uasset_status {
            if (out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Outputs are required", GSection);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_destructible_mesh_save(
                    swapped != 0U, has_collision_overlaps != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "UDestructibleMesh canonical save encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_destructible_fracture_settings_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_blob_range* out_blob,
    size_t* out_consumed, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected fracture settings decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_blob == nullptr || out_consumed == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and outputs are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::BlobWrapper> decoded =
                libuasset::plugin_part_b::decode_destructible_fracture_settings(
                    swapped != 0U, input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            *out_blob = {decoded->blobs[0].size, decoded->blobs[0].offset};
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        });
}

uasset_status
uasset_plugin_part_b_destructible_fracture_settings_encode(uint8_t swapped, const uint8_t* raw,
                                                           size_t raw_size, uint8_t** out_data,
                                                           size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected fracture settings encode failure", [&]() -> uasset_status {
            if ((raw == nullptr && raw_size != 0U) || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and outputs are required", GSection);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_destructible_fracture_settings(
                    swapped != 0U, input_bytes(raw, raw_size));
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "UDestructibleFractureSettings encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_control_rig_compact_transform_decode(
    uint8_t swapped, uint8_t store_compact_transforms, uint8_t legacy_full_transform,
    const uint8_t* data, size_t size, uasset_plugin_part_b_compact_transform* out,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected compact transform decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::CompactTransform> decoded =
                libuasset::plugin_part_b::decode_control_rig_compact_transform(
                    swapped != 0U, input_bytes(data, size), store_compact_transforms != 0U,
                    legacy_full_transform != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_compact_transform result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.state = decoded->state;
            result.has_position = decoded->has_position ? 1U : 0U;
            result.has_rotation = decoded->has_rotation ? 1U : 0U;
            result.has_scale = decoded->has_scale ? 1U : 0U;
            result.single_scale_x = decoded->single_scale_x ? 1U : 0U;
            std::memcpy(result.position, decoded->position.data(), 3U * sizeof(float));
            std::memcpy(result.rotation, decoded->rotation.data(), 4U * sizeof(float));
            std::memcpy(result.scale, decoded->scale.data(), 3U * sizeof(float));
            result.full_transform = decoded->full_transform ? 1U : 0U;
            std::memcpy(result.full_rotation, decoded->full_rotation.data(), 4U * sizeof(double));
            std::memcpy(result.full_translation, decoded->full_translation.data(),
                        3U * sizeof(double));
            std::memcpy(result.full_scale, decoded->full_scale.data(), 3U * sizeof(double));
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_compact_transform_encode(
    uint8_t swapped, uint8_t store_compact_transforms,
    const uasset_plugin_part_b_compact_transform* transform, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected compact transform encode failure", [&]() -> uasset_status {
            if (transform == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Transform and outputs are required", GSection);
            }
            libuasset::plugin_part_b::CompactTransform native;
            native.state = transform->state;
            native.has_position = transform->has_position != 0U;
            native.has_rotation = transform->has_rotation != 0U;
            native.has_scale = transform->has_scale != 0U;
            native.single_scale_x = transform->single_scale_x != 0U;
            std::memcpy(native.position.data(), transform->position, 3U * sizeof(float));
            std::memcpy(native.rotation.data(), transform->rotation, 4U * sizeof(float));
            std::memcpy(native.scale.data(), transform->scale, 3U * sizeof(float));
            native.full_transform = transform->full_transform != 0U;
            std::memcpy(native.full_rotation.data(), transform->full_rotation, 4U * sizeof(double));
            std::memcpy(native.full_translation.data(), transform->full_translation,
                        3U * sizeof(double));
            std::memcpy(native.full_scale.data(), transform->full_scale, 3U * sizeof(double));
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_control_rig_compact_transform(
                    swapped != 0U, native, store_compact_transforms != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "FRigCompactTransform encode",
                                        GSection, error);
        });
}

uasset_status uasset_plugin_part_b_control_rig_compact_transform_decode_ex(
    uint8_t swapped, uint8_t store_compact_transforms, uint8_t legacy_full_transform,
    uint8_t double_precision, const uint8_t* data, size_t size,
    uasset_plugin_part_b_compact_transform* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected compact transform decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::CompactTransform> decoded =
                libuasset::plugin_part_b::decode_control_rig_compact_transform(
                    swapped != 0U, input_bytes(data, size), store_compact_transforms != 0U,
                    legacy_full_transform != 0U, double_precision != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_compact_transform result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.state = decoded->state;
            result.has_position = decoded->has_position ? 1U : 0U;
            result.has_rotation = decoded->has_rotation ? 1U : 0U;
            result.has_scale = decoded->has_scale ? 1U : 0U;
            result.single_scale_x = decoded->single_scale_x ? 1U : 0U;
            std::memcpy(result.position, decoded->position.data(), 3U * sizeof(float));
            std::memcpy(result.rotation, decoded->rotation.data(), 4U * sizeof(float));
            std::memcpy(result.scale, decoded->scale.data(), 3U * sizeof(float));
            result.full_transform = decoded->full_transform ? 1U : 0U;
            std::memcpy(result.full_rotation, decoded->full_rotation.data(), 4U * sizeof(double));
            std::memcpy(result.full_translation, decoded->full_translation.data(),
                        3U * sizeof(double));
            std::memcpy(result.full_scale, decoded->full_scale.data(), 3U * sizeof(double));
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_compact_transform_encode_ex(
    uint8_t swapped, uint8_t store_compact_transforms, uint8_t double_precision,
    const uasset_plugin_part_b_compact_transform* transform, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected compact transform encode failure", [&]() -> uasset_status {
            if (transform == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Transform and outputs are required", GSection);
            }
            libuasset::plugin_part_b::CompactTransform native;
            native.state = transform->state;
            native.has_position = transform->has_position != 0U;
            native.has_rotation = transform->has_rotation != 0U;
            native.has_scale = transform->has_scale != 0U;
            native.single_scale_x = transform->single_scale_x != 0U;
            std::memcpy(native.position.data(), transform->position, 3U * sizeof(float));
            std::memcpy(native.rotation.data(), transform->rotation, 4U * sizeof(float));
            std::memcpy(native.scale.data(), transform->scale, 3U * sizeof(float));
            native.full_transform = transform->full_transform != 0U;
            std::memcpy(native.full_rotation.data(), transform->full_rotation, 4U * sizeof(double));
            std::memcpy(native.full_translation.data(), transform->full_translation,
                        3U * sizeof(double));
            std::memcpy(native.full_scale.data(), transform->full_scale, 3U * sizeof(double));
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_control_rig_compact_transform(
                    swapped != 0U, native, store_compact_transforms != 0U, double_precision != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "FRigCompactTransform encode",
                                        GSection, error);
        });
}

uasset_status uasset_plugin_part_b_control_rig_limit_enabled_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_control_limit_enabled* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected control limit decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::ControlLimitEnabled> decoded =
                libuasset::plugin_part_b::decode_control_rig_limit_enabled(swapped != 0U,
                                                                           input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_control_limit_enabled result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.minimum = decoded->minimum ? 1U : 0U;
            result.maximum = decoded->maximum ? 1U : 0U;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_limit_enabled_encode(
    uint8_t swapped, const uasset_plugin_part_b_control_limit_enabled* limit, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected control limit encode failure", [&]() -> uasset_status {
            if (limit == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Limit and outputs are required", GSection);
            }
            libuasset::plugin_part_b::ControlLimitEnabled native;
            native.minimum = limit->minimum != 0U;
            native.maximum = limit->maximum != 0U;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_control_rig_limit_enabled(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigControlLimitEnabled encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_control_rig_hierarchy_settings_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_control_rig_hierarchy_settings* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected hierarchy settings decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::RigHierarchySettings> decoded =
                libuasset::plugin_part_b::decode_control_rig_hierarchy_settings(
                    swapped != 0U, input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_control_rig_hierarchy_settings result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.control_rig_version = decoded->control_rig_version;
            result.is_serializing_to_package = decoded->is_serializing_to_package ? 1U : 0U;
            result.use_compressed_archive = decoded->use_compressed_archive ? 1U : 0U;
            result.store_compact_transforms = decoded->store_compact_transforms ? 1U : 0U;
            result.serialize_local_transform = decoded->serialize_local_transform ? 1U : 0U;
            result.serialize_global_transform = decoded->serialize_global_transform ? 1U : 0U;
            result.serialize_initial_transform = decoded->serialize_initial_transform ? 1U : 0U;
            result.serialize_current_transform = decoded->serialize_current_transform ? 1U : 0U;
            result.serialization_phase = decoded->serialization_phase;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_hierarchy_settings_encode(
    uint8_t swapped, const uasset_plugin_part_b_control_rig_hierarchy_settings* settings,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected hierarchy settings encode failure", [&]() -> uasset_status {
            if (settings == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Settings and outputs are required", GSection);
            }
            libuasset::plugin_part_b::RigHierarchySettings native;
            native.control_rig_version = settings->control_rig_version;
            native.is_serializing_to_package = settings->is_serializing_to_package != 0U;
            native.use_compressed_archive = settings->use_compressed_archive != 0U;
            native.store_compact_transforms = settings->store_compact_transforms != 0U;
            native.serialize_local_transform = settings->serialize_local_transform != 0U;
            native.serialize_global_transform = settings->serialize_global_transform != 0U;
            native.serialize_initial_transform = settings->serialize_initial_transform != 0U;
            native.serialize_current_transform = settings->serialize_current_transform != 0U;
            native.serialization_phase = settings->serialization_phase;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_control_rig_hierarchy_settings(swapped != 0U,
                                                                                native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigHierarchySerializationSettings encode", GSection,
                                        error);
        });
}

uasset_status uasset_plugin_part_b_control_rig_metadata_header_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_control_rig_metadata_header* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata header decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::ControlMetadataHeader> decoded =
                libuasset::plugin_part_b::decode_control_rig_metadata_header(
                    swapped != 0U, input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_control_rig_metadata_header result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.name = {decoded->name.index, decoded->name.number};
            result.type = decoded->type;
            result.opaque_offset = decoded->opaque_offset;
            result.opaque_size = decoded->opaque_size;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_metadata_header_encode(
    uint8_t swapped, const uasset_plugin_part_b_control_rig_metadata_header* header,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata header encode failure", [&]() -> uasset_status {
            if (header == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Header and outputs are required", GSection);
            }
            libuasset::plugin_part_b::ControlMetadataHeader native;
            native.name = {header->name.index, header->name.number};
            native.type = header->type;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_control_rig_metadata_header(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigBaseMetadata header encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_hierarchy_elements_info_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_hierarchy_elements_info* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected hierarchy elements info decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::HierarchyElementsInfo> decoded =
                libuasset::plugin_part_b::decode_hierarchy_elements_info(swapped != 0U,
                                                                         input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_hierarchy_elements_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            std::memcpy(result.counts, decoded->counts.data(), 7U * sizeof(std::uint32_t));
            result.num_components = decoded->num_components;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_hierarchy_elements_info_encode(
    uint8_t swapped, const uasset_plugin_part_b_hierarchy_elements_info* info, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected hierarchy elements info encode failure",
        [&]() -> uasset_status {
            if (info == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Info and outputs are required", GSection);
            }
            libuasset::plugin_part_b::HierarchyElementsInfo native;
            std::memcpy(native.counts.data(), info->counts, 7U * sizeof(std::uint32_t));
            native.num_components = info->num_components;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_hierarchy_elements_info(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigHierarchyElementsInfo encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_preferred_euler_angles_decode(
    uint8_t swapped, uint8_t double_precision, const uint8_t* data, size_t size,
    uasset_plugin_part_b_preferred_euler_angles* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected preferred euler angles decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::PreferredEulerAngles> decoded =
                libuasset::plugin_part_b::decode_preferred_euler_angles(
                    swapped != 0U, input_bytes(data, size), double_precision != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_preferred_euler_angles result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.rotation_order = {decoded->rotation_order.index, decoded->rotation_order.number};
            std::memcpy(result.current, decoded->current.data(), 3U * sizeof(double));
            std::memcpy(result.initial, decoded->initial.data(), 3U * sizeof(double));
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_preferred_euler_angles_encode(
    uint8_t swapped, uint8_t double_precision,
    const uasset_plugin_part_b_preferred_euler_angles* angles, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected preferred euler angles encode failure",
        [&]() -> uasset_status {
            if (angles == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Angles and outputs are required", GSection);
            }
            libuasset::plugin_part_b::PreferredEulerAngles native;
            native.rotation_order = {angles->rotation_order.index, angles->rotation_order.number};
            std::memcpy(native.current.data(), angles->current, 3U * sizeof(double));
            std::memcpy(native.initial.data(), angles->initial, 3U * sizeof(double));
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_preferred_euler_angles(swapped != 0U, native,
                                                                        double_precision != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigPreferredEulerAngles encode", GSection, error);
        });
}

namespace {

uasset_plugin_part_b_rig_metadata_value
to_public_metadata_value(const libuasset::plugin_part_b::MetadataScalarValue& value) {
    uasset_plugin_part_b_rig_metadata_value result;
    std::memset(&result, 0, sizeof(result));
    result.struct_size = static_cast<std::uint32_t>(sizeof(result));
    result.boolean = value.boolean ? 1U : 0U;
    result.float32_value = value.float32;
    result.int32_value = value.int32_value;
    result.name = {value.name.index, value.name.number};
    std::memcpy(result.vector, value.vector.data(), 3U * sizeof(double));
    std::memcpy(result.rotator, value.rotator.data(), 3U * sizeof(double));
    std::memcpy(result.quat, value.quat.data(), 4U * sizeof(double));
    std::memcpy(result.transform, value.transform.data(), 10U * sizeof(double));
    std::memcpy(result.linear_color, value.linear_color.data(), 4U * sizeof(float));
    result.consumed = value.consumed;
    return result;
}

libuasset::plugin_part_b::MetadataScalarValue
to_internal_metadata_value(const uasset_plugin_part_b_rig_metadata_value& value) {
    libuasset::plugin_part_b::MetadataScalarValue result;
    result.boolean = value.boolean != 0U;
    result.float32 = value.float32_value;
    result.int32_value = value.int32_value;
    result.name = {value.name.index, value.name.number};
    std::memcpy(result.vector.data(), value.vector, 3U * sizeof(double));
    std::memcpy(result.rotator.data(), value.rotator, 3U * sizeof(double));
    std::memcpy(result.quat.data(), value.quat, 4U * sizeof(double));
    std::memcpy(result.transform.data(), value.transform, 10U * sizeof(double));
    std::memcpy(result.linear_color.data(), value.linear_color, 4U * sizeof(float));
    result.consumed = value.consumed;
    return result;
}

} // namespace

uasset_status uasset_plugin_part_b_control_rig_metadata_scalar_decode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision, const uint8_t* data,
    size_t size, uasset_plugin_part_b_rig_metadata_value* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata scalar decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || metadata_type > 19U ||
                (metadata_type & 1U) != 0U) {
                return set_bounded_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Input bytes, output and scalar metadata type are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::MetadataScalarValue> decoded =
                libuasset::plugin_part_b::decode_metadata_scalar(
                    swapped != 0U,
                    static_cast<libuasset::plugin_part_b::MetadataType>(metadata_type),
                    input_bytes(data, size), double_precision != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            *out = to_public_metadata_value(*decoded);
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_metadata_scalar_encode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision,
    const uasset_plugin_part_b_rig_metadata_value* value, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata scalar encode failure", [&]() -> uasset_status {
            if (value == nullptr || out_data == nullptr || out_size == nullptr ||
                metadata_type > 19U || (metadata_type & 1U) != 0U) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Value, outputs and scalar metadata type are required",
                                         GSection);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_metadata_scalar(
                    swapped != 0U,
                    static_cast<libuasset::plugin_part_b::MetadataType>(metadata_type),
                    to_internal_metadata_value(*value), double_precision != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigBaseMetadata scalar encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_control_rig_metadata_array_decode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision, const uint8_t* data,
    size_t size, uasset_plugin_part_b_rig_metadata_array* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata array decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || metadata_type > 19U ||
                (metadata_type & 1U) == 0U) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes, output and array metadata type are required",
                                         GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::MetadataArrayValue> decoded =
                libuasset::plugin_part_b::decode_metadata_array(
                    swapped != 0U,
                    static_cast<libuasset::plugin_part_b::MetadataType>(metadata_type),
                    input_bytes(data, size), double_precision != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_rig_metadata_array result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.count = static_cast<std::uint32_t>(decoded->elements.size());
            result.consumed = decoded->consumed;
            if (allocate_array(result.count, result.elements, error) != UASSET_OK) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Metadata array allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->elements.size(); ++i) {
                result.elements[i] = to_public_metadata_value(decoded->elements[i]);
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_control_rig_metadata_array_encode(
    uint8_t swapped, uint32_t metadata_type, uint8_t double_precision,
    const uasset_plugin_part_b_rig_metadata_array* value, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected metadata array encode failure", [&]() -> uasset_status {
            if (value == nullptr || out_data == nullptr || out_size == nullptr ||
                metadata_type > 19U || (metadata_type & 1U) == 0U ||
                (value->count > 0U && value->elements == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Value, outputs and array metadata type are required",
                                         GSection);
            }
            libuasset::plugin_part_b::MetadataArrayValue native;
            native.elements.reserve(value->count);
            for (std::uint32_t i = 0; i < value->count; ++i) {
                native.elements.push_back(to_internal_metadata_value(value->elements[i]));
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_metadata_array(
                    swapped != 0U,
                    static_cast<libuasset::plugin_part_b::MetadataType>(metadata_type), native,
                    double_precision != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FRigBaseMetadata array encode", GSection, error);
        });
}

void uasset_plugin_part_b_control_rig_metadata_array_release(
    uasset_plugin_part_b_rig_metadata_array* value) {
    if (value == nullptr) {
        return;
    }
    free_array(value->elements);
    value->count = 0U;
    value->consumed = 0U;
}

uasset_status uasset_plugin_part_b_field_path_decode(uint8_t swapped, uint8_t has_owner_gate,
                                                     const uint8_t* data, size_t size,
                                                     uasset_plugin_part_b_field_path* out,
                                                     uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FFieldPath decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::FieldPathRecord> decoded =
                libuasset::plugin_part_b::decode_field_path(swapped != 0U, input_bytes(data, size),
                                                            has_owner_gate != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_field_path result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.segment_count = static_cast<std::uint32_t>(decoded->path.size());
            result.owner_index = decoded->owner_index;
            result.has_owner = decoded->has_owner ? 1U : 0U;
            result.consumed = decoded->consumed;
            if (allocate_array(result.segment_count, result.segments, error) != UASSET_OK) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "FFieldPath segment allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->path.size(); ++i) {
                result.segments[i] = {decoded->path[i].index, decoded->path[i].number};
            }
            *out = result;
            return UASSET_OK;
        });
}

void uasset_plugin_part_b_field_path_release(uasset_plugin_part_b_field_path* field) {
    if (field == nullptr) {
        return;
    }
    free_array(field->segments);
    field->segment_count = 0U;
    field->consumed = 0U;
}

uasset_status uasset_plugin_part_b_script_properties_decode(
    uint8_t swapped, uint8_t has_owner_gate, const uint8_t* data, size_t size,
    uasset_plugin_part_b_script_properties* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ScriptProperties decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::ScriptProperties> decoded =
                libuasset::plugin_part_b::decode_script_properties(
                    swapped != 0U, input_bytes(data, size), has_owner_gate != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_script_properties result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.count = static_cast<std::uint32_t>(decoded->properties.size());
            result.consumed = decoded->consumed;
            if (allocate_array(result.count, result.entries, error) != UASSET_OK) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "ScriptProperties allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->properties.size(); ++i) {
                const libuasset::plugin_part_b::FieldPathRecord& field = decoded->properties[i];
                uasset_plugin_part_b_field_path& entry = result.entries[i];
                std::memset(&entry, 0, sizeof(entry));
                entry.struct_size = static_cast<std::uint32_t>(sizeof(entry));
                entry.segment_count = static_cast<std::uint32_t>(field.path.size());
                entry.owner_index = field.owner_index;
                entry.has_owner = field.has_owner ? 1U : 0U;
                entry.consumed = field.consumed;
                if (allocate_array(entry.segment_count, entry.segments, error) != UASSET_OK) {
                    uasset_plugin_part_b_script_properties_release(&result);
                    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                             "ScriptProperties segment allocation failed",
                                             GSection);
                }
                for (std::size_t j = 0; j < field.path.size(); ++j) {
                    entry.segments[j] = {field.path[j].index, field.path[j].number};
                }
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_script_properties_encode(
    uint8_t swapped, uint8_t has_owner_gate,
    const uasset_plugin_part_b_script_properties* properties, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ScriptProperties encode failure", [&]() -> uasset_status {
            if (properties == nullptr || out_data == nullptr || out_size == nullptr ||
                (properties->count > 0U && properties->entries == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Properties and outputs are required", GSection);
            }
            libuasset::plugin_part_b::ScriptProperties native;
            native.properties.reserve(properties->count);
            for (std::uint32_t i = 0; i < properties->count; ++i) {
                const uasset_plugin_part_b_field_path& public_field = properties->entries[i];
                if (public_field.segment_count > 0U && public_field.segments == nullptr) {
                    return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                             "FFieldPath segments are required", GSection);
                }
                libuasset::plugin_part_b::FieldPathRecord field;
                field.owner_index = public_field.owner_index;
                field.has_owner = public_field.has_owner != 0U;
                field.path.reserve(public_field.segment_count);
                for (std::uint32_t j = 0; j < public_field.segment_count; ++j) {
                    field.path.push_back(
                        {public_field.segments[j].index, public_field.segments[j].number});
                }
                native.properties.push_back(std::move(field));
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_script_properties(swapped != 0U, native,
                                                                   has_owner_gate != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "ScriptProperties encode",
                                        GSection, error);
        });
}

void uasset_plugin_part_b_script_properties_release(
    uasset_plugin_part_b_script_properties* properties) {
    if (properties == nullptr) {
        return;
    }
    if (properties->entries != nullptr) {
        for (std::uint32_t i = 0; i < properties->count; ++i) {
            uasset_plugin_part_b_field_path_release(&properties->entries[i]);
        }
    }
    free_array(properties->entries);
    properties->count = 0U;
    properties->consumed = 0U;
}

uasset_status uasset_plugin_part_b_mutable_streamable_block_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_mutable_block* out,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FMutableStreamableBlock decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::MutableStreamableBlock> decoded =
                libuasset::plugin_part_b::decode_mutable_streamable_block(swapped != 0U,
                                                                          input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_mutable_block result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.file_id = decoded->file_id;
            result.flags = decoded->flags;
            result.reserved_padding = decoded->reserved_padding;
            result.offset = decoded->offset;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_mutable_streamable_block_encode(
    uint8_t swapped, const uasset_plugin_part_b_mutable_block* block, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FMutableStreamableBlock encode failure",
        [&]() -> uasset_status {
            if (block == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Block and outputs are required", GSection);
            }
            libuasset::plugin_part_b::MutableStreamableBlock native;
            native.file_id = block->file_id;
            native.flags = block->flags;
            native.reserved_padding = block->reserved_padding;
            native.offset = block->offset;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_mutable_streamable_block(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FMutableStreamableBlock encode", GSection, error);
        });
}

uasset_status uasset_plugin_part_b_mutable_bulk_data_decode(
    uint8_t swapped, uint8_t cooked, const uint8_t* data, size_t size,
    uasset_plugin_part_b_mutable_bulk_data* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FModelStreamableBulkData decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::MutableStreamableBulkData>
                decoded = libuasset::plugin_part_b::decode_mutable_streamable_bulk_data(
                    swapped != 0U, input_bytes(data, size), cooked != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_mutable_bulk_data result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.streamable_count = static_cast<std::uint32_t>(decoded->streamables.size());
            result.bulk_data_count = static_cast<std::uint32_t>(decoded->bulk_datas.size());
            result.consumed = decoded->consumed;
            if (allocate_array(result.streamable_count, result.streamables, error) != UASSET_OK ||
                allocate_array(result.bulk_data_count, result.bulk_datas, error) != UASSET_OK) {
                free_array(result.streamables);
                free_array(result.bulk_datas);
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "FModelStreamableBulkData allocation failed", GSection);
            }
            for (std::size_t i = 0; i < decoded->streamables.size(); ++i) {
                result.streamables[i].key = decoded->streamables[i].first;
                result.streamables[i].block.struct_size =
                    static_cast<std::uint32_t>(sizeof(uasset_plugin_part_b_mutable_block));
                result.streamables[i].block.file_id = decoded->streamables[i].second.file_id;
                result.streamables[i].block.flags = decoded->streamables[i].second.flags;
                result.streamables[i].block.reserved_padding =
                    decoded->streamables[i].second.reserved_padding;
                result.streamables[i].block.offset = decoded->streamables[i].second.offset;
                result.streamables[i].block.consumed = decoded->streamables[i].second.consumed;
            }
            for (std::size_t i = 0; i < decoded->bulk_datas.size(); ++i) {
                result.bulk_datas[i] = public_bulk_record(decoded->bulk_datas[i]);
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_mutable_bulk_data_encode(
    uint8_t swapped, uint8_t cooked, const uasset_plugin_part_b_mutable_bulk_data* data,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FModelStreamableBulkData encode failure",
        [&]() -> uasset_status {
            if (data == nullptr || out_data == nullptr || out_size == nullptr ||
                (data->streamable_count > 0U && data->streamables == nullptr) ||
                (data->bulk_data_count > 0U && data->bulk_datas == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Data and outputs are required", GSection);
            }
            libuasset::plugin_part_b::MutableStreamableBulkData native;
            native.cooked = cooked != 0U;
            native.streamables.reserve(data->streamable_count);
            for (std::uint32_t i = 0; i < data->streamable_count; ++i) {
                const uasset_plugin_part_b_mutable_block& block = data->streamables[i].block;
                libuasset::plugin_part_b::MutableStreamableBlock internal;
                internal.file_id = block.file_id;
                internal.flags = block.flags;
                internal.reserved_padding = block.reserved_padding;
                internal.offset = block.offset;
                native.streamables.emplace_back(data->streamables[i].key, internal);
            }
            native.bulk_datas.reserve(data->bulk_data_count);
            for (std::uint32_t i = 0; i < data->bulk_data_count; ++i) {
                native.bulk_datas.push_back(bulk_record_from_public(data->bulk_datas[i]));
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_mutable_streamable_bulk_data(swapped != 0U,
                                                                              native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "FModelStreamableBulkData encode", GSection, error);
        });
}

void uasset_plugin_part_b_mutable_bulk_data_release(uasset_plugin_part_b_mutable_bulk_data* data) {
    if (data == nullptr) {
        return;
    }
    free_array(data->streamables);
    free_array(data->bulk_datas);
    data->streamable_count = 0U;
    data->bulk_data_count = 0U;
    data->consumed = 0U;
}

uasset_status uasset_plugin_part_b_direct_soft_object_path_decode(
    uint8_t swapped, const uint8_t* data, size_t size, uasset_plugin_part_b_soft_object_path* out,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FSoftObjectPath decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::DirectSoftObjectPath> decoded =
                libuasset::plugin_part_b::decode_direct_soft_object_path(swapped != 0U,
                                                                         input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_soft_object_path result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.package_name = {decoded->package_name.index, decoded->package_name.number};
            result.asset_name = {decoded->asset_name.index, decoded->asset_name.number};
            result.consumed = decoded->consumed;
            const uasset_status sub_status =
                make_uasset_string(decoded->sub_path, &result.sub_path, error);
            if (sub_status != UASSET_OK) {
                return sub_status;
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_direct_soft_object_path_encode(
    uint8_t swapped, const uasset_plugin_part_b_soft_object_path* path, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FSoftObjectPath encode failure", [&]() -> uasset_status {
            if (path == nullptr || out_data == nullptr || out_size == nullptr ||
                (path->sub_path.data == nullptr && path->sub_path.length != 0U)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Path and outputs are required", GSection);
            }
            libuasset::plugin_part_b::DirectSoftObjectPath native;
            native.package_name = {path->package_name.index, path->package_name.number};
            native.asset_name = {path->asset_name.index, path->asset_name.number};
            native.sub_path.assign(path->sub_path.data != nullptr ? path->sub_path.data : "",
                                   path->sub_path.length);
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_direct_soft_object_path(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "FSoftObjectPath encode",
                                        GSection, error);
        });
}

void uasset_plugin_part_b_soft_object_path_release(uasset_plugin_part_b_soft_object_path* path) {
    if (path == nullptr) {
        return;
    }
    uasset_string_release(&path->sub_path);
    path->consumed = 0U;
}

uasset_status uasset_plugin_part_b_ftg_material_decode(uint8_t swapped, const uint8_t* data,
                                                       size_t size,
                                                       uasset_plugin_part_b_soft_object_path* out,
                                                       uasset_error* error) {
    return uasset_plugin_part_b_direct_soft_object_path_decode(swapped, data, size, out, error);
}

uasset_status uasset_plugin_part_b_ftg_material_encode(
    uint8_t swapped, const uasset_plugin_part_b_soft_object_path* path, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return uasset_plugin_part_b_direct_soft_object_path_encode(swapped, path, out_data, out_size,
                                                               error);
}

uasset_status uasset_plugin_part_b_pose_search_index_base_decode(
    uint8_t swapped, uint8_t include_editor_stats, const uint8_t* data, size_t size,
    uasset_plugin_part_b_pose_search_index_base* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FSearchIndex base decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::PoseSearchIndexBase> decoded =
                libuasset::plugin_part_b::decode_pose_search_index_base(
                    swapped != 0U, input_bytes(data, size), include_editor_stats != 0U);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_pose_search_index_base result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.values_count = static_cast<std::uint32_t>(decoded->values.size());
            result.pose_metadata_count = static_cast<std::uint32_t>(decoded->pose_metadata.size());
            result.asset_count = static_cast<std::uint32_t>(decoded->assets.size());
            result.event_count = static_cast<std::uint32_t>(decoded->events.size());
            result.any_block_transition = decoded->any_block_transition ? 1U : 0U;
            result.min_cost_addend = decoded->min_cost_addend;
            result.has_editor_stats = decoded->has_editor_stats ? 1U : 0U;
            std::memcpy(result.editor_stats, decoded->editor_stats.data(), 4U * sizeof(float));
            result.consumed = decoded->consumed;
            result.values_to_pose_indexes.max_key = decoded->values_to_pose_indexes.max_key;
            result.values_to_pose_indexes.max_value = decoded->values_to_pose_indexes.max_value;
            result.values_to_pose_indexes.delta_key_value =
                decoded->values_to_pose_indexes.delta_key_value;
            result.values_to_pose_indexes.value_count =
                static_cast<std::uint32_t>(decoded->values_to_pose_indexes.values.size());

            const bool allocations_ok =
                allocate_array(result.values_count, result.values, error) == UASSET_OK &&
                allocate_array(result.values_to_pose_indexes.value_count,
                               result.values_to_pose_indexes.values, error) == UASSET_OK &&
                allocate_array(result.pose_metadata_count, result.pose_metadata, error) ==
                    UASSET_OK &&
                allocate_array(result.asset_count, result.assets, error) == UASSET_OK &&
                allocate_array(result.event_count, result.events, error) == UASSET_OK;
            if (!allocations_ok) {
                free_array(result.values);
                free_array(result.values_to_pose_indexes.values);
                free_array(result.pose_metadata);
                free_array(result.assets);
                free_array(result.events);
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "FSearchIndex allocation failed", GSection);
            }
            if (!decoded->values.empty()) {
                std::memcpy(result.values, decoded->values.data(),
                            decoded->values.size() * sizeof(float));
            }
            if (!decoded->values_to_pose_indexes.values.empty()) {
                std::memcpy(result.values_to_pose_indexes.values,
                            decoded->values_to_pose_indexes.values.data(),
                            decoded->values_to_pose_indexes.values.size() * sizeof(std::int32_t));
            }
            for (std::size_t i = 0; i < decoded->pose_metadata.size(); ++i) {
                const libuasset::plugin_part_b::PoseMetadata& source = decoded->pose_metadata[i];
                result.pose_metadata[i].value_offset = source.value_offset;
                result.pose_metadata[i].asset_index = source.asset_index;
                result.pose_metadata[i].in_block_transition = source.in_block_transition ? 1U : 0U;
                result.pose_metadata[i].cost_addend = source.cost_addend;
            }
            for (std::size_t i = 0; i < decoded->assets.size(); ++i) {
                const libuasset::plugin_part_b::SearchIndexAsset& source = decoded->assets[i];
                uasset_plugin_part_b_search_index_asset& target = result.assets[i];
                target.source_asset_idx = source.source_asset_idx;
                target.mirrored = source.mirrored ? 1U : 0U;
                target.looping = source.looping ? 1U : 0U;
                target.disable_reselection = source.disable_reselection ? 1U : 0U;
                target.permutation_idx = source.permutation_idx;
                target.blend_parameter_x = source.blend_parameter_x;
                target.blend_parameter_y = source.blend_parameter_y;
                target.first_pose_idx = source.first_pose_idx;
                target.first_sample_idx = source.first_sample_idx;
                target.last_sample_idx = source.last_sample_idx;
                target.to_real_time_factor = source.to_real_time_factor;
            }
            for (std::size_t i = 0; i < decoded->events.size(); ++i) {
                const libuasset::plugin_part_b::SearchIndexEvent& source = decoded->events[i];
                uasset_plugin_part_b_search_index_event& target = result.events[i];
                target.tag = {source.tag.index, source.tag.number};
                target.pose_count = static_cast<std::uint32_t>(source.pose_indices.size());
                if (allocate_array(target.pose_count, target.pose_indices, error) != UASSET_OK) {
                    uasset_plugin_part_b_pose_search_index_base_release(&result);
                    return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                             "FSearchIndex event allocation failed", GSection);
                }
                if (!source.pose_indices.empty()) {
                    std::memcpy(target.pose_indices, source.pose_indices.data(),
                                source.pose_indices.size() * sizeof(std::int32_t));
                }
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_pose_search_index_base_encode(
    uint8_t swapped, const uasset_plugin_part_b_pose_search_index_base* index, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FSearchIndex base encode failure", [&]() -> uasset_status {
            if (index == nullptr || out_data == nullptr || out_size == nullptr ||
                (index->values_count > 0U && index->values == nullptr) ||
                (index->values_to_pose_indexes.value_count > 0U &&
                 index->values_to_pose_indexes.values == nullptr) ||
                (index->pose_metadata_count > 0U && index->pose_metadata == nullptr) ||
                (index->asset_count > 0U && index->assets == nullptr) ||
                (index->event_count > 0U && index->events == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Index arrays and outputs are required", GSection);
            }
            libuasset::plugin_part_b::PoseSearchIndexBase native;
            if (index->values_count > 0U) {
                native.values.assign(index->values, index->values + index->values_count);
            }
            native.values_to_pose_indexes.max_key = index->values_to_pose_indexes.max_key;
            native.values_to_pose_indexes.max_value = index->values_to_pose_indexes.max_value;
            native.values_to_pose_indexes.delta_key_value =
                index->values_to_pose_indexes.delta_key_value;
            if (index->values_to_pose_indexes.value_count > 0U) {
                native.values_to_pose_indexes.values.assign(
                    index->values_to_pose_indexes.values,
                    index->values_to_pose_indexes.values +
                        index->values_to_pose_indexes.value_count);
            }
            native.pose_metadata.reserve(index->pose_metadata_count);
            for (std::uint32_t i = 0; i < index->pose_metadata_count; ++i) {
                libuasset::plugin_part_b::PoseMetadata metadata;
                metadata.value_offset = index->pose_metadata[i].value_offset;
                metadata.asset_index = index->pose_metadata[i].asset_index;
                metadata.in_block_transition = index->pose_metadata[i].in_block_transition != 0U;
                metadata.cost_addend = index->pose_metadata[i].cost_addend;
                native.pose_metadata.push_back(metadata);
            }
            native.any_block_transition = index->any_block_transition != 0U;
            native.assets.reserve(index->asset_count);
            for (std::uint32_t i = 0; i < index->asset_count; ++i) {
                const uasset_plugin_part_b_search_index_asset& source = index->assets[i];
                libuasset::plugin_part_b::SearchIndexAsset asset;
                asset.source_asset_idx = source.source_asset_idx;
                asset.mirrored = source.mirrored != 0U;
                asset.looping = source.looping != 0U;
                asset.disable_reselection = source.disable_reselection != 0U;
                asset.permutation_idx = source.permutation_idx;
                asset.blend_parameter_x = source.blend_parameter_x;
                asset.blend_parameter_y = source.blend_parameter_y;
                asset.first_pose_idx = source.first_pose_idx;
                asset.first_sample_idx = source.first_sample_idx;
                asset.last_sample_idx = source.last_sample_idx;
                asset.to_real_time_factor = source.to_real_time_factor;
                native.assets.push_back(asset);
            }
            native.events.reserve(index->event_count);
            for (std::uint32_t i = 0; i < index->event_count; ++i) {
                const uasset_plugin_part_b_search_index_event& source = index->events[i];
                if (source.pose_count > 0U && source.pose_indices == nullptr) {
                    return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                             "Event pose indices are required", GSection);
                }
                libuasset::plugin_part_b::SearchIndexEvent event;
                event.tag = {source.tag.index, source.tag.number};
                if (source.pose_count > 0U) {
                    event.pose_indices.assign(source.pose_indices,
                                              source.pose_indices + source.pose_count);
                }
                native.events.push_back(std::move(event));
            }
            native.min_cost_addend = index->min_cost_addend;
            native.has_editor_stats = index->has_editor_stats != 0U;
            std::memcpy(native.editor_stats.data(), index->editor_stats, 4U * sizeof(float));
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_pose_search_index_base(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "FSearchIndex base encode",
                                        GSection, error);
        });
}

void uasset_plugin_part_b_pose_search_index_base_release(
    uasset_plugin_part_b_pose_search_index_base* index) {
    if (index == nullptr) {
        return;
    }
    free_array(index->values);
    free_array(index->values_to_pose_indexes.values);
    free_array(index->pose_metadata);
    free_array(index->assets);
    if (index->events != nullptr) {
        for (std::uint32_t i = 0; i < index->event_count; ++i) {
            free_array(index->events[i].pose_indices);
        }
    }
    free_array(index->events);
    index->values_count = 0U;
    index->pose_metadata_count = 0U;
    index->asset_count = 0U;
    index->event_count = 0U;
    index->consumed = 0U;
}

uasset_status
uasset_plugin_part_b_acl_database_framing_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uasset_plugin_part_b_acl_database_framing* out,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ACL database framing decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::AclDatabaseFraming> decoded =
                libuasset::plugin_part_b::decode_acl_database_framing(swapped != 0U,
                                                                      input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_acl_database_framing result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.cooked = decoded->cooked ? 1U : 0U;
            result.has_bulk_record = decoded->has_bulk_record ? 1U : 0U;
            if (decoded->has_bulk_record) {
                result.bulk = public_bulk_record(decoded->bulk);
            }
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_acl_database_framing_encode(
    uint8_t swapped, const uasset_plugin_part_b_acl_database_framing* framing, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ACL database framing encode failure", [&]() -> uasset_status {
            if (framing == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Framing and outputs are required", GSection);
            }
            libuasset::plugin_part_b::AclDatabaseFraming native;
            native.cooked = framing->cooked != 0U;
            native.has_bulk_record = framing->has_bulk_record != 0U;
            native.bulk = bulk_record_from_public(framing->bulk);
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_acl_database_framing(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "ACL database framing encode",
                                        GSection, error);
        });
}

uasset_status
uasset_plugin_part_b_usd_cache_version_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                              uasset_plugin_part_b_usd_cache_version* out,
                                              uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected USD cache version decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::UsdCacheVersion> decoded =
                libuasset::plugin_part_b::decode_usd_cache_version(swapped != 0U,
                                                                   input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_usd_cache_version result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.version = decoded->version;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_usd_cache_version_encode(uint8_t swapped, uint8_t** out_data,
                                                            size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected USD cache version encode failure", [&]() -> uasset_status {
            if (out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Outputs are required", GSection);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_usd_cache_version(swapped != 0U);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "USD cache version encode",
                                        GSection, error);
        });
}

uasset_status
uasset_plugin_part_b_compute_graph_header_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uasset_plugin_part_b_compute_graph_header* out,
                                                 uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UComputeGraph header decode failure", [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::ComputeGraphHeader> decoded =
                libuasset::plugin_part_b::decode_compute_graph_header(swapped != 0U,
                                                                      input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_compute_graph_header result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.kernel_resource_count = decoded->kernel_resource_count;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_compute_graph_header_encode(
    uint8_t swapped, const uasset_plugin_part_b_compute_graph_header* header, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UComputeGraph header encode failure", [&]() -> uasset_status {
            if (header == nullptr || out_data == nullptr || out_size == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Header and outputs are required", GSection);
            }
            libuasset::plugin_part_b::ComputeGraphHeader native;
            native.kernel_resource_count = header->kernel_resource_count;
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_compute_graph_header(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size, "UComputeGraph header encode",
                                        GSection, error);
        });
}

uasset_status uasset_plugin_part_b_deformer_legacy_kernels_decode(
    uint8_t swapped, const uint8_t* data, size_t size,
    uasset_plugin_part_b_deformer_legacy_kernels* out, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UOptimusDeformer legacy kernel decode failure",
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Input bytes and output are required", GSection);
            }
            const libuasset::ValueResult<libuasset::plugin_part_b::DeformerLegacyKernels> decoded =
                libuasset::plugin_part_b::decode_deformer_legacy_kernels(swapped != 0U,
                                                                         input_bytes(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_plugin_part_b_deformer_legacy_kernels result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.num_kernels = static_cast<std::uint32_t>(decoded->num_kernels);
            result.consumed = decoded->consumed;
            if (allocate_array(static_cast<std::size_t>(decoded->num_kernels),
                               result.resources_per_kernel, error) != UASSET_OK) {
                return set_bounded_error(error, UASSET_ERROR_INTERNAL,
                                         "Legacy kernel array allocation failed", GSection);
            }
            if (!decoded->resources_per_kernel.empty()) {
                std::memcpy(result.resources_per_kernel, decoded->resources_per_kernel.data(),
                            decoded->resources_per_kernel.size() * sizeof(std::int32_t));
            }
            *out = result;
            return UASSET_OK;
        });
}

uasset_status uasset_plugin_part_b_deformer_legacy_kernels_encode(
    uint8_t swapped, const uasset_plugin_part_b_deformer_legacy_kernels* kernels,
    uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected UOptimusDeformer legacy kernel encode failure",
        [&]() -> uasset_status {
            if (kernels == nullptr || out_data == nullptr || out_size == nullptr ||
                (kernels->num_kernels > 0U && kernels->resources_per_kernel == nullptr)) {
                return set_bounded_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                         "Kernels and outputs are required", GSection);
            }
            libuasset::plugin_part_b::DeformerLegacyKernels native;
            native.num_kernels = static_cast<std::int32_t>(kernels->num_kernels);
            if (kernels->num_kernels > 0U) {
                native.resources_per_kernel.assign(kernels->resources_per_kernel,
                                                   kernels->resources_per_kernel +
                                                       kernels->num_kernels);
            }
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::plugin_part_b::encode_deformer_legacy_kernels(swapped != 0U, native);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return publish_uasset_bytes(*encoded, out_data, out_size,
                                        "UOptimusDeformer legacy kernel encode", GSection, error);
        });
}

void uasset_plugin_part_b_deformer_legacy_kernels_release(
    uasset_plugin_part_b_deformer_legacy_kernels* kernels) {
    if (kernels == nullptr) {
        return;
    }
    free_array(kernels->resources_per_kernel);
    kernels->num_kernels = 0U;
    kernels->consumed = 0U;
}
