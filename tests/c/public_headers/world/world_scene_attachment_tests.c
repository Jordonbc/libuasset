// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_scene_components.h>
#include <libuasset/advanced/world/world_scene_transform.h>

int main(void) {
    uasset_scene_attachment_chain_info chain_info = {0};
    chain_info.struct_size = (uint32_t)sizeof(chain_info);
    chain_info.state = (uint32_t)UASSET_SCENE_ATTACHMENT_CONFIRMED;
    chain_info.reason = (uint32_t)UASSET_SCENE_ATTACHMENT_REASON_CONFIRMED_SCENE_COMPONENT;
    uasset_scene_attachment_edge_info edge_info = {0};
    edge_info.struct_size = (uint32_t)sizeof(edge_info);
    edge_info.state = (uint32_t)UASSET_SCENE_ATTACHMENT_CYCLE;
    edge_info.parent_tag_state = (uint32_t)UASSET_SCENE_FIELD_PRESENT;
    edge_info.socket_state = (uint32_t)UASSET_SCENE_FIELD_SKIPPED;
    uasset_scene_component_boundary_frame frame = {0};
    frame.struct_size = (uint32_t)sizeof(frame);
    frame.parent_object_path = "/Game/Ext.Parent";
    frame.rotation[3] = 1.0;
    frame.scale[0] = 1.0;
    frame.scale[1] = 1.0;
    frame.scale[2] = 1.0;
    uasset_scene_transform_node_info node_info = {0};
    node_info.struct_size = (uint32_t)sizeof(node_info);
    node_info.kind = (uint32_t)UASSET_SCENE_TRANSFORM_NODE_CALLER_BOUNDARY;
    (void)chain_info;
    (void)edge_info;
    (void)frame;
    (void)node_info;
    const int kinds_ok =
        UASSET_SCENE_ATTACHMENT_ABSENT != UASSET_SCENE_ATTACHMENT_LIMIT &&
        UASSET_SCENE_TRANSFORM_NODE_LOCAL != UASSET_SCENE_TRANSFORM_NODE_CALLER_BOUNDARY &&
        UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_EXTERNAL_EXPORT_MISSING !=
            UASSET_SCENE_TRANSFORM_BLOCKER_PARENT_EXTERNAL_EXPORT_AMBIGUOUS;
    uasset_scene_attachment_chain_release(NULL);
    uasset_scene_component_world_transform_result_release(NULL);
    const uasset_status chain_status =
        uasset_package_query_scene_component_attachment_chain(NULL, 0U, NULL, NULL, NULL);
    const uasset_status transform_status =
        uasset_package_resolve_scene_component_world_transform_with_context(NULL, 0U, NULL, NULL,
                                                                            0U, NULL, NULL);
    return kinds_ok && chain_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   transform_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   UASSET_SCENE_TRANSFORM_NO_EXPORT == UINT32_MAX
               ? 0
               : 1;
}
