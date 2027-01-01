// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/mesh_native.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/mesh_native_conformance.h"
#include "assets/skeletal_mesh_native.h"
#include "assets/static_mesh_native.h"

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::publish_uasset_bytes;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "mesh-native";

/** Validates a caller output structure's leading struct_size field. */
template <typename T> bool valid_struct_size(const T* value) noexcept {
    return value != nullptr && value->struct_size == static_cast<std::uint32_t>(sizeof(T));
}

/** Publishes encoded bytes to caller outputs; leaves outputs unchanged on failure. */
uasset_status publish_bytes(const ValueResult<std::vector<std::uint8_t>>& encoded,
                            std::uint8_t** out_data, size_t* out_size, uasset_error* error) {
    if (!encoded) {
        return set_error(error, encoded.error());
    }
    return publish_uasset_bytes(*encoded, out_data, out_size,
                                "Mesh native output allocation failed", GSection, error);
}

constexpr const char* GDecodeInputMessage = "Input bytes and outputs are required";

} // namespace

uasset_status uasset_mesh_packed_mip_header_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uasset_mesh_packed_mip_header* out,
                                                   size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            if (out->struct_size != 0U &&
                out->struct_size != static_cast<std::uint32_t>(sizeof(*out))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "struct_size does not match this library build", GSection);
            }
            ValueResult<libuasset::MeshPackedMipHeader> decoded =
                libuasset::decode_mesh_packed_mip_header(
                    swapped, std::span<const std::uint8_t>(data, size), out_consumed);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_mesh_packed_mip_header result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.version = decoded->version;
            result.mode = decoded->mode;
            result.reserved0 = decoded->reserved0;
            result.size_x = decoded->size_x;
            result.size_y = decoded->size_y;
            result.size_z = decoded->size_z;
            result.reserved1 = decoded->reserved1;
            result.num_bricks = decoded->num_bricks;
            result.face_bytes = decoded->face_bytes;
            result.side_bytes = decoded->side_bytes;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected DFPK header decode failure");
}

uasset_status uasset_mesh_packed_mip_header_encode(uint8_t swapped,
                                                   const uasset_mesh_packed_mip_header* header,
                                                   uint8_t** out_data, size_t* out_size,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(header) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Header, out_data and out_size are required", GSection);
            }
            libuasset::MeshPackedMipHeader internal;
            internal.version = header->version;
            internal.mode = header->mode;
            internal.reserved0 = header->reserved0;
            internal.size_x = header->size_x;
            internal.size_y = header->size_y;
            internal.size_z = header->size_z;
            internal.reserved1 = header->reserved1;
            internal.num_bricks = header->num_bricks;
            internal.face_bytes = header->face_bytes;
            internal.side_bytes = header->side_bytes;
            return publish_bytes(libuasset::encode_mesh_packed_mip_header(swapped, internal),
                                 out_data, out_size, error);
        },
        GSection, "Unexpected DFPK header encode failure");
}

uasset_status uasset_mesh_packed_mip_header_validate(const uasset_mesh_packed_mip_header* header,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (header == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Header is required",
                                    GSection);
            }
            libuasset::MeshPackedMipHeader internal;
            internal.version = header->version;
            internal.mode = header->mode;
            internal.size_x = header->size_x;
            internal.size_y = header->size_y;
            internal.size_z = header->size_z;
            internal.num_bricks = header->num_bricks;
            const libuasset::Status validation =
                libuasset::validate_mesh_packed_mip_header(internal);
            if (!validation) {
                return set_error(error, validation.error());
            }
            return UASSET_OK;
        },
        GSection, "Unexpected DFPK header validation failure");
}

uasset_status uasset_static_mesh_section_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uint8_t has_force_opaque_field,
                                                uint8_t editor_uv_data, uint32_t uv_channel_count,
                                                uasset_static_mesh_section_info* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            if (out->struct_size != 0U &&
                out->struct_size != static_cast<std::uint32_t>(sizeof(*out))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "struct_size does not match this library build", GSection);
            }
            if (uv_channel_count > 8U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uv_channel_count must be at most 8", GSection);
            }
            libuasset::MeshNativeGates gates;
            gates.section_force_opaque_field = has_force_opaque_field != 0U;
            ValueResult<libuasset::StaticMeshSection> decoded =
                libuasset::decode_static_mesh_section(
                    swapped != 0U, std::span<const std::uint8_t>(data, size), gates,
                    editor_uv_data != 0U, uv_channel_count);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_static_mesh_section_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.material_index = decoded->material_index;
            result.first_index = decoded->first_index;
            result.num_triangles = decoded->num_triangles;
            result.min_vertex_index = decoded->min_vertex_index;
            result.max_vertex_index = decoded->max_vertex_index;
            result.enable_collision = decoded->enable_collision ? 1U : 0U;
            result.cast_shadow = decoded->cast_shadow ? 1U : 0U;
            result.force_opaque = decoded->force_opaque ? 1U : 0U;
            result.has_force_opaque_field = decoded->has_force_opaque_field ? 1U : 0U;
            result.visible_in_ray_tracing = decoded->visible_in_ray_tracing ? 1U : 0U;
            result.affect_distance_field_lighting =
                decoded->affect_distance_field_lighting ? 1U : 0U;
            result.has_editor_uv_data = editor_uv_data != 0U ? 1U : 0U;
            result.uv_channel_count = static_cast<uint8_t>(uv_channel_count);
            for (std::uint32_t channel = 0U; channel < decoded->uv_densities.size() && channel < 8U;
                 ++channel) {
                result.uv_densities[channel] = decoded->uv_densities[channel];
                result.uv_weights[channel] = decoded->uv_weights[channel];
            }
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FStaticMeshSection decode failure");
}

uasset_status uasset_static_mesh_section_encode(uint8_t swapped,
                                                const uasset_static_mesh_section_info* section,
                                                uint8_t editor_uv_data, uint8_t** out_data,
                                                size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(section) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Section, out_data and out_size are required", GSection);
            }
            if (section->uv_channel_count > 8U) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "uv_channel_count must be at most 8", GSection);
            }
            libuasset::MeshNativeGates gates;
            libuasset::StaticMeshSection internal;
            internal.material_index = section->material_index;
            internal.first_index = section->first_index;
            internal.num_triangles = section->num_triangles;
            internal.min_vertex_index = section->min_vertex_index;
            internal.max_vertex_index = section->max_vertex_index;
            internal.enable_collision = section->enable_collision != 0U;
            internal.cast_shadow = section->cast_shadow != 0U;
            internal.force_opaque = section->force_opaque != 0U;
            internal.visible_in_ray_tracing = section->visible_in_ray_tracing != 0U;
            internal.affect_distance_field_lighting = section->affect_distance_field_lighting != 0U;
            if (editor_uv_data != 0U) {
                internal.uv_densities.assign(section->uv_densities,
                                             section->uv_densities + section->uv_channel_count);
                internal.uv_weights.assign(section->uv_weights,
                                           section->uv_weights + section->uv_channel_count);
            }
            return publish_bytes(libuasset::encode_static_mesh_section(swapped != 0U, internal,
                                                                       gates, editor_uv_data != 0U,
                                                                       section->uv_channel_count),
                                 out_data, out_size, error);
        },
        GSection, "Unexpected FStaticMeshSection encode failure");
}

uasset_status uasset_static_mesh_availability_decode(uint8_t swapped, const uint8_t* data,
                                                     size_t size,
                                                     uasset_static_mesh_availability_info* out,
                                                     size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            if (out->struct_size != 0U &&
                out->struct_size != static_cast<std::uint32_t>(sizeof(*out))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "struct_size does not match this library build", GSection);
            }
            ValueResult<libuasset::StaticMeshAvailabilityInfo> decoded =
                libuasset::decode_static_mesh_availability_info(
                    swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_static_mesh_availability_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.depth_only_num_triangles = decoded->depth_only_num_triangles;
            result.packed = decoded->packed;
            result.unknown_packed_bits = decoded->unknown_packed_bits;
            result.legacy_adjacency_info = decoded->legacy_adjacency_info ? 1U : 0U;
            result.has_depth_only_indices = decoded->has_depth_only_indices ? 1U : 0U;
            result.has_reversed_indices = decoded->has_reversed_indices ? 1U : 0U;
            result.has_reversed_depth_only_indices =
                decoded->has_reversed_depth_only_indices ? 1U : 0U;
            result.has_color_vertex_data = decoded->has_color_vertex_data ? 1U : 0U;
            result.has_wireframe_indices = decoded->has_wireframe_indices ? 1U : 0U;
            *out_consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected availability info decode failure");
}

uasset_status
uasset_static_mesh_availability_encode(uint8_t swapped,
                                       const uasset_static_mesh_availability_info* info,
                                       uint8_t** out_data, size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(info) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Info, out_data and out_size are required", GSection);
            }
            libuasset::StaticMeshAvailabilityInfo internal;
            internal.depth_only_num_triangles = info->depth_only_num_triangles;
            internal.packed = info->packed;
            internal.unknown_packed_bits = info->unknown_packed_bits;
            internal.legacy_adjacency_info = info->legacy_adjacency_info != 0U;
            internal.has_depth_only_indices = info->has_depth_only_indices != 0U;
            internal.has_reversed_indices = info->has_reversed_indices != 0U;
            internal.has_reversed_depth_only_indices = info->has_reversed_depth_only_indices != 0U;
            internal.has_color_vertex_data = info->has_color_vertex_data != 0U;
            internal.has_wireframe_indices = info->has_wireframe_indices != 0U;
            return publish_bytes(
                libuasset::encode_static_mesh_availability_info(swapped != 0U, internal), out_data,
                out_size, error);
        },
        GSection, "Unexpected availability info encode failure");
}

uasset_status
uasset_ray_tracing_geometry_offline_header_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                  uasset_ray_tracing_geometry_offline_header* out,
                                                  size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            ValueResult<libuasset::StaticMeshRayTracingGeometryHeader> decoded =
                libuasset::decode_ray_tracing_geometry_offline_header(
                    swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_ray_tracing_geometry_offline_header result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.offline_bvh_offset = decoded->offline_bvh_offset;
            result.offline_bvh_size = decoded->offline_bvh_size;
            result.quantized_mesh_offset = decoded->quantized_mesh_offset;
            result.quantized_mesh_size = decoded->quantized_mesh_size;
            result.bvh_node_data_offset = decoded->bvh_node_data_offset;
            result.bvh_node_data_num = decoded->bvh_node_data_num;
            *out_consumed = 24U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected ray-tracing header decode failure");
}

uasset_status uasset_ray_tracing_geometry_offline_header_encode(
    uint8_t swapped, const uasset_ray_tracing_geometry_offline_header* header, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(header) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Header, out_data and out_size are required", GSection);
            }
            libuasset::StaticMeshRayTracingGeometryHeader internal;
            internal.offline_bvh_offset = header->offline_bvh_offset;
            internal.offline_bvh_size = header->offline_bvh_size;
            internal.quantized_mesh_offset = header->quantized_mesh_offset;
            internal.quantized_mesh_size = header->quantized_mesh_size;
            internal.bvh_node_data_offset = header->bvh_node_data_offset;
            internal.bvh_node_data_num = header->bvh_node_data_num;
            return publish_bytes(
                libuasset::encode_ray_tracing_geometry_offline_header(swapped != 0U, internal),
                out_data, out_size, error);
        },
        GSection, "Unexpected ray-tracing header encode failure");
}

uasset_status uasset_nanite_page_streaming_state_decode(uint8_t swapped, const uint8_t* data,
                                                        size_t size,
                                                        uasset_nanite_page_streaming_state* out,
                                                        size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            ValueResult<libuasset::NanitePageStreamingState> decoded =
                libuasset::decode_nanite_page_streaming_state(
                    swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_nanite_page_streaming_state result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.bulk_offset = decoded->bulk_offset;
            result.bulk_size = decoded->bulk_size;
            result.page_size = decoded->page_size;
            result.dependencies_start = decoded->dependencies_start;
            result.dependencies_num = decoded->dependencies_num;
            result.max_hierarchy_depth = decoded->max_hierarchy_depth;
            result.flags = decoded->flags;
            *out_consumed = 20U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FPageStreamingState decode failure");
}

uasset_status uasset_nanite_page_streaming_state_encode(
    uint8_t swapped, const uasset_nanite_page_streaming_state* state, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(state) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "State, out_data and out_size are required", GSection);
            }
            libuasset::NanitePageStreamingState internal;
            internal.bulk_offset = state->bulk_offset;
            internal.bulk_size = state->bulk_size;
            internal.page_size = state->page_size;
            internal.dependencies_start = state->dependencies_start;
            internal.dependencies_num = state->dependencies_num;
            internal.max_hierarchy_depth = state->max_hierarchy_depth;
            internal.flags = state->flags;
            return publish_bytes(
                libuasset::encode_nanite_page_streaming_state(swapped != 0U, internal), out_data,
                out_size, error);
        },
        GSection, "Unexpected FPageStreamingState encode failure");
}

uasset_status uasset_nanite_page_range_key_decode(uint32_t raw, uint8_t* out_count,
                                                  uint32_t* out_start_index,
                                                  uint8_t* out_has_streaming_pages,
                                                  uint8_t* out_multi_range, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_count == nullptr || out_start_index == nullptr ||
                out_has_streaming_pages == nullptr || out_multi_range == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            const libuasset::NanitePageRangeKey key = libuasset::decode_nanite_page_range_key(raw);
            *out_count = key.count;
            *out_start_index = key.start_index;
            *out_has_streaming_pages = key.has_streaming_pages ? 1U : 0U;
            *out_multi_range = key.multi_range ? 1U : 0U;
            return UASSET_OK;
        },
        GSection, "Unexpected FPageRangeKey decode failure");
}

uasset_status uasset_nanite_page_range_key_encode(uint8_t count, uint32_t start_index,
                                                  uint8_t has_streaming_pages, uint8_t multi_range,
                                                  uint32_t* out_raw, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out_raw == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "out_raw is required",
                                    GSection);
            }
            libuasset::NanitePageRangeKey key;
            key.count = count;
            key.start_index = start_index;
            key.has_streaming_pages = has_streaming_pages != 0U;
            key.multi_range = multi_range != 0U;
            ValueResult<std::uint32_t> raw = libuasset::encode_nanite_page_range_key(key);
            if (!raw) {
                return set_error(error, raw.error());
            }
            *out_raw = *raw;
            return UASSET_OK;
        },
        GSection, "Unexpected FPageRangeKey encode failure");
}

uasset_status uasset_nanite_packed_hierarchy_node_decode(uint8_t swapped, const uint8_t* data,
                                                         size_t size,
                                                         uasset_nanite_packed_hierarchy_node* out,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            if (out->struct_size != 0U &&
                out->struct_size != static_cast<std::uint32_t>(sizeof(*out))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "struct_size does not match this library build", GSection);
            }
            ValueResult<libuasset::NanitePackedHierarchyNode> decoded =
                libuasset::decode_nanite_packed_hierarchy_node(
                    swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_nanite_packed_hierarchy_node result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            for (std::size_t member = 0U; member < 4U; ++member) {
                const libuasset::NaniteHierarchyNodeMember& source = decoded->members[member];
                uasset_nanite_hierarchy_node_member& target = result.members[member];
                const float lod[4] = {source.lod_bounds.x, source.lod_bounds.y, source.lod_bounds.z,
                                      source.lod_bounds.w};
                std::memcpy(target.lod_bounds, lod, sizeof(lod));
                const float center[3] = {source.box_bounds_center.x, source.box_bounds_center.y,
                                         source.box_bounds_center.z};
                std::memcpy(target.box_bounds_center, center, sizeof(center));
                target.min_lod_error_max_parent_lod_error =
                    source.min_lod_error_max_parent_lod_error;
                const float extent[3] = {source.box_bounds_extent.x, source.box_bounds_extent.y,
                                         source.box_bounds_extent.z};
                std::memcpy(target.box_bounds_extent, extent, sizeof(extent));
                target.child_start_reference = source.child_start_reference;
                target.resource_page_range_key = source.resource_page_range_key;
                target.group_part_size_assembly_part_index =
                    source.group_part_size_assembly_part_index;
                target.num_bones_bone_indices_offset = source.num_bones_bone_indices_offset;
            }
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FPackedHierarchyNode decode failure");
}

uasset_status uasset_nanite_packed_hierarchy_node_encode(
    uint8_t swapped, const uasset_nanite_packed_hierarchy_node* node, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(node) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Node, out_data and out_size are required", GSection);
            }
            libuasset::NanitePackedHierarchyNode internal;
            for (std::size_t member = 0U; member < 4U; ++member) {
                const uasset_nanite_hierarchy_node_member& source = node->members[member];
                libuasset::NaniteHierarchyNodeMember& target = internal.members[member];
                target.lod_bounds =
                    libuasset::MeshVector4f{source.lod_bounds[0], source.lod_bounds[1],
                                            source.lod_bounds[2], source.lod_bounds[3]};
                target.box_bounds_center = libuasset::MeshVector3f{source.box_bounds_center[0],
                                                                   source.box_bounds_center[1],
                                                                   source.box_bounds_center[2]};
                target.min_lod_error_max_parent_lod_error =
                    source.min_lod_error_max_parent_lod_error;
                target.box_bounds_extent = libuasset::MeshVector3f{source.box_bounds_extent[0],
                                                                   source.box_bounds_extent[1],
                                                                   source.box_bounds_extent[2]};
                target.child_start_reference = source.child_start_reference;
                target.resource_page_range_key = source.resource_page_range_key;
                target.group_part_size_assembly_part_index =
                    source.group_part_size_assembly_part_index;
                target.num_bones_bone_indices_offset = source.num_bones_bone_indices_offset;
            }
            return publish_bytes(
                libuasset::encode_nanite_packed_hierarchy_node(swapped != 0U, internal), out_data,
                out_size, error);
        },
        GSection, "Unexpected FPackedHierarchyNode encode failure");
}

uasset_status uasset_skeletal_morph_delta_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uasset_skeletal_morph_delta* out,
                                                 size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            libuasset::MeshNativeGates gates;
            ValueResult<libuasset::MorphTargetDelta> decoded = libuasset::decode_morph_target_delta(
                swapped != 0U, std::span<const std::uint8_t>(data, size), gates);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_skeletal_morph_delta result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            result.position_delta[0] = decoded->position_delta.x;
            result.position_delta[1] = decoded->position_delta.y;
            result.position_delta[2] = decoded->position_delta.z;
            result.tangent_z_delta[0] = decoded->tangent_z_delta.x;
            result.tangent_z_delta[1] = decoded->tangent_z_delta.y;
            result.tangent_z_delta[2] = decoded->tangent_z_delta.z;
            result.source_idx = decoded->source_idx;
            *out_consumed = 28U;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FMorphTargetDelta decode failure");
}

uasset_status uasset_skeletal_morph_delta_encode(uint8_t swapped,
                                                 const uasset_skeletal_morph_delta* delta,
                                                 uint8_t** out_data, size_t* out_size,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(delta) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Delta, out_data and out_size are required", GSection);
            }
            libuasset::MeshNativeGates gates;
            libuasset::MorphTargetDelta internal;
            internal.position_delta = libuasset::MeshVector3f{
                delta->position_delta[0], delta->position_delta[1], delta->position_delta[2]};
            internal.tangent_z_delta = libuasset::MeshVector3f{
                delta->tangent_z_delta[0], delta->tangent_z_delta[1], delta->tangent_z_delta[2]};
            internal.source_idx = delta->source_idx;
            return publish_bytes(
                libuasset::encode_morph_target_delta(swapped != 0U, internal, gates), out_data,
                out_size, error);
        },
        GSection, "Unexpected FMorphTargetDelta encode failure");
}

uasset_status
uasset_skeletal_delta_batch_header_record_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uasset_skeletal_delta_batch_header_record* out,
                                                 size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            if (out->struct_size != 0U &&
                out->struct_size != static_cast<std::uint32_t>(sizeof(*out))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "struct_size does not match this library build", GSection);
            }
            ValueResult<libuasset::DeltaBatchHeaderRecord> decoded =
                libuasset::decode_delta_batch_header_record(
                    swapped != 0U, std::span<const std::uint8_t>(data, size));
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_skeletal_delta_batch_header_record result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            for (std::size_t index = 0U; index < libuasset::kDeltaBatchHeaderDwords; ++index) {
                result.dwords[index] = decoded->dwords[index];
            }
            *out_consumed = libuasset::kDeltaBatchHeaderBytes;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FDeltaBatchHeader record decode failure");
}

uasset_status uasset_skeletal_delta_batch_header_record_encode(
    uint8_t swapped, const uasset_skeletal_delta_batch_header_record* record, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(record) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Record, out_data and out_size are required", GSection);
            }
            libuasset::DeltaBatchHeaderRecord internal;
            for (std::size_t index = 0U; index < libuasset::kDeltaBatchHeaderDwords; ++index) {
                internal.dwords[index] = record->dwords[index];
            }
            return publish_bytes(
                libuasset::encode_delta_batch_header_record(swapped != 0U, internal), out_data,
                out_size, error);
        },
        GSection, "Unexpected FDeltaBatchHeader record encode failure");
}

uasset_status uasset_mesh_to_mesh_vert_data_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uint8_t weight_field_present,
                                                   uasset_mesh_to_mesh_vert_data* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, GDecodeInputMessage,
                                    GSection);
            }
            if (out->struct_size != 0U &&
                out->struct_size != static_cast<std::uint32_t>(sizeof(*out))) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "struct_size does not match this library build", GSection);
            }
            libuasset::MeshNativeGates gates;
            gates.release_weight_cloth_vert_data = weight_field_present != 0U;
            ValueResult<libuasset::MeshToMeshVertData> decoded =
                libuasset::decode_mesh_to_mesh_vert_data(
                    swapped != 0U, std::span<const std::uint8_t>(data, size), gates);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_mesh_to_mesh_vert_data result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = static_cast<std::uint32_t>(sizeof(result));
            const libuasset::MeshVector4d* vectors[3] = {&decoded->position_barycoords_and_dist,
                                                         &decoded->normal_barycoords_and_dist,
                                                         &decoded->tangent_barycoords_and_dist};
            double* targets[3] = {result.position_barycoords_and_dist,
                                  result.normal_barycoords_and_dist,
                                  result.tangent_barycoords_and_dist};
            for (std::size_t index = 0U; index < 3U; ++index) {
                targets[index][0] = vectors[index]->x;
                targets[index][1] = vectors[index]->y;
                targets[index][2] = vectors[index]->z;
                targets[index][3] = vectors[index]->w;
            }
            for (std::size_t index = 0U; index < 4U; ++index) {
                result.source_mesh_vert_indices[index] = decoded->source_mesh_vert_indices[index];
            }
            result.has_weight = decoded->has_weight ? 1U : 0U;
            result.weight = decoded->weight;
            result.padding = decoded->padding;
            result.consumed = decoded->consumed;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected FMeshToMeshVertData decode failure");
}

uasset_status uasset_mesh_to_mesh_vert_data_encode(uint8_t swapped,
                                                   const uasset_mesh_to_mesh_vert_data* data,
                                                   uint8_t weight_field_present, uint8_t** out_data,
                                                   size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (!valid_struct_size(data) || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Data, out_data and out_size are required", GSection);
            }
            libuasset::MeshNativeGates gates;
            gates.release_weight_cloth_vert_data = weight_field_present != 0U;
            libuasset::MeshToMeshVertData internal;
            const double* vectors[3] = {data->position_barycoords_and_dist,
                                        data->normal_barycoords_and_dist,
                                        data->tangent_barycoords_and_dist};
            libuasset::MeshVector4d* targets[3] = {&internal.position_barycoords_and_dist,
                                                   &internal.normal_barycoords_and_dist,
                                                   &internal.tangent_barycoords_and_dist};
            for (std::size_t index = 0U; index < 3U; ++index) {
                targets[index]->x = vectors[index][0];
                targets[index]->y = vectors[index][1];
                targets[index]->z = vectors[index][2];
                targets[index]->w = vectors[index][3];
            }
            for (std::size_t index = 0U; index < 4U; ++index) {
                internal.source_mesh_vert_indices[index] = data->source_mesh_vert_indices[index];
            }
            internal.weight = data->weight;
            internal.padding = data->padding;
            return publish_bytes(
                libuasset::encode_mesh_to_mesh_vert_data(swapped != 0U, internal, gates), out_data,
                out_size, error);
        },
        GSection, "Unexpected FMeshToMeshVertData encode failure");
}
