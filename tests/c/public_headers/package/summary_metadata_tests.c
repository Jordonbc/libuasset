// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/summary_metadata.h>

#include <stdint.h>
#include <string.h>

int main(void) {
    uasset_package_summary_metadata metadata;
    memset(&metadata, 0x5A, sizeof(metadata));
    const uasset_package_summary_metadata before = metadata;
    const uasset_status status = uasset_package_get_summary_metadata(NULL, &metadata, NULL);
    if (status != UASSET_ERROR_INVALID_ARGUMENT ||
        memcmp(&metadata, &before, sizeof(metadata)) != 0) {
        return 1;
    }
    uasset_package_info info = {0};
    const uasset_status info_status = uasset_package_get_info(NULL, &info, NULL);
    const uasset_status flags_status = uasset_package_set_package_flags(NULL, 0U, NULL);
    uasset_package_summary_metadata defaults = {0};
    return info_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   flags_status == UASSET_ERROR_INVALID_ARGUMENT && defaults.struct_size == 0U &&
                   defaults.total_header_size == 0 && defaults.bulk_data_start_offset == 0 &&
                   defaults.payload_toc_offset == 0 && defaults.data_resource_offset == 0
               ? 0
               : 1;
}
