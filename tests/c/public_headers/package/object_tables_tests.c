// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>

int main(void) {
    uasset_import_info import = {0};
    uasset_export_info export_info = {0};
    const uasset_status import_status = uasset_package_get_import(NULL, 0U, &import, NULL);
    const uasset_status export_status = uasset_package_get_export(NULL, 0U, &export_info, NULL);
    return import_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   export_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   uasset_package_import_count(NULL) == 0U &&
                   uasset_package_export_count(NULL) == 0U
               ? 0
               : 1;
}
