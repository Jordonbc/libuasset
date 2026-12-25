#include <libuasset/advanced/world/world_partition_validation.h>

static lu_status exists_probe(void* user_data, const char* package_path, uint8_t* out_exists,
                              lu_error* error) {
    (void)user_data;
    (void)package_path;
    (void)error;
    *out_exists = 0U;
    return LU_OK;
}

int main(void) {
    lu_ofpa_package_validation info = {0};
    const lu_status status = lu_package_validate_ofpa_package_metadata(NULL, NULL, &info, NULL);
    lu_ofpa_external_package_report* report = NULL;
    const lu_ofpa_external_package_exists_fn probe = exists_probe;
    const lu_status external_status =
        lu_package_validate_ofpa_external_packages(NULL, NULL, probe, NULL, &report, NULL);
    lu_ofpa_external_package_validation_info external_info = {0};
    const lu_status get_info_status =
        lu_ofpa_external_package_report_get_info(NULL, &external_info, NULL);
    lu_ofpa_external_package_missing_info missing_info = {0};
    lu_string path = {NULL, 0U};
    const lu_status get_missing_status =
        lu_ofpa_external_package_report_get_missing(NULL, 0U, &missing_info, &path, NULL);
    lu_ofpa_external_package_report_release(NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && info.struct_size == 0U &&
                   LU_OFPA_VALIDATION_ISSUE_MALFORMED_OFPA_PACKAGE_PATH == 0x80U &&
                   external_status == LU_ERROR_INVALID_ARGUMENT && report == NULL &&
                   get_info_status == LU_ERROR_INVALID_ARGUMENT &&
                   external_info.struct_size == 0U &&
                   get_missing_status == LU_ERROR_INVALID_ARGUMENT &&
                   lu_ofpa_external_package_report_missing_count(NULL) == 0U &&
                   LU_OFPA_EXTERNAL_REFERENCE_ACTOR_DESCRIPTOR == 4U
               ? 0
               : 1;
}
