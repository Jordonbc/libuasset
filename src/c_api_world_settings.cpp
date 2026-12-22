#include <libuasset/libuasset_level_fields.h>

#include <cstring>
#include <string>

#include "libuasset/libuasset_world_levels.h"
#include "level_property_access.h"

lu_status lu_package_decode_world_settings(const lu_package* package, uint32_t export_index,
                                           lu_world_settings_info* out_info,
                                           uint8_t* out_world_setting_ver_found,
                                           int32_t* out_world_setting_ver, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_info == nullptr ||
                out_world_setting_ver_found == nullptr || out_world_setting_ver == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            PropertyAccessor accessor(source, export_index);
            lu_status status = accessor.open(package, error);
            if (status != LU_OK) {
                return status;
            }
            lu_world_settings_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            auto decode_object = [&](const char* field, std::uint8_t& has,
                                     std::int32_t& out_ref) -> lu_status {
                lu_property_value* value = nullptr;
                bool found = false;
                const lu_status local = accessor.decode(field, &value, found, error);
                if (local != LU_OK) {
                    return local;
                }
                if (!found) {
                    return LU_OK;
                }
                lu_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                std::int32_t ref = 0;
                node_status = node_status ? node_object_ref(info, ref) : node_status;
                lu_property_value_release(value);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_ref = ref;
                return LU_OK;
            };
            status = decode_object("WorldPartition", result.has_world_partition,
                                   result.world_partition_ref);
            if (status != LU_OK) {
                return status;
            }
            status = decode_object("NavigationSystemConfig", result.has_navigation_system_config,
                                   result.navigation_system_config_ref);
            if (status != LU_OK) {
                return status;
            }
            status = decode_object("KillZDamageType", result.has_kill_z_damage_type,
                                   result.kill_z_damage_type_ref);
            if (status != LU_OK) {
                return status;
            }
            status = decode_object("AISystemClass", result.has_ai_system_class,
                                   result.ai_system_class_ref);
            if (status != LU_OK) {
                return status;
            }
            auto decode_number_field = [&](const char* field, std::uint8_t& has,
                                           double& out_value) -> lu_status {
                lu_property_value* value = nullptr;
                bool found = false;
                const lu_status local = accessor.decode(field, &value, found, error);
                if (local != LU_OK) {
                    return local;
                }
                if (!found) {
                    return LU_OK;
                }
                lu_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                double number = 0.0;
                node_status = node_status ? node_number(value, info, number) : node_status;
                lu_property_value_release(value);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_value = number;
                return LU_OK;
            };
            status = decode_number_field("WorldToMeters", result.has_world_to_meters,
                                         result.world_to_meters);
            if (status != LU_OK) {
                return status;
            }
            status = decode_number_field("KillZ", result.has_kill_z, result.kill_z);
            if (status != LU_OK) {
                return status;
            }
            lu_property_value* value = nullptr;
            bool found = false;
            status = accessor.decode("bEnableWorldComposition", &value, found, error);
            if (status != LU_OK) {
                return status;
            }
            if (found) {
                lu_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                bool decoded_bool = false;
                node_status = node_status ? node_bool(value, info, decoded_bool) : node_status;
                lu_property_value_release(value);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                result.has_enable_world_composition = 1U;
                result.enable_world_composition = decoded_bool ? 1U : 0U;
            }
            value = nullptr;
            found = false;
            status = accessor.decode("LevelInstancePivotOffset", &value, found, error);
            if (status != LU_OK) {
                return status;
            }
            if (found) {
                result.has_level_instance_pivot_offset = 1U;
                lu_value_node_info info;
                libuasset::Status node_status = node_info(value, 0U, info);
                node_status = node_status
                                  ? node_vector(source, value, info, result.pivot_offset)
                                  : node_status;
                result.pivot_offset_decoded = node_status ? 1U : 0U;
                lu_property_value_release(value);
            }
            std::uint8_t version_found = 0U;
            std::int32_t version = 0;
            const lu_status version_status = lu_package_get_world_setting_custom_version(
                package, &version_found, &version, error);
            if (version_status != LU_OK) {
                return version_status;
            }
            *out_info = result;
            *out_world_setting_ver_found = version_found;
            *out_world_setting_ver = version;
            return LU_OK;
        },
        GSection, "Unexpected world settings decode failure");
}

