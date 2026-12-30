// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_partition_validation.h>

static uasset_status exists_probe(void* user_data, const char* package_path, uint8_t* out_exists,
                                  uasset_error* error) {
    (void)user_data;
    (void)package_path;
    (void)error;
    *out_exists = 0U;
    return UASSET_OK;
}

int main(void) {
    uasset_ofpa_package_validation info = {0};
    const uasset_status status =
        uasset_package_validate_ofpa_package_metadata(NULL, NULL, &info, NULL);
    uasset_ofpa_external_package_report* report = NULL;
    const uasset_ofpa_external_package_exists_fn probe = exists_probe;
    const uasset_status external_status =
        uasset_package_validate_ofpa_external_packages(NULL, NULL, probe, NULL, &report, NULL);
    uasset_ofpa_external_package_report* context_report = NULL;
    const uasset_status context_status =
        uasset_package_validate_ofpa_external_packages_with_context(NULL, NULL, NULL,
                                                                    &context_report, NULL);
    uasset_ofpa_external_package_validation_info external_info = {0};
    const uasset_status get_info_status =
        uasset_ofpa_external_package_report_get_info(NULL, &external_info, NULL);
    uasset_ofpa_external_package_missing_info missing_info = {0};
    uasset_string path = {NULL, 0U};
    const uasset_status get_missing_status =
        uasset_ofpa_external_package_report_get_missing(NULL, 0U, &missing_info, &path, NULL);
    uasset_ofpa_external_package_report_release(NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && info.struct_size == 0U &&
                   UASSET_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH == 0x80U &&
                   external_status == UASSET_ERROR_INVALID_ARGUMENT && report == NULL &&
                   context_status == UASSET_ERROR_INVALID_ARGUMENT && context_report == NULL &&
                   get_info_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   external_info.struct_size == 0U &&
                   get_missing_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   uasset_ofpa_external_package_report_missing_count(NULL) == 0U &&
                   UASSET_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR == 4U
               ? 0
               : 1;
}
