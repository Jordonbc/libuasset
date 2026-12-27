// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition_registry.h>

int main(void) {
    uasset_actor_registry_discovery* discovery = NULL;
    const uasset_status status =
        uasset_package_discover_actor_registry_metadata(NULL, &discovery, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && discovery == NULL ? 0 : 1;
}
