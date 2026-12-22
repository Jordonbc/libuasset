#include <libuasset/libuasset_world_partition_runtime.h>

#include <array>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "package_tables.h"
#include "versioning.h"

struct lu_wp_data_layer_names {
    std::uint8_t flag = 0U;
    std::vector<libuasset::NameRef> names;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "wp-runtime";
constexpr std::uint32_t GMaxEntries = 1U << 20;

/** Reads a validated FName reference. */
libuasset::Status read_name(libuasset::BinaryReader& reader, const libuasset::Package& package,
                            libuasset::NameRef& out) {
    libuasset::Status status = reader.read_name_ref(out);
    if (!status) {
        return status;
    }
    return package.names.validate_reference(out, libuasset::ParseLimits{});
}

/** Reads a validated FName reference into a public name struct. */
libuasset::Status read_name(libuasset::BinaryReader& reader, const libuasset::Package& package,
                            lu_name_ref& out) {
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

/** Reads FName or FTopLevelAssetPath. */
libuasset::Status read_class_path(libuasset::BinaryReader& reader, const libuasset::Package& package,
                                  bool top_level, libuasset::NameRef& package_name,
                                  libuasset::NameRef& asset_name) {
    if (top_level) {
        libuasset::Status status = read_name(reader, package, package_name);
        status = status ? read_name(reader, package, asset_name) : status;
        return status;
    }
    return read_name(reader, package, asset_name);
}

/** Reads FName or FTopLevelAssetPath into public name structs. */
libuasset::Status read_class_path(libuasset::BinaryReader& reader, const libuasset::Package& package,
                                  bool top_level, lu_name_ref& package_name,
                                  lu_name_ref& asset_name) {
    if (top_level) {
        libuasset::Status status = read_name(reader, package, package_name);
        status = status ? read_name(reader, package, asset_name) : status;
        return status;
    }
    return read_name(reader, package, asset_name);
}

} // namespace

lu_status lu_wp_runtime_cell_data_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                         lu_wp_cell_data_info* out, lu_string* out_debug_name,
                                         size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out == nullptr || out_debug_name == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            ValueResult<libuasset::FString> debug_name =
                reader.read_fstring(libuasset::ParseLimits{});
            if (!debug_name) {
                return set_error(error, debug_name.error());
            }
            lu_wp_cell_data_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.debug_name_length = debug_name->stored_character_units();
            result.opaque_tail_offset = reader.position();
            const lu_status string_status =
                make_lu_string(debug_name->to_utf8(), out_debug_name, error);
            if (string_status != LU_OK) {
                return string_status;
            }
            *out = result;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected runtime cell data decode failure");
}

lu_status lu_wp_data_layer_names_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                        lu_wp_data_layer_names** out_names,
                                        size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_names == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           swapped != 0U);
            bool flag = false;
            libuasset::Status status = reader.read_bool32(flag);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataLayerInstanceNames bool is truncated or invalid",
                                    GSection);
            }
            lu_wp_data_layer_names* handle = new lu_wp_data_layer_names();
            handle->flag = flag ? 1U : 0U;
            std::int32_t count = 0;
            status = reader.read_i32(count);
            if (!status || count < 0 || static_cast<std::uint32_t>(count) > GMaxEntries ||
                static_cast<std::uint64_t>(count) * 8U > reader.remaining()) {
                delete handle;
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataLayerInstanceNames array is invalid or truncated",
                                    GSection);
            }
            handle->names.reserve(static_cast<std::size_t>(count));
            for (std::int32_t index = 0; index < count; ++index) {
                libuasset::NameRef name;
                status = reader.read_name_ref(name);
                if (!status) {
                    delete handle;
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "DataLayerInstanceNames entry is truncated", GSection);
                }
                handle->names.push_back(name);
            }
            *out_names = handle;
            *out_consumed = static_cast<size_t>(reader.position());
            return LU_OK;
        },
        GSection, "Unexpected DataLayerInstanceNames decode failure");
}

lu_status lu_wp_data_layer_names_flag(const lu_wp_data_layer_names* names, uint8_t* out_flag,
                                      lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (names == nullptr || out_flag == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle and output are required", GSection);
            }
            *out_flag = names->flag;
            return LU_OK;
        },
        GSection, "Unexpected DataLayerInstanceNames flag read failure");
}

uint32_t lu_wp_data_layer_names_count(const lu_wp_data_layer_names* names) {
    return names == nullptr ? 0U : static_cast<uint32_t>(names->names.size());
}

lu_status lu_wp_data_layer_names_get(const lu_wp_data_layer_names* names, uint32_t index,
                                     lu_name_ref* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (names == nullptr || out_name == nullptr || index >= names->names.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Handle, index and output are required", GSection);
            }
            out_name->index = names->names[index].index;
            out_name->number = names->names[index].number;
            return LU_OK;
        },
        GSection, "Unexpected DataLayerInstanceNames entry read failure");
}

void lu_wp_data_layer_names_release(lu_wp_data_layer_names* names) {
    delete names;
}

lu_status lu_package_decode_wp_runtime_cell_object_mapping(
    const lu_package* package, const uint8_t* data, size_t size,
    lu_wp_cell_mapping_info* out_info, size_t* out_consumed, const uint8_t** out_opaque_data,
    size_t* out_opaque_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || (data == nullptr && size != 0U) || out_info == nullptr ||
                out_consumed == nullptr || out_opaque_data == nullptr ||
                out_opaque_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, input and outputs are required", GSection);
            }
            const libuasset::Package& source = package->package;
            libuasset::BinaryReader reader(std::span<const std::uint8_t>(data, size),
                                           source.byte_swapped);
            const bool lwc = source.summary.versions.ue5_at_least(
                libuasset::ue5_version::kLargeWorldCoordinates);
            lu_wp_cell_mapping_info result;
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
            status = status ? read_class_path(reader, source, true,
                                              result.native_class_package_name,
                                              result.native_class_name)
                            : status;
            status = status ? read_guid(reader, result.container_id_words) : status;
            if (!status) {
                return set_error(error, status.error());
            }
            status = read_transform(reader, result.container_rotation,
                                    result.container_translation, result.container_scale, lwc);
            if (!status) {
                return set_error(error, status.error());
            }
            result.has_container_transform = 1U;
            status = read_transform(reader, result.editor_parent_rotation,
                                    result.editor_parent_translation, result.editor_parent_scale,
                                    lwc);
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
            if (!status || override_count < 0 ||
                static_cast<std::uint32_t>(override_count) > GMaxEntries) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "PropertyOverrides array count is invalid", GSection);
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
            return LU_OK;
        },
        GSection, "Unexpected runtime cell object mapping decode failure");
}
