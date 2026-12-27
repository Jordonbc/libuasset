// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table_inspection.h>

int main(void) {
    uasset_data_table_inspection_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    uasset_data_table_property_info property = {0};
    uasset_data_table_row_info row = {0};
    const uint8_t* data = 0;
    size_t size = 0U;
    const uasset_status status =
        uasset_data_table_inspection_get_data_section_raw(0, &data, &size, 0);
    uasset_data_table_inspection_release(0);
    return info.struct_size == sizeof(info) && property.struct_size == 0U &&
                   row.struct_size == 0U && data == 0 && size == 0U &&
                   status == UASSET_ERROR_INVALID_ARGUMENT &&
                   UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT == 1U &&
                   UASSET_DATA_TABLE_INSPECTION_DATA_SECTION_PRESENT != 0U
               ? 0
               : 1;
}
