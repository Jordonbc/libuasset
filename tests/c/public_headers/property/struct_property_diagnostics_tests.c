// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/struct_property_diagnostics.h>

int main(void) {
    uasset_struct_property_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const uint8_t* raw = 0;
    size_t raw_size = 0U;
    const uasset_status status = uasset_struct_property_report_get_raw_value(0, &raw, &raw_size, 0);
    uasset_struct_property_report_release(0);
    return info.struct_size == sizeof(info) && raw == 0 && raw_size == 0U &&
                   status == UASSET_ERROR_INVALID_ARGUMENT &&
                   UASSET_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_TAGGED_SKIP_BY_SIZE == 6U &&
                   UASSET_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED != 0U
               ? 0
               : 1;
}
