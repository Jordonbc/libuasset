#include <libuasset/libuasset_world_composition.h>

#include <cstring>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"

struct lu_world_composition_tile {
    libuasset::NameRef package_name;
    lu_world_tile_info_data info{};
    std::string layer_name;
    std::string parent_name;
    std::vector<libuasset::NameRef> lod_names;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-composition";
constexpr std::uint32_t GFlagHas3DPosition = 0x1U;
constexpr std::uint32_t GFlagHasHideAndParent = 0x2U;
constexpr std::size_t GLodEntryBytes = 20U;
constexpr std::uint32_t GMaxLodCount = 1U << 20;

} // namespace

lu_status lu_world_composition_tile_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                           uint32_t flags, lu_world_composition_tile** out_tile,
                                           size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_tile == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::BinaryReader reader(bytes, swapped != 0U);
            libuasset::ParseLimits limits;
            lu_world_composition_tile decoded;
            std::memset(&decoded.info, 0, sizeof(decoded.info));
            decoded.info.struct_size = sizeof(decoded.info);
            libuasset::Status status = reader.read_name_ref(decoded.package_name);
            if (!status) {
                return set_error(error, status.error());
            }
            const bool has_3d = (flags & GFlagHas3DPosition) != 0U;
            const bool has_hide_parent = (flags & GFlagHasHideAndParent) != 0U;
            decoded.info.has_3d_position = has_3d ? 1U : 0U;
            status = reader.read_i32(decoded.info.position_x);
            status = status ? reader.read_i32(decoded.info.position_y) : status;
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World tile position is truncated", GSection);
            }
            if (has_3d) {
                status = reader.read_i32(decoded.info.position_z);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "World tile Z position is truncated", GSection);
                }
            } else {
                decoded.info.position_z = 0;
            }
            for (float& bound : decoded.info.bounds) {
                status = reader.read_f32(bound);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "World tile bounds are truncated", GSection);
                }
            }
            ValueResult<libuasset::FString> layer_name = reader.read_fstring(limits);
            if (!layer_name) {
                return set_error(error, layer_name.error());
            }
            decoded.layer_name = layer_name->to_utf8();
            status = reader.read_i32(decoded.info.layer_reserved0);
            status = status ? reader.read_i32(decoded.info.layer_reserved1_x) : status;
            status = status ? reader.read_i32(decoded.info.layer_reserved1_y) : status;
            status = status ? reader.read_i32(decoded.info.layer_streaming_distance) : status;
            bool layer_streaming = false;
            status = status ? reader.read_bool32(layer_streaming) : status;
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World tile layer fields are truncated", GSection);
            }
            decoded.info.layer_distance_streaming_enabled = layer_streaming ? 1U : 0U;
            if (has_hide_parent) {
                bool hide = false;
                status = reader.read_bool32(hide);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "World tile hide flag is truncated", GSection);
                }
                decoded.info.hide_in_tile_view = hide ? 1U : 0U;
                ValueResult<libuasset::FString> parent = reader.read_fstring(limits);
                if (!parent) {
                    return set_error(error, parent.error());
                }
                decoded.parent_name = parent->to_utf8();
            }
            std::int32_t lod_count = 0;
            status = reader.read_i32(lod_count);
            if (!status || lod_count < 0 ||
                static_cast<std::uint32_t>(lod_count) > GMaxLodCount) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World tile LOD count is invalid", GSection);
            }
            const std::uint64_t lod_bytes = static_cast<std::uint64_t>(lod_count) * GLodEntryBytes;
            if (lod_bytes > reader.remaining()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World tile LOD entries are truncated", GSection);
            }
            status = reader.skip(lod_bytes);
            if (!status) {
                return set_error(error, status.error());
            }
            decoded.info.lod_count = static_cast<std::uint32_t>(lod_count);
            status = reader.read_i32(decoded.info.z_order);
            if (!status) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World tile ZOrder is truncated", GSection);
            }
            std::int32_t lod_name_count = 0;
            status = reader.read_i32(lod_name_count);
            if (!status || lod_name_count < 0 ||
                static_cast<std::uint32_t>(lod_name_count) > GMaxLodCount) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World composition LOD package count is invalid", GSection);
            }
            decoded.lod_names.reserve(static_cast<std::size_t>(lod_name_count));
            for (std::int32_t index = 0; index < lod_name_count; ++index) {
                libuasset::NameRef name;
                status = reader.read_name_ref(name);
                if (!status) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "World composition LOD package name is truncated",
                                        GSection);
                }
                decoded.lod_names.push_back(name);
            }
            *out_consumed = static_cast<size_t>(reader.position());
            lu_world_composition_tile* handle = new lu_world_composition_tile(std::move(decoded));
            *out_tile = handle;
            return LU_OK;
        },
        GSection, "Unexpected world composition tile decode failure");
}

lu_status lu_world_composition_tile_package_name(const lu_world_composition_tile* tile,
                                                 lu_name_ref* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tile == nullptr || out_name == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            out_name->index = tile->package_name.index;
            out_name->number = tile->package_name.number;
            return LU_OK;
        },
        GSection, "Unexpected world composition package name read failure");
}

lu_status lu_world_composition_tile_info(const lu_world_composition_tile* tile,
                                         lu_world_tile_info_data* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tile == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            *out = tile->info;
            return LU_OK;
        },
        GSection, "Unexpected world tile info read failure");
}

lu_status lu_world_composition_tile_layer_name(const lu_world_composition_tile* tile,
                                               lu_string* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tile == nullptr || out_name == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            return make_lu_string(tile->layer_name, out_name, error);
        },
        GSection, "Unexpected world tile layer name read failure");
}

lu_status lu_world_composition_tile_parent_name(const lu_world_composition_tile* tile,
                                                lu_string* out_name, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tile == nullptr || out_name == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            return make_lu_string(tile->parent_name, out_name, error);
        },
        GSection, "Unexpected world tile parent name read failure");
}

lu_status lu_world_composition_tile_lod_name(const lu_world_composition_tile* tile,
                                             uint32_t index, lu_name_ref* out_name,
                                             lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tile == nullptr || out_name == nullptr || index >= tile->lod_names.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile, index and output are required", GSection);
            }
            out_name->index = tile->lod_names[index].index;
            out_name->number = tile->lod_names[index].number;
            return LU_OK;
        },
        GSection, "Unexpected world tile LOD name read failure");
}

void lu_world_composition_tile_release(lu_world_composition_tile* tile) {
    delete tile;
}
