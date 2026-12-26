#include <libuasset/advanced/world/data_layers.h>

int main(void) {
    uint32_t state = 99U;
    const uasset_status status = uasset_data_layer_runtime_state_from_cvar(0, &state, NULL);
    uasset_world_data_layers_consistency_info info;
    info.struct_size = sizeof(info);
    const uasset_status info_status =
        uasset_world_data_layers_consistency_report_get_info(NULL, &info, NULL);
    uasset_world_data_layers_consistency_report* report = NULL;
    const uasset_status consistency_status =
        uasset_package_validate_data_layer_membership_consistency(NULL, NULL, &report, NULL);

    uasset_package* package = uasset_package_create(NULL);
    uasset_world_data_layers_consistency_report* success_report = NULL;
    uasset_world_data_layers_consistency_info success_info = {0};
    const uasset_status success_status = package == NULL
                                         ? UASSET_ERROR_INTERNAL
                                         : uasset_package_validate_data_layer_membership_consistency(
                                               package, NULL, &success_report, NULL);
    const uasset_status success_info_status =
        uasset_world_data_layers_consistency_report_get_info(success_report, &success_info, NULL);
    const uint32_t success_entries =
        uasset_world_data_layers_consistency_report_entry_count(success_report);
    const uint8_t success_matches =
        success_status == UASSET_OK && success_report != NULL && success_info_status == UASSET_OK &&
        success_info.struct_size == sizeof(success_info) && success_info.export_count == 0U &&
        success_info.entry_count == 0U && success_entries == 0U;
    uasset_world_data_layers_consistency_report_release(success_report);
    uasset_package_release(package);

    return status == UASSET_OK && state == UASSET_DATA_LAYER_RUNTIME_UNLOADED &&
                   info_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   consistency_status == UASSET_ERROR_INVALID_ARGUMENT && report == NULL &&
                   success_matches
               ? 0
               : 1;
}
