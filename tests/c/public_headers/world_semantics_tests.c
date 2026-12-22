#include <libuasset/libuasset_world_semantics.h>

int main(void) {
    lu_world_partition_status status_info = {0};
    const lu_status status =
        lu_package_classify_world_partition(NULL, 0U, &status_info, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && status_info.struct_size == 0U &&
                   LU_REFERENCE_NULL == 0U
               ? 0
               : 1;
}
