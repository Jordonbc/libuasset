#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_levels.h>

#include <cstdint>
#include <cstring>
#include <memory>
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

struct uasset_level_reflected_extras {
    std::vector<std::uint8_t> nav_data_chunks_raw;
    std::vector<std::uint8_t> static_navigable_geometry;
    std::string world_partition_runtime_cell_path;
};

#include "api/advanced/world/level_property_access.h"

namespace {

constexpr const char* GReflectedSection = "world-levels-reflected";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GIntVectorBytes = 12U;
constexpr std::uint32_t GVectorComponents = 3U;

using PropertyValueOwner = std::unique_ptr<uasset_property_value, void (*)(uasset_property_value*)>;

/** Wraps a decoded property value with the C release function. */
PropertyValueOwner own_value(uasset_property_value* value) noexcept {
    return PropertyValueOwner(value, &uasset_property_value_release);
}

/** Decodes one wire-backed FGuid property. */
uasset_status decode_guid_property(const uasset_package* package, PropertyAccessor& accessor,
                                   const char* field, bool& found, std::uint32_t out_words[4],
                                   uasset_error* error) {
    found = false;
    uasset_property_value* raw = nullptr;
    const uasset_status status = accessor.decode(field, &raw, found, error);
    if (status != UASSET_OK || !found) {
        return status;
    }
    const PropertyValueOwner owner = own_value(raw);
    uasset_value_wire_view wire;
    std::memset(&wire, 0, sizeof(wire));
    if (uasset_property_value_get_wire(raw, 0U, &wire, nullptr) != UASSET_OK ||
        wire.data == nullptr || wire.size != GGuidBytes) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "FGuid struct value is not sixteen wire bytes", GReflectedSection);
    }
    libuasset::BinaryReader reader(std::span<const std::uint8_t>(wire.data, GGuidBytes),
                                   package->package.byte_swapped);
    libuasset::Guid guid;
    if (!reader.read_guid(guid)) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE, "FGuid value is truncated",
                            GReflectedSection);
    }
    out_words[0] = guid.a;
    out_words[1] = guid.b;
    out_words[2] = guid.c;
    out_words[3] = guid.d;
    return UASSET_OK;
}

uasset_status decode_level_reflected_impl(const uasset_package* package, uint32_t export_index,
                                          uasset_level_reflected_info* out,
                                          uasset_level_reflected_extras* extras,
                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GReflectedSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GReflectedSection);
            }
            PropertyAccessor accessor(source, export_index);
            uasset_status status = accessor.open(package, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_level_reflected_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            auto decode_ref = [&](const char* field, std::uint8_t& has,
                                  std::int32_t& out_ref) -> uasset_status {
                uasset_property_value* raw = nullptr;
                bool local_found = false;
                const uasset_status local = accessor.decode(field, &raw, local_found, error);
                if (local != UASSET_OK || !local_found) {
                    return local;
                }
                const PropertyValueOwner value = own_value(raw);
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(raw, 0U, info);
                std::int32_t ref = 0;
                node_status = node_status ? node_object_ref(info, ref) : node_status;
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_ref = ref;
                return UASSET_OK;
            };
            auto decode_number = [&](const char* field, std::uint8_t& has,
                                     double& out_number) -> uasset_status {
                uasset_property_value* raw = nullptr;
                bool local_found = false;
                const uasset_status local = accessor.decode(field, &raw, local_found, error);
                if (local != UASSET_OK || !local_found) {
                    return local;
                }
                const PropertyValueOwner value = own_value(raw);
                uasset_value_node_info info;
                libuasset::Status node_status = node_info(raw, 0U, info);
                double number = 0.0;
                node_status = node_status ? node_number(raw, info, number) : node_status;
                if (!node_status) {
                    return set_error(error, node_status.error());
                }
                has = 1U;
                out_number = number;
                return UASSET_OK;
            };
            status = decode_ref("LevelScriptActor", result.has_level_script_actor,
                                result.level_script_actor_ref);
            status = status == UASSET_OK ? decode_ref("WorldSettings", result.has_world_settings,
                                                      result.world_settings_ref)
                                         : status;
            status = status == UASSET_OK
                         ? decode_ref("WorldDataLayers", result.has_world_data_layers,
                                      result.world_data_layers_ref)
                         : status;
            if (status != UASSET_OK) {
                return status;
            }
            bool found = false;
            status = decode_guid_property(package, accessor, "LevelBuildDataId", found,
                                          result.level_build_data_id_words, error);
            if (status != UASSET_OK) {
                return status;
            }
            result.has_level_build_data_id = found ? 1U : 0U;
            {
                uasset_property_value* raw = nullptr;
                bool vector_found = false;
                status = accessor.decode("LightBuildLevelOffset", &raw, vector_found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (vector_found) {
                    const PropertyValueOwner value = own_value(raw);
                    uasset_value_wire_view wire;
                    std::memset(&wire, 0, sizeof(wire));
                    if (uasset_property_value_get_wire(raw, 0U, &wire, nullptr) != UASSET_OK ||
                        wire.data == nullptr || wire.size != GIntVectorBytes) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "FIntVector struct value is not twelve wire bytes",
                                            GReflectedSection);
                    }
                    libuasset::BinaryReader reader(
                        std::span<const std::uint8_t>(wire.data, GIntVectorBytes),
                        source.byte_swapped);
                    for (std::uint32_t index = 0U; index < GVectorComponents; ++index) {
                        if (!reader.read_i32(result.light_build_level_offset[index])) {
                            return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                                "FIntVector value is truncated", GReflectedSection);
                        }
                    }
                    result.has_light_build_level_offset = 1U;
                }
            }
            status = decode_number("LightmapTotalSize", result.has_lightmap_total_size,
                                   result.lightmap_total_size);
            status = status == UASSET_OK
                         ? decode_number("ShadowmapTotalSize", result.has_shadowmap_total_size,
                                         result.shadowmap_total_size)
                         : status;
            status = status == UASSET_OK ? decode_ref("MapBuildData", result.has_map_build_data,
                                                      result.map_build_data_ref)
                                         : status;
            if (status != UASSET_OK) {
                return status;
            }
            {
                uasset_property_value* raw = nullptr;
                bool cell_found = false;
                status = accessor.decode("WorldPartitionRuntimeCell", &raw, cell_found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (cell_found) {
                    const PropertyValueOwner value = own_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    if (info.kind != UASSET_VALUE_SOFT_OBJECT_REF &&
                        info.kind != UASSET_VALUE_SOFT_CLASS_REF) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "WorldPartitionRuntimeCell is not a soft object path",
                                            GReflectedSection);
                    }
                    if (extras != nullptr) {
                        libuasset::c_api_detail::OwnedUassetString path;
                        if (uasset_property_value_get_reference_path(raw, 0U, path.out(),
                                                                     nullptr) == UASSET_OK &&
                            path.value().data != nullptr) {
                            extras->world_partition_runtime_cell_path.assign(path.value().data,
                                                                             path.value().length);
                        }
                    }
                    result.has_world_partition_runtime_cell = 1U;
                    result.world_partition_runtime_cell_decoded = 1U;
                    result.world_partition_runtime_cell_table_index = info.table_index;
                    result.world_partition_runtime_cell_has_soft_path_names =
                        info.has_soft_path_names;
                    if (info.has_soft_path_names != 0U) {
                        result.world_partition_runtime_cell_package_name.index =
                            info.soft_package_name.index;
                        result.world_partition_runtime_cell_package_name.number =
                            info.soft_package_name.number;
                        result.world_partition_runtime_cell_asset_name.index =
                            info.soft_asset_name.index;
                        result.world_partition_runtime_cell_asset_name.number =
                            info.soft_asset_name.number;
                    }
                }
            }
            {
                uasset_property_value* raw = nullptr;
                bool geometry_found = false;
                status = accessor.decode("StaticNavigableGeometry", &raw, geometry_found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (geometry_found) {
                    const PropertyValueOwner value = own_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    result.has_static_navigable_geometry = 1U;
                    std::vector<std::uint8_t> bytes;
                    bool decoded = info.kind == UASSET_VALUE_ARRAY || info.kind == UASSET_VALUE_SET;
                    if (decoded) {
                        node_status = for_each_child(
                            raw, info,
                            [&](std::uint32_t child_index, const uasset_value_node_info& child) {
                                if (child.role != UASSET_VALUE_ROLE_ELEMENT) {
                                    return libuasset::Status{};
                                }
                                if (child.kind == UASSET_VALUE_UINT8) {
                                    bytes.push_back(child.byte_value);
                                    return libuasset::Status{};
                                }
                                uasset_value_wire_view child_wire;
                                std::memset(&child_wire, 0, sizeof(child_wire));
                                if (uasset_property_value_get_wire(raw, child_index, &child_wire,
                                                                   nullptr) == UASSET_OK &&
                                    child_wire.data != nullptr && child_wire.size == 1U) {
                                    bytes.push_back(child_wire.data[0]);
                                    return libuasset::Status{};
                                }
                                decoded = false;
                                return libuasset::Status{};
                            });
                        if (!node_status) {
                            return set_error(error, node_status.error());
                        }
                    }
                    if (!decoded) {
                        bytes.clear();
                        uasset_value_wire_view wire;
                        std::memset(&wire, 0, sizeof(wire));
                        if (uasset_property_value_get_wire(raw, 0U, &wire, nullptr) != UASSET_OK ||
                            (wire.data == nullptr && wire.size != 0U)) {
                            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                                "StaticNavigableGeometry value is unavailable",
                                                GReflectedSection);
                        }
                        if (wire.data != nullptr) {
                            bytes.assign(wire.data, wire.data + wire.size);
                        }
                    }
                    result.static_navigable_geometry_size = bytes.size();
                    result.static_navigable_geometry_decoded = decoded ? 1U : 0U;
                    if (extras != nullptr) {
                        extras->static_navigable_geometry = std::move(bytes);
                    }
                }
            }
            {
                uasset_property_value* raw = nullptr;
                bool nav_found = false;
                status = accessor.decode("NavDataChunks", &raw, nav_found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (nav_found) {
                    const PropertyValueOwner value = own_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    result.has_nav_data_chunks = 1U;
                    result.nav_data_chunks_kind = info.kind;
                    const std::uint64_t declared =
                        info.element_count != 0U ? info.element_count : info.child_count;
                    result.nav_data_chunks_count = static_cast<std::uint32_t>(declared);
                    uasset_value_wire_view wire;
                    std::memset(&wire, 0, sizeof(wire));
                    if (uasset_property_value_get_wire(raw, 0U, &wire, nullptr) == UASSET_OK &&
                        wire.data != nullptr) {
                        result.nav_data_chunks_value_size = wire.size;
                        if (extras != nullptr) {
                            extras->nav_data_chunks_raw.assign(wire.data, wire.data + wire.size);
                        }
                    } else {
                        result.nav_data_chunks_value_size = info.value_size;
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
    return guard_tagged_operation(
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
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_extras == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GReflectedSection);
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
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (extras == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and outputs are required", GReflectedSection);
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
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (extras == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and outputs are required", GReflectedSection);
            }
            *out_data = extras->static_navigable_geometry.empty()
                            ? nullptr
                            : extras->static_navigable_geometry.data();
            *out_size = extras->static_navigable_geometry.size();
            return UASSET_OK;
        },
        GReflectedSection, "Unexpected geometry payload read failure");
}

uasset_status uasset_level_reflected_extras_get_world_partition_runtime_cell_path(
    const uasset_level_reflected_extras* extras, uasset_string* out_path, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (extras == nullptr || out_path == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GReflectedSection);
            }
            return make_uasset_string(extras->world_partition_runtime_cell_path, out_path, error);
        },
        GReflectedSection, "Unexpected runtime cell path read failure");
}

void uasset_level_reflected_extras_release(uasset_level_reflected_extras* extras) {
    delete extras;
}
