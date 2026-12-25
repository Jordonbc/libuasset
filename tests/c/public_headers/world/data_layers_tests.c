#include <libuasset/advanced/world/data_layers.h>

int main(void) {
    uint32_t state = 99U;
    const lu_status status = lu_data_layer_runtime_state_from_cvar(0, &state, NULL);
    lu_world_data_layers_consistency_info info;
    info.struct_size = sizeof(info);
    const lu_status info_status =
        lu_world_data_layers_consistency_report_get_info(NULL, &info, NULL);
    lu_world_data_layers_consistency_report* report = NULL;
    const lu_status consistency_status =
        lu_package_validate_data_layer_membership_consistency(NULL, NULL, &report, NULL);

    lu_package* package = lu_package_create(NULL);
    lu_world_data_layers_consistency_report* success_report = NULL;
    lu_world_data_layers_consistency_info success_info = {0};
    const lu_status success_status = package == NULL
                                         ? LU_ERROR_INTERNAL
                                         : lu_package_validate_data_layer_membership_consistency(
                                               package, NULL, &success_report, NULL);
    const lu_status success_info_status =
        lu_world_data_layers_consistency_report_get_info(success_report, &success_info, NULL);
    const uint32_t success_entries =
        lu_world_data_layers_consistency_report_entry_count(success_report);
    const uint8_t success_matches =
        success_status == LU_OK && success_report != NULL && success_info_status == LU_OK &&
        success_info.struct_size == sizeof(success_info) && success_info.export_count == 0U &&
        success_info.entry_count == 0U && success_entries == 0U;
    lu_world_data_layers_consistency_report_release(success_report);
    lu_package_release(package);

    return status == LU_OK && state == LU_DATA_LAYER_RUNTIME_UNLOADED &&
                   info_status == LU_ERROR_INVALID_ARGUMENT &&
                   consistency_status == LU_ERROR_INVALID_ARGUMENT && report == NULL &&
                   success_matches
               ? 0
               : 1;
}
