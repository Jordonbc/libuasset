#include <libuasset/advanced/package/name_table.h>

int main(void) {
    lu_name_table_diagnostics_info info = {0};
    lu_name_table_entry_diagnostics_info entry = {0};
    const lu_status status = lu_package_get_name_table_diagnostics(NULL, &info, NULL);
    const lu_status entry_status =
        lu_package_get_name_table_entry_diagnostics(NULL, 0U, &entry, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && entry_status == LU_ERROR_INVALID_ARGUMENT &&
                   info.struct_size == 0U && entry.struct_size == 0U
               ? 0
               : 1;
}
