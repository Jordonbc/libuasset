#include <libuasset/libuasset_validation_report.h>

int main(void) {
    lu_validation_report* report = NULL;
    const lu_status status = lu_package_validate_layers(NULL, &report, NULL);
    const lu_property_value* value = NULL;
    lu_validation_report* value_report = NULL;
    const lu_status value_status =
        lu_package_validate_layers_with_value(NULL, value, &value_report, NULL);

    lu_validation_report_options options;
    lu_validation_report_options_init(&options);
    const lu_status options_status = options.struct_size == sizeof(options) &&
                                             options.verify_saved_hash == 0U
                                         ? LU_OK
                                         : LU_ERROR_INTERNAL;
    lu_validation_report* options_report = NULL;
    const lu_status with_options_status = lu_package_validate_layers_with_options(
        NULL, value, &options, &options_report, NULL);

    lu_validation_saved_hash_info hash_info = {0};
    const lu_status hash_status = lu_validation_report_saved_hash_info(NULL, &hash_info, NULL);

    lu_validation_report_release(NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && value_status == LU_ERROR_INVALID_ARGUMENT &&
                   with_options_status == LU_ERROR_INVALID_ARGUMENT &&
                   hash_status == LU_ERROR_INVALID_ARGUMENT && options_status == LU_OK &&
                   report == NULL && value_report == NULL && options_report == NULL &&
                   lu_validation_report_count(NULL) == 0U
               ? 0
               : 1;
}
