// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/verse_cells.h>

int main(void) {
    uasset_verse_cell_summary_info info = {0};
    const uasset_status status = uasset_package_get_verse_cell_summary(NULL, &info, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT ? 0 : 1;
}
