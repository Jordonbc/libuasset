// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/mesh_native.h>

int main(void) {
    uasset_mesh_packed_mip_header header = {0};
    uasset_static_mesh_section_info section = {0};
    uasset_static_mesh_availability_info availability = {0};
    uasset_ray_tracing_geometry_offline_header offline = {0};
    uasset_nanite_page_streaming_state state = {0};
    uasset_nanite_hierarchy_node_member member = {0};
    uasset_nanite_packed_hierarchy_node node = {0};
    uasset_skeletal_morph_delta delta = {0};
    uasset_skeletal_delta_batch_header_record record = {0};
    uasset_mesh_to_mesh_vert_data vert = {0};
    header.struct_size = (uint32_t)sizeof(header);
    section.struct_size = (uint32_t)sizeof(section);
    availability.struct_size = (uint32_t)sizeof(availability);
    offline.struct_size = (uint32_t)sizeof(offline);
    state.struct_size = (uint32_t)sizeof(state);
    node.struct_size = (uint32_t)sizeof(node);
    delta.struct_size = (uint32_t)sizeof(delta);
    record.struct_size = (uint32_t)sizeof(record);
    vert.struct_size = (uint32_t)sizeof(vert);
    (void)member;
    const uasset_status status = uasset_mesh_packed_mip_header_validate(NULL, NULL);
    const uasset_status range_status =
        uasset_nanite_page_range_key_encode(0U, 0U, 0U, 0U, NULL, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT &&
                   range_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   header.struct_size == sizeof(header) && section.struct_size == sizeof(section) &&
                   availability.struct_size == sizeof(availability) &&
                   offline.struct_size == sizeof(offline) && state.struct_size == sizeof(state) &&
                   node.struct_size == sizeof(node) && delta.struct_size == sizeof(delta) &&
                   record.struct_size == sizeof(record) && vert.struct_size == sizeof(vert)
               ? 0
               : 1;
}
