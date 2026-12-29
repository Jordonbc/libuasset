// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/world/world_composition.h>

#include <bit>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "core/versioning.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"
#include "world/world_composition_codec.h"

struct uasset_world_composition_tile {
    libuasset::WorldCompositionTileDecoded tile;
};

struct uasset_world_composition_tiles {
    std::vector<uasset_world_composition_tile> tiles;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "world-composition";
constexpr std::string_view GWorldCompositionClassPath = "/Script/Engine.WorldComposition";
constexpr std::string_view GTilesPropertyName = "Tiles";
constexpr std::string_view GArrayPropertyTypeName = "ArrayProperty";
constexpr std::uint32_t GCurrentTileFlags =
    UASSET_WORLD_TILE_FLAG_HAS_3D_POSITION | UASSET_WORLD_TILE_FLAG_HAS_HIDE_AND_PARENT;

/** Copies internal numeric tile fields into the public ABI view. */
void fill_public_info(const libuasset::WorldCompositionTileDecoded& source,
                      uasset_world_tile_info_data& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = sizeof(out);
    out.position_x = source.position_x;
    out.position_y = source.position_y;
    out.position_z = source.position_z;
    for (std::size_t index = 0U; index < 6U; ++index) {
        out.bounds[index] = source.bounds[index];
    }
    out.layer_reserved0 = source.layer_reserved0;
    out.layer_reserved1_x = source.layer_reserved1_x;
    out.layer_reserved1_y = source.layer_reserved1_y;
    out.layer_streaming_distance = source.layer_streaming_distance;
    out.z_order = source.z_order;
    out.lod_count = source.lod_count;
    out.layer_distance_streaming_enabled = source.layer_distance_streaming_enabled ? 1U : 0U;
    out.hide_in_tile_view = source.hide_in_tile_view ? 1U : 0U;
    out.has_3d_position = source.has_3d_position ? 1U : 0U;
}

/** Converts a standalone wire decode into an owned public handle. */
uasset_status decode_tile_handle(bool swapped, std::span<const std::uint8_t> bytes,
                                 std::uint32_t flags, uasset_world_composition_tile** out_tile,
                                 size_t* out_consumed, uasset_error* error) {
    ValueResult<libuasset::WorldCompositionTileDecodeResult> decoded =
        libuasset::decode_world_composition_tile_wire(swapped, bytes, flags,
                                                      libuasset::ParseLimits{});
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    std::unique_ptr<uasset_world_composition_tile> handle =
        std::make_unique<uasset_world_composition_tile>();
    handle->tile = std::move(decoded->tile);
    *out_consumed = decoded->consumed;
    *out_tile = handle.release();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_world_composition_tile_decode(uint8_t swapped, const uint8_t* data,
                                                   size_t size, uint32_t flags,
                                                   uasset_world_composition_tile** out_tile,
                                                   size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_tile == nullptr || out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::Status valid = libuasset::validate_world_composition_flags(flags);
            if (!valid) {
                return set_error(error, valid.error());
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            return decode_tile_handle(swapped != 0U, bytes, flags, out_tile, out_consumed, error);
        },
        GSection, "Unexpected world composition tile decode failure");
}

uasset_status uasset_world_composition_tiles_decode(uint8_t swapped, const uint8_t* data,
                                                    size_t size, uint32_t flags,
                                                    uasset_world_composition_tiles** out_tiles,
                                                    size_t* out_consumed, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if ((data == nullptr && size != 0U) || out_tiles == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            const libuasset::Status valid = libuasset::validate_world_composition_flags(flags);
            if (!valid) {
                return set_error(error, valid.error());
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            ValueResult<libuasset::WorldCompositionTilesDecodeResult> decoded =
                libuasset::decode_world_composition_tiles_wire(swapped != 0U, bytes, flags,
                                                               libuasset::ParseLimits{});
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_world_composition_tiles> handle =
                std::make_unique<uasset_world_composition_tiles>();
            handle->tiles.reserve(decoded->tiles.tiles.size());
            for (libuasset::WorldCompositionTileDecoded& tile : decoded->tiles.tiles) {
                uasset_world_composition_tile converted;
                converted.tile = std::move(tile);
                handle->tiles.push_back(std::move(converted));
            }
            *out_consumed = decoded->consumed;
            *out_tiles = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected world composition tiles decode failure");
}

uasset_status uasset_world_composition_tile_package_name(const uasset_world_composition_tile* tile,
                                                         uasset_name_ref* out_name,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tile == nullptr || out_name == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            out_name->index = tile->tile.package_name.index;
            out_name->number = tile->tile.package_name.number;
            return UASSET_OK;
        },
        GSection, "Unexpected world composition package name read failure");
}

uasset_status uasset_world_composition_tile_info(const uasset_world_composition_tile* tile,
                                                 uasset_world_tile_info_data* out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tile == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            fill_public_info(tile->tile, *out);
            return UASSET_OK;
        },
        GSection, "Unexpected world tile info read failure");
}

uasset_status uasset_world_composition_tile_get_lod_info(const uasset_world_composition_tile* tile,
                                                         uint32_t index,
                                                         uasset_world_tile_lod_info* out,
                                                         uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tile == nullptr || out == nullptr ||
                index >= static_cast<uint32_t>(tile->tile.lod_count)) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile, LOD index and output are required", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(index) * 5U;
            uasset_world_tile_lod_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.relative_streaming_distance =
                static_cast<std::int32_t>(tile->tile.lod_words[offset]);
            result.reserved0 = std::bit_cast<float>(tile->tile.lod_words[offset + 1U]);
            result.reserved1 = std::bit_cast<float>(tile->tile.lod_words[offset + 2U]);
            result.reserved2 = static_cast<std::int32_t>(tile->tile.lod_words[offset + 3U]);
            result.reserved3 = static_cast<std::int32_t>(tile->tile.lod_words[offset + 4U]);
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected world tile LOD info read failure");
}

uasset_status uasset_world_composition_tile_layer_name(const uasset_world_composition_tile* tile,
                                                       uasset_string* out_name,
                                                       uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tile == nullptr || out_name == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            return make_uasset_string(tile->tile.layer_name, out_name, error);
        },
        GSection, "Unexpected world tile layer name read failure");
}

uasset_status uasset_world_composition_tile_parent_name(const uasset_world_composition_tile* tile,
                                                        uasset_string* out_name,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tile == nullptr || out_name == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile and output are required", GSection);
            }
            return make_uasset_string(tile->tile.parent_name, out_name, error);
        },
        GSection, "Unexpected world tile parent name read failure");
}

uint32_t uasset_world_composition_tile_lod_name_count(const uasset_world_composition_tile* tile) {
    return tile == nullptr ? 0U : static_cast<uint32_t>(tile->tile.lod_names.size());
}

uasset_status uasset_world_composition_tile_lod_name(const uasset_world_composition_tile* tile,
                                                     uint32_t index, uasset_name_ref* out_name,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tile == nullptr || out_name == nullptr || index >= tile->tile.lod_names.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile, index and output are required", GSection);
            }
            out_name->index = tile->tile.lod_names[index].index;
            out_name->number = tile->tile.lod_names[index].number;
            return UASSET_OK;
        },
        GSection, "Unexpected world tile LOD name read failure");
}

void uasset_world_composition_tile_release(uasset_world_composition_tile* tile) {
    delete tile;
}

uint32_t uasset_world_composition_tiles_count(const uasset_world_composition_tiles* tiles) {
    return tiles == nullptr ? 0U : static_cast<uint32_t>(tiles->tiles.size());
}

uasset_status uasset_world_composition_tiles_get_tile(const uasset_world_composition_tiles* tiles,
                                                      uint32_t index,
                                                      uasset_world_composition_tile** out_tile,
                                                      uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (tiles == nullptr || out_tile == nullptr || index >= tiles->tiles.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Tile array, index and output are required", GSection);
            }
            uasset_world_composition_tile* handle =
                new uasset_world_composition_tile(tiles->tiles[index]);
            *out_tile = handle;
            return UASSET_OK;
        },
        GSection, "Unexpected world composition tile array lookup failure");
}

void uasset_world_composition_tiles_release(uasset_world_composition_tiles* tiles) {
    delete tiles;
}

uasset_status
uasset_package_decode_world_composition_tiles(const uasset_package* package,
                                              uasset_world_composition_tiles** out_tiles,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_tiles == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output tile array are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (!source.summary.versions.ue4_at_least(libuasset::kCurrentUE4Version)) {
                return tagged_error(
                    error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                    "UWorldComposition Tiles requires the current UE4=522 tile layout; older "
                    "tile sub-gates are unspecified",
                    GSection);
            }
            std::optional<std::size_t> target_export;
            const libuasset::ExportTable& exports = source.exports;
            for (std::size_t export_index = 0U; export_index < exports.size(); ++export_index) {
                const libuasset::ExportEntry& entry = exports[export_index];
                const libuasset::ValueResult<std::string> class_path =
                    libuasset::resolve_object_path(source, entry.class_index, {});
                if (!class_path) {
                    return set_error(error, class_path.error());
                }
                if (!libuasset::package_ascii_name_equal(*class_path, GWorldCompositionClassPath)) {
                    continue;
                }
                if (target_export.has_value()) {
                    return tagged_error(
                        error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Package contains multiple UWorldComposition exports; cannot choose one",
                        GSection);
                }
                target_export = export_index;
            }
            if (!target_export.has_value()) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Package has no UWorldComposition export", GSection);
            }
            uasset_object_property_frame frame{};
            uasset_tagged_property_list* list = nullptr;
            const uasset_status read_status = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), static_cast<std::uint32_t>(*target_export),
                &frame, &list, error);
            if (read_status != UASSET_OK) {
                return read_status;
            }
            const std::unique_ptr<uasset_tagged_property_list,
                                  decltype(&uasset_tagged_property_list_release)>
                list_owner(list, uasset_tagged_property_list_release);
            bool found = false;
            uasset_tagged_property_info tiles_info{};
            const std::uint32_t tag_count = uasset_tagged_property_list_count(list);
            for (std::uint32_t ordinal = 0U; ordinal < tag_count; ++ordinal) {
                uasset_tagged_property_info info{};
                const uasset_status get_status =
                    uasset_tagged_property_list_get(list, ordinal, &info, error);
                if (get_status != UASSET_OK) {
                    return get_status;
                }
                const libuasset::ValueResult<std::string> property_name =
                    libuasset::resolve_name_ref(source, {info.name.index, info.name.number});
                if (!property_name) {
                    return set_error(error, property_name.error());
                }
                if (*property_name != GTilesPropertyName) {
                    continue;
                }
                if (found) {
                    return tagged_error(
                        error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                        "Package contains multiple top-level Tiles properties; cannot choose one",
                        GSection);
                }
                found = true;
                tiles_info = info;
            }
            if (!found) {
                *out_tiles = new uasset_world_composition_tiles();
                return UASSET_OK;
            }
            const libuasset::ValueResult<std::string> root_type = libuasset::resolve_name_ref(
                source, {tiles_info.root_type.index, tiles_info.root_type.number});
            if (!root_type) {
                return set_error(error, root_type.error());
            }
            if (!libuasset::package_ascii_name_equal(*root_type, GArrayPropertyTypeName)) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "UWorldComposition Tiles property is not an ArrayProperty",
                                    GSection);
            }
            if (tiles_info.has_value_bytes == 0U) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition Tiles property has no serialized value "
                                    "bytes",
                                    GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(*target_export, payload)) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition export payload is unavailable", GSection);
            }
            if (tiles_info.value_offset > payload.size() ||
                tiles_info.value_size > payload.size() - tiles_info.value_offset) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition Tiles value exceeds its export payload",
                                    GSection);
            }
            const std::span<const std::uint8_t> value_bytes =
                payload.subspan(static_cast<std::size_t>(tiles_info.value_offset),
                                static_cast<std::size_t>(tiles_info.value_size));
            libuasset::BinaryReader reader(value_bytes, source.byte_swapped);
            libuasset::WorldCompositionTilesDecoded decoded;
            const libuasset::Status decode_status = libuasset::decode_world_composition_tiles(
                reader, GCurrentTileFlags, source.limits, decoded);
            if (!decode_status) {
                return set_error(error, decode_status.error());
            }
            if (reader.position() != value_bytes.size()) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition Tiles value has trailing bytes after the "
                                    "stored tile array",
                                    GSection);
            }
            std::unique_ptr<uasset_world_composition_tiles> handle =
                std::make_unique<uasset_world_composition_tiles>();
            handle->tiles.reserve(decoded.tiles.size());
            for (libuasset::WorldCompositionTileDecoded& tile : decoded.tiles) {
                uasset_world_composition_tile converted;
                converted.tile = std::move(tile);
                handle->tiles.push_back(std::move(converted));
            }
            *out_tiles = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected UWorldComposition package tile decode failure");
}
