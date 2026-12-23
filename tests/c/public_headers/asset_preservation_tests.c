#include <libuasset/libuasset_asset_preservation.h>

int main(void) {
    lu_asset_preservation_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const uint8_t* data = 0;
    size_t size = 0U;
    const lu_status status =
        lu_asset_preservation_get_export_payload(0, &data, &size, 0);
    lu_asset_preservation_report_release(0);
    return info.struct_size == sizeof(info) && data == 0 && size == 0U &&
                   status == LU_ERROR_INVALID_ARGUMENT &&
                   LU_ASSET_PRESERVATION_FLAG_COOKED_REJECTED != 0U &&
                   LU_ASSET_PRESERVATION_FLAG_EXPORT_PAYLOAD_PRESERVED == (1U << 1)
               ? 0
               : 1;
}
