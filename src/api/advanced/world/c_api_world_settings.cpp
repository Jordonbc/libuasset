// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/level_fields.h>
#include <libuasset/advanced/world/world_levels.h>

#include <cstring>
#include <optional>
#include <string>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "world/level_property_access.h"

namespace {

constexpr const char* GSection = "world-settings";
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

} // namespace

uasset_status uasset_package_decode_world_settings(
    const uasset_package* package, uint32_t export_index, uasset_world_settings_info* out_info,
    uint8_t* out_world_setting_ver_found, int32_t* out_world_setting_ver, uasset_error* error) {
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
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            libuasset::Status accessor_status = accessor.open();
            if (!accessor_status) {
                return set_error(error, accessor_status.error());
            }
            uasset_world_settings_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            auto decode_object = [&](const char* field, std::uint8_t& has,
                                     std::int32_t& out_ref) -> uasset_status {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool found = false;
                const libuasset::Status local = accessor.decode_field(field, value, found);
                if (!local) {
                    return set_error(error, local.error());
                }
                if (!found) {
                    return UASSET_OK;
                }
                const libuasset::DecodedValueNode* root = nullptr;
                libuasset::Status node_status = libuasset::value_root(*value, root);
                std::int32_t ref = 0;
                node_status = node_status ? libuasset::value_object_ref(*root, ref) : node_status;
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_ref = ref;
                return UASSET_OK;
            };
            uasset_status status = decode_object("WorldPartition", result.has_world_partition,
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
                std::optional<libuasset::DecodedPropertyValue> value;
                bool found = false;
                const libuasset::Status local = accessor.decode_field(field, value, found);
                if (!local) {
                    return set_error(error, local.error());
                }
                if (!found) {
                    return UASSET_OK;
                }
                double number = 0.0;
                const libuasset::Status node_status = libuasset::value_number(*value, number);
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
            std::optional<libuasset::DecodedPropertyValue> value;
            bool found = false;
            accessor_status = accessor.decode_field("bEnableWorldComposition", value, found);
            if (!accessor_status) {
                return set_error(error, accessor_status.error());
            }
            if (found) {
                bool decoded_bool = false;
                const libuasset::Status node_status = libuasset::value_bool(*value, decoded_bool);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                result.has_enable_world_composition = 1U;
                result.enable_world_composition = decoded_bool ? 1U : 0U;
            }
            value.reset();
            found = false;
            accessor_status = accessor.decode_field("LevelInstancePivotOffset", value, found);
            if (!accessor_status) {
                return set_error(error, accessor_status.error());
            }
            if (found) {
                result.has_level_instance_pivot_offset = 1U;
                const libuasset::Status node_status =
                    libuasset::value_vector(source, *value, result.pivot_offset);
                result.pivot_offset_decoded = node_status ? 1U : 0U;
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
