// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_scene_components.h>

int main(void) {
    uasset_scene_component_fields_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    info.attach_parent_state = (uint32_t)UASSET_SCENE_FIELD_ABSENT;
    info.rotation_representation = (uint32_t)UASSET_SCENE_ROTATION_ROTATOR;
    uasset_scene_component_fields_release(NULL);
    return info.struct_size == sizeof(info) ? 0 : 1;
}
