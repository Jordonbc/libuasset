// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/comparison.h>

int main(void) {
    uasset_comparison_summary summary = {0};
    uasset_comparison_byte_range range = {0};
    uasset_comparison_difference difference = {0};
    uasset_comparison_opaque_marker marker = {0};
    uasset_package_comparison_report* report = NULL;
    const uasset_status status =
        uasset_package_compare(NULL, NULL, UASSET_COMPARISON_CONTENT, &report, NULL);
    const uasset_status summary_status =
        uasset_package_comparison_get_summary(NULL, &summary, NULL);
    const uasset_status range_status =
        uasset_package_comparison_get_byte_range(NULL, 0U, &range, NULL);
    const uasset_status difference_status =
        uasset_package_comparison_get_difference(NULL, 0U, &difference, NULL);
    const uasset_status marker_status =
        uasset_package_comparison_get_opaque_marker(NULL, 0U, &marker, NULL);
    uasset_package_comparison_report_release(NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && report == NULL &&
                   summary_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   range_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   difference_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   marker_status == UASSET_ERROR_INVALID_ARGUMENT && summary.struct_size == 0U &&
                   range.struct_size == 0U && difference.struct_size == 0U &&
                   marker.struct_size == 0U && UASSET_COMPARISON_BYTE == 3U
               ? 0
               : 1;
}
