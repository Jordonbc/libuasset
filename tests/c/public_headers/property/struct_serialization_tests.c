// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/struct_serialization.h>

int main(void) {
    uasset_struct_serialization_info info = {0};
    const uasset_status status =
        uasset_package_classify_struct_property(NULL, NULL, 0U, 0U, &info, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && info.struct_size == 0U &&
                   UASSET_STRUCT_SERIALIZATION_UNKNOWN == 0U
               ? 0
               : 1;
}
