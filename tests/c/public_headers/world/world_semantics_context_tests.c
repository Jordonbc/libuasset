// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_levels.h>

int main(void) {
    uasset_actor_containment_info containment = {0};
    uasset_component_owner_info owner = {0};
    uasset_actor_root_info root = {0};
    uasset_level_actor_membership_info membership = {0};
    uasset_level_actor_list* list = NULL;
    containment.struct_size = (uint32_t)sizeof(containment);
    containment.state = (uint32_t)UASSET_ACTOR_CONTAINMENT_UNKNOWN;
    owner.struct_size = (uint32_t)sizeof(owner);
    owner.state = (uint32_t)UASSET_COMPONENT_OWNER_NOT_ACTOR;
    root.struct_size = (uint32_t)sizeof(root);
    root.state = (uint32_t)UASSET_ACTOR_ROOT_ABSENT;
    membership.struct_size = (uint32_t)sizeof(membership);
    membership.reflected_state = (uint32_t)UASSET_LEVEL_ACTOR_LIST_STORED;
    membership.reflected_provenance = (uint32_t)UASSET_LEVEL_ACTOR_PROVENANCE_REFLECTED;
    membership.native_state = (uint32_t)UASSET_LEVEL_ACTOR_NATIVE_STATE_UNAVAILABLE;
    membership.native_blocker = (uint32_t)UASSET_LEVEL_ACTOR_NATIVE_BLOCKER_RELEASE_GATE_ABSENT;
    membership.native_count = 0U;
    const uasset_status containment_status =
        uasset_package_query_actor_containment_with_context(NULL, 0U, NULL, &containment, NULL);
    const uasset_status owner_status =
        uasset_package_query_component_owner_with_context(NULL, 0U, NULL, &owner, NULL);
    const uasset_status root_status =
        uasset_package_resolve_actor_root_component_with_context(NULL, 0U, NULL, &root, NULL);
    const uasset_status decode_status =
        uasset_package_decode_level_reflected_actors_with_context(NULL, 0U, NULL, &list, NULL);
    const uasset_status membership_status =
        uasset_package_query_level_actor_membership(NULL, 0U, NULL, &membership, NULL);
    return containment_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   owner_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   root_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   decode_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   membership_status == UASSET_ERROR_INVALID_ARGUMENT && list == NULL &&
                   containment.struct_size == sizeof(containment) &&
                   owner.struct_size == sizeof(owner) && root.struct_size == sizeof(root) &&
                   membership.struct_size == sizeof(membership)
               ? 0
               : 1;
}
