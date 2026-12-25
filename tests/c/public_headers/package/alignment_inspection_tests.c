#include <libuasset/advanced/package/alignment_inspection.h>

int main(void) {
    lu_alignment_report_info report = {0};
    lu_alignment_span_info span = {0};
    const lu_status status = lu_package_get_alignment_report(NULL, &report, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && report.struct_size == 0U &&
                   span.struct_size == 0U && LU_ALIGNMENT_REQUIREMENT_4_BYTE == 1U
               ? 0
               : 1;
}
