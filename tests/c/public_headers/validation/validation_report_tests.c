// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/validation/validation_report.h>

int main(void) {
    uasset_validation_report* report = NULL;
    const uasset_status status = uasset_package_validate_layers(NULL, &report, NULL);
    const uasset_property_value* value = NULL;
    uasset_validation_report* value_report = NULL;
    const uasset_status value_status =
        uasset_package_validate_layers_with_value(NULL, value, &value_report, NULL);

    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    const uasset_status options_status =
        options.struct_size == sizeof(options) && options.verify_saved_hash == 0U
            ? UASSET_OK
            : UASSET_ERROR_INTERNAL;
    uasset_validation_report* options_report = NULL;
    const uasset_status with_options_status =
        uasset_package_validate_layers_with_options(NULL, value, &options, &options_report, NULL);

    uasset_validation_saved_hash_info hash_info = {0};
    const uasset_status hash_status =
        uasset_validation_report_saved_hash_info(NULL, &hash_info, NULL);

    uasset_validation_report_release(NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT &&
                   value_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   with_options_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   hash_status == UASSET_ERROR_INVALID_ARGUMENT && options_status == UASSET_OK &&
                   report == NULL && value_report == NULL && options_report == NULL &&
                   uasset_validation_report_count(NULL) == 0U
               ? 0
               : 1;
}
