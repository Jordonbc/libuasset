#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

#include <array>
#include <cstring>
#include <memory>
#include <new>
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

#include "api/advanced/world/level_property_access.h"

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GWpRuntimeSection = "wp-runtime";
constexpr std::uint32_t GMaxEntries = 1U << 20;
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GMaxRawPropertyBytes = 1U << 20;
constexpr std::size_t GNameRefBytes = 8U;
constexpr std::int32_t GSourceCellGuidGate = 83;

using DataLayerNamesOwner =
    std::unique_ptr<uasset_wp_data_layer_names, decltype(&uasset_wp_data_layer_names_release)>;

/** Reads a validated FName reference. */
libuasset::Status read_name(libuasset::BinaryReader& reader, const libuasset::Package& package,
                            libuasset::NameRef& out) {
    libuasset::Status status = reader.read_name_ref(out);
    if (!status) {
        return status;
    }
    return package.names.validate_reference(out, package.limits);
}

/** Reads a validated FName reference into a public name struct. */
libuasset::Status read_name(libuasset::BinaryReader& reader, const libuasset::Package& package,
                            uasset_name_ref& out) {
    libuasset::NameRef internal;
    libuasset::Status status = read_name(reader, package, internal);
    if (!status) {
        return status;
    }
    out.index = internal.index;
    out.number = internal.number;
    return {};
}

/** Reads scalar vector/quat with LWC gate. */
libuasset::Status read_floats(libuasset::BinaryReader& reader, double* out, std::size_t count,
                              bool wide) {
    for (std::size_t index = 0U; index < count; ++index) {
        if (wide) {
            libuasset::Status status = reader.read_f64(out[index]);
            if (!status) {
                return status;
            }
        } else {
            float value = 0.0F;
            libuasset::Status status = reader.read_f32(value);
            if (!status) {
                return status;
            }
            out[index] = static_cast<double>(value);
        }
    }
    return {};
}

/** Reads FTransform. */
libuasset::Status read_transform(libuasset::BinaryReader& reader, double rotation[4],
                                 double translation[3], double scale[3], bool wide) {
    libuasset::Status status = read_floats(reader, rotation, 4U, wide);
    status = status ? read_floats(reader, translation, 3U, wide) : status;
    status = status ? read_floats(reader, scale, 3U, wide) : status;
    return status;
}

/** Reads FGuid words. */
libuasset::Status read_guid(libuasset::BinaryReader& reader, std::uint32_t out[4]) {
    libuasset::Guid guid;
    libuasset::Status status = reader.read_guid(guid);
    if (!status) {
        return status;
    }
    out[0] = guid.a;
    out[1] = guid.b;
    out[2] = guid.c;
    out[3] = guid.d;
    return {};
}

/** Reads FName or FTopLevelAssetPath into public name structs. */
libuasset::Status read_class_path(libuasset::BinaryReader& reader,
                                  const libuasset::Package& package, bool top_level,
                                  uasset_name_ref& package_name, uasset_name_ref& asset_name) {
    if (top_level) {
        libuasset::Status status = read_name(reader, package, package_name);
        status = status ? read_name(reader, package, asset_name) : status;
        return status;
    }
    return read_name(reader, package, asset_name);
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
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            ValueResult<libuasset::FString> debug_name =
                reader.read_fstring(libuasset::ParseLimits{});
            if (!debug_name) {
                return set_error(error, debug_name.error());
            }
            uasset_wp_cell_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.debug_name_length = debug_name->stored_character_units();
            result.opaque_tail_offset = reader.position();
            const uasset_status string_status =
                make_uasset_string(debug_name->to_utf8(), out_debug_name, error);
            if (string_status != UASSET_OK) {
                return string_status;
            }
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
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
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            bool flag = false;
            libuasset::Status status = reader.read_bool32(flag);
            if (!status) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "DataLayerInstanceNames bool is truncated or invalid",
                                    GWpRuntimeSection);
            }
            DataLayerNamesOwner handle(new uasset_wp_data_layer_names(),
                                       &uasset_wp_data_layer_names_release);
            handle->flag = flag ? 1U : 0U;
            std::int32_t count = 0;
            status = reader.read_i32(count);
            const std::size_t max_entries = libuasset::bounded_limit(
                libuasset::effective_max_entries(libuasset::ParseLimits{}), GMaxEntries);
            if (!status || count < 0 || static_cast<std::uint32_t>(count) > max_entries ||
                static_cast<std::uint64_t>(count) * 8U > reader.remaining()) {
                return set_error(error, libuasset::bounded_limit_error(
                                            libuasset::ErrorCategory::malformed_structure,
                                            "DataLayerInstanceNames array is invalid or truncated",
                                            GWpRuntimeSection, "data_layer_names", max_entries));
            }
            handle->names.reserve(static_cast<std::size_t>(count));
            for (std::int32_t index = 0; index < count; ++index) {
                libuasset::NameRef name;
                status = reader.read_name_ref(name);
                if (!status) {
                    return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                        "DataLayerInstanceNames entry is truncated",
                                        GWpRuntimeSection);
                }
                handle->names.push_back(name);
            }
            *out_names = handle.release();
            *out_consumed = static_cast<size_t>(reader.position());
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
            const libuasset::Package& source = package->package;
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           source.byte_swapped);
            const bool lwc = source.summary.versions.ue5_at_least(
                libuasset::ue5_version::kLargeWorldCoordinates);
            uasset_wp_cell_mapping_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            libuasset::Status status = read_name(reader, source, result.package);
            status = status ? read_name(reader, source, result.path) : status;
            if (!status) {
                return set_error(error, status.error());
            }
            result.base_class_is_top_level = 1U;
            result.native_class_is_top_level = 1U;
            status = read_class_path(reader, source, true, result.base_class_package_name,
                                     result.base_class_name);
            status = status
                         ? read_class_path(reader, source, true, result.native_class_package_name,
                                           result.native_class_name)
                         : status;
            status = status ? read_guid(reader, result.container_id_words) : status;
            if (!status) {
                return set_error(error, status.error());
            }
            status = read_transform(reader, result.container_rotation, result.container_translation,
                                    result.container_scale, lwc);
            if (!status) {
                return set_error(error, status.error());
            }
            result.has_container_transform = 1U;
            status =
                read_transform(reader, result.editor_parent_rotation,
                               result.editor_parent_translation, result.editor_parent_scale, lwc);
            if (!status) {
                return set_error(error, status.error());
            }
            result.has_editor_only_parent_transform = 1U;
            status = read_name(reader, source, result.container_package);
            status = status ? read_name(reader, source, result.world_package) : status;
            status = status ? read_guid(reader, result.actor_instance_guid_words) : status;
            status = status ? read_name(reader, source, result.loaded_path) : status;
            if (!status) {
                return set_error(error, status.error());
            }
            bool editor_only = false;
            status = reader.read_bool32(editor_only);
            if (!status) {
                return set_error(error, status.error());
            }
            result.has_is_editor_only = 1U;
            result.is_editor_only = editor_only ? 1U : 0U;
            std::int32_t override_count = 0;
            status = reader.read_i32(override_count);
            const std::size_t max_entries = libuasset::bounded_limit(
                libuasset::effective_max_entries(source.limits), GMaxEntries);
            if (!status || override_count < 0 ||
                static_cast<std::uint32_t>(override_count) > max_entries) {
                return set_error(error, libuasset::bounded_limit_error(
                                            libuasset::ErrorCategory::malformed_structure,
                                            "PropertyOverrides array count is invalid",
                                            GWpRuntimeSection, "property_overrides", max_entries));
            }
            result.has_property_overrides = 1U;
            result.property_override_count = static_cast<std::uint32_t>(override_count);
            result.opaque_tail_offset = reader.position();
            result.opaque_tail_size = reader.remaining();
            *out_info = result;
            *out_consumed = static_cast<size_t>(reader.position() + reader.remaining());
            *out_opaque_data = reader.remaining() == 0U
                                   ? nullptr
                                   : data + static_cast<std::size_t>(reader.position());
            *out_opaque_size = static_cast<size_t>(reader.remaining());
            return UASSET_OK;
        },
        GWpRuntimeSection, "Unexpected runtime cell object mapping decode failure");
}

namespace {

using RuntimeValueOwner = std::unique_ptr<uasset_property_value, void (*)(uasset_property_value*)>;

RuntimeValueOwner own_runtime_value(uasset_property_value* value) noexcept {
    return RuntimeValueOwner(value, &uasset_property_value_release);
}

uasset_status decode_runtime_bool(PropertyAccessor& accessor, const char* field, std::uint8_t& has,
                                  std::uint8_t& value, uasset_error* error) {
    uasset_property_value* raw = nullptr;
    bool found = false;
    const uasset_status status = accessor.decode(field, &raw, found, error);
    if (status != UASSET_OK || !found) {
        return status;
    }
    const RuntimeValueOwner owner = own_runtime_value(raw);
    uasset_value_node_info info;
    libuasset::Status node_status = node_info(raw, 0U, info);
    bool decoded = false;
    node_status = node_status ? node_bool(raw, info, decoded) : node_status;
    if (!node_status) {
        return set_error(error, node_status.error());
    }
    has = 1U;
    value = decoded ? 1U : 0U;
    return UASSET_OK;
}

uasset_status decode_runtime_guid(PropertyAccessor& accessor, const uasset_package* package,
                                  const char* field, std::uint8_t& has, std::uint32_t out_words[4],
                                  uasset_error* error) {
    uasset_property_value* raw = nullptr;
    bool found = false;
    const uasset_status status = accessor.decode(field, &raw, found, error);
    if (status != UASSET_OK || !found) {
        return status;
    }
    const RuntimeValueOwner owner = own_runtime_value(raw);
    uasset_value_wire_view wire;
    std::memset(&wire, 0, sizeof(wire));
    if (uasset_property_value_get_wire(raw, 0U, &wire, nullptr) != UASSET_OK ||
        wire.data == nullptr || wire.size != GGuidBytes) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "FGuid property value is not sixteen wire bytes", GWpRuntimeSection);
    }
    libuasset::BinaryReader reader(std::span<const std::uint8_t>(wire.data, GGuidBytes),
                                   package->package.byte_swapped);
    libuasset::Guid guid;
    if (!reader.read_guid(guid)) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE, "FGuid value is truncated",
                            GWpRuntimeSection);
    }
    out_words[0] = guid.a;
    out_words[1] = guid.b;
    out_words[2] = guid.c;
    out_words[3] = guid.d;
    has = 1U;
    return UASSET_OK;
}

/** Reads the exact stored value bytes of one named top-level property. */
uasset_status read_raw_property(const uasset_package* package, uint32_t export_index,
                                const char* field, bool& found, std::span<const std::uint8_t>& out,
                                uasset_error* error) {
    found = false;
    out = {};
    const libuasset::Package& source = package->package;
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    const uasset_status status = uasset_package_read_export_properties(
        const_cast<uasset_package*>(package), export_index, &frame, &list, error);
    if (status != UASSET_OK) {
        return status;
    }
    const std::unique_ptr<uasset_tagged_property_list,
                          decltype(&uasset_tagged_property_list_release)>
        owner(list, &uasset_tagged_property_list_release);
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(export_index, payload)) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY, "Export payload is unavailable",
                            GWpRuntimeSection);
    }
    const std::uint32_t count = uasset_tagged_property_list_count(list);
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        uasset_tagged_property_info property{};
        const uasset_status get_status =
            uasset_tagged_property_list_get(list, ordinal, &property, error);
        if (get_status != UASSET_OK) {
            return get_status;
        }
        const libuasset::ValueResult<std::string> name =
            libuasset::resolve_name_ref(source, {property.name.index, property.name.number});
        if (!name) {
            return set_error(error, name.error());
        }
        if (*name != field) {
            continue;
        }
        if (found) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Duplicate top-level property name", GWpRuntimeSection);
        }
        found = true;
        if (property.has_value_bytes == 0U) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Property has no serialized value bytes", GWpRuntimeSection);
        }
        if (property.value_offset > payload.size() ||
            property.value_size > payload.size() - property.value_offset) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Property value exceeds the export payload", GWpRuntimeSection);
        }
        out = payload.subspan(static_cast<std::size_t>(property.value_offset),
                              static_cast<std::size_t>(property.value_size));
    }
    return UASSET_OK;
}

} // namespace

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
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GWpRuntimeSection);
            }
            PropertyAccessor accessor(source, export_index);
            uasset_status status = accessor.open(package, error);
            if (status != UASSET_OK) {
                return status;
            }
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
                    libuasset::BinaryReader reader(bytes, source.byte_swapped);
                    bool flag = false;
                    libuasset::Status read = reader.read_bool32(flag);
                    if (!read) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "DataLayers bool is truncated or invalid",
                                            GWpRuntimeSection);
                    }
                    cell->data_layers_flag = flag ? 1U : 0U;
                    info.data_layers_flag = flag ? 1 : 0;
                    std::int32_t count = 0;
                    read = reader.read_i32(count);
                    const std::size_t max_entries = libuasset::bounded_limit(
                        libuasset::effective_max_entries(source.limits), GMaxEntries);
                    if (!read || count < 0 || static_cast<std::uint32_t>(count) > max_entries ||
                        static_cast<std::uint64_t>(count) * GNameRefBytes > reader.remaining()) {
                        return set_error(error, libuasset::bounded_limit_error(
                                                    libuasset::ErrorCategory::malformed_structure,
                                                    "DataLayers name array is invalid or truncated",
                                                    GWpRuntimeSection, "data_layers", max_entries));
                    }
                    cell->data_layer_names.reserve(static_cast<std::size_t>(count));
                    for (std::int32_t index = 0; index < count; ++index) {
                        libuasset::NameRef name;
                        read = reader.read_name_ref(name);
                        if (!read) {
                            return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                                "DataLayers name is truncated", GWpRuntimeSection);
                        }
                        const libuasset::Status valid =
                            source.names.validate_reference(name, source.limits);
                        if (!valid) {
                            return set_error(error, valid.error());
                        }
                        cell->data_layer_names.push_back(name);
                    }
                    info.has_data_layers = 1U;
                    info.data_layers_name_count =
                        static_cast<std::uint32_t>(cell->data_layer_names.size());
                }
            }
            status = decode_runtime_guid(accessor, package, "ContentBundleID",
                                         info.has_content_bundle_id, info.content_bundle_id_words,
                                         error);
            status = status == UASSET_OK
                         ? decode_runtime_guid(accessor, package, "CellGuid", info.has_cell_guid,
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
                uasset_property_value* raw = nullptr;
                bool found = false;
                status = accessor.decode("SourceCellGuid", &raw, found, error);
                if (status != UASSET_OK) {
                    return status;
                }
                const bool gate_active =
                    has_fortnite_main_version != 0U && fortnite_main_version >= GSourceCellGuidGate;
                info.source_cell_guid_gate_active = gate_active ? 1U : 0U;
                if (found) {
                    info.has_source_cell_guid_property = 1U;
                }
                if (found && !gate_active) {
                    uasset_property_value_release(raw);
                } else if (found) {
                    const RuntimeValueOwner owner = own_runtime_value(raw);
                    uasset_value_wire_view wire;
                    std::memset(&wire, 0, sizeof(wire));
                    if (uasset_property_value_get_wire(raw, 0U, &wire, nullptr) != UASSET_OK ||
                        wire.data == nullptr || wire.size != GGuidBytes) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                            "SourceCellGuid value is not sixteen wire bytes",
                                            GWpRuntimeSection);
                    }
                    libuasset::BinaryReader reader(
                        std::span<const std::uint8_t>(wire.data, GGuidBytes), source.byte_swapped);
                    libuasset::Guid guid;
                    if (!reader.read_guid(guid)) {
                        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                            "SourceCellGuid value is truncated", GWpRuntimeSection);
                    }
                    info.source_cell_guid_words[0] = guid.a;
                    info.source_cell_guid_words[1] = guid.b;
                    info.source_cell_guid_words[2] = guid.c;
                    info.source_cell_guid_words[3] = guid.d;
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
