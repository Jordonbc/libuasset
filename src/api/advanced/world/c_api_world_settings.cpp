#include <libuasset/advanced/world/level_fields.h>

#include <cstring>
#include <string>

#include "api/advanced/world/level_property_access.h"
#include <libuasset/advanced/world/world_levels.h>

uasset_status uasset_package_decode_world_settings(const uasset_package* package, uint32_t export_index,
                                           uasset_world_settings_info* out_info,
                                           uint8_t* out_world_setting_ver_found,
                                           int32_t* out_world_setting_ver, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr ||
                out_world_setting_ver_found == nullptr || out_world_setting_ver == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            PropertyAccessor accessor(source, export_index);
            uasset_status status = accessor.open(package, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_world_settings_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            auto decode_object = [&](const char* field, std::uint8_t& has,
                                     std::int32_t& out_ref) -> uasset_status {
                uasset_property_value* value = nullptr;
                bool found = false;
                const uasset_status local = accessor.decode(field, &value, found, error);
                if (local != UASSET_OK) {
                    return local;
                }
                if (!found) {
                    return UASSET_OK;
                }
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                std::int32_t ref = 0;
                node_status = node_status ? node_object_ref(info, ref) : node_status;
                uasset_property_value_release(value);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_ref = ref;
                return UASSET_OK;
            };
            status = decode_object("WorldPartition", result.has_world_partition,
                                   result.world_partition_ref);
            if (status != UASSET_OK) {
                return status;
            }
            status = decode_object("NavigationSystemConfig", result.has_navigation_system_config,
                                   result.navigation_system_config_ref);
            if (status != UASSET_OK) {
                return status;
            }
            status = decode_object("KillZDamageType", result.has_kill_z_damage_type,
                                   result.kill_z_damage_type_ref);
            if (status != UASSET_OK) {
                return status;
            }
            status = decode_object("AISystemClass", result.has_ai_system_class,
                                   result.ai_system_class_ref);
            if (status != UASSET_OK) {
                return status;
            }
            auto decode_number_field = [&](const char* field, std::uint8_t& has,
                                           double& out_value) -> uasset_status {
                uasset_property_value* value = nullptr;
                bool found = false;
                const uasset_status local = accessor.decode(field, &value, found, error);
                if (local != UASSET_OK) {
                    return local;
                }
                if (!found) {
                    return UASSET_OK;
                }
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                double number = 0.0;
                node_status = node_status ? node_number(value, info, number) : node_status;
                uasset_property_value_release(value);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_value = number;
                return UASSET_OK;
            };
            status = decode_number_field("WorldToMeters", result.has_world_to_meters,
                                         result.world_to_meters);
            if (status != UASSET_OK) {
                return status;
            }
            status = decode_number_field("KillZ", result.has_kill_z, result.kill_z);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_property_value* value = nullptr;
            bool found = false;
            status = accessor.decode("bEnableWorldComposition", &value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                bool decoded_bool = false;
                node_status = node_status ? node_bool(value, info, decoded_bool) : node_status;
                uasset_property_value_release(value);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                result.has_enable_world_composition = 1U;
                result.enable_world_composition = decoded_bool ? 1U : 0U;
            }
            value = nullptr;
            found = false;
            status = accessor.decode("LevelInstancePivotOffset", &value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                result.has_level_instance_pivot_offset = 1U;
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                node_status = node_status ? node_vector(source, value, info, result.pivot_offset)
                                          : node_status;
                result.pivot_offset_decoded = node_status ? 1U : 0U;
                uasset_property_value_release(value);
            }
            std::uint8_t version_found = 0U;
            std::int32_t version = 0;
            const uasset_status version_status = uasset_package_get_world_setting_custom_version(
                package, &version_found, &version, error);
            if (version_status != UASSET_OK) {
                return version_status;
            }
            *out_info = result;
            *out_world_setting_ver_found = version_found;
            *out_world_setting_ver = version;
            return UASSET_OK;
        },
        GSection, "Unexpected world settings decode failure");
}
