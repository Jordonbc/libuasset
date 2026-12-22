#include <libuasset/libuasset_world_partition_validation.h>

int main(void) {
    lu_ofpa_package_validation info = {0};
    const lu_status status =
        lu_package_validate_ofpa_package_metadata(NULL, NULL, &info, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && info.struct_size == 0U &&
                   LU_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH == 0x80U
               ? 0
               : 1;
}
