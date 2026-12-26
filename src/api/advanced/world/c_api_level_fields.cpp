#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/level_fields.h>

#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_levels.h>

struct uasset_world_data_layers_fields {
    uasset_world_data_layers_info info{};
    std::vector<int32_t> data_layer_refs;
};

struct uasset_level_streaming_fields {
    uasset_level_streaming_info info{};
    std::vector<libuasset::NameRef> lod_names;
    std::string world_asset_subpath;
    std::vector<std::uint8_t> transform_raw;
};

#include "api/advanced/world/level_property_access.h"

namespace {

using PropertyValueOwner =
    std::unique_ptr<uasset_property_value, decltype(&uasset_property_value_release)>;

/** Owns a decoded property value for the duration of one field read. */
PropertyValueOwner own_property_value(uasset_property_value* value) noexcept {
    return PropertyValueOwner(value, &uasset_property_value_release);
}

} // namespace

uasset_status uasset_package_decode_data_layer_instance(const uasset_package* package,
                                                        uint32_t export_index,
                                                        uasset_data_layer_instance_info* out_info,
                                                        uasset_string* out_state_name_text,
                                                        uasset_string* out_override_cvar_text,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_info == nullptr || out_state_name_text == nullptr ||
                out_override_cvar_text == nullptr) {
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
            uasset_data_layer_instance_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            std::string state_text;
            std::string cvar_text;
            uasset_property_value* raw_value = nullptr;
            bool found = false;
            status = accessor.decode("InitialRuntimeState", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                result.has_initial_runtime_state = 1U;
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                libuasset::NameRef name;
                if (node_name_ref(info, name)) {
                    result.initial_runtime_state_name.index = name.index;
                    result.initial_runtime_state_name.number = name.number;
                    state_text = resolved_name_text(source, name);
                } else {
                    uasset_string text{nullptr, 0U};
                    if (uasset_property_value_get_name_text(value.get(), 0U, &text, nullptr) ==
                        UASSET_OK) {
                        const std::unique_ptr<uasset_string, decltype(&uasset_string_release)>
                            text_owner(&text, &uasset_string_release);
                        state_text = text.data != nullptr ? text.data : "";
                    }
                    std::int64_t number = 0;
                    node_status = node_int(value.get(), info, number);
                    if (!node_status && info.kind == UASSET_VALUE_UINT8) {
                        number = info.byte_value;
                        node_status = libuasset::Status{};
                    }
                    if (node_status) {
                        result.has_state_numeric = 1U;
                        result.state_numeric = number;
                    }
                }
            }
            raw_value = nullptr;
            found = false;
            status =
                accessor.decode("InitialRuntimeStateOverrideCVarName", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                result.has_override_cvar_name = 1U;
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                libuasset::NameRef name;
                if (node_name_ref(info, name)) {
                    result.override_cvar_name.index = name.index;
                    result.override_cvar_name.number = name.number;
                    cvar_text = resolved_name_text(source, name);
                }
            }
            const uasset_status strings_status = libuasset::c_api_detail::make_uasset_strings(
                {{&state_text, out_state_name_text}, {&cvar_text, out_override_cvar_text}}, error);
            if (strings_status != UASSET_OK) {
                return strings_status;
            }
            *out_info = result;
            return UASSET_OK;
        },
        GSection, "Unexpected data layer instance decode failure");
}

uasset_status uasset_package_decode_world_data_layers(const uasset_package* package,
                                                      uint32_t export_index,
                                                      uasset_world_data_layers_fields** out_fields,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_fields == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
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
            uasset_world_data_layers_fields decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            const char* bool_fields[2] = {"bUseExternalPackageDataLayerInstances",
                                          "bAllowRuntimeDataLayerEditing"};
            for (const char* field : bool_fields) {
                uasset_property_value* raw_value = nullptr;
                bool found = false;
                status = accessor.decode(field, &raw_value, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (!found) {
                    continue;
                }
                bool decoded_bool = false;
                libuasset::Status node_status;
                {
                    const PropertyValueOwner value = own_property_value(raw_value);
                    uasset_value_node_info info;
                    node_status = node_info(value.get(), 0U, info);
                    node_status =
                        node_status ? node_bool(value.get(), info, decoded_bool) : node_status;
                }
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                if (std::string(field) == "bUseExternalPackageDataLayerInstances") {
                    decoded.info.has_use_external_package = 1U;
                    decoded.info.use_external_package = decoded_bool ? 1U : 0U;
                } else {
                    decoded.info.has_allow_runtime_editing = 1U;
                    decoded.info.allow_runtime_editing = decoded_bool ? 1U : 0U;
                }
            }
            uasset_property_value* raw_value = nullptr;
            bool found = false;
            status = accessor.decode("DataLayerInstances", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                decoded.info.has_data_layer_instances = 1U;
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                if (info.kind != UASSET_VALUE_SET) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "DataLayerInstances must be a SetProperty", GSection);
                }
                node_status = for_each_child(
                    value.get(), info, [&](std::uint32_t, const uasset_value_node_info& child) {
                        if (child.role != UASSET_VALUE_ROLE_SET_ELEMENT) {
                            return libuasset::Status{};
                        }
                        std::int32_t pkg = 0;
                        libuasset::Status ref = node_object_ref(child, pkg);
                        if (!ref) {
                            return ref;
                        }
                        decoded.data_layer_refs.push_back(pkg);
                        return libuasset::Status{};
                    });
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                decoded.info.data_layer_instance_count =
                    static_cast<uint32_t>(decoded.data_layer_refs.size());
            }
            raw_value = nullptr;
            found = false;
            status = accessor.decode("RootExternalDataLayerInstance", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                std::int32_t pkg = 0;
                node_status = node_status ? node_object_ref(info, pkg) : node_status;
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                decoded.info.has_root_external_data_layer = 1U;
                decoded.info.root_external_data_layer_ref = pkg;
            }
            *out_fields = new uasset_world_data_layers_fields(std::move(decoded));
            return UASSET_OK;
        },
        GSection, "Unexpected world data layers decode failure");
}

uasset_status uasset_world_data_layers_get_info(const uasset_world_data_layers_fields* fields,
                                                uasset_world_data_layers_info* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            *out = fields->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected world data layers info read failure");
}

uasset_status
uasset_world_data_layers_get_data_layer_instance(const uasset_world_data_layers_fields* fields,
                                                 uint32_t index, int32_t* out_package_index,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out_package_index == nullptr ||
                index >= fields->data_layer_refs.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            *out_package_index = fields->data_layer_refs[index];
            return UASSET_OK;
        },
        GSection, "Unexpected world data layers entry read failure");
}

void uasset_world_data_layers_release(uasset_world_data_layers_fields* fields) {
    delete fields;
}

uasset_status uasset_package_decode_level_streaming(const uasset_package* package,
                                                    uint32_t export_index,
                                                    uasset_level_streaming_fields** out_fields,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_fields == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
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
            uasset_level_streaming_fields decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            auto decode_name_field = [&](const char* field, std::uint8_t& has,
                                         uasset_name_ref& out_name) -> uasset_status {
                uasset_property_value* raw_value = nullptr;
                bool found = false;
                const uasset_status local = accessor.decode(field, &raw_value, found, error);
                const PropertyValueOwner value = own_property_value(raw_value);
                if (local != UASSET_OK) {
                    return local;
                }
                if (!found) {
                    return UASSET_OK;
                }
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                libuasset::NameRef name;
                if (node_status && node_name_ref(info, name)) {
                    out_name.index = name.index;
                    out_name.number = name.number;
                    has = 1U;
                } else if (node_status) {
                    node_status = std::unexpected(
                        libuasset::make_error(libuasset::ErrorCategory::malformed_property,
                                              "Expected FName property value", GSection));
                }
                return node_status ? UASSET_OK : set_error(error, node_status.error());
            };
            status = decode_name_field("PackageName_DEPRECATED",
                                       decoded.info.has_package_name_deprecated,
                                       decoded.info.package_name_deprecated);
            if (status != UASSET_OK) {
                return status;
            }
            status = decode_name_field("PackageNameToLoad", decoded.info.has_package_name_to_load,
                                       decoded.info.package_name_to_load);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_property_value* raw_value = nullptr;
            bool found = false;
            status = accessor.decode("WorldAsset", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                if (node_status) {
                    decoded.info.has_world_asset = 1U;
                    decoded.info.world_asset_package_name.index = info.soft_package_name.index;
                    decoded.info.world_asset_package_name.number = info.soft_package_name.number;
                    decoded.info.world_asset_asset_name.index = info.soft_asset_name.index;
                    decoded.info.world_asset_asset_name.number = info.soft_asset_name.number;
                    uasset_string sub{nullptr, 0U};
                    if (uasset_property_value_get_sub_path(value.get(), 0U, &sub, nullptr) ==
                        UASSET_OK) {
                        const std::unique_ptr<uasset_string, decltype(&uasset_string_release)>
                            sub_owner(&sub, &uasset_string_release);
                        decoded.world_asset_subpath = sub.data != nullptr ? sub.data : "";
                    }
                }
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
            }
            raw_value = nullptr;
            found = false;
            status = accessor.decode("StreamingPriority", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                std::int64_t number = 0;
                node_status = node_status ? node_int(value.get(), info, number) : node_status;
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                decoded.info.has_streaming_priority = 1U;
                decoded.info.streaming_priority = static_cast<std::int32_t>(number);
            }
            raw_value = nullptr;
            found = false;
            status = accessor.decode("LODPackageNames", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                decoded.info.has_lod_package_names = 1U;
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                node_status = for_each_child(
                    value.get(), info, [&](std::uint32_t, const uasset_value_node_info& child) {
                        libuasset::NameRef name;
                        if (!node_name_ref(child, name)) {
                            return libuasset::Status{std::unexpected(libuasset::make_error(
                                libuasset::ErrorCategory::malformed_property,
                                "LOD package name is not an FName", GSection))};
                        }
                        decoded.lod_names.push_back(name);
                        return libuasset::Status{};
                    });
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                decoded.info.lod_package_count = static_cast<uint32_t>(decoded.lod_names.size());
            }
            raw_value = nullptr;
            found = false;
            status = accessor.decode("LevelTransform", &raw_value, found, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (found) {
                const PropertyValueOwner value = own_property_value(raw_value);
                decoded.info.has_level_transform = 1U;
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                bool decoded_ok = decode_component_wire(package, value.get(), "Rotation",
                                                        decoded.info.level_rotation, 4U);
                decoded_ok =
                    decoded_ok && decode_component_wire(package, value.get(), "Translation",
                                                        decoded.info.level_translation, 3U);
                decoded_ok = decoded_ok && decode_component_wire(package, value.get(), "Scale3D",
                                                                 decoded.info.level_scale, 3U);
                decoded.info.level_transform_decoded = decoded_ok ? 1U : 0U;
                uasset_value_wire_view wire;
                std::memset(&wire, 0, sizeof(wire));
                if (uasset_property_value_get_wire(value.get(), 0U, &wire, nullptr) == UASSET_OK &&
                    wire.data != nullptr) {
                    decoded.transform_raw.assign(wire.data, wire.data + wire.size);
                }
            }
            const char* bool_fields[4] = {"bClientOnlyVisible", "bShouldBeVisibleInEditor",
                                          "bShouldBeVisible", "bShouldBeLoaded"};
            for (const char* field : bool_fields) {
                raw_value = nullptr;
                found = false;
                status = accessor.decode(field, &raw_value, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (!found) {
                    continue;
                }
                const PropertyValueOwner value = own_property_value(raw_value);
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(value.get(), 0U, info);
                bool decoded_bool = false;
                node_status =
                    node_status ? node_bool(value.get(), info, decoded_bool) : node_status;
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                const std::string field_name(field);
                if (field_name == "bClientOnlyVisible") {
                    decoded.info.has_client_only_visible = 1U;
                    decoded.info.client_only_visible = decoded_bool ? 1U : 0U;
                } else if (field_name == "bShouldBeVisibleInEditor") {
                    decoded.info.has_should_be_visible_in_editor = 1U;
                    decoded.info.should_be_visible_in_editor = decoded_bool ? 1U : 0U;
                } else if (field_name == "bShouldBeVisible") {
                    decoded.info.has_should_be_visible = 1U;
                    decoded.info.should_be_visible = decoded_bool ? 1U : 0U;
                } else {
                    decoded.info.has_should_be_loaded = 1U;
                    decoded.info.should_be_loaded = decoded_bool ? 1U : 0U;
                }
            }
            *out_fields = new uasset_level_streaming_fields(std::move(decoded));
            return UASSET_OK;
        },
        GSection, "Unexpected level streaming decode failure");
}

uasset_status uasset_level_streaming_get_info(const uasset_level_streaming_fields* fields,
                                              uasset_level_streaming_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            *out = fields->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GSection, "Unexpected level streaming info read failure");
}

uasset_status uasset_level_streaming_get_lod_name(const uasset_level_streaming_fields* fields,
                                                  uint32_t index, uasset_name_ref* out_name,
                                                  uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out_name == nullptr || index >= fields->lod_names.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            out_name->index = fields->lod_names[index].index;
            out_name->number = fields->lod_names[index].number;
            return UASSET_OK;
        },
        GSection, "Unexpected LOD package name read failure");
}

uasset_status
uasset_level_streaming_get_world_asset_subpath(const uasset_level_streaming_fields* fields,
                                               uasset_string* out_subpath, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out_subpath == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            return make_uasset_string(fields->world_asset_subpath, out_subpath, error);
        },
        GSection, "Unexpected world asset subpath read failure");
}

uasset_status uasset_level_streaming_get_transform_raw(const uasset_level_streaming_fields* fields,
                                                       const uint8_t** out_data, size_t* out_size,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (fields == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and outputs are required", GSection);
            }
            *out_data = fields->transform_raw.empty() ? nullptr : fields->transform_raw.data();
            *out_size = fields->transform_raw.size();
            return UASSET_OK;
        },
        GSection, "Unexpected level transform raw read failure");
}

void uasset_level_streaming_release(uasset_level_streaming_fields* fields) {
    delete fields;
}
