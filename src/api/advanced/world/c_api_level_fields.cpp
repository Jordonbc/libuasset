// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/level_fields.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/level_property_access.h"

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

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::resolve_name_text_or_empty;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "level-fields";
constexpr std::size_t GRotationComponents = 4U;
constexpr std::size_t GTransformComponents = 3U;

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
            if (export_index >= source.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            libuasset::Status status = accessor.open();
            if (!status) {
                return set_error(error, status.error());
            }
            uasset_data_layer_instance_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            std::string state_text;
            std::string cvar_text;
            std::optional<libuasset::DecodedPropertyValue> value;
            bool found = false;
            status = accessor.decode_field("InitialRuntimeState", value, found);
            if (!status) {
                return set_error(error, status.error());
            }
            if (found) {
                result.has_initial_runtime_state = 1U;
                state_text =
                    libuasset::node_text(*value, value->nodes.empty() ? libuasset::ValueTextSpan{}
                                                                      : value->nodes[0U].name_text);
                const libuasset::DecodedValueNode* root = nullptr;
                status = libuasset::value_root(*value, root);
                if (!status) {
                    return set_error(error, status.error());
                }
                libuasset::NameRef name;
                if (libuasset::value_name_ref(*root, name)) {
                    result.initial_runtime_state_name.index = name.index;
                    result.initial_runtime_state_name.number = name.number;
                    state_text = resolve_name_text_or_empty(source, name);
                } else {
                    std::int64_t number = 0;
                    status = libuasset::value_int(*value, number);
                    if (!status && root->kind == libuasset::GValueKindUint8) {
                        number = root->byte_value;
                        result.has_state_numeric = 1U;
                        result.state_numeric = number;
                        state_text.clear();
                    }
                    if (!status) {
                        result.has_state_numeric = 1U;
                        result.state_numeric = number;
                        status = libuasset::Status{};
                    }
                    if (!status) {
                        result.has_state_numeric = 1U;
                        result.state_numeric = number;
                    }
                }
            }
            value.reset();
            found = false;
            status = accessor.decode_field("InitialRuntimeStateOverrideCVarName", value, found);
            if (!status) {
                return set_error(error, status.error());
            }
            if (found) {
                result.has_override_cvar_name = 1U;
                const libuasset::DecodedValueNode* root = nullptr;
                status = libuasset::value_root(*value, root);
                if (!status) {
                    return set_error(error, status.error());
                }
                libuasset::NameRef name;
                if (libuasset::value_name_ref(*root, name)) {
                    result.override_cvar_name.index = name.index;
                    result.override_cvar_name.number = name.number;
                    cvar_text = resolve_name_text_or_empty(source, name);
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
            if (export_index >= source.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            libuasset::Status status = accessor.open();
            if (!status) {
                return set_error(error, status.error());
            }
            uasset_world_data_layers_fields decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            const char* bool_fields[2] = {"bUseExternalPackageDataLayerInstances",
                                          "bAllowRuntimeDataLayerEditing"};
            for (const char* field : bool_fields) {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool found = false;
                status = accessor.decode_field(field, value, found);
                if (!status) {
                    return set_error(error, status.error());
                }
                if (!found) {
                    continue;
                }
                bool decoded_bool = false;
                status = libuasset::value_bool(*value, decoded_bool);
                if (!status) {
                    return set_error(error, status.error());
                }
                if (std::string(field) == "bUseExternalPackageDataLayerInstances") {
                    decoded.info.has_use_external_package = 1U;
                    decoded.info.use_external_package = decoded_bool ? 1U : 0U;
                } else {
                    decoded.info.has_allow_runtime_editing = 1U;
                    decoded.info.allow_runtime_editing = decoded_bool ? 1U : 0U;
                }
            }
            std::optional<libuasset::DecodedPropertyValue> value;
            bool found = false;
            status = accessor.decode_field("DataLayerInstances", value, found);
            if (!status) {
                return set_error(error, status.error());
            }
            if (found) {
                decoded.info.has_data_layer_instances = 1U;
                const libuasset::DecodedValueNode* root = nullptr;
                status = libuasset::value_root(*value, root);
                if (!status) {
                    return set_error(error, status.error());
                }
                if (root->kind != libuasset::GValueKindSet) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                        "DataLayerInstances must be a SetProperty", GSection);
                }
                status = libuasset::for_each_child(
                    *value, *root, [&](std::uint32_t, const libuasset::DecodedValueNode& child) {
                        if (child.role != libuasset::GValueRoleSetElement) {
                            return libuasset::Status{};
                        }
                        std::int32_t pkg = 0;
                        libuasset::Status ref = libuasset::value_object_ref(child, pkg);
                        if (!ref) {
                            return ref;
                        }
                        decoded.data_layer_refs.push_back(pkg);
                        return libuasset::Status{};
                    });
                if (!status) {
                    return set_error(error, status.error());
                }
                decoded.info.data_layer_instance_count =
                    static_cast<uint32_t>(decoded.data_layer_refs.size());
            }
            value.reset();
            found = false;
            status = accessor.decode_field("RootExternalDataLayerInstance", value, found);
            if (!status) {
                return set_error(error, status.error());
            }
            if (found) {
                const libuasset::DecodedValueNode* root = nullptr;
                status = libuasset::value_root(*value, root);
                std::int32_t pkg = 0;
                status = status ? libuasset::value_object_ref(*root, pkg) : status;
                if (!status) {
                    return set_error(error, status.error());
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
        GSection, "Unexpected data layers entry read failure");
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
            if (export_index >= source.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            libuasset::Status open_status = accessor.open();
            if (!open_status) {
                return set_error(error, open_status.error());
            }
            uasset_level_streaming_fields decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            uasset_status status = UASSET_OK;
            auto decode_name_field = [&](const char* field, std::uint8_t& has,
                                         uasset_name_ref& out_name) -> uasset_status {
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
                libuasset::NameRef name;
                if (node_status && libuasset::value_name_ref(*root, name)) {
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
            std::optional<libuasset::DecodedPropertyValue> value;
            bool found = false;
            libuasset::Status st = accessor.decode_field("WorldAsset", value, found);
            if (!st) {
                return set_error(error, st.error());
            }
            if (found) {
                decoded.info.has_world_asset = 1U;
                const libuasset::DecodedValueNode* root = nullptr;
                st = libuasset::value_root(*value, root);
                if (st) {
                    decoded.info.world_asset_package_name.index = root->soft_package_name.index;
                    decoded.info.world_asset_package_name.number = root->soft_package_name.number;
                    decoded.info.world_asset_asset_name.index = root->soft_asset_name.index;
                    decoded.info.world_asset_asset_name.number = root->soft_asset_name.number;
                    const std::size_t offset = root->sub_path.offset;
                    const std::size_t length = root->sub_path.length;
                    if (offset <= value->text_pool.size() &&
                        length <= value->text_pool.size() - offset) {
                        decoded.world_asset_subpath.assign(value->text_pool.data() + offset,
                                                           length);
                    }
                }
                if (!st) {
                    return set_error(error, st.error());
                }
            }
            value.reset();
            found = false;
            st = accessor.decode_field("StreamingPriority", value, found);
            if (!st) {
                return set_error(error, st.error());
            }
            if (found) {
                std::int64_t number = 0;
                st = libuasset::value_int(*value, number);
                if (!st) {
                    return set_error(error, st.error());
                }
                decoded.info.has_streaming_priority = 1U;
                decoded.info.streaming_priority = static_cast<std::int32_t>(number);
            }
            value.reset();
            found = false;
            st = accessor.decode_field("LODPackageNames", value, found);
            if (!st) {
                return set_error(error, st.error());
            }
            if (found) {
                decoded.info.has_lod_package_names = 1U;
                const libuasset::DecodedValueNode* root = nullptr;
                st = libuasset::value_root(*value, root);
                if (!st) {
                    return set_error(error, st.error());
                }
                st = libuasset::for_each_child(
                    *value, *root, [&](std::uint32_t, const libuasset::DecodedValueNode& child) {
                        libuasset::NameRef name;
                        if (!libuasset::value_name_ref(child, name)) {
                            return libuasset::Status{std::unexpected(libuasset::make_error(
                                libuasset::ErrorCategory::malformed_property,
                                "LOD package name is not an FName", GSection))};
                        }
                        decoded.lod_names.push_back(name);
                        return libuasset::Status{};
                    });
                if (!st) {
                    return set_error(error, st.error());
                }
                decoded.info.lod_package_count = static_cast<uint32_t>(decoded.lod_names.size());
            }
            value.reset();
            found = false;
            st = accessor.decode_field("LevelTransform", value, found);
            if (!st) {
                return set_error(error, st.error());
            }
            if (found) {
                decoded.info.has_level_transform = 1U;
                const libuasset::DecodedValueNode* root = nullptr;
                st = libuasset::value_root(*value, root);
                if (!st) {
                    return set_error(error, st.error());
                }
                bool decoded_ok = libuasset::decode_component_wire(
                    source, *value, "Rotation", decoded.info.level_rotation, GRotationComponents);
                decoded_ok =
                    decoded_ok && libuasset::decode_component_wire(source, *value, "Translation",
                                                                   decoded.info.level_translation,
                                                                   GTransformComponents);
                decoded_ok = decoded_ok && libuasset::decode_component_wire(
                                               source, *value, "Scale3D", decoded.info.level_scale,
                                               GTransformComponents);
                decoded.info.level_transform_decoded = decoded_ok ? 1U : 0U;
                if (root->value_offset <= value->value_bytes.size() &&
                    root->value_size <= value->value_bytes.size() - root->value_offset) {
                    decoded.transform_raw.assign(
                        value->value_bytes.begin() +
                            static_cast<std::ptrdiff_t>(root->value_offset),
                        value->value_bytes.begin() +
                            static_cast<std::ptrdiff_t>(root->value_offset + root->value_size));
                }
            }
            const char* bool_fields[4] = {"bClientOnlyVisible", "bShouldBeVisibleInEditor",
                                          "bShouldBeVisible", "bShouldBeLoaded"};
            for (const char* field : bool_fields) {
                value.reset();
                found = false;
                st = accessor.decode_field(field, value, found);
                if (!st) {
                    return set_error(error, st.error());
                }
                if (!found) {
                    continue;
                }
                bool decoded_bool = false;
                st = libuasset::value_bool(*value, decoded_bool);
                if (!st) {
                    return set_error(error, st.error());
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
        GSection, "Unexpected level streaming LOD name read failure");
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
            return libuasset::c_api_detail::make_uasset_string(fields->world_asset_subpath,
                                                               out_subpath, error);
        },
        GSection, "Unexpected level streaming subpath read failure");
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
        GSection, "Unexpected level streaming transform raw read failure");
}

void uasset_level_streaming_release(uasset_level_streaming_fields* fields) {
    delete fields;
}
