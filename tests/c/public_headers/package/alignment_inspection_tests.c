// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/alignment_inspection.h>

int main(void) {
    uasset_alignment_report_info report = {0};
    uasset_alignment_span_info span = {0};
    const uasset_status status = uasset_package_get_alignment_report(NULL, &report, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && report.struct_size == 0U &&
                   span.struct_size == 0U && UASSET_ALIGNMENT_REQUIREMENT_4_BYTE == 1U
               ? 0
               : 1;
}
