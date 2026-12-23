#include <libuasset/libuasset_section_inspection.h>

int main(void) {
    lu_package_inspection_summary summary = {0};
    summary.struct_size = (uint32_t)sizeof(summary);
    lu_offset_table_range_info range = {0};
    range.struct_size = (uint32_t)sizeof(range);
    lu_package_inspection_release(NULL);
    return (LU_INSPECTION_ALL & LU_INSPECTION_NAMES) != 0U &&
                   summary.struct_size == sizeof(summary) &&
                   range.struct_size == sizeof(range)
               ? 0
               : 1;
}
