// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_levels.h>

int main(void) {
    uasset_level_actor_list_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    info.state = (uint32_t)UASSET_LEVEL_ACTOR_LIST_ABSENT;
    uasset_level_actor_list_release(NULL);
    return info.struct_size == sizeof(info) ? 0 : 1;
}
