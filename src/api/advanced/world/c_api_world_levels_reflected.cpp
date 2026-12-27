#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_levels.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/level_property_access.h"

struct uasset_level_reflected_extras {
    std::vector<std::uint8_t> nav_data_chunks_raw;
    std::vector<std::uint8_t> static_navigable_geometry;
    std::string world_partition_runtime_cell_path;
};

namespace {

constexpr const char* GReflectedSection = "world-levels-reflected";
constexpr std::size_t GIntVectorBytes = 12U;
constexpr std::uint32_t GVectorComponents = 3U;

uasset_status decode_level_reflected_impl(const uasset_package* package, uint32_t export_index,
                                          uasset_level_reflected_info* out,
                                          uasset_level_reflected_extras* extras,
                                          uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const auto set_err = [error](const libuasset::Error& source) {
                return libuasset::c_api_detail::set_error(error, source);
            };
            if (package == nullptr || out == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Package and output are required",
                                                             GReflectedSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Export index is out of range",
                                                             GReflectedSection);
            }
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            libuasset::Status open_status = accessor.open();
            if (!open_status) {
                return set_err(open_status.error());
            }
            uasset_level_reflected_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            auto decode_ref = [&](const char* field, std::uint8_t& has,
                                  std::int32_t& out_ref) -> uasset_status {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool found = false;
                const libuasset::Status local = accessor.decode_field(field, value, found);
                if (!local) {
                    return set_err(local.error());
                }
                if (!found) {
                    return UASSET_OK;
                }
                const libuasset::DecodedValueNode* root = nullptr;
                libuasset::Status node_status = libuasset::value_root(*value, root);
                std::int32_t ref = 0;
                node_status = node_status ? libuasset::value_object_ref(*root, ref) : node_status;
                if (!node_status) {
                    return set_err(node_status.error());
                }
                has = 1U;
                out_ref = ref;
                return UASSET_OK;
            };
            auto decode_number = [&](const char* field, std::uint8_t& has,
                                     double& out_number) -> uasset_status {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool found = false;
                const libuasset::Status local = accessor.decode_field(field, value, found);
                if (!local) {
                    return set_err(local.error());
                }
                if (!found) {
                    return UASSET_OK;
                }
                double number = 0.0;
                const libuasset::Status node_status = libuasset::value_number(*value, number);
                if (!node_status) {
                    return set_err(node_status.error());
                }
                has = 1U;
                out_number = number;
                return UASSET_OK;
            };
            uasset_status status = UASSET_OK;
            uasset_status stepped = decode_ref("LevelScriptActor", result.has_level_script_actor,
                                               result.level_script_actor_ref);
            status = stepped;
            stepped = status == UASSET_OK ? decode_ref("WorldSettings", result.has_world_settings,
                                                       result.world_settings_ref)
                                          : UASSET_OK;
            status = status != UASSET_OK ? status : stepped;
            stepped = status == UASSET_OK
                          ? decode_ref("WorldDataLayers", result.has_world_data_layers,
                                       result.world_data_layers_ref)
                          : UASSET_OK;
            status = status != UASSET_OK ? status : stepped;
            if (status != UASSET_OK) {
                return status;
            }
            bool found = false;
            {
                std::optional<libuasset::DecodedPropertyValue> value;
                const libuasset::Status local =
                    accessor.decode_field("LevelBuildDataId", value, found);
                if (!local) {
                    return set_err(local.error());
                }
                if (found) {
                    const libuasset::DecodedValueNode* root = nullptr;
                    const libuasset::Status node_status = libuasset::value_root(*value, root);
                    if (!node_status) {
                        return set_err(node_status.error());
                    }
                    if (root->value_offset > value->value_bytes.size() ||
                        root->value_size > value->value_bytes.size() - root->value_offset) {
                        status = libuasset::c_api_detail::tagged_error(
                            error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "FGuid struct value is not sixteen wire bytes", GReflectedSection);
                    } else {
                        std::uint32_t words[4] = {};
                        const libuasset::Status guid_status = libuasset::decode_guid_wire(
                            source,
                            std::span<const std::uint8_t>(
                                value->value_bytes.data() + root->value_offset, root->value_size),
                            words);
                        if (!guid_status) {
                            status = guid_status.error().category ==
                                             libuasset::ErrorCategory::malformed_property
                                         ? libuasset::c_api_detail::tagged_error(
                                               error, UASSET_ERROR_MALFORMED_PROPERTY,
                                               "FGuid struct value is not sixteen wire bytes",
                                               GReflectedSection)
                                         : libuasset::c_api_detail::tagged_error(
                                               error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                               "FGuid value is truncated", GReflectedSection);
                        } else {
                            std::memcpy(result.level_build_data_id_words, words, sizeof(words));
                            result.has_level_build_data_id = 1U;
                        }
                    }
                }
                if (status != UASSET_OK) {
                    return status;
                }
            }
            {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool vector_found = false;
                const libuasset::Status local =
                    accessor.decode_field("LightBuildLevelOffset", value, vector_found);
                if (!local) {
                    return set_err(local.error());
                }
                if (vector_found) {
                    const libuasset::DecodedValueNode* root = nullptr;
                    const libuasset::Status node_status = libuasset::value_root(*value, root);
                    if (!node_status) {
                        return set_err(node_status.error());
                    }
                    if (root->value_offset > value->value_bytes.size() ||
                        root->value_size > value->value_bytes.size() - root->value_offset ||
                        root->value_size != GIntVectorBytes) {
                        return libuasset::c_api_detail::tagged_error(
                            error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "FIntVector struct value is not twelve wire bytes", GReflectedSection);
                    }
                    libuasset::BinaryReader reader(
                        std::span<const std::uint8_t>(
                            value->value_bytes.data() + root->value_offset, GIntVectorBytes),
                        source.byte_swapped);
                    for (std::uint32_t index = 0U; index < GVectorComponents; ++index) {
                        if (!reader.read_i32(result.light_build_level_offset[index])) {
                            return libuasset::c_api_detail::tagged_error(
                                error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                "FIntVector value is truncated", GReflectedSection);
                        }
                    }
                    result.has_light_build_level_offset = 1U;
                }
            }
            status = decode_number("LightmapTotalSize", result.has_lightmap_total_size,
                                   result.lightmap_total_size);
            stepped = status == UASSET_OK
                          ? decode_number("ShadowmapTotalSize", result.has_shadowmap_total_size,
                                          result.shadowmap_total_size)
                          : UASSET_OK;
            status = status != UASSET_OK ? status : stepped;
            stepped = status == UASSET_OK ? decode_ref("MapBuildData", result.has_map_build_data,
                                                       result.map_build_data_ref)
                                          : UASSET_OK;
            status = status != UASSET_OK ? status : stepped;
            if (status != UASSET_OK) {
                return status;
            }
            {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool cell_found = false;
                const libuasset::Status local =
                    accessor.decode_field("WorldPartitionRuntimeCell", value, cell_found);
                if (!local) {
                    return set_err(local.error());
                }
                if (cell_found) {
                    const libuasset::DecodedValueNode* root = nullptr;
                    libuasset::Status node_status = libuasset::value_root(*value, root);
                    if (!node_status) {
                        return set_err(node_status.error());
                    }
                    if (root->kind != libuasset::GValueKindSoftObjectRef &&
                        root->kind != libuasset::GValueKindSoftClassRef) {
                        return libuasset::c_api_detail::tagged_error(
                            error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "WorldPartitionRuntimeCell is not a soft object path",
                            GReflectedSection);
                    }
                    if (extras != nullptr &&
                        root->reference_path.offset <= value->text_pool.size() &&
                        root->reference_path.length <=
                            value->text_pool.size() - root->reference_path.offset) {
                        extras->world_partition_runtime_cell_path.assign(
                            value->text_pool.data() + root->reference_path.offset,
                            root->reference_path.length);
                    }
                    result.has_world_partition_runtime_cell = 1U;
                    result.world_partition_runtime_cell_decoded = 1U;
                    result.world_partition_runtime_cell_table_index = root->table_index;
                    result.world_partition_runtime_cell_has_soft_path_names =
                        root->has_soft_path_names ? 1U : 0U;
                    if (root->has_soft_path_names) {
                        result.world_partition_runtime_cell_package_name.index =
                            root->soft_package_name.index;
                        result.world_partition_runtime_cell_package_name.number =
                            root->soft_package_name.number;
                        result.world_partition_runtime_cell_asset_name.index =
                            root->soft_asset_name.index;
                        result.world_partition_runtime_cell_asset_name.number =
                            root->soft_asset_name.number;
                    }
                }
            }
            {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool geometry_found = false;
                const libuasset::Status local =
                    accessor.decode_field("StaticNavigableGeometry", value, geometry_found);
                if (!local) {
                    return set_err(local.error());
                }
                if (geometry_found) {
                    const libuasset::DecodedValueNode* root = nullptr;
                    libuasset::Status node_status = libuasset::value_root(*value, root);
                    if (!node_status) {
                        return set_err(node_status.error());
                    }
                    result.has_static_navigable_geometry = 1U;
                    std::vector<std::uint8_t> bytes;
                    bool decoded = root->kind == libuasset::GValueKindArray ||
                                   root->kind == libuasset::GValueKindSet;
                    if (decoded) {
                        node_status = libuasset::for_each_child(
                            *value, *root,
                            [&](std::uint32_t child_index,
                                const libuasset::DecodedValueNode& child) {
                                if (child.role != libuasset::GValueRoleElement) {
                                    return libuasset::Status{};
                                }
                                if (child.kind == libuasset::GValueKindUint8) {
                                    bytes.push_back(child.byte_value);
                                    return libuasset::Status{};
                                }
                                if (child.value_size == 1U &&
                                    child.value_offset <= value->value_bytes.size() &&
                                    child.value_size <=
                                        value->value_bytes.size() - child.value_offset) {
                                    bytes.push_back(value->value_bytes[child.value_offset]);
                                    return libuasset::Status{};
                                }
                                (void)child_index;
                                decoded = false;
                                return libuasset::Status{};
                            });
                        if (!node_status) {
                            return set_err(node_status.error());
                        }
                    }
                    if (!decoded) {
                        bytes.clear();
                        if (root->value_offset > value->value_bytes.size() ||
                            root->value_size > value->value_bytes.size() - root->value_offset) {
                            return libuasset::c_api_detail::tagged_error(
                                error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "StaticNavigableGeometry value is unavailable", GReflectedSection);
                        }
                        bytes.assign(
                            value->value_bytes.begin() +
                                static_cast<std::ptrdiff_t>(root->value_offset),
                            value->value_bytes.begin() +
                                static_cast<std::ptrdiff_t>(root->value_offset + root->value_size));
                    }
                    result.static_navigable_geometry_size = bytes.size();
                    result.static_navigable_geometry_decoded = decoded ? 1U : 0U;
                    if (extras != nullptr) {
                        extras->static_navigable_geometry = std::move(bytes);
                    }
                }
            }
            {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool nav_found = false;
                const libuasset::Status local =
                    accessor.decode_field("NavDataChunks", value, nav_found);
                if (!local) {
                    return set_err(local.error());
                }
                if (nav_found) {
                    const libuasset::DecodedValueNode* root = nullptr;
                    const libuasset::Status node_status = libuasset::value_root(*value, root);
                    if (!node_status) {
                        return set_err(node_status.error());
                    }
                    result.has_nav_data_chunks = 1U;
                    result.nav_data_chunks_kind = root->kind;
                    const std::uint64_t declared =
                        root->element_count != 0U ? root->element_count : root->child_count;
                    result.nav_data_chunks_count = static_cast<std::uint32_t>(declared);
                    if (root->value_offset <= value->value_bytes.size() &&
                        root->value_size <= value->value_bytes.size() - root->value_offset) {
                        result.nav_data_chunks_value_size = root->value_size;
                        if (extras != nullptr) {
                            extras->nav_data_chunks_raw.assign(
                                value->value_bytes.begin() +
                                    static_cast<std::ptrdiff_t>(root->value_offset),
                                value->value_bytes.begin() +
                                    static_cast<std::ptrdiff_t>(root->value_offset +
                                                                root->value_size));
                        }
                    } else {
                        result.nav_data_chunks_value_size = root->value_size;
                    }
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GReflectedSection, "Unexpected reflected level fields decode failure");
}

} // namespace

uasset_status uasset_package_decode_level_reflected(const uasset_package* package,
                                                    uint32_t export_index,
                                                    uasset_level_reflected_info* out,
                                                    uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_level_reflected_impl(package, export_index, out, nullptr, error);
        },
        GReflectedSection, "Unexpected reflected level fields decode failure");
}

uasset_status
uasset_package_decode_level_reflected_extras(const uasset_package* package, uint32_t export_index,
                                             uasset_level_reflected_extras** out_extras,
                                             uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_extras == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Package and output are required",
                                                             GReflectedSection);
            }
            uasset_level_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            std::unique_ptr<uasset_level_reflected_extras> extras(
                new uasset_level_reflected_extras());
            const uasset_status status =
                decode_level_reflected_impl(package, export_index, &info, extras.get(), error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_extras = extras.release();
            return UASSET_OK;
        },
        GReflectedSection, "Unexpected level reflected extras decode failure");
}

uasset_status
uasset_level_reflected_extras_get_nav_data_chunks_raw(const uasset_level_reflected_extras* extras,
                                                      const uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (extras == nullptr || out_data == nullptr || out_size == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Handle and outputs are required",
                                                             GReflectedSection);
            }
            *out_data =
                extras->nav_data_chunks_raw.empty() ? nullptr : extras->nav_data_chunks_raw.data();
            *out_size = extras->nav_data_chunks_raw.size();
            return UASSET_OK;
        },
        GReflectedSection, "Unexpected NavDataChunks raw read failure");
}

uasset_status uasset_level_reflected_extras_get_static_navigable_geometry(
    const uasset_level_reflected_extras* extras, const uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (extras == nullptr || out_data == nullptr || out_size == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Handle and outputs are required",
                                                             GReflectedSection);
            }
            *out_data = extras->static_navigable_geometry.empty()
                            ? nullptr
                            : extras->static_navigable_geometry.data();
            *out_size = extras->static_navigable_geometry.size();
            return UASSET_OK;
        },
        GReflectedSection, "Unexpected StaticNavigableGeometry raw read failure");
}

uasset_status uasset_level_reflected_extras_get_world_partition_runtime_cell_path(
    const uasset_level_reflected_extras* extras, uasset_string* out_path, uasset_error* error) {
    return libuasset::c_api_detail::guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (extras == nullptr || out_path == nullptr) {
                return libuasset::c_api_detail::tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                                             "Handle and output are required",
                                                             GReflectedSection);
            }
            return libuasset::c_api_detail::make_uasset_string(
                extras->world_partition_runtime_cell_path, out_path, error);
        },
        GReflectedSection, "Unexpected runtime cell path read failure");
}

void uasset_level_reflected_extras_release(uasset_level_reflected_extras* extras) {
    delete extras;
}
