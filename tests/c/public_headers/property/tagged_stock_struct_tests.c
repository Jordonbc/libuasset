// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/tagged_stock_struct.h>

int main(void) {
    uasset_tagged_stock_struct_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const uasset_status status = uasset_package_classify_tagged_stock_struct(0, 0, 0U, 0, 0);
    return info.struct_size == sizeof(info) && status == UASSET_ERROR_INVALID_ARGUMENT &&
                   UASSET_TAGGED_STOCK_STRUCT_ORIENTED_BOX == 13U &&
                   UASSET_TAGGED_STOCK_STRUCT_RANDOM_STREAM != 0U
               ? 0
               : 1;
}
