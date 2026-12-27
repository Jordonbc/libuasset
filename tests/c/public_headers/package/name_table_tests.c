// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>

int main(void) {
    uasset_name_table_diagnostics_info info = {0};
    uasset_name_table_entry_diagnostics_info entry = {0};
    uasset_name_ref reference = {0};
    uasset_string name = {0};
    const uasset_status status = uasset_package_get_name_table_diagnostics(NULL, &info, NULL);
    const uasset_status entry_status =
        uasset_package_get_name_table_entry_diagnostics(NULL, 0U, &entry, NULL);
    const uasset_status name_status = uasset_package_get_name(NULL, 0U, &name, NULL);
    const uasset_status resolve_status = uasset_package_resolve_name(NULL, reference, &name, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT &&
                   entry_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   name_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   resolve_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   uasset_package_name_count(NULL) == 0U && info.struct_size == 0U &&
                   entry.struct_size == 0U
               ? 0
               : 1;
}
