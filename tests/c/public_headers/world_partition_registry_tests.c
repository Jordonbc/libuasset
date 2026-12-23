#include <libuasset/libuasset_world_partition_registry.h>

int main(void) {
    lu_actor_registry_discovery* discovery = NULL;
    const lu_status status =
        lu_package_discover_actor_registry_metadata(NULL, &discovery, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && discovery == NULL ? 0 : 1;
}
