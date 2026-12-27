// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/raw.h>

int main(void) {
    const uint8_t* data = NULL;
    size_t size = 0U;
    const uasset_status original_status =
        uasset_package_get_original_bytes(NULL, &data, &size, NULL);
    const uasset_status payload_status =
        uasset_package_get_export_payload(NULL, 0U, &data, &size, NULL);
    const uasset_status set_status =
        uasset_package_set_export_payload(NULL, 0U, NULL, 0U, 0, 0, NULL);
    return original_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   payload_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   set_status == UASSET_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
