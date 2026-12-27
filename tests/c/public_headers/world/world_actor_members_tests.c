// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_actor_members.h>

int main(void) {
    uasset_actor_member_arrays_info actor = {0};
    uasset_actor_soft_path_info path = {0};
    uasset_actor_component_member_arrays_info component = {0};
    actor.struct_size = (uint32_t)sizeof(actor);
    path.struct_size = (uint32_t)sizeof(path);
    component.struct_size = (uint32_t)sizeof(component);
    uasset_actor_member_arrays_release(NULL);
    uasset_actor_component_member_arrays_release(NULL);
    return actor.struct_size == sizeof(actor) && path.struct_size == sizeof(path) &&
                   component.struct_size == sizeof(component)
               ? 0
               : 1;
}
