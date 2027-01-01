// SPDX-License-Identifier: MPL-2.0

#include "assets/static_mesh_native.h"

#include <limits>
#include <utility>

#include "core/versioning.h"
#include "package/editor_bulk_data.h"

namespace libuasset {
namespace {

constexpr const char* GSection = "static-mesh";

std::unexpected<Error> malformed(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, section));
}

std::unexpected<Error> unsupported(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::unsupported_operation, message, section));
}

std::unexpected<Error> invalid(const char* message, const char* section) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument, message, section));
}

ValueResult<bool> read_bool32(BinaryReader& reader, const char* message, const char* section) {
    bool value = false;
    if (!reader.read_bool32(value)) {
        return malformed(message, section);
    }
    return value;
}

ValueResult<std::int32_t> read_count32(BinaryReader& reader, const ParseLimits& limits,
                                       const char* message, const char* section) {
    std::int32_t count = 0;
    if (!reader.read_i32(count)) {
        return malformed(message, section);
    }
    if (count < 0 || static_cast<std::size_t>(count) > effective_max_entries(limits)) {
        return malformed("Array count is negative or exceeds configured limit", section);
    }
    return count;
}

} // namespace

std::uint32_t pack_static_mesh_material_key(std::uint16_t lod_index,
                                            std::uint16_t section_index) noexcept {
    return (static_cast<std::uint32_t>(lod_index) << 16U) |
           static_cast<std::uint32_t>(section_index);
}

std::uint16_t unpack_static_mesh_material_key_section(std::uint32_t key) noexcept {
    return static_cast<std::uint16_t>(key & 0xFFFFU);
}

std::uint16_t unpack_static_mesh_material_key_lod(std::uint32_t key) noexcept {
    return static_cast<std::uint16_t>((key >> 16U) & 0xFFFFU);
}

ValueResult<StaticMeshSection>
decode_static_mesh_section(bool swapped, std::span<const std::uint8_t> bytes,
                           const MeshNativeGates& gates, bool editor_uv_data,
                           std::uint32_t uv_channel_count, const ParseLimits& limits,
                           const char* section) {
    if (static_cast<std::size_t>(uv_channel_count) > limits.max_container_elements) {
        return malformed("UV channel count exceeds configured limit", section);
    }
    BinaryReader reader(bytes, swapped);
    StaticMeshSection result;
    const bool fixed_ok =
        reader.read_i32(result.material_index) && reader.read_u32(result.first_index) &&
        reader.read_u32(result.num_triangles) && reader.read_u32(result.min_vertex_index) &&
        reader.read_u32(result.max_vertex_index);
    if (!fixed_ok) {
        return malformed("FStaticMeshSection fixed fields are truncated", section);
    }
    ValueResult<bool> enable =
        read_bool32(reader, "FStaticMeshSection bEnableCollision is truncated or invalid", section);
    if (!enable) {
        return std::unexpected(enable.error());
    }
    ValueResult<bool> cast =
        read_bool32(reader, "FStaticMeshSection bCastShadow is truncated or invalid", section);
    if (!cast) {
        return std::unexpected(cast.error());
    }
    result.enable_collision = *enable;
    result.cast_shadow = *cast;
    if (gates.section_force_opaque_field) {
        ValueResult<bool> force =
            read_bool32(reader, "FStaticMeshSection bForceOpaque is truncated or invalid", section);
        if (!force) {
            return std::unexpected(force.error());
        }
        result.has_force_opaque_field = true;
        result.force_opaque = *force;
    }
    if (editor_uv_data) {
        result.uv_densities.resize(uv_channel_count);
        result.uv_weights.resize(uv_channel_count);
        for (std::uint32_t channel = 0U; channel < uv_channel_count; ++channel) {
            if (!reader.read_f32(result.uv_densities[channel]) ||
                !reader.read_f32(result.uv_weights[channel])) {
                return malformed("FStaticMeshSection editor UV density/weight pair is truncated",
                                 section);
            }
        }
    }
    ValueResult<bool> visible = read_bool32(
        reader, "FStaticMeshSection bVisibleInRayTracing is truncated or invalid", section);
    if (!visible) {
        return std::unexpected(visible.error());
    }
    ValueResult<bool> affect = read_bool32(
        reader, "FStaticMeshSection bAffectDistanceFieldLighting is truncated or invalid", section);
    if (!affect) {
        return std::unexpected(affect.error());
    }
    result.visible_in_ray_tracing = *visible;
    result.affect_distance_field_lighting = *affect;
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_static_mesh_section(bool swapped, const StaticMeshSection& section,
                           const MeshNativeGates& gates, bool editor_uv_data,
                           std::uint32_t uv_channel_count, const ParseLimits& limits,
                           const char* section_name) {
    (void)gates;
    if (editor_uv_data) {
        if (section.uv_densities.size() != uv_channel_count ||
            section.uv_weights.size() != uv_channel_count) {
            return invalid(
                "FStaticMeshSection editor UV density/weight arrays must match uv_channel_count",
                section_name);
        }
        if (static_cast<std::size_t>(uv_channel_count) > limits.max_container_elements) {
            return invalid("UV channel count exceeds configured limit", section_name);
        }
    }
    BinaryWriter writer(swapped);
    writer.write_i32(section.material_index);
    writer.write_u32(section.first_index);
    writer.write_u32(section.num_triangles);
    writer.write_u32(section.min_vertex_index);
    writer.write_u32(section.max_vertex_index);
    writer.write_bool32(section.enable_collision);
    writer.write_bool32(section.cast_shadow);
    /* Saves always write bForceOpaque regardless of the load-side version gate. */
    writer.write_bool32(section.force_opaque);
    if (editor_uv_data) {
        for (std::uint32_t channel = 0U; channel < uv_channel_count; ++channel) {
            writer.write_f32(section.uv_densities[channel]);
            writer.write_f32(section.uv_weights[channel]);
        }
    }
    writer.write_bool32(section.visible_in_ray_tracing);
    writer.write_bool32(section.affect_distance_field_lighting);
    return writer.take_bytes();
}

ValueResult<std::vector<StaticMeshSectionInfoEntry>>
decode_legacy_section_info_map(bool swapped, std::span<const std::uint8_t> bytes,
                               const ParseLimits& limits, const char* section,
                               std::size_t* out_consumed) {
    BinaryReader reader(bytes, swapped);
    ValueResult<std::int32_t> count =
        read_count32(reader, limits, "Legacy FMeshSectionInfoMap count is truncated", section);
    if (!count) {
        return std::unexpected(count.error());
    }
    std::vector<StaticMeshSectionInfoEntry> entries;
    entries.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        StaticMeshSectionInfoEntry entry;
        if (!reader.read_u32(entry.key) || !reader.read_i32(entry.info.material_index)) {
            return malformed("Legacy FMeshSectionInfoMap entry is truncated", section);
        }
        ValueResult<bool> enable = read_bool32(
            reader, "FMeshSectionInfo bEnableCollision is truncated or invalid", section);
        ValueResult<bool> cast =
            read_bool32(reader, "FMeshSectionInfo bCastShadow is truncated or invalid", section);
        ValueResult<bool> visible = read_bool32(
            reader, "FMeshSectionInfo bVisibleInRayTracing is truncated or invalid", section);
        ValueResult<bool> affect = read_bool32(
            reader, "FMeshSectionInfo bAffectDistanceFieldLighting is truncated or invalid",
            section);
        ValueResult<bool> force =
            read_bool32(reader, "FMeshSectionInfo bForceOpaque is truncated or invalid", section);
        if (!enable || !cast || !visible || !affect || !force) {
            return malformed("FMeshSectionInfo fields are truncated or invalid", section);
        }
        entry.info.enable_collision = *enable;
        entry.info.cast_shadow = *cast;
        entry.info.visible_in_ray_tracing = *visible;
        entry.info.affect_distance_field_lighting = *affect;
        entry.info.force_opaque = *force;
        entries.push_back(entry);
    }
    if (out_consumed != nullptr) {
        *out_consumed = static_cast<std::size_t>(reader.position());
    }
    return entries;
}

ValueResult<std::vector<std::uint8_t>>
encode_legacy_section_info_map(bool swapped, std::span<const StaticMeshSectionInfoEntry> entries,
                               const ParseLimits& limits, const char* section) {
    if (entries.size() > effective_max_entries(limits) ||
        entries.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid("Legacy FMeshSectionInfoMap entry count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(entries.size()));
    for (const StaticMeshSectionInfoEntry& entry : entries) {
        writer.write_u32(entry.key);
        writer.write_i32(entry.info.material_index);
        writer.write_bool32(entry.info.enable_collision);
        writer.write_bool32(entry.info.cast_shadow);
        writer.write_bool32(entry.info.visible_in_ray_tracing);
        writer.write_bool32(entry.info.affect_distance_field_lighting);
        writer.write_bool32(entry.info.force_opaque);
    }
    return writer.take_bytes();
}

ValueResult<StaticMeshLODResourcesPrefix> decode_static_mesh_lod_resources_prefix(
    bool swapped, std::span<const std::uint8_t> bytes, const MeshNativeGates& gates,
    bool editor_uv_data, std::uint32_t uv_channel_count, bool editor_wedge_map_present,
    const ParseLimits& limits, const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticMeshLODResourcesPrefix result;
    Status status = read_mesh_strip_flags(reader, result.strip);
    if (!status) {
        return malformed("FStaticMeshLODResources strip flags are truncated", section);
    }
    ValueResult<std::int32_t> count =
        read_count32(reader, limits, "FStaticMeshLODResources section count is truncated", section);
    if (!count) {
        return std::unexpected(count.error());
    }
    result.sections.reserve(static_cast<std::size_t>(*count));
    const std::span<const std::uint8_t> full = bytes;
    for (std::int32_t index = 0; index < *count; ++index) {
        const std::uint64_t offset = reader.position();
        if (offset > full.size()) {
            return malformed("FStaticMeshLODResources section offset is out of bounds", section);
        }
        ValueResult<StaticMeshSection> decoded =
            decode_static_mesh_section(swapped, full.subspan(static_cast<std::size_t>(offset)),
                                       gates, editor_uv_data, uv_channel_count, limits, section);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        const std::uint64_t next = offset + decoded->consumed;
        status = reader.seek(next);
        if (!status) {
            return malformed("FStaticMeshLODResources section consumed out of bounds", section);
        }
        result.sections.push_back(std::move(*decoded));
    }
    status = read_mesh_box_sphere_bounds(reader, result.source_mesh_bounds, gates.lwc);
    if (!status || !reader.read_f32(result.max_deviation)) {
        return malformed("FStaticMeshLODResources bounds or MaxDeviation is truncated", section);
    }
    if (editor_wedge_map_present) {
        return unsupported("FStaticMeshLODResources editor WedgeMap layout is not specified",
                           section);
    }
    ValueResult<bool> cooked_out = read_bool32(
        reader, "FStaticMeshLODResources bIsLODCookedOut is truncated or invalid", section);
    ValueResult<bool> inlined =
        read_bool32(reader, "FStaticMeshLODResources bInlined is truncated or invalid", section);
    if (!cooked_out || !inlined) {
        return malformed("FStaticMeshLODResources flags are truncated or invalid", section);
    }
    result.is_lod_cooked_out = *cooked_out;
    result.inlined = *inlined;
    result.opaque_tail_offset = reader.position();
    result.opaque_tail_size =
        result.opaque_tail_offset <= full.size()
            ? static_cast<std::uint64_t>(full.size()) - result.opaque_tail_offset
            : 0U;
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_static_mesh_lod_resources_prefix(
    bool swapped, const StaticMeshLODResourcesPrefix& prefix, const MeshNativeGates& gates,
    bool editor_uv_data, std::uint32_t uv_channel_count, bool editor_wedge_map_present,
    std::span<const std::uint8_t> opaque_tail, const ParseLimits& limits, const char* section) {
    if (editor_wedge_map_present) {
        return unsupported("FStaticMeshLODResources editor WedgeMap layout is not specified",
                           section);
    }
    if (prefix.sections.size() > effective_max_entries(limits) ||
        prefix.sections.size() >
            static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid("FStaticMeshLODResources section count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    write_mesh_strip_flags(writer, prefix.strip.global_flags, prefix.strip.class_flags);
    writer.write_i32(static_cast<std::int32_t>(prefix.sections.size()));
    for (const StaticMeshSection& section_entry : prefix.sections) {
        ValueResult<std::vector<std::uint8_t>> encoded = encode_static_mesh_section(
            swapped, section_entry, gates, editor_uv_data, uv_channel_count, limits, section);
        if (!encoded) {
            return std::unexpected(encoded.error());
        }
        writer.write_bytes(*encoded);
    }
    write_mesh_box_sphere_bounds(writer, prefix.source_mesh_bounds, gates.lwc);
    writer.write_f32(prefix.max_deviation);
    writer.write_bool32(prefix.is_lod_cooked_out);
    writer.write_bool32(prefix.inlined);
    if (!opaque_tail.empty()) {
        writer.write_bytes(opaque_tail);
    }
    return writer.take_bytes();
}

ValueResult<StaticMeshAvailabilityInfo>
decode_static_mesh_availability_info(bool swapped, std::span<const std::uint8_t> bytes,
                                     const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticMeshAvailabilityInfo info;
    if (!reader.read_i32(info.depth_only_num_triangles) || !reader.read_u32(info.packed)) {
        return malformed("StaticMesh availability info is truncated", section);
    }
    info.legacy_adjacency_info = (info.packed & 0x01U) != 0U;
    info.has_depth_only_indices = (info.packed & 0x02U) != 0U;
    info.has_reversed_indices = (info.packed & 0x04U) != 0U;
    info.has_reversed_depth_only_indices = (info.packed & 0x08U) != 0U;
    info.has_color_vertex_data = (info.packed & 0x10U) != 0U;
    info.has_wireframe_indices = (info.packed & 0x20U) != 0U;
    info.unknown_packed_bits = info.packed & ~0x3FU;
    info.consumed = static_cast<std::size_t>(reader.position());
    return info;
}

ValueResult<std::vector<std::uint8_t>>
encode_static_mesh_availability_info(bool swapped, const StaticMeshAvailabilityInfo& info,
                                     const char* section) {
    (void)section;
    std::uint32_t packed = info.unknown_packed_bits & ~0x3FU;
    if (info.legacy_adjacency_info) {
        packed |= 0x01U;
    }
    if (info.has_depth_only_indices) {
        packed |= 0x02U;
    }
    if (info.has_reversed_indices) {
        packed |= 0x04U;
    }
    if (info.has_reversed_depth_only_indices) {
        packed |= 0x08U;
    }
    if (info.has_color_vertex_data) {
        packed |= 0x10U;
    }
    if (info.has_wireframe_indices) {
        packed |= 0x20U;
    }
    BinaryWriter writer(swapped);
    writer.write_i32(info.depth_only_num_triangles);
    writer.write_u32(packed);
    return writer.take_bytes();
}

bool StaticMeshRayTracingGeometryHeader::is_valid() const noexcept {
    const std::uint32_t invalid = 0xFFFFFFFFU;
    return offline_bvh_offset != invalid && offline_bvh_size != invalid &&
           quantized_mesh_offset != invalid && quantized_mesh_size != invalid &&
           bvh_node_data_offset != invalid && bvh_node_data_num != invalid;
}

ValueResult<StaticMeshRayTracingGeometryHeader>
decode_ray_tracing_geometry_offline_header(bool swapped, std::span<const std::uint8_t> bytes,
                                           const char* section) {
    BinaryReader reader(bytes, swapped);
    StaticMeshRayTracingGeometryHeader header;
    const bool ok =
        reader.read_u32(header.offline_bvh_offset) && reader.read_u32(header.offline_bvh_size) &&
        reader.read_u32(header.quantized_mesh_offset) &&
        reader.read_u32(header.quantized_mesh_size) &&
        reader.read_u32(header.bvh_node_data_offset) && reader.read_u32(header.bvh_node_data_num);
    if (!ok) {
        return malformed("FRayTracingGeometryOfflineDataHeader is truncated", section);
    }
    return header;
}

ValueResult<std::vector<std::uint8_t>> encode_ray_tracing_geometry_offline_header(
    bool swapped, const StaticMeshRayTracingGeometryHeader& header, const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_u32(header.offline_bvh_offset);
    writer.write_u32(header.offline_bvh_size);
    writer.write_u32(header.quantized_mesh_offset);
    writer.write_u32(header.quantized_mesh_size);
    writer.write_u32(header.bvh_node_data_offset);
    writer.write_u32(header.bvh_node_data_num);
    return writer.take_bytes();
}

ValueResult<NanitePageStreamingState>
decode_nanite_page_streaming_state(bool swapped, std::span<const std::uint8_t> bytes,
                                   const char* section) {
    BinaryReader reader(bytes, swapped);
    NanitePageStreamingState state;
    const bool ok = reader.read_u32(state.bulk_offset) && reader.read_u32(state.bulk_size) &&
                    reader.read_u32(state.page_size) && reader.read_u32(state.dependencies_start) &&
                    reader.read_u16(state.dependencies_num) &&
                    reader.read_u8(state.max_hierarchy_depth) && reader.read_u8(state.flags);
    if (!ok) {
        return malformed("FPageStreamingState is truncated", section);
    }
    return state;
}

ValueResult<std::vector<std::uint8_t>>
encode_nanite_page_streaming_state(bool swapped, const NanitePageStreamingState& state,
                                   const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_u32(state.bulk_offset);
    writer.write_u32(state.bulk_size);
    writer.write_u32(state.page_size);
    writer.write_u32(state.dependencies_start);
    writer.write_u16(state.dependencies_num);
    writer.write_u8(state.max_hierarchy_depth);
    writer.write_u8(state.flags);
    return writer.take_bytes();
}

NanitePageRangeKey decode_nanite_page_range_key(std::uint32_t raw) noexcept {
    NanitePageRangeKey key;
    key.raw = raw;
    key.count = static_cast<std::uint8_t>(raw & 0x1FU);
    key.start_index = (raw >> 5U) & 0x1FFFFFFU;
    key.has_streaming_pages = (raw & 0x40000000U) != 0U;
    key.multi_range = (raw & 0x80000000U) != 0U;
    return key;
}

ValueResult<std::uint32_t> encode_nanite_page_range_key(const NanitePageRangeKey& key,
                                                        const char* section) {
    if (key.count > 31U || key.start_index > 0x1FFFFFEU) {
        return invalid("FPageRangeKey count/start exceeds packed field width", section);
    }
    if (key.count == 0U && (key.start_index != 0U || key.has_streaming_pages || key.multi_range)) {
        return invalid("FPageRangeKey empty range must have zero fields", section);
    }
    std::uint32_t raw = static_cast<std::uint32_t>(key.count) | (key.start_index << 5U);
    if (key.has_streaming_pages) {
        raw |= 0x40000000U;
    }
    if (key.multi_range) {
        raw |= 0x80000000U;
    }
    return raw;
}

ValueResult<NanitePackedHierarchyNode>
decode_nanite_packed_hierarchy_node(bool swapped, std::span<const std::uint8_t> bytes,
                                    const char* section) {
    BinaryReader reader(bytes, swapped);
    NanitePackedHierarchyNode node;
    for (NaniteHierarchyNodeMember& member : node.members) {
        Status status = read_mesh_vector4f(reader, member.lod_bounds);
        status = status ? read_mesh_vector3f(reader, member.box_bounds_center) : status;
        if (!status || !reader.read_u32(member.min_lod_error_max_parent_lod_error)) {
            return malformed("FPackedHierarchyNode member prefix is truncated", section);
        }
        status = read_mesh_vector3f(reader, member.box_bounds_extent);
        if (!status || !reader.read_u32(member.child_start_reference) ||
            !reader.read_u32(member.resource_page_range_key) ||
            !reader.read_u32(member.group_part_size_assembly_part_index) ||
            !reader.read_u32(member.num_bones_bone_indices_offset)) {
            return malformed("FPackedHierarchyNode member fields are truncated", section);
        }
    }
    node.consumed = static_cast<std::size_t>(reader.position());
    return node;
}

ValueResult<std::vector<std::uint8_t>>
encode_nanite_packed_hierarchy_node(bool swapped, const NanitePackedHierarchyNode& node,
                                    const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    for (const NaniteHierarchyNodeMember& member : node.members) {
        write_mesh_vector4f(writer, member.lod_bounds);
        write_mesh_vector3f(writer, member.box_bounds_center);
        writer.write_u32(member.min_lod_error_max_parent_lod_error);
        write_mesh_vector3f(writer, member.box_bounds_extent);
        writer.write_u32(member.child_start_reference);
        writer.write_u32(member.resource_page_range_key);
        writer.write_u32(member.group_part_size_assembly_part_index);
        writer.write_u32(member.num_bones_bone_indices_offset);
    }
    return writer.take_bytes();
}

ValueResult<NanitePageGPUHeader> decode_nanite_page_gpu_header(bool swapped,
                                                               std::span<const std::uint8_t> bytes,
                                                               const char* section) {
    BinaryReader reader(bytes, swapped);
    NanitePageGPUHeader header;
    if (!reader.read_u32(header.packed_word) || !reader.read_u32(header.padding[0]) ||
        !reader.read_u32(header.padding[1]) || !reader.read_u32(header.padding[2])) {
        return malformed("FPageGPUHeader is truncated", section);
    }
    header.num_clusters = static_cast<std::uint16_t>(header.packed_word & 0xFFFFU);
    header.max_cluster_bone_influences =
        static_cast<std::uint8_t>((header.packed_word >> 16U) & 0xFFU);
    header.max_voxel_bone_influences =
        static_cast<std::uint8_t>((header.packed_word >> 24U) & 0xFFU);
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_nanite_page_gpu_header(bool swapped, const NanitePageGPUHeader& header,
                              const char* section) {
    if (header.padding[0] != 0U || header.padding[1] != 0U || header.padding[2] != 0U) {
        return invalid("FPageGPUHeader padding words must be zero", section);
    }
    const std::uint32_t packed =
        static_cast<std::uint32_t>(header.num_clusters) |
        (static_cast<std::uint32_t>(header.max_cluster_bone_influences) << 16U) |
        (static_cast<std::uint32_t>(header.max_voxel_bone_influences) << 24U);
    BinaryWriter writer(swapped);
    writer.write_u32(packed);
    writer.write_u32(0U);
    writer.write_u32(0U);
    writer.write_u32(0U);
    return writer.take_bytes();
}

ValueResult<NanitePageDiskHeader>
decode_nanite_page_disk_header(bool swapped, std::span<const std::uint8_t> bytes,
                               const char* section) {
    BinaryReader reader(bytes, swapped);
    NanitePageDiskHeader header;
    const bool ok =
        reader.read_u32(header.num_clusters) && reader.read_u32(header.num_raw_float4s) &&
        reader.read_u32(header.num_vertex_refs) && reader.read_u32(header.strip_bitmask_offset) &&
        reader.read_u32(header.vertex_ref_bitmask_offset);
    if (!ok) {
        return malformed("FPageDiskHeader is truncated", section);
    }
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_nanite_page_disk_header(bool swapped, const NanitePageDiskHeader& header,
                               const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    writer.write_u32(header.num_clusters);
    writer.write_u32(header.num_raw_float4s);
    writer.write_u32(header.num_vertex_refs);
    writer.write_u32(header.strip_bitmask_offset);
    writer.write_u32(header.vertex_ref_bitmask_offset);
    return writer.take_bytes();
}

ValueResult<NaniteClusterDiskHeader>
decode_nanite_cluster_disk_header(bool swapped, std::span<const std::uint8_t> bytes,
                                  const char* section) {
    BinaryReader reader(bytes, swapped);
    NaniteClusterDiskHeader header;
    for (std::uint32_t& word : header.words) {
        if (!reader.read_u32(word)) {
            return malformed("FClusterDiskHeader is truncated", section);
        }
    }
    return header;
}

ValueResult<std::vector<std::uint8_t>>
encode_nanite_cluster_disk_header(bool swapped, const NaniteClusterDiskHeader& header,
                                  const char* section) {
    (void)section;
    BinaryWriter writer(swapped);
    for (const std::uint32_t word : header.words) {
        writer.write_u32(word);
    }
    return writer.take_bytes();
}

ValueResult<MeshCardsBuildData> decode_mesh_cards_build_data(bool swapped,
                                                             std::span<const std::uint8_t> bytes,
                                                             const MeshNativeGates& gates,
                                                             const ParseLimits& limits,
                                                             const char* section) {
    BinaryReader reader(bytes, swapped);
    MeshCardsBuildData result;
    Status status = read_mesh_box(reader, result.bounds, gates.lwc);
    if (!status) {
        return malformed("FMeshCardsBuildData Bounds is truncated", section);
    }
    ValueResult<bool> mostly =
        read_bool32(reader, "FMeshCardsBuildData bMostlyTwoSided is truncated or invalid", section);
    if (!mostly) {
        return std::unexpected(mostly.error());
    }
    result.mostly_two_sided = *mostly;
    ValueResult<std::int32_t> count =
        read_count32(reader, limits, "FMeshCardsBuildData card count is truncated", section);
    if (!count) {
        return std::unexpected(count.error());
    }
    result.cards.reserve(static_cast<std::size_t>(*count));
    for (std::int32_t index = 0; index < *count; ++index) {
        LumenCardBuildData card;
        status = read_mesh_vector3f(reader, card.obb.axis_x);
        status = status ? read_mesh_vector3f(reader, card.obb.axis_y) : status;
        status = status ? read_mesh_vector3f(reader, card.obb.axis_z) : status;
        status = status ? read_mesh_vector3f(reader, card.obb.origin) : status;
        status = status ? read_mesh_vector3f(reader, card.obb.extent) : status;
        if (!status || !reader.read_u8(card.axis_aligned_direction_index)) {
            return malformed("FLumenCardBuildData entry is truncated", section);
        }
        result.cards.push_back(card);
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_mesh_cards_build_data(bool swapped,
                                                                    const MeshCardsBuildData& data,
                                                                    const MeshNativeGates& gates,
                                                                    const ParseLimits& limits,
                                                                    const char* section) {
    if (data.cards.size() > effective_max_entries(limits) ||
        data.cards.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid("FMeshCardsBuildData card count exceeds configured limit", section);
    }
    BinaryWriter writer(swapped);
    write_mesh_box(writer, data.bounds, gates.lwc);
    writer.write_bool32(data.mostly_two_sided);
    writer.write_i32(static_cast<std::int32_t>(data.cards.size()));
    for (const LumenCardBuildData& card : data.cards) {
        write_mesh_vector3f(writer, card.obb.axis_x);
        write_mesh_vector3f(writer, card.obb.axis_y);
        write_mesh_vector3f(writer, card.obb.axis_z);
        write_mesh_vector3f(writer, card.obb.origin);
        write_mesh_vector3f(writer, card.obb.extent);
        writer.write_u8(card.axis_aligned_direction_index);
    }
    return writer.take_bytes();
}

ValueResult<MeshDescriptionBulkDataInfo>
decode_mesh_description_bulk_data(bool swapped, std::span<const std::uint8_t> bytes,
                                  const MeshNativeGates& gates, bool bulk_payload_bytes_present,
                                  const ParseLimits& limits, const char* section) {
    if (bulk_payload_bytes_present) {
        return unsupported(
            "FMeshDescriptionBulkData inline payload bytes are not decoded fail-closed", section);
    }
    BinaryReader reader(bytes, swapped);
    MeshDescriptionBulkDataInfo result;
    if (!reader.read_i32(result.ue_version) || !reader.read_i32(result.licensee_ue_version)) {
        return malformed("FMeshDescriptionBulkData version fields are truncated", section);
    }
    const Status versions = result.custom_versions.read(reader, -6, limits);
    if (!versions) {
        return std::unexpected(versions.error());
    }
    ValueResult<bool> updated = read_bool32(
        reader, "FMeshDescriptionBulkData bBulkDataUpdated is truncated or invalid", section);
    if (!updated) {
        return std::unexpected(updated.error());
    }
    result.bulk_data_updated = *updated;
    result.legacy_virtualized_branch = gates.legacy_virtualized_bulk_guid_branch;
    if (gates.legacy_virtualized_bulk_guid_branch && gates.mesh_description_legacy_virtualization) {
        result.legacy_temp_bulk = true;
        const std::uint64_t offset = reader.position();
        if (offset > bytes.size()) {
            return malformed("FMeshDescriptionBulkData bulk offset is out of bounds", section);
        }
        BulkRecordInfo record;
        ValueResult<std::size_t> bulk =
            decode_bulk_record(bytes.subspan(static_cast<std::size_t>(offset)), swapped, record);
        if (!bulk) {
            return std::unexpected(bulk.error());
        }
        if (record.placement == BulkPlacement::inline_payload && record.size_on_disk > 0) {
            return unsupported(
                "FMeshDescriptionBulkData legacy inline bulk payload is not specified", section);
        }
        result.has_legacy_bulk = true;
        result.legacy_bulk = record;
        const std::uint64_t next = offset + *bulk;
        if (!reader.seek(next)) {
            return malformed("FMeshDescriptionBulkData legacy bulk record out of bounds", section);
        }
        ValueResult<bool> old_types = read_bool32(
            reader, "FMeshDescriptionBulkData bSerializedOldDataTypes is truncated or invalid",
            section);
        if (!old_types) {
            return std::unexpected(old_types.error());
        }
        result.serialized_old_data_types = *old_types;
    } else {
        const std::uint64_t offset = reader.position();
        if (offset > bytes.size()) {
            return malformed("FMeshDescriptionBulkData editor bulk offset is out of bounds",
                             section);
        }
        EditorBulkDataInfo editor_bulk;
        ValueResult<std::size_t> bulk = decode_editor_bulk_data(
            bytes.subspan(static_cast<std::size_t>(offset)), swapped, editor_bulk);
        if (!bulk) {
            return std::unexpected(bulk.error());
        }
        result.has_editor_bulk = true;
        result.editor_bulk = editor_bulk;
        const std::uint64_t next = offset + *bulk;
        if (!reader.seek(next)) {
            return malformed("FMeshDescriptionBulkData editor bulk prefix out of bounds", section);
        }
    }
    if (gates.mesh_description_bulk_data_guid) {
        if (!reader.read_guid(result.guid)) {
            return malformed("FMeshDescriptionBulkData Guid is truncated", section);
        }
        result.has_guid = true;
    }
    if (gates.mesh_description_guid_is_hash) {
        ValueResult<bool> is_hash = read_bool32(
            reader, "FMeshDescriptionBulkData bGuidIsHash is truncated or invalid", section);
        if (!is_hash) {
            return std::unexpected(is_hash.error());
        }
        result.has_guid_is_hash = true;
        result.guid_is_hash = *is_hash;
    }
    result.opaque_tail_offset = reader.position();
    result.opaque_tail_size =
        result.opaque_tail_offset <= bytes.size()
            ? static_cast<std::uint64_t>(bytes.size()) - result.opaque_tail_offset
            : 0U;
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>> encode_mesh_description_bulk_data(
    bool swapped, const MeshDescriptionBulkDataInfo& info, const MeshNativeGates& gates,
    std::span<const std::uint8_t> opaque_tail, const ParseLimits& limits, const char* section) {
    (void)limits;
    BinaryWriter writer(swapped);
    writer.write_i32(info.ue_version);
    writer.write_i32(info.licensee_ue_version);
    const Status versions = info.custom_versions.write(writer, -6);
    if (!versions) {
        return std::unexpected(versions.error());
    }
    writer.write_bool32(info.bulk_data_updated);
    if (gates.legacy_virtualized_bulk_guid_branch && gates.mesh_description_legacy_virtualization) {
        if (!info.has_legacy_bulk) {
            return invalid("FMeshDescriptionBulkData legacy bulk record is required", section);
        }
        ValueResult<std::vector<std::uint8_t>> record =
            encode_bulk_record(info.legacy_bulk, swapped);
        if (!record) {
            return std::unexpected(record.error());
        }
        writer.write_bytes(*record);
        writer.write_bool32(info.serialized_old_data_types);
    } else {
        if (!info.has_editor_bulk) {
            return invalid("FMeshDescriptionBulkData editor bulk prefix is required", section);
        }
        ValueResult<std::vector<std::uint8_t>> prefix =
            encode_editor_bulk_data(info.editor_bulk, swapped);
        if (!prefix) {
            return std::unexpected(prefix.error());
        }
        writer.write_bytes(*prefix);
    }
    if (gates.mesh_description_bulk_data_guid) {
        if (!info.has_guid) {
            return invalid("FMeshDescriptionBulkData Guid is required by gate", section);
        }
        writer.write_guid(info.guid);
    }
    if (gates.mesh_description_guid_is_hash) {
        writer.write_bool32(info.guid_is_hash);
    }
    if (!opaque_tail.empty()) {
        writer.write_bytes(opaque_tail);
    }
    return writer.take_bytes();
}

} // namespace libuasset
