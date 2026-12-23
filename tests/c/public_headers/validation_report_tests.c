#include <libuasset/libuasset_validation_report.h>

int main(void) {
    lu_validation_report* report = NULL;
    const lu_status status = lu_package_validate_layers(NULL, &report, NULL);
    const lu_property_value* value = NULL;
    lu_validation_report* value_report = NULL;
    const lu_status value_status =
        lu_package_validate_layers_with_value(NULL, value, &value_report, NULL);
    lu_validation_report_release(NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && value_status == LU_ERROR_INVALID_ARGUMENT &&
                   report == NULL && value_report == NULL &&
                   lu_validation_report_count(NULL) == 0U
               ? 0
               : 1;
}
