// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/section_inspection.h>

int main(void) {
    uasset_package_inspection_summary summary = {0};
    summary.struct_size = (uint32_t)sizeof(summary);
    uasset_offset_table_range_info range = {0};
    range.struct_size = (uint32_t)sizeof(range);
    uasset_package_inspection_release(NULL);
    return (UASSET_INSPECTION_ALL & UASSET_INSPECTION_NAMES) != 0U &&
                   summary.struct_size == sizeof(summary) && range.struct_size == sizeof(range)
               ? 0
               : 1;
}
