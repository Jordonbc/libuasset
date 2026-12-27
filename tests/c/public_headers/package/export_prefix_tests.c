// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/export_prefix.h>

int main(void) {
    uasset_export_prefix_info info = {0};
    const uasset_status status =
        uasset_package_detect_export_property_prefix(NULL, 0U, &info, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && info.struct_size == 0U ? 0 : 1;
}
