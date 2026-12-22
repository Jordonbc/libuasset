#include <libuasset/libuasset_data_table.h>

int main(void) {
    lu_data_table_row_values_release(NULL);
    return lu_data_table_row_values_count(NULL) == 0U &&
                   sizeof(lu_data_table_row_values*) != 0U
               ? 0
               : 1;
}
