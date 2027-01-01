// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/merge.h>

int main(void) {
    uasset_package_merge_conflict conflict = {0};
    uasset_package_merge_report* report = NULL;
    const uasset_status status = uasset_package_merge(NULL, NULL, NULL, &report, NULL);
    uint8_t* data = NULL;
    size_t size = 0U;
    const uasset_status output_status =
        uasset_package_merge_report_get_output(NULL, &data, &size, NULL);
    const uasset_status conflict_status =
        uasset_package_merge_report_get_conflict(NULL, 0U, &conflict, NULL);
    uasset_package_merge_report_release(NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && report == NULL &&
                   output_status == UASSET_ERROR_INVALID_ARGUMENT && data == NULL && size == 0U &&
                   conflict_status == UASSET_ERROR_INVALID_ARGUMENT && conflict.struct_size == 0U &&
                   uasset_package_merge_report_conflict_count(NULL) == 0U &&
                   uasset_package_merge_report_auto_resolution_count(NULL) == 0U &&
                   uasset_package_merge_report_metadata_stale(NULL) == 0U
               ? 0
               : 1;
}
