#include <libuasset/advanced/world/verse_cells.h>

int main(void) {
    lu_verse_cell_summary_info info = {0};
    const lu_status status = lu_package_get_verse_cell_summary(NULL, &info, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT ? 0 : 1;
}
