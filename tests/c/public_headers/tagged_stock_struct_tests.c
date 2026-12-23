#include <libuasset/libuasset_tagged_stock_struct.h>

int main(void) {
    lu_tagged_stock_struct_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const lu_status status =
        lu_package_classify_tagged_stock_struct(0, 0, 0U, 0, 0);
    return info.struct_size == sizeof(info) &&
                   status == LU_ERROR_INVALID_ARGUMENT &&
                   LU_TAGGED_STOCK_STRUCT_ORIENTED_BOX == 13U &&
                   LU_TAGGED_STOCK_STRUCT_RANDOM_STREAM != 0U
               ? 0
               : 1;
}
