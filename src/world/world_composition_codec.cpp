// SPDX-License-Identifier: MPL-2.0

#include "world/world_composition_codec.h"

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package_sections.h"
#include "world/world_prefix_layout.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace libuasset {

Status validate_world_composition_flags(std::uint32_t flags) {
    if ((flags & ~GWorldTileKnownFlags) != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "World composition tile gate flags contain unknown bits",
                                          "world-composition"));
    }
    return {};
}

namespace {

constexpr const char* GDecodeSection = "world-composition";
constexpr const char* GEncodeSection = "world-serialization";
constexpr std::size_t GFieldsPerLod = 5U;
constexpr std::uint64_t GLodEntryBytes = 20U;
constexpr std::uint64_t GLodNameRefBytes = 8U;
constexpr std::uint32_t GMaxLodCount = 1U << 20;
constexpr std::uint32_t GMaxCompositionTiles = 1U << 20;
constexpr std::uint64_t GTileMinBytes = 76U;
constexpr std::uint64_t GTile3DExtraBytes = 4U;
constexpr std::uint64_t GTileHideParentExtraBytes = 8U;
constexpr std::size_t GBoundsCount = 6U;

/** Builds a structured error with optional path/limit. */
Error composition_error(ErrorCategory category, std::string message, const char* section,
                        const char* path = nullptr, const char* limit = nullptr) {
    Error error = make_error(category, std::move(message), section);
    if (path != nullptr) {
        error.path = path;
    }
    if (limit != nullptr) {
        error.limit = limit;
    }
    return error;
}

bool tile_has_3d(std::uint32_t flags) noexcept {
    return (flags & GWorldTileFlagHas3DPosition) != 0U;
}

bool tile_has_hide_parent(std::uint32_t flags) noexcept {
    return (flags & GWorldTileFlagHasHideAndParent) != 0U;
}

Error encode_unknown_flags_error() {
    return composition_error(
        ErrorCategory::unsupported_operation,
        "World composition tile gate flags contain unknown bits; older sub-gate ordinals "
        "and layouts are unspecified (specification U-006), only documented 2D/3D and "
        "hide/parent flags 0x1/0x2 are supported",
        GEncodeSection, "flags", "known=0x1|0x2");
}

std::uint64_t minimum_tile_bytes(std::uint32_t flags) noexcept {
    std::uint64_t bytes = GTileMinBytes;
    if (tile_has_3d(flags)) {
        bytes += GTile3DExtraBytes;
    }
    if (tile_has_hide_parent(flags)) {
        bytes += GTileHideParentExtraBytes;
    }
    return bytes;
}

std::size_t max_lod_count(const ParseLimits& limits) noexcept {
    return bounded_limit(effective_max_entries(limits), GMaxLodCount);
}

std::size_t max_composition_tiles(const ParseLimits& limits) noexcept {
    return bounded_limit(effective_max_entries(limits), GMaxCompositionTiles);
}

std::size_t bounded_entries(const ParseLimits& limits) noexcept {
    return bounded_limit(effective_max_entries(limits), GMaxLodCount);
}

struct TileWire {
    NameRef package_name{};
    std::int32_t position_x = 0;
    std::int32_t position_y = 0;
    std::int32_t position_z = 0;
    std::array<float, GBoundsCount> bounds{};
    FString layer_name;
    std::int32_t layer_reserved0 = 0;
    std::int32_t layer_reserved1_x = 0;
    std::int32_t layer_reserved1_y = 0;
    std::int32_t layer_streaming_distance = 0;
    std::uint32_t lod_count = 0U;
    bool layer_distance_streaming_enabled = false;
    bool hide_in_tile_view = false;
    FString parent_name;
    std::vector<std::uint32_t> lod_words;
    std::int32_t z_order = 0;
    std::vector<NameRef> lod_names;
};

Status validate_fstring(const FString& value, const ParseLimits& limits, const char* field) {
    if (value.encoded_as_zero_length && !value.is_semantically_empty()) {
        return std::unexpected(composition_error(
            ErrorCategory::malformed_property,
            std::string(field) + " canonical empty flag disagrees with non-empty payload",
            GEncodeSection, field, "consistent-fstring"));
    }
    const std::size_t units = value.stored_character_units();
    constexpr std::size_t GInt32Max =
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 1U;
    if (units > limits.max_string_characters || units > GInt32Max) {
        return std::unexpected(composition_error(ErrorCategory::malformed_property,
                                                 std::string(field) + " exceeds string limits",
                                                 GEncodeSection, field, "string-limit"));
    }
    return {};
}

template <typename Tile>
Status validate_tile_for_encode(std::uint32_t flags, const Tile& tile, const ParseLimits& limits) {
    if ((flags & ~GWorldTileKnownFlags) != 0U) {
        return std::unexpected(encode_unknown_flags_error());
    }
    if (tile.lod_count != tile.lod_words.size() / GFieldsPerLod ||
        tile.lod_words.size() % GFieldsPerLod != 0U) {
        return std::unexpected(
            composition_error(ErrorCategory::invalid_argument,
                              "World composition tile lod_count disagrees with array",
                              GEncodeSection, "info.lod_count"));
    }
    if (tile.lod_count > bounded_entries(limits) ||
        tile.lod_count > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(composition_error(
            ErrorCategory::invalid_argument, "World composition LOD count exceeds limit",
            GEncodeSection, "info.lod_count", "maximum=1048576"));
    }
    if (tile.lod_names.size() > bounded_entries(limits)) {
        return std::unexpected(composition_error(ErrorCategory::invalid_argument,
                                                 "World composition LOD name count exceeds limit",
                                                 GEncodeSection, "lod_names", "maximum=1048576"));
    }
    for (const NameRef& name : tile.lod_names) {
        if (name.index < 0 || name.number < 0) {
            return std::unexpected(composition_error(ErrorCategory::invalid_argument,
                                                     "World composition LOD name ref is negative",
                                                     GEncodeSection, "lod_names"));
        }
    }
    const bool has_3d = tile_has_3d(flags);
    const bool has_hide_parent = tile_has_hide_parent(flags);
    if (!has_3d && tile.position_z != 0) {
        return std::unexpected(
            composition_error(ErrorCategory::invalid_argument,
                              "2D world composition tile gate cannot encode a nonzero Z position",
                              GEncodeSection, "info.position_z"));
    }
    if (!has_hide_parent && (tile.hide_in_tile_view || !tile.parent_name.is_semantically_empty())) {
        return std::unexpected(composition_error(
            ErrorCategory::invalid_argument,
            "Hide/parent gate is disabled but hide flag or parent package name is present",
            GEncodeSection, "parent_name"));
    }
    const Status layer_valid = validate_fstring(tile.layer_name, limits, "Layer.Name");
    if (!layer_valid) {
        return std::unexpected(layer_valid.error());
    }
    const Status parent_valid = validate_fstring(tile.parent_name, limits, "ParentTilePackageName");
    if (!parent_valid) {
        return std::unexpected(parent_valid.error());
    }
    return {};
}

WorldCompositionTileDecoded from_wire(std::uint32_t flags, TileWire&& tile) {
    WorldCompositionTileDecoded decoded;
    decoded.package_name = tile.package_name;
    decoded.position_x = tile.position_x;
    decoded.position_y = tile.position_y;
    decoded.position_z = tile.position_z;
    decoded.bounds = tile.bounds;
    decoded.layer_name = tile.layer_name.to_utf8();
    decoded.layer_reserved0 = tile.layer_reserved0;
    decoded.layer_reserved1_x = tile.layer_reserved1_x;
    decoded.layer_reserved1_y = tile.layer_reserved1_y;
    decoded.layer_streaming_distance = tile.layer_streaming_distance;
    decoded.lod_count = tile.lod_count;
    decoded.layer_distance_streaming_enabled = tile.layer_distance_streaming_enabled;
    decoded.has_3d_position = tile_has_3d(flags);
    decoded.hide_in_tile_view = tile.hide_in_tile_view;
    decoded.parent_name = tile.parent_name.to_utf8();
    decoded.lod_words = std::move(tile.lod_words);
    decoded.z_order = tile.z_order;
    decoded.lod_names = std::move(tile.lod_names);
    return decoded;
}

template <SerializationArchive Archive, typename Tile>
Status transfer_tile(Archive& archive, std::uint32_t flags, const ParseLimits& limits,
                     Tile&& tile) {
    const bool has_3d = tile_has_3d(flags);
    const bool has_hide_parent = tile_has_hide_parent(flags);
    if constexpr (Archive::is_loading) {
        tile = TileWire{};
    } else {
        const Status valid = validate_tile_for_encode(flags, tile, limits);
        if (!valid) {
            return valid;
        }
    }
    Status status = archive.name_ref(tile.package_name);
    if (!status) {
        return status;
    }
    status = archive.i32(tile.position_x);
    status = status ? archive.i32(tile.position_y) : status;
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                     "World tile position is truncated",
                                                     GDecodeSection));
        } else {
            return status;
        }
    }
    if (has_3d) {
        status = archive.i32(tile.position_z);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                         "World tile Z position is truncated",
                                                         GDecodeSection));
            } else {
                return status;
            }
        }
    } else if constexpr (Archive::is_loading) {
        tile.position_z = 0;
    }
    for (std::size_t index = 0U; index < GBoundsCount; ++index) {
        status = archive.f32(tile.bounds[index]);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                         "World tile bounds are truncated",
                                                         GDecodeSection));
            } else {
                return status;
            }
        }
    }
    status = archive.fstring(tile.layer_name);
    if (!status) {
        return status;
    }
    status = archive.i32(tile.layer_reserved0);
    status = status ? archive.i32(tile.layer_reserved1_x) : status;
    status = status ? archive.i32(tile.layer_reserved1_y) : status;
    status = status ? archive.i32(tile.layer_streaming_distance) : status;
    status = status ? archive.bool32(tile.layer_distance_streaming_enabled) : status;
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                     "World tile layer fields are truncated",
                                                     GDecodeSection));
        } else {
            return status;
        }
    }
    if (has_hide_parent) {
        status = archive.bool32(tile.hide_in_tile_view);
        if (!status) {
            if constexpr (Archive::is_loading) {
                return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                         "World tile hide flag is truncated",
                                                         GDecodeSection));
            } else {
                return status;
            }
        }
        status = archive.fstring(tile.parent_name);
        if (!status) {
            return status;
        }
    }
    const std::size_t lod_limit = max_lod_count(limits);
    std::int32_t lod_count = 0;
    if constexpr (Archive::is_loading) {
        status = archive.i32(lod_count);
        if (!status || lod_count < 0 || static_cast<std::uint32_t>(lod_count) > lod_limit) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::malformed_structure, "World tile LOD count is invalid",
                GDecodeSection, "tile.lod_count", lod_limit));
        }
        const std::uint64_t lod_bytes = static_cast<std::uint64_t>(lod_count) * GLodEntryBytes;
        if (lod_bytes > archive.remaining()) {
            return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                     "World tile LOD entries are truncated",
                                                     GDecodeSection));
        }
        tile.lod_words.reserve(static_cast<std::size_t>(lod_count) * GFieldsPerLod);
    } else {
        lod_count = static_cast<std::int32_t>(tile.lod_count);
        status = archive.i32(lod_count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < lod_count; ++index) {
        if constexpr (Archive::is_loading) {
            std::int32_t relative_streaming_distance = 0;
            std::uint32_t reserved_words[4] = {0U, 0U, 0U, 0U};
            status = archive.i32(relative_streaming_distance);
            status = status ? archive.u32(reserved_words[0]) : status;
            status = status ? archive.u32(reserved_words[1]) : status;
            status = status ? archive.u32(reserved_words[2]) : status;
            status = status ? archive.u32(reserved_words[3]) : status;
            if (!status) {
                return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                         "World tile LOD entry is truncated",
                                                         GDecodeSection));
            }
            tile.lod_words.push_back(static_cast<std::uint32_t>(relative_streaming_distance));
            for (const std::uint32_t word : reserved_words) {
                tile.lod_words.push_back(word);
            }
        } else {
            const std::size_t offset = static_cast<std::size_t>(index) * GFieldsPerLod;
            status = archive.u32(tile.lod_words[offset]);
            status = status ? archive.u32(tile.lod_words[offset + 1U]) : status;
            status = status ? archive.u32(tile.lod_words[offset + 2U]) : status;
            status = status ? archive.u32(tile.lod_words[offset + 3U]) : status;
            status = status ? archive.u32(tile.lod_words[offset + 4U]) : status;
            if (!status) {
                return status;
            }
        }
    }
    if constexpr (Archive::is_loading) {
        tile.lod_count = static_cast<std::uint32_t>(lod_count);
    }
    status = archive.i32(tile.z_order);
    if (!status) {
        if constexpr (Archive::is_loading) {
            return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                     "World tile ZOrder is truncated",
                                                     GDecodeSection));
        } else {
            return status;
        }
    }
    std::int32_t lod_name_count = 0;
    if constexpr (Archive::is_loading) {
        status = archive.i32(lod_name_count);
        if (!status || lod_name_count < 0 ||
            static_cast<std::uint32_t>(lod_name_count) > lod_limit) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::malformed_structure,
                                    "World composition LOD package count is invalid",
                                    GDecodeSection, "tile.lod_names", lod_limit));
        }
        const std::uint64_t lod_name_bytes =
            static_cast<std::uint64_t>(lod_name_count) * GLodNameRefBytes;
        if (lod_name_bytes > archive.remaining()) {
            return std::unexpected(composition_error(
                ErrorCategory::malformed_structure,
                "World composition LOD package names are truncated", GDecodeSection));
        }
        tile.lod_names.reserve(static_cast<std::size_t>(lod_name_count));
    } else {
        lod_name_count = static_cast<std::int32_t>(tile.lod_names.size());
        status = archive.i32(lod_name_count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < lod_name_count; ++index) {
        if constexpr (Archive::is_loading) {
            NameRef name;
            status = archive.name_ref(name);
            if (!status) {
                return std::unexpected(composition_error(
                    ErrorCategory::malformed_structure,
                    "World composition LOD package name is truncated", GDecodeSection));
            }
            tile.lod_names.push_back(name);
        } else {
            status = archive.name_ref(tile.lod_names[static_cast<std::size_t>(index)]);
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

template <SerializationArchive Archive, typename Tiles>
Status transfer_tiles(Archive& archive, std::uint32_t flags, const ParseLimits& limits,
                      Tiles&& tiles) {
    std::int32_t tile_count = 0;
    Status status;
    if constexpr (Archive::is_loading) {
        status = archive.i32(tile_count);
        const std::size_t max_tiles = max_composition_tiles(limits);
        if (!status || tile_count < 0 || static_cast<std::uint32_t>(tile_count) > max_tiles) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::malformed_structure, "World composition tile count is invalid",
                GDecodeSection, "composition.tiles", max_tiles));
        }
        const std::uint64_t needed =
            static_cast<std::uint64_t>(tile_count) * minimum_tile_bytes(flags);
        if (needed > archive.remaining()) {
            return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                     "World composition tile array is truncated",
                                                     GDecodeSection));
        }
        tiles.clear();
        tiles.reserve(static_cast<std::size_t>(tile_count));
    } else {
        if ((flags & ~GWorldTileKnownFlags) != 0U) {
            return std::unexpected(encode_unknown_flags_error());
        }
        if (tiles.size() > bounded_entries(limits) ||
            tiles.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
            return std::unexpected(composition_error(
                ErrorCategory::invalid_argument, "World composition tile count exceeds limit",
                GEncodeSection, "tile_count", "maximum=1048576"));
        }
        tile_count = static_cast<std::int32_t>(tiles.size());
        status = archive.i32(tile_count);
        if (!status) {
            return status;
        }
    }
    for (std::int32_t index = 0; index < tile_count; ++index) {
        if constexpr (Archive::is_loading) {
            TileWire tile;
            status = transfer_tile(archive, flags, limits, tile);
            if (!status) {
                return status;
            }
            tiles.push_back(std::move(tile));
        } else {
            status = transfer_tile(archive, flags, limits, tiles[static_cast<std::size_t>(index)]);
            if (!status) {
                return status;
            }
        }
    }
    return {};
}

/** Decodes each tile directly into its final record, one tile at a time. */
Status decode_tile_records(LoadArchive& archive, std::uint32_t flags, const ParseLimits& limits,
                           std::vector<WorldCompositionTileDecoded>& tiles) {
    std::int32_t tile_count = 0;
    Status status = archive.i32(tile_count);
    const std::size_t max_tiles = max_composition_tiles(limits);
    if (!status || tile_count < 0 || static_cast<std::uint32_t>(tile_count) > max_tiles) {
        return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                                   "World composition tile count is invalid",
                                                   GDecodeSection, "composition.tiles", max_tiles));
    }
    const std::uint64_t needed = static_cast<std::uint64_t>(tile_count) * minimum_tile_bytes(flags);
    if (needed > archive.remaining()) {
        return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                                 "World composition tile array is truncated",
                                                 GDecodeSection));
    }
    tiles.clear();
    tiles.reserve(static_cast<std::size_t>(tile_count));
    for (std::int32_t index = 0; index < tile_count; ++index) {
        TileWire tile;
        status = transfer_tile(archive, flags, limits, tile);
        if (!status) {
            return status;
        }
        tiles.push_back(from_wire(flags, std::move(tile)));
    }
    return {};
}

} // namespace

Status decode_world_composition_tile(BinaryReader& reader, std::uint32_t flags,
                                     const ParseLimits& limits, WorldCompositionTileDecoded& out) {
    out = WorldCompositionTileDecoded{};
    SerializationContext context = world_prefix_layout::make_context(limits);
    LoadArchive archive(reader, context);
    TileWire tile;
    const Status status = transfer_tile(archive, flags, limits, tile);
    if (!status) {
        return status;
    }
    out = from_wire(flags, std::move(tile));
    return {};
}

Status decode_world_composition_tiles(BinaryReader& reader, std::uint32_t flags,
                                      const ParseLimits& limits,
                                      WorldCompositionTilesDecoded& out) {
    out = WorldCompositionTilesDecoded{};
    SerializationContext context = world_prefix_layout::make_context(limits);
    LoadArchive archive(reader, context);
    const Status status = decode_tile_records(archive, flags, limits, out.tiles);
    if (!status) {
        out = WorldCompositionTilesDecoded{};
        return status;
    }
    return {};
}

ValueResult<WorldCompositionTileDecodeResult>
decode_world_composition_tile_wire(bool swapped, std::span<const std::uint8_t> bytes,
                                   std::uint32_t flags, const ParseLimits& limits) {
    BinaryReader reader(bytes, swapped);
    SerializationContext context = world_prefix_layout::make_context(limits);
    LoadArchive archive(reader, context);
    WorldCompositionTileDecodeResult result;
    TileWire tile;
    const Status status = transfer_tile(archive, flags, limits, tile);
    if (!status) {
        return std::unexpected(status.error());
    }
    result.tile = from_wire(flags, std::move(tile));
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<WorldCompositionTilesDecodeResult>
decode_world_composition_tiles_wire(bool swapped, std::span<const std::uint8_t> bytes,
                                    std::uint32_t flags, const ParseLimits& limits) {
    BinaryReader reader(bytes, swapped);
    SerializationContext context = world_prefix_layout::make_context(limits);
    LoadArchive archive(reader, context);
    WorldCompositionTilesDecodeResult result;
    const Status status = decode_tile_records(archive, flags, limits, result.tiles.tiles);
    if (!status) {
        return std::unexpected(status.error());
    }
    result.consumed = static_cast<std::size_t>(reader.position());
    return result;
}

ValueResult<std::vector<std::uint8_t>>
encode_world_composition_tile(bool swapped, std::uint32_t flags,
                              const WorldCompositionTileEncodeInput& input,
                              const ParseLimits& limits) {
    SerializationContext context = world_prefix_layout::make_context(limits);
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, context);
    const Status status = transfer_tile(archive, flags, limits, input);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_world_composition_tiles(bool swapped, std::uint32_t flags,
                               std::span<const WorldCompositionTileEncodeInput> tiles,
                               const ParseLimits& limits) {
    SerializationContext context = world_prefix_layout::make_context(limits);
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, context);
    const Status status = transfer_tiles(archive, flags, limits, tiles);
    if (!status) {
        return std::unexpected(status.error());
    }
    return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_world_tile_info_layout(const PackageFileVersion& versions, bool swapped,
                              const ParseLimits& limits, const WorldTileInfo& info) {
    if (versions.is_unversioned_native()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_unversioned,
                                          "Unversioned packages are unsupported", "world-tile-info",
                                          0U, "WorldTileInfoDataOffset", "versioned"));
    }
    if (versions.ue4 < kCurrentUE4Version) {
        Error error = make_error(
            ErrorCategory::unsupported_operation,
            "World tile info is present for UE4 version " + std::to_string(versions.ue4) +
                ", but older sub-gates (VER_UE4_WORLD_LEVEL_INFO_UPDATED, "
                "VER_UE4_WORLD_LAYER_ENABLE_DISTANCE_STREAMING, "
                "VER_UE4_WORLD_LEVEL_INFO_LOD_LIST, VER_UE4_WORLD_LEVEL_INFO_ZORDER) and the "
                "legacy FIntPoint/WorldCompositionTile3DOffset path have no enumerated numeric "
                "ordinals in the specification; only the current UE4=522 layout is specified. "
                "PIE AbsolutePosition is not persisted in normal package files",
            "world-tile-info", 0U);
        error.path = "WorldTileInfoDataOffset";
        error.limit = "minimum-ue4=" + std::to_string(kCurrentUE4Version);
        error.no_output = true;
        return std::unexpected(error);
    }
    if (versions.ue4 > kMaxSupportedUE4Version) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "World tile info writer supports only the UE4=522 layout; stored UE4 version " +
                std::to_string(versions.ue4) + " is newer",
            "world-tile-info", 0U, "WorldTileInfoDataOffset",
            "maximum=" + std::to_string(kMaxSupportedUE4Version)));
    }
    if (info.lod_info.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "World tile LOD list exceeds int32"));
    }
    if (info.lod_info.size() > limits.max_container_elements) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "World tile LOD list exceeds configured limit", "world-tile-info", 0U,
                       "LODInfo", "maximum=" + std::to_string(limits.max_container_elements)));
    }
    const auto validate_string = [&limits](const FString& value, const char* field) -> Status {
        if (value.encoded_as_zero_length && !value.is_semantically_empty()) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                std::string(field) + " is marked zero-length but carries non-empty contents",
                "world-tile-info", 0U, field, "zero-length-consistency"));
        }
        if (value.stored_character_units() > limits.max_string_characters) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           std::string(field) + " stored length exceeds configured string limit",
                           "world-tile-info", 0U, field,
                           "maximum=" + std::to_string(limits.max_string_characters)));
        }
        return {};
    };
    Status status = validate_string(info.layer.name, "Layer.Name");
    if (!status) {
        return std::unexpected(status.error());
    }
    status = validate_string(info.parent_tile_package_name, "ParentTilePackageName");
    if (!status) {
        return std::unexpected(status.error());
    }
    SerializationContext context = world_prefix_layout::make_context(limits);
    BinaryWriter writer(swapped);
    SaveArchive archive(writer, context);
    status = archive.i32(info.position_x);
    status = status ? archive.i32(info.position_y) : status;
    status = status ? archive.i32(info.position_z) : status;
    for (std::size_t index = 0U; status && index < GBoundsCount; ++index) {
        status = archive.f32(info.bounds[index]);
    }
    if (status) {
        status = archive.fstring(info.layer.name);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    status = archive.i32(info.layer.reserved0);
    status = status ? archive.i32(info.layer.reserved1_x) : status;
    status = status ? archive.i32(info.layer.reserved1_y) : status;
    status = status ? archive.i32(info.layer.streaming_distance) : status;
    status = status ? archive.bool32(info.layer.distance_streaming_enabled) : status;
    status = status ? archive.bool32(info.hide_in_tile_view) : status;
    if (status) {
        status = archive.fstring(info.parent_tile_package_name);
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    status = archive.i32(static_cast<std::int32_t>(info.lod_info.size()));
    for (const WorldTileLodInfo& lod : info.lod_info) {
        if (!status) {
            return std::unexpected(status.error());
        }
        status = archive.i32(lod.relative_streaming_distance);
        status = status ? archive.f32(lod.reserved0) : status;
        status = status ? archive.f32(lod.reserved1) : status;
        status = status ? archive.i32(lod.reserved2) : status;
        status = status ? archive.i32(lod.reserved3) : status;
    }
    status = status ? archive.i32(info.z_order) : status;
    if (!status) {
        return std::unexpected(status.error());
    }
    if (writer.size() < GTileMinBytes) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "World tile writer emitted a short section"));
    }
    return writer.take_bytes();
}

} // namespace libuasset
