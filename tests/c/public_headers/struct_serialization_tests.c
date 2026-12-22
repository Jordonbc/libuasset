#include <libuasset/libuasset_struct_serialization.h>

int main(void) {
    lu_struct_serialization_info info = {0};
    const lu_status status = lu_package_classify_struct_property(
        NULL, NULL, 0U, 0U, &info, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && info.struct_size == 0U &&
                   LU_STRUCT_SERIALIZATION_UNKNOWN == 0U
               ? 0
               : 1;
}
