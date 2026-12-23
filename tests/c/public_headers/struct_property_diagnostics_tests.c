#include <libuasset/libuasset_struct_property_diagnostics.h>

int main(void) {
    lu_struct_property_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const uint8_t* raw = 0;
    size_t raw_size = 0U;
    const lu_status status =
        lu_struct_property_report_get_raw_value(0, &raw, &raw_size, 0);
    lu_struct_property_report_release(0);
    return info.struct_size == sizeof(info) && raw == 0 && raw_size == 0U &&
                   status == LU_ERROR_INVALID_ARGUMENT &&
                   LU_STRUCT_PROPERTY_RESOLUTION_UNKNOWN_TAGGED_SKIP_BY_SIZE == 6U &&
                   LU_STRUCT_PROPERTY_FLAG_CLASS_VS_STRUCT_DISTINGUISHED != 0U
               ? 0
               : 1;
}
