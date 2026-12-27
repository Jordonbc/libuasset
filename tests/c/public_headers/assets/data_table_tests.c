// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>

int main(void) {
    uasset_data_table_row_values_release(NULL);
    const uasset_status resolved_status =
        uasset_package_decode_data_table_row_values_resolved(NULL, NULL, 0U, NULL, NULL);
    return uasset_data_table_row_values_count(NULL) == 0U &&
                   resolved_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   sizeof(uasset_data_table_row_values*) != 0U
               ? 0
               : 1;
}
