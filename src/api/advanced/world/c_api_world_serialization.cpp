// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_serialization.h>

#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_error_guard.h"
#include "api/common/c_api_internal.h"
#include "core/parse_limits.h"
#include "package/package_sections.h"
#include "world/world_composition_codec.h"
#include "world/world_encode_codec.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;

namespace {

constexpr const char* GSection = "world-serialization";
constexpr std::size_t GMaxCompositionEntries = 1U << 20;

uasset_status report(uasset_error* error, const Error& source) {
    return set_error(error, source);
}

/** Fills a public error using only fixed-size, allocation-free field copies. */
uasset_status fixed_error(uasset_error* error, uasset_status status, const char* message,
                          const char* path, const char* limit) noexcept {
    set_bounded_error(error, status, message != nullptr ? message : "", GSection);
    if (error != nullptr && path != nullptr) {
        copy_c_string(error->path, sizeof(error->path), path);
    }
    if (error != nullptr && limit != nullptr) {
        copy_c_string(error->limit, sizeof(error->limit), limit);
    }
    return status;
}

uasset_status invalid(uasset_error* error, const char* message, const char* path = nullptr,
                      const char* limit = nullptr) noexcept {
    return fixed_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, path, limit);
}

uasset_status unsupported(uasset_error* error, const char* message, const char* path = nullptr,
                          const char* limit = nullptr) noexcept {
    return fixed_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION, message, path, limit);
}

/** Converts one public owned FString into internal raw form; NULL is canonical empty. */
Status from_public_fstring(const uasset_fstring_value* value, FString& out) {
    if (copy_public_fstring(value, out, GSection, nullptr) != UASSET_OK) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Invalid FString value", GSection));
    }
    return {};
}

uasset_status copy_output(const std::vector<std::uint8_t>& bytes, uint8_t** out_data,
                          size_t* out_size, uasset_error* error) {
    return publish_uasset_bytes(bytes, out_data, out_size, "Output allocation failed", GSection,
                                error);
}

size_t bounded_entries() noexcept {
    return bounded_limit(effective_max_entries(ParseLimits{}), GMaxCompositionEntries);
}

bool valid_swapped(uint8_t swapped) noexcept {
    return swapped <= 1U;
}

/** Fills one C-neutral composition encode input from the public descriptor fields. */
WorldCompositionTileEncodeInput
make_composition_encode_input(uasset_name_ref package_name, const uasset_world_tile_info_data& info,
                              const uasset_world_tile_lod_info* lods, size_t lod_count,
                              const uasset_name_ref* lod_names, size_t lod_name_count,
                              FString layer, FString parent) {
    WorldCompositionTileEncodeInput input;
    input.package_name = NameRef{package_name.index, package_name.number};
    input.position_x = info.position_x;
    input.position_y = info.position_y;
    input.position_z = info.position_z;
    for (size_t index = 0U; index < 6U; ++index) {
        input.bounds[index] = info.bounds[index];
    }
    input.layer_name = std::move(layer);
    input.parent_name = std::move(parent);
    input.layer_reserved0 = info.layer_reserved0;
    input.layer_reserved1_x = info.layer_reserved1_x;
    input.layer_reserved1_y = info.layer_reserved1_y;
    input.layer_streaming_distance = info.layer_streaming_distance;
    input.layer_distance_streaming_enabled = info.layer_distance_streaming_enabled != 0U;
    input.z_order = info.z_order;
    input.lod_count = static_cast<std::uint32_t>(lod_count);
    input.has_3d_position = info.has_3d_position != 0U;
    input.hide_in_tile_view = info.hide_in_tile_view != 0U;
    input.lod_words.reserve(lod_count * 5U);
    for (size_t index = 0U; index < lod_count; ++index) {
        input.lod_words.push_back(
            static_cast<std::uint32_t>(lods[index].relative_streaming_distance));
        input.lod_words.push_back(std::bit_cast<std::uint32_t>(lods[index].reserved0));
        input.lod_words.push_back(std::bit_cast<std::uint32_t>(lods[index].reserved1));
        input.lod_words.push_back(static_cast<std::uint32_t>(lods[index].reserved2));
        input.lod_words.push_back(static_cast<std::uint32_t>(lods[index].reserved3));
    }
    input.lod_names.reserve(lod_name_count);
    for (size_t index = 0U; index < lod_name_count; ++index) {
        input.lod_names.push_back(NameRef{lod_names[index].index, lod_names[index].number});
    }
    return input;
}

uasset_status convert_descriptor_tile(const uasset_world_composition_tile_desc& tile,
                                      FString& layer, FString& parent, uasset_error* error) {
    if (tile.struct_size != sizeof(uasset_world_composition_tile_desc) || tile.reserved != 0U) {
        return invalid(error, "Invalid uasset_world_composition_tile_desc struct_size", "tile");
    }
    if (tile.info.struct_size != sizeof(uasset_world_tile_info_data)) {
        return invalid(error, "Invalid uasset_world_tile_info_data struct_size",
                       "tile.info.struct_size");
    }
    if (tile.lod_count != static_cast<std::size_t>(tile.info.lod_count)) {
        return invalid(error, "World composition tile lod_count disagrees with array",
                       "tile.lod_count");
    }
    if (tile.lod_count > bounded_entries() ||
        tile.lod_count > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
        return invalid(error, "World composition LOD count exceeds limit", "tile.lod_count",
                       "maximum=1048576");
    }
    if (tile.lod_count != 0U && tile.lods == nullptr) {
        return invalid(error, "Missing world composition LOD array", "tile.lods");
    }
    for (size_t index = 0U; index < tile.lod_count; ++index) {
        if (tile.lods[index].struct_size != sizeof(uasset_world_tile_lod_info)) {
            return invalid(error, "Invalid uasset_world_tile_lod_info struct_size", "tile.lods");
        }
    }
    if (tile.lod_name_count != 0U && tile.lod_names == nullptr) {
        return invalid(error, "Missing world composition LOD name array", "tile.lod_names");
    }
    if (tile.lod_name_count > bounded_entries()) {
        return invalid(error, "World composition LOD name count exceeds limit", "tile.lod_names",
                       "maximum=1048576");
    }
    for (size_t index = 0U; index < tile.lod_name_count; ++index) {
        if (tile.lod_names[index].index < 0 || tile.lod_names[index].number < 0) {
            return invalid(error, "World composition LOD name ref is negative", "tile.lod_names");
        }
    }
    if (tile.info.layer_distance_streaming_enabled > 1U || tile.info.hide_in_tile_view > 1U) {
        return invalid(error, "World tile boolean fields must be 0 or 1", "tile.info.booleans");
    }
    const Status layer_status = from_public_fstring(tile.layer_name, layer);
    if (!layer_status) {
        return report(error, layer_status.error());
    }
    const Status parent_status = from_public_fstring(tile.parent_name, parent);
    if (!parent_status) {
        return report(error, parent_status.error());
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_encode_world_tile_info(
    const uasset_package* package, const uasset_world_tile_info* info,
    const uasset_fstring_value* layer_name, const uasset_fstring_value* parent_tile_package_name,
    const uasset_world_tile_lod_info* lods, size_t lod_count, uint8_t** out_data, size_t* out_size,
    uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected world tile info encode failure", [&]() -> uasset_status {
            if (package == nullptr || info == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Package, info and outputs are required");
            }
            if (info->struct_size != sizeof(uasset_world_tile_info)) {
                return invalid(error, "Invalid uasset_world_tile_info struct_size",
                               "info.struct_size");
            }
            if (lod_count > package->package.limits.max_container_elements ||
                lod_count > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid(error, "World tile info LOD count exceeds limit", "info.lod_count");
            }
            if (info->lod_count != lod_count) {
                return invalid(error, "World tile info lod_count disagrees with supplied array",
                               "info.lod_count");
            }
            if (lod_count != 0U && lods == nullptr) {
                return invalid(error, "Missing world tile LOD array", "lods");
            }
            for (size_t index = 0U; index < lod_count; ++index) {
                if (lods[index].struct_size != sizeof(uasset_world_tile_lod_info)) {
                    return invalid(error, "Invalid uasset_world_tile_lod_info struct_size",
                                   "lods.struct_size");
                }
            }
            FString layer;
            FString parent;
            Status converted = from_public_fstring(layer_name, layer);
            if (!converted) {
                return report(error, converted.error());
            }
            converted = from_public_fstring(parent_tile_package_name, parent);
            if (!converted) {
                return report(error, converted.error());
            }
            WorldTileInfo section_info;
            section_info.position_x = info->position_x;
            section_info.position_y = info->position_y;
            section_info.position_z = info->position_z;
            for (size_t index = 0U; index < 6U; ++index) {
                section_info.bounds[index] = info->bounds[index];
            }
            section_info.layer.name = std::move(layer);
            section_info.layer.reserved0 = info->layer_reserved0;
            section_info.layer.reserved1_x = info->layer_reserved1_x;
            section_info.layer.reserved1_y = info->layer_reserved1_y;
            section_info.layer.streaming_distance = info->layer_streaming_distance;
            section_info.layer.distance_streaming_enabled =
                info->layer_distance_streaming_enabled != 0U;
            section_info.hide_in_tile_view = info->hide_in_tile_view != 0U;
            section_info.parent_tile_package_name = std::move(parent);
            section_info.z_order = info->z_order;
            section_info.lod_info.reserve(lod_count);
            for (size_t index = 0U; index < lod_count; ++index) {
                WorldTileLodInfo lod;
                lod.relative_streaming_distance = lods[index].relative_streaming_distance;
                lod.reserved0 = lods[index].reserved0;
                lod.reserved1 = lods[index].reserved1;
                lod.reserved2 = lods[index].reserved2;
                lod.reserved3 = lods[index].reserved3;
                section_info.lod_info.push_back(lod);
            }
            ValueResult<std::vector<std::uint8_t>> encoded = encode_world_tile_info_layout(
                package->package.summary.versions, package->package.byte_swapped,
                package->package.limits, section_info);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}

uasset_status uasset_world_composition_tile_encode(
    uint8_t swapped, uint32_t flags, uasset_name_ref package_name,
    const uasset_world_tile_info_data* info, const uasset_fstring_value* layer_name,
    const uasset_fstring_value* parent_name, const uasset_world_tile_lod_info* lods,
    size_t lod_count, const uasset_name_ref* lod_names, size_t lod_name_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected world composition tile encode failure",
        [&]() -> uasset_status {
            if (!valid_swapped(swapped) || info == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Byte order, info and outputs are required");
            }
            if ((flags & ~GWorldTileKnownFlags) != 0U) {
                return unsupported(
                    error,
                    "World composition tile gate flags contain unknown bits; older sub-gate "
                    "ordinals and layouts are unspecified (specification U-006), only documented "
                    "2D/3D and hide/parent flags 0x1/0x2 are supported",
                    "flags", "known=0x1|0x2");
            }
            if (info->struct_size != sizeof(uasset_world_tile_info_data)) {
                return invalid(error, "Invalid uasset_world_tile_info_data struct_size",
                               "info.struct_size");
            }
            if (lod_count > bounded_entries() ||
                lod_count > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid(error, "World composition LOD count exceeds limit", "info.lod_count",
                               "maximum=1048576");
            }
            if (lod_count != static_cast<std::size_t>(info->lod_count)) {
                return invalid(error, "World composition tile lod_count disagrees with array",
                               "info.lod_count");
            }
            if (lod_count != 0U && lods == nullptr) {
                return invalid(error, "Missing world composition LOD array", "lods");
            }
            for (size_t index = 0U; index < lod_count; ++index) {
                if (lods[index].struct_size != sizeof(uasset_world_tile_lod_info)) {
                    return invalid(error, "Invalid uasset_world_tile_lod_info struct_size",
                                   "lods.struct_size");
                }
            }
            if (lod_name_count != 0U && lod_names == nullptr) {
                return invalid(error, "Missing world composition LOD name array", "lod_names");
            }
            if (lod_name_count > bounded_entries()) {
                return invalid(error, "World composition LOD name count exceeds limit", "lod_names",
                               "maximum=1048576");
            }
            for (size_t index = 0U; index < lod_name_count; ++index) {
                if (lod_names[index].index < 0 || lod_names[index].number < 0) {
                    return invalid(error, "World composition LOD name ref is negative",
                                   "lod_names");
                }
            }
            if (info->layer_distance_streaming_enabled > 1U || info->hide_in_tile_view > 1U) {
                return invalid(error, "World tile boolean fields must be 0 or 1", "info.booleans");
            }
            const bool has_3d = (flags & GWorldTileFlagHas3DPosition) != 0U;
            const bool has_hide_parent = (flags & GWorldTileFlagHasHideAndParent) != 0U;
            if (!has_3d && info->position_z != 0) {
                return invalid(error,
                               "2D world composition tile gate cannot encode a nonzero Z position",
                               "info.position_z");
            }
            FString layer;
            FString parent;
            Status converted = from_public_fstring(layer_name, layer);
            if (!converted) {
                return report(error, converted.error());
            }
            converted = from_public_fstring(parent_name, parent);
            if (!converted) {
                return report(error, converted.error());
            }
            if (!has_hide_parent &&
                (info->hide_in_tile_view != 0U || !parent.is_semantically_empty())) {
                return invalid(
                    error,
                    "Hide/parent gate is disabled but hide flag or parent package name is present",
                    "parent_name");
            }
            WorldCompositionTileEncodeInput input =
                make_composition_encode_input(package_name, *info, lods, lod_count, lod_names,
                                              lod_name_count, std::move(layer), std::move(parent));
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_world_composition_tile(swapped != 0U, flags, input, ParseLimits{});
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}

uasset_status uasset_world_composition_tiles_encode(uint8_t swapped, uint32_t flags,
                                                    const uasset_world_composition_tile_desc* tiles,
                                                    size_t tile_count, uint8_t** out_data,
                                                    size_t* out_size, uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected world composition tiles encode failure",
        [&]() -> uasset_status {
            if (!valid_swapped(swapped) || out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Byte order and outputs are required");
            }
            if ((flags & ~GWorldTileKnownFlags) != 0U) {
                return unsupported(
                    error,
                    "World composition tile gate flags contain unknown bits; older sub-gate "
                    "ordinals and layouts are unspecified (specification U-006), only documented "
                    "2D/3D and hide/parent flags 0x1/0x2 are supported",
                    "flags", "known=0x1|0x2");
            }
            if (tile_count != 0U && tiles == nullptr) {
                return invalid(error, "Missing composition tile array", "tiles");
            }
            if (tile_count > bounded_entries() ||
                tile_count > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid(error, "World composition tile count exceeds limit", "tile_count",
                               "maximum=1048576");
            }
            std::vector<WorldCompositionTileEncodeInput> inputs;
            inputs.reserve(tile_count);
            const bool has_3d = (flags & GWorldTileFlagHas3DPosition) != 0U;
            const bool has_hide_parent = (flags & GWorldTileFlagHasHideAndParent) != 0U;
            for (size_t index = 0U; index < tile_count; ++index) {
                const uasset_world_composition_tile_desc& tile = tiles[index];
                FString layer;
                FString parent;
                const uasset_status checked = convert_descriptor_tile(tile, layer, parent, error);
                if (checked != UASSET_OK) {
                    return checked;
                }
                if (!has_3d && tile.info.position_z != 0) {
                    return invalid(
                        error, "2D world composition tile gate cannot encode a nonzero Z position",
                        "tile.info.position_z");
                }
                if (!has_hide_parent &&
                    (tile.info.hide_in_tile_view != 0U || !parent.is_semantically_empty())) {
                    return invalid(error,
                                   "Hide/parent gate is disabled but hide flag or parent package "
                                   "name is present",
                                   "tile.parent_name");
                }
                inputs.push_back(make_composition_encode_input(
                    tile.package_name, tile.info, tile.lods, tile.lod_count, tile.lod_names,
                    tile.lod_name_count, std::move(layer), std::move(parent)));
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_world_composition_tiles(swapped != 0U, flags, inputs, ParseLimits{});
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}

uasset_status uasset_level_native_actors_encode(uint8_t swapped, const int32_t* actor_refs,
                                                size_t actor_count, uint8_t legacy_trans_array,
                                                uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected ULevel actors encode failure", [&]() -> uasset_status {
            if (!valid_swapped(swapped) || out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Byte order and outputs are required");
            }
            if (legacy_trans_array != 0U) {
                return unsupported(
                    error,
                    "Legacy ULevel TTransArray form is not specified for writing; only the "
                    "documented TArray layout is available",
                    "legacy_trans_array");
            }
            if (actor_count != 0U && actor_refs == nullptr) {
                return invalid(error, "Missing actor reference array", "actor_refs");
            }
            if (actor_count > bounded_entries() ||
                actor_count > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid(error, "ULevel actor count exceeds limit", "actor_count");
            }
            const std::span<const int32_t> refs =
                actor_refs == nullptr ? std::span<const int32_t>()
                                      : std::span<const int32_t>(actor_refs, actor_count);
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_level_native_actors(swapped != 0U, refs);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}

uasset_status uasset_actor_instance_guid_encode(uint8_t swapped, const uint32_t* guid_words,
                                                uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected GUID encode failure", [&]() -> uasset_status {
            if (!valid_swapped(swapped) || guid_words == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Byte order, GUID words and outputs are required");
            }
            std::array<std::uint32_t, 8> words{};
            for (std::size_t index = 0U; index < words.size(); ++index) {
                words[index] = guid_words[index];
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_actor_instance_guid(swapped != 0U, words);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}

uasset_status uasset_level_instance_actor_guid_encode(uint8_t swapped, const uint32_t* guid_words,
                                                      uint8_t** out_data, size_t* out_size,
                                                      uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected GUID encode failure", [&]() -> uasset_status {
            if (!valid_swapped(swapped) || guid_words == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Byte order, GUID words and outputs are required");
            }
            const std::array<std::uint32_t, 4> words{guid_words[0], guid_words[1], guid_words[2],
                                                     guid_words[3]};
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_level_instance_actor_guid(swapped != 0U, words);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}

uasset_status uasset_wp_data_layer_names_encode(uint8_t swapped, uint8_t flag,
                                                const uasset_name_ref* names, size_t count,
                                                uint8_t** out_data, size_t* out_size,
                                                uasset_error* error) {
    return guard_c_api_operation(
        error, GSection, "Unexpected FDataLayerInstanceNames encode failure",
        [&]() -> uasset_status {
            if (!valid_swapped(swapped) || out_data == nullptr || out_size == nullptr) {
                return invalid(error, "Byte order and outputs are required");
            }
            if (flag > 1U) {
                return invalid(error, "FDataLayerInstanceNames flag must be 0 or 1", "flag");
            }
            if (count != 0U && names == nullptr) {
                return invalid(error, "Missing data layer name array", "names");
            }
            if (count > bounded_entries() ||
                count > static_cast<size_t>(std::numeric_limits<std::int32_t>::max())) {
                return invalid(error, "Data layer name count exceeds limit", "count");
            }
            std::vector<NameRef> refs;
            refs.reserve(count);
            for (size_t index = 0U; index < count; ++index) {
                refs.push_back(NameRef{names[index].index, names[index].number});
            }
            ValueResult<std::vector<std::uint8_t>> encoded =
                encode_wp_data_layer_names(swapped != 0U, flag != 0U, refs);
            if (!encoded) {
                return set_error(error, encoded.error());
            }
            return copy_output(*encoded, out_data, out_size, error);
        });
}
