// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_scene_transform.h>

int main(void) {
    uasset_scene_component_world_transform_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    info.state = (uint32_t)UASSET_SCENE_TRANSFORM_COMPLETE;
    info.blocker = (uint32_t)UASSET_SCENE_TRANSFORM_BLOCKER_NONE;
    info.blocker_field = (uint32_t)UASSET_SCENE_TRANSFORM_FIELD_NONE;
    return info.struct_size == sizeof(info) && UASSET_SCENE_TRANSFORM_NO_EXPORT == UINT32_MAX ? 0
                                                                                              : 1;
}
