#include <libuasset/advanced/assets/data_table.h>

int main(void) {
    lu_data_table_row_values_release(NULL);
    const lu_status resolved_status =
        lu_package_decode_data_table_row_values_resolved(NULL, NULL, 0U, NULL, NULL);
    return lu_data_table_row_values_count(NULL) == 0U &&
                   resolved_status == LU_ERROR_INVALID_ARGUMENT &&
                   sizeof(lu_data_table_row_values*) != 0U
               ? 0
               : 1;
}
