// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_semantics.h>

int main(void) {
    uasset_world_partition_status status_info = {0};
    const uasset_status status =
        uasset_package_classify_world_partition(NULL, 0U, &status_info, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && status_info.struct_size == 0U &&
                   UASSET_REFERENCE_NULL == 0U
               ? 0
               : 1;
}
