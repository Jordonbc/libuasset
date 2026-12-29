// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "format/binary_io.h"
#include "package/package_sections.h"
#include "package/package_tables.h"

namespace libuasset {

struct WorldCompositionTileDecoded {
    NameRef package_name{};
    std::int32_t position_x = 0;
    std::int32_t position_y = 0;
    std::int32_t position_z = 0;
    std::array<float, 6> bounds{};
    std::string layer_name;
    std::int32_t layer_reserved0 = 0;
    std::int32_t layer_reserved1_x = 0;
    std::int32_t layer_reserved1_y = 0;
    std::int32_t layer_streaming_distance = 0;
    std::uint32_t lod_count = 0U;
    bool layer_distance_streaming_enabled = false;
    bool has_3d_position = false;
    bool hide_in_tile_view = false;
    std::string parent_name;
    std::vector<std::uint32_t> lod_words;
    std::int32_t z_order = 0;
    std::vector<NameRef> lod_names;
};

struct WorldCompositionTilesDecoded {
    std::vector<WorldCompositionTileDecoded> tiles;
};

struct WorldCompositionTileDecodeResult {
    WorldCompositionTileDecoded tile;
    std::size_t consumed = 0U;
};

struct WorldCompositionTilesDecodeResult {
    WorldCompositionTilesDecoded tiles;
    std::size_t consumed = 0U;
};

struct WorldCompositionTileEncodeInput {
    NameRef package_name{};
    std::int32_t position_x = 0;
    std::int32_t position_y = 0;
    std::int32_t position_z = 0;
    std::array<float, 6> bounds{};
    FString layer_name;
    FString parent_name;
    std::int32_t layer_reserved0 = 0;
    std::int32_t layer_reserved1_x = 0;
    std::int32_t layer_reserved1_y = 0;
    std::int32_t layer_streaming_distance = 0;
    bool layer_distance_streaming_enabled = false;
    std::int32_t z_order = 0;
    std::uint32_t lod_count = 0U;
    bool has_3d_position = false;
    bool hide_in_tile_view = false;
    std::vector<std::uint32_t> lod_words;
    std::vector<NameRef> lod_names;
};

/** Gate flags for the current FWorldCompositionTile layout. */
inline constexpr std::uint32_t GWorldTileFlagHas3DPosition = 0x1U;
inline constexpr std::uint32_t GWorldTileFlagHasHideAndParent = 0x2U;
inline constexpr std::uint32_t GWorldTileKnownFlags =
    GWorldTileFlagHas3DPosition | GWorldTileFlagHasHideAndParent;

/** Validates public tile gate flags; unknown bits are invalid. */
Status validate_world_composition_flags(std::uint32_t flags);

/** Decodes one FWorldCompositionTile from reader state. */
Status decode_world_composition_tile(BinaryReader& reader, std::uint32_t flags,
                                     const ParseLimits& limits, WorldCompositionTileDecoded& out);

/** Decodes a persisted TArray<FWorldCompositionTile>. */
Status decode_world_composition_tiles(BinaryReader& reader, std::uint32_t flags,
                                      const ParseLimits& limits, WorldCompositionTilesDecoded& out);

/** Decodes one standalone FWorldCompositionTile wire region. */
ValueResult<WorldCompositionTileDecodeResult>
decode_world_composition_tile_wire(bool swapped, std::span<const std::uint8_t> bytes,
                                   std::uint32_t flags, const ParseLimits& limits);

/** Decodes one standalone TArray<FWorldCompositionTile> wire region. */
ValueResult<WorldCompositionTilesDecodeResult>
decode_world_composition_tiles_wire(bool swapped, std::span<const std::uint8_t> bytes,
                                    std::uint32_t flags, const ParseLimits& limits);

/** Encodes one FWorldCompositionTile using explicit gate flags. */
ValueResult<std::vector<std::uint8_t>>
encode_world_composition_tile(bool swapped, std::uint32_t flags,
                              const WorldCompositionTileEncodeInput& input,
                              const ParseLimits& limits);

/** Encodes a persisted TArray<FWorldCompositionTile>. */
ValueResult<std::vector<std::uint8_t>>
encode_world_composition_tiles(bool swapped, std::uint32_t flags,
                               std::span<const WorldCompositionTileEncodeInput> tiles,
                               const ParseLimits& limits);

/** Encodes a complete current-layout WorldTileInfo section. */
ValueResult<std::vector<std::uint8_t>>
encode_world_tile_info_layout(const PackageFileVersion& versions, bool swapped,
                              const ParseLimits& limits, const WorldTileInfo& info);

} // namespace libuasset
