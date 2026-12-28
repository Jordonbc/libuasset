// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_actor_members.h>

int main(void) {
    uasset_actor_member_arrays_info actor = {0};
    uasset_actor_soft_path_info path = {0};
    uasset_actor_component_member_arrays_info component = {0};
    uasset_actor_containment_info containment = {0};
    uasset_component_owner_info owner = {0};
    uasset_actor_root_info root = {0};
    actor.struct_size = (uint32_t)sizeof(actor);
    path.struct_size = (uint32_t)sizeof(path);
    component.struct_size = (uint32_t)sizeof(component);
    containment.struct_size = (uint32_t)sizeof(containment);
    containment.state = (uint32_t)UASSET_ACTOR_CONTAINMENT_UNKNOWN;
    owner.struct_size = (uint32_t)sizeof(owner);
    owner.state = (uint32_t)UASSET_COMPONENT_OWNER_NOT_ACTOR;
    root.struct_size = (uint32_t)sizeof(root);
    root.state = (uint32_t)UASSET_ACTOR_ROOT_ABSENT;
    uasset_actor_member_arrays_release(NULL);
    uasset_actor_component_member_arrays_release(NULL);
    return actor.struct_size == sizeof(actor) && path.struct_size == sizeof(path) &&
                   component.struct_size == sizeof(component) &&
                   containment.struct_size == sizeof(containment) &&
                   owner.struct_size == sizeof(owner) && root.struct_size == sizeof(root)
               ? 0
               : 1;
}
