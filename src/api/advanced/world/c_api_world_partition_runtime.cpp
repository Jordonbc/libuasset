// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

#include <array>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "world/level_property_access.h"
#include "world/world_native_decode.h"
#include "world/world_partition_runtime_mapping.h"

struct uasset_wp_data_layer_names {
    std::uint8_t flag = 0U;
    std::vector<libuasset::NameRef> names;
};

struct uasset_wp_runtime_cell {
    uasset_wp_runtime_cell_info info{};
    std::uint8_t data_layers_flag = 0U;
    std::vector<libuasset::NameRef> data_layer_names;
    std::vector<std::uint8_t> debug_color_raw;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::copy_public_fstring;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GWpRuntimeSection = "wp-runtime";
constexpr std::size_t GMaxRawPropertyBytes = 1U << 20;
constexpr std::int32_t GSourceCellGuidGate = 83;

using DataLayerNamesOwner =
    std::unique_ptr<uasset_wp_data_layer_names, decltype(&uasset_wp_data_layer_names_release)>;

/** Extracts and decodes one FGuid property value into four public words. */
uasset_status decode_runtime_guid(const uasset_package* package,
                                  libuasset::LevelPropertyAccessor& accessor, const char* field,
                                  std::uint8_t& has, std::uint32_t out_words[4],
                                  uasset_error* error) {
    std::optional<libuasset::DecodedPropertyValue> value;
    bool found = false;
    const libuasset::Status status = accessor.decode_field(field, value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    const libuasset::DecodedValueNode* root = nullptr;
    const libuasset::Status root_status = libuasset::value_root(*value, root);
    if (!root_status) {
        return set_error(error, root_status.error());
    }
    if (root->value_offset > value->value_bytes.size() ||
        root->value_size > value->value_bytes.size() - root->value_offset) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "FGuid property value is not sixteen wire bytes", GWpRuntimeSection);
    }
    std::uint32_t words[4] = {};
    const libuasset::Status guid_status = libuasset::decode_guid_wire(
        package->package,
        std::span<const std::uint8_t>(value->value_bytes.data() + root->value_offset,
                                      root->value_size),
        words);
    if (!guid_status) {
        if (guid_status.error().category == libuasset::ErrorCategory::malformed_property) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "FGuid property value is not sixteen wire bytes",
                                GWpRuntimeSection);
        }
        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE, "FGuid value is truncated",
                            GWpRuntimeSection);
    }
    for (std::size_t index = 0U; index < 4U; ++index) {
        out_words[index] = words[index];
    }
    has = 1U;
    return UASSET_OK;
}

uasset_status decode_runtime_bool(libuasset::LevelPropertyAccessor& accessor, const char* field,
                                  std::uint8_t& has, std::uint8_t& value, uasset_error* error) {
    std::optional<libuasset::DecodedPropertyValue> decoded_value;
    bool found = false;
    const libuasset::Status status = accessor.decode_field(field, decoded_value, found);
    if (!status) {
        return set_error(error, status.error());
    }
    if (!found) {
        return UASSET_OK;
    }
    bool decoded = false;
    const libuasset::Status node_status = libuasset::value_bool(*decoded_value, decoded);
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    has = 1U;
    value = decoded ? 1U : 0U;
    return UASSET_OK;
}

/** Reads the exact stored value bytes of one named top-level property. */
uasset_status read_raw_property(const uasset_package* package, uint32_t export_index,
                                const char* field, bool& found, std::span<const std::uint8_t>& out,
                                uasset_error* error) {
    found = false;
    out = {};
    libuasset::RawPropertyLookup lookup;
    const libuasset::Status status = libuasset::find_raw_property(package->package, export_index,
                                                                  field, GWpRuntimeSection, lookup);
    if (!status) {
        return set_error(error, status.error());
    }
    found = lookup.found;
    out = lookup.value_bytes;
    return UASSET_OK;
}

} // namespace

uasset_status uasset_wp_runtime_cell_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                 uasset_wp_cell_data_info* out,
                                                 uasset_string* out_debug_name,
                                                 size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_debug_name == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GWpRuntimeSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            const ValueResult<libuasset::RuntimeCellDataPrefixDecoded> decoded =
                libuasset::decode_runtime_cell_data_prefix(swapped != 0U, bytes);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_wp_cell_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.debug_name_length = decoded->debug_name_length;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            const uasset_status string_status =
                make_uasset_string(decoded->debug_name, out_debug_name, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out = result;
            *out_consumed = decoded->consumed;
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected runtime cell data decode failure");
}

uasset_status uasset_wp_data_layer_names_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                                uasset_wp_data_layer_names** out_names,
                                                size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_names == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GWpRuntimeSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            constexpr libuasset::DataLayersWireMessages kMessages{
                "DataLayerInstanceNames bool is truncated or invalid",
                "DataLayerInstanceNames array is invalid or truncated",
                "DataLayerInstanceNames entry is truncated"};
            const ValueResult<libuasset::DataLayersWire> decoded =
                libuasset::decode_data_layers_wire(swapped != 0U, bytes, libuasset::ParseLimits{},
                                                   false, nullptr, "data_layer_names",
                                                   GWpRuntimeSection, kMessages);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            DataLayerNamesOwner handle(new uasset_wp_data_layer_names(),
                                       &uasset_wp_data_layer_names_release);
            handle->flag = decoded->flag ? 1U : 0U;
            handle->names = decoded->names;
            *out_names = handle.release();
            *out_consumed = bytes.size();
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected DataLayerInstanceNames decode failure");
}

uasset_status uasset_wp_data_layer_names_flag(const uasset_wp_data_layer_names* names,
                                              uint8_t* out_flag, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (names == nullptr || out_flag == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWpRuntimeSection);
            }
            *out_flag = names->flag;
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected DataLayerInstanceNames flag read failure");
}

uint32_t uasset_wp_data_layer_names_count(const uasset_wp_data_layer_names* names) {
    return names == nullptr ? 0U : static_cast<uint32_t>(names->names.size());
}

uasset_status uasset_wp_data_layer_names_get(const uasset_wp_data_layer_names* names,
                                             uint32_t index, uasset_name_ref* out_name,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (names == nullptr || out_name == nullptr || index >= names->names.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWpRuntimeSection);
            }
            out_name->index = names->names[index].index;
            out_name->number = names->names[index].number;
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected DataLayerInstanceNames entry read failure");
}

void uasset_wp_data_layer_names_release(uasset_wp_data_layer_names* names) {
    delete names;
}

uasset_status uasset_package_decode_wp_runtime_cell_object_mapping(
    const uasset_package* package, const uint8_t* data, size_t size,
    uasset_wp_cell_mapping_info* out_info, size_t* out_consumed, const uint8_t** out_opaque_data,
    size_t* out_opaque_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || (data == nullptr && size != 0U) || out_info == nullptr ||
                out_consumed == nullptr || out_opaque_data == nullptr ||
                out_opaque_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, input and outputs are required", GWpRuntimeSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            const ValueResult<libuasset::RuntimeCellMappingTaggedView> decoded =
                libuasset::decode_wp_runtime_cell_mapping_view(package->package, bytes,
                                                               GWpRuntimeSection);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            uasset_wp_cell_mapping_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.package =
                uasset_name_ref{decoded->package_name.index, decoded->package_name.number};
            result.path = uasset_name_ref{decoded->path.index, decoded->path.number};
            result.base_class_package_name = uasset_name_ref{
                decoded->base_class_package_name.index, decoded->base_class_package_name.number};
            result.base_class_name =
                uasset_name_ref{decoded->base_class_name.index, decoded->base_class_name.number};
            result.native_class_package_name =
                uasset_name_ref{decoded->native_class_package_name.index,
                                decoded->native_class_package_name.number};
            result.native_class_name = uasset_name_ref{decoded->native_class_name.index,
                                                       decoded->native_class_name.number};
            for (std::size_t index = 0U; index < 4U; ++index) {
                result.container_id_words[index] = decoded->container_id_words[index];
                result.container_rotation[index] = decoded->container_rotation[index];
                result.editor_parent_rotation[index] = decoded->editor_parent_rotation[index];
            }
            for (std::size_t index = 0U; index < 3U; ++index) {
                result.container_translation[index] = decoded->container_translation[index];
                result.container_scale[index] = decoded->container_scale[index];
                result.editor_parent_translation[index] = decoded->editor_parent_translation[index];
                result.editor_parent_scale[index] = decoded->editor_parent_scale[index];
            }
            result.base_class_is_top_level = 1U;
            result.native_class_is_top_level = 1U;
            result.has_container_transform = 1U;
            result.has_editor_only_parent_transform = 1U;
            result.container_package = uasset_name_ref{decoded->container_package.index,
                                                       decoded->container_package.number};
            result.world_package =
                uasset_name_ref{decoded->world_package.index, decoded->world_package.number};
            for (std::size_t index = 0U; index < 4U; ++index) {
                result.actor_instance_guid_words[index] = decoded->actor_instance_guid_words[index];
            }
            result.loaded_path =
                uasset_name_ref{decoded->loaded_path.index, decoded->loaded_path.number};
            result.has_is_editor_only = 1U;
            result.is_editor_only = decoded->is_editor_only ? 1U : 0U;
            result.has_property_overrides = 1U;
            result.property_override_count = decoded->property_override_count;
            result.opaque_tail_offset = decoded->opaque_tail_offset;
            result.opaque_tail_size = decoded->opaque_tail_size;
            *out_info = result;
            *out_consumed = decoded->consumed;
            *out_opaque_data =
                decoded->opaque_tail_size == 0U ? nullptr : data + decoded->opaque_tail_offset;
            *out_opaque_size = decoded->opaque_tail_size;
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected runtime cell object mapping decode failure");
}

uasset_status uasset_package_decode_world_partition_runtime_cell(
    const uasset_package* package, uint32_t export_index, uint8_t has_fortnite_main_version,
    int32_t fortnite_main_version, uasset_wp_runtime_cell** out_cell, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_cell == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GWpRuntimeSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GWpRuntimeSection);
            }
            libuasset::LevelPropertyAccessor accessor(source, export_index);
            libuasset::Status open_status = accessor.open();
            if (!open_status) {
                return set_error(error, open_status.error());
            }
            uasset_status status = UASSET_OK;
            std::unique_ptr<uasset_wp_runtime_cell> cell(new uasset_wp_runtime_cell());
            uasset_wp_runtime_cell_info& info = cell->info;
            std::memset(&info, 0, sizeof(info));
            info.struct_size = sizeof(info);
            status = decode_runtime_bool(accessor, "bIsAlwaysLoaded", info.has_is_always_loaded,
                                         info.is_always_loaded, error);
            status = status == UASSET_OK ? decode_runtime_bool(accessor, "bIsSpatiallyLoaded",
                                                               info.has_is_spatially_loaded,
                                                               info.is_spatially_loaded, error)
                                         : status;
            status = status == UASSET_OK ? decode_runtime_bool(accessor, "bClientOnlyVisible",
                                                               info.has_client_only_visible,
                                                               info.client_only_visible, error)
                                         : status;
            status = status == UASSET_OK
                         ? decode_runtime_bool(accessor, "bIsHLOD", info.has_is_hlod, info.is_hlod,
                                               error)
                         : status;
            status = status == UASSET_OK
                         ? decode_runtime_bool(accessor, "bIsCustomHLODPlaceholderCell",
                                               info.has_is_custom_hlod_placeholder_cell,
                                               info.is_custom_hlod_placeholder_cell, error)
                         : status;
            status = status == UASSET_OK ? decode_runtime_bool(accessor, "bBlockOnSlowLoading",
                                                               info.has_block_on_slow_loading,
                                                               info.block_on_slow_loading, error)
                                         : status;
            if (status != UASSET_OK) {
                return status;
            }
            {
                bool found = false;
                std::span<const std::uint8_t> bytes;
                status =
                    read_raw_property(package, export_index, "DataLayers", found, bytes, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (found) {
                    if (bytes.empty()) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "DataLayers value is empty", GWpRuntimeSection);
                    }
                    constexpr libuasset::DataLayersWireMessages kMessages{
                        "DataLayers bool is truncated or invalid",
                        "DataLayers name array is invalid or truncated",
                        "DataLayers name is truncated"};
                    const ValueResult<libuasset::DataLayersWire> decoded =
                        libuasset::decode_data_layers_wire(
                            source.byte_swapped, bytes, source.limits, true, &source.names,
                            "data_layers", GWpRuntimeSection, kMessages);
                    if (!decoded) {
                        return set_error(error, decoded.error());
                    }
                    cell->data_layers_flag = decoded->flag ? 1U : 0U;
                    info.data_layers_flag = decoded->flag ? 1 : 0;
                    cell->data_layer_names = decoded->names;
                    info.has_data_layers = 1U;
                    info.data_layers_name_count =
                        static_cast<std::uint32_t>(cell->data_layer_names.size());
                }
            }
            status = decode_runtime_guid(package, accessor, "ContentBundleID",
                                         info.has_content_bundle_id, info.content_bundle_id_words,
                                         error);
            status = status == UASSET_OK
                         ? decode_runtime_guid(package, accessor, "CellGuid", info.has_cell_guid,
                                               info.cell_guid_words, error)
                         : status;
            if (status != UASSET_OK) {
                return status;
            }
            {
                bool found = false;
                std::span<const std::uint8_t> bytes;
                status =
                    read_raw_property(package, export_index, "CellDebugColor", found, bytes, error);
                if (status != UASSET_OK) {
                    return status;
                }
                if (found) {
                    if (bytes.size() > GMaxRawPropertyBytes) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "CellDebugColor value is too large", GWpRuntimeSection);
                    }
                    cell->debug_color_raw.assign(bytes.begin(), bytes.end());
                    info.has_cell_debug_color = 1U;
                    info.cell_debug_color_size = cell->debug_color_raw.size();
                }
            }
            {
                std::optional<libuasset::DecodedPropertyValue> value;
                bool found = false;
                libuasset::Status local_status =
                    accessor.decode_field("SourceCellGuid", value, found);
                if (!local_status) {
                    return set_error(error, local_status.error());
                }
                const bool gate_active =
                    has_fortnite_main_version != 0U && fortnite_main_version >= GSourceCellGuidGate;
                info.source_cell_guid_gate_active = gate_active ? 1U : 0U;
                if (found) {
                    info.has_source_cell_guid_property = 1U;
                }
                if (found && gate_active) {
                    const libuasset::DecodedValueNode* root = nullptr;
                    local_status = libuasset::value_root(*value, root);
                    if (!local_status) {
                        return set_error(error, local_status.error());
                    }
                    if (root->value_offset > value->value_bytes.size() ||
                        root->value_size > value->value_bytes.size() - root->value_offset) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "SourceCellGuid value is not sixteen wire bytes",
                                            GWpRuntimeSection);
                    }
                    std::uint32_t words[4] = {};
                    const libuasset::Status guid_status = libuasset::decode_guid_wire(
                        source,
                        std::span<const std::uint8_t>(
                            value->value_bytes.data() + root->value_offset, root->value_size),
                        words);
                    if (!guid_status) {
                        if (guid_status.error().category ==
                            libuasset::ErrorCategory::malformed_property) {
                            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                                "SourceCellGuid value is not sixteen wire bytes",
                                                GWpRuntimeSection);
                        }
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "SourceCellGuid value is truncated", GWpRuntimeSection);
                    }
                    info.source_cell_guid_words[0] = words[0];
                    info.source_cell_guid_words[1] = words[1];
                    info.source_cell_guid_words[2] = words[2];
                    info.source_cell_guid_words[3] = words[3];
                    info.has_source_cell_guid = 1U;
                }
            }
            *out_cell = cell.release();
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected runtime cell property decode failure");
}

uasset_status uasset_wp_runtime_cell_get_info(const uasset_wp_runtime_cell* cell,
                                              uasset_wp_runtime_cell_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (cell == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWpRuntimeSection);
            }
            *out = cell->info;
            out->struct_size = sizeof(*out);
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected runtime cell info read failure");
}

uasset_status uasset_wp_runtime_cell_get_data_layers_flag(const uasset_wp_runtime_cell* cell,
                                                          uint8_t* out_flag, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (cell == nullptr || out_flag == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GWpRuntimeSection);
            }
            *out_flag = cell->data_layers_flag;
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected DataLayers flag read failure");
}

uint32_t uasset_wp_runtime_cell_data_layer_count(const uasset_wp_runtime_cell* cell) {
    return cell == nullptr ? 0U : static_cast<uint32_t>(cell->data_layer_names.size());
}

uasset_status uasset_wp_runtime_cell_get_data_layer(const uasset_wp_runtime_cell* cell,
                                                    uint32_t index, uasset_name_ref* out_name,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (cell == nullptr || out_name == nullptr || index >= cell->data_layer_names.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GWpRuntimeSection);
            }
            out_name->index = cell->data_layer_names[index].index;
            out_name->number = cell->data_layer_names[index].number;
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected DataLayers name read failure");
}

uasset_status uasset_wp_runtime_cell_get_debug_color_raw(const uasset_wp_runtime_cell* cell,
                                                         const uint8_t** out_data, size_t* out_size,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (cell == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Handle and outputs are required", GWpRuntimeSection);
            }
            *out_data = cell->debug_color_raw.empty() ? nullptr : cell->debug_color_raw.data();
            *out_size = cell->debug_color_raw.size();
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected CellDebugColor raw read failure");
}

void uasset_wp_runtime_cell_release(uasset_wp_runtime_cell* cell) {
    delete cell;
}
