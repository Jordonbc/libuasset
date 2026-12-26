#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"

#include "api/advanced/world/level_property_access.h"

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GGridSection = "wp-spatial-grid";
constexpr std::uint32_t GCvarOverridesGate = 104U;
constexpr const char* GGridNameField = "GridName";
constexpr const char* GCellSizeField = "CellSize";
constexpr const char* GLoadingRangeField = "LoadingRange";
constexpr const char* GBlockOnSlowStreamingField = "bBlockOnSlowStreaming";

using GridValueOwner = std::unique_ptr<uasset_property_value, void (*)(uasset_property_value*)>;

/** Wraps a decoded value with the C release function. */
GridValueOwner own_grid_value(uasset_property_value* value) noexcept {
    return GridValueOwner(value, &uasset_property_value_release);
}

} // namespace

uasset_status uasset_package_decode_world_partition_spatial_hash_grid(
    const uasset_package* package, uint32_t export_index, uint8_t has_fortnite_main_version,
    int32_t fortnite_main_version, uasset_wp_spatial_hash_grid_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GGridSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GGridSection);
            }
            PropertyAccessor accessor(source, export_index);
            uasset_status status = accessor.open(package, error);
            if (status != UASSET_OK) {
                return status;
            }
            uasset_wp_spatial_hash_grid_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.cvar_overrides_gate_active =
                (has_fortnite_main_version != 0U &&
                 fortnite_main_version >= static_cast<int32_t>(GCvarOverridesGate))
                    ? 1U
                    : 0U;
            {
                uasset_property_value* raw = nullptr;
                bool found = false;
                status = accessor.decode(GGridNameField, &raw, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (found) {
                    const GridValueOwner owner = own_grid_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    libuasset::NameRef name;
                    if (!node_status || !node_name_ref(info, name)) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "GridName is not an FName value", GGridSection);
                    }
                    result.has_grid_name = 1U;
                    result.grid_name.index = name.index;
                    result.grid_name.number = name.number;
                    result.grid_name_is_name = 1U;
                }
            }
            {
                uasset_property_value* raw = nullptr;
                bool found = false;
                status = accessor.decode(GCellSizeField, &raw, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (found) {
                    const GridValueOwner owner = own_grid_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    if (info.kind != UASSET_VALUE_INT32 ||
                        info.numeric.kind != UASSET_NUMERIC_INT32) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "CellSize is not an IntProperty value", GGridSection);
                    }
                    result.has_cell_size = 1U;
                    result.cell_size = info.numeric.value.i32;
                }
            }
            {
                uasset_property_value* raw = nullptr;
                bool found = false;
                status = accessor.decode(GLoadingRangeField, &raw, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (found) {
                    const GridValueOwner owner = own_grid_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    double value = 0.0;
                    node_status = node_status ? node_number(raw, info, value) : node_status;
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    result.has_loading_range = 1U;
                    result.loading_range = value;
                }
            }
            {
                uasset_property_value* raw = nullptr;
                bool found = false;
                status = accessor.decode(GBlockOnSlowStreamingField, &raw, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (found) {
                    const GridValueOwner owner = own_grid_value(raw);
                    uasset_value_node_info info;
                    libuasset::Status node_status = node_info(raw, 0U, info);
                    bool value = false;
                    node_status = node_status ? node_bool(raw, info, value) : node_status;
                    if (!node_status) {
                        return set_error(error, node_status.error());
                    }
                    result.has_block_on_slow_streaming = 1U;
                    result.block_on_slow_streaming = value ? 1U : 0U;
                }
            }
            uasset_object_property_frame frame{};
            uasset_tagged_property_list* list = nullptr;
            status = uasset_package_read_export_properties(const_cast<uasset_package*>(package),
                                                           export_index, &frame, &list, error);
            if (status != UASSET_OK) {
                return status;
            }
            const std::unique_ptr<uasset_tagged_property_list,
                                  decltype(&uasset_tagged_property_list_release)>
                list_owner(list, &uasset_tagged_property_list_release);
            const std::uint32_t count = uasset_tagged_property_list_count(list);
            for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
                uasset_tagged_property_info property{};
                status = uasset_tagged_property_list_get(list, ordinal, &property, error);
                if (status != UASSET_OK) {
                    return status;
                }
                const ValueResult<std::string> name = libuasset::resolve_name_ref(
                    source, {property.name.index, property.name.number});
                if (!name) {
                    return set_error(error, name.error());
                }
                const bool known = *name == GGridNameField || *name == GCellSizeField ||
                                   *name == GLoadingRangeField ||
                                   *name == GBlockOnSlowStreamingField;
                if (!known) {
                    ++result.unknown_property_count;
                    result.unknown_value_size += property.value_size;
                }
            }
            *out = result;
            return UASSET_OK;
        },
        GGridSection, "Unexpected spatial hash grid decode failure");
}
