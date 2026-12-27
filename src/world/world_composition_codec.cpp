// SPDX-License-Identifier: MPL-2.0

#include "world/world_composition_codec.h"

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_sections.h"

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
constexpr const char* GComponentPath = "tile.lod_count";
constexpr std::size_t GFieldsPerLod = 5U;
constexpr std::uint64_t GLodEntryBytes = 20U;
constexpr std::uint64_t GLodNameRefBytes = 8U;
constexpr std::uint32_t GMaxLodCount = 1U << 20;
constexpr std::uint32_t GMaxCompositionTiles = 1U << 20;
constexpr std::uint64_t GTileMinBytes = 76U;
constexpr std::uint64_t GTile3DExtraBytes = 4U;
constexpr std::uint64_t GTileHideParentExtraBytes = 8U;
constexpr std::uint32_t GKnownFlags = GWorldTileKnownFlags;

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

std::uint64_t minimum_tile_bytes(std::uint32_t flags) noexcept {
  std::uint64_t bytes = GTileMinBytes;
  if ((flags & GWorldTileFlagHas3DPosition) != 0U) {
    bytes += GTile3DExtraBytes;
  }
  if ((flags & GWorldTileFlagHasHideAndParent) != 0U) {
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

Status decode_composition_tile_impl(BinaryReader& reader, std::uint32_t flags,
                                    const ParseLimits& limits,
                                    WorldCompositionTileDecoded& decoded) {
  const std::size_t lod_limit = max_lod_count(limits);
  const bool has_3d = (flags & GWorldTileFlagHas3DPosition) != 0U;
  const bool has_hide_parent = (flags & GWorldTileFlagHasHideAndParent) != 0U;
  decoded = WorldCompositionTileDecoded{};
  decoded.has_3d_position = has_3d;
  Status status = reader.read_name_ref(decoded.package_name);
  if (!status) {
    return std::unexpected(status.error());
  }
  status = reader.read_i32(decoded.position_x);
  status = status ? reader.read_i32(decoded.position_y) : status;
  if (!status) {
    return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                             "World tile position is truncated",
                                             GDecodeSection));
  }
  if (has_3d) {
    status = reader.read_i32(decoded.position_z);
    if (!status) {
      return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                               "World tile Z position is truncated",
                                               GDecodeSection));
    }
  } else {
    decoded.position_z = 0;
  }
  for (std::size_t index = 0U; index < 6U; ++index) {
    float& bound = decoded.bounds[index];
    status = reader.read_f32(bound);
    if (!status) {
      return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                               "World tile bounds are truncated",
                                               GDecodeSection));
    }
  }
  ValueResult<FString> layer_name = reader.read_fstring(limits);
  if (!layer_name) {
    return std::unexpected(layer_name.error());
  }
  decoded.layer_name = layer_name->to_utf8();
  status = reader.read_i32(decoded.layer_reserved0);
  status = status ? reader.read_i32(decoded.layer_reserved1_x) : status;
  status = status ? reader.read_i32(decoded.layer_reserved1_y) : status;
  status = status ? reader.read_i32(decoded.layer_streaming_distance) : status;
  bool layer_streaming = false;
  status = status ? reader.read_bool32(layer_streaming) : status;
  if (!status) {
    return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                             "World tile layer fields are truncated",
                                             GDecodeSection));
  }
  decoded.layer_distance_streaming_enabled = layer_streaming;
  if (has_hide_parent) {
    bool hide = false;
    status = reader.read_bool32(hide);
    if (!status) {
      return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                               "World tile hide flag is truncated",
                                               GDecodeSection));
    }
    decoded.hide_in_tile_view = hide;
    ValueResult<FString> parent = reader.read_fstring(limits);
    if (!parent) {
      return std::unexpected(parent.error());
    }
    decoded.parent_name = parent->to_utf8();
  }
  std::int32_t lod_count = 0;
  status = reader.read_i32(lod_count);
  if (!status || lod_count < 0 || static_cast<std::uint32_t>(lod_count) > lod_limit) {
    return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                               "World tile LOD count is invalid", GDecodeSection,
                                               "tile.lod_count", lod_limit));
  }
  const std::uint64_t lod_bytes = static_cast<std::uint64_t>(lod_count) * GLodEntryBytes;
  if (lod_bytes > reader.remaining()) {
    return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                             "World tile LOD entries are truncated",
                                             GDecodeSection));
  }
  decoded.lod_words.reserve(static_cast<std::size_t>(lod_count) * GFieldsPerLod);
  for (std::int32_t index = 0; index < lod_count; ++index) {
    std::int32_t relative_streaming_distance = 0;
    std::uint32_t reserved_words[4] = {0U, 0U, 0U, 0U};
    status = reader.read_i32(relative_streaming_distance);
    status = status ? reader.read_u32(reserved_words[0]) : status;
    status = status ? reader.read_u32(reserved_words[1]) : status;
    status = status ? reader.read_u32(reserved_words[2]) : status;
    status = status ? reader.read_u32(reserved_words[3]) : status;
    if (!status) {
      return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                               "World tile LOD entry is truncated",
                                               GDecodeSection));
    }
    decoded.lod_words.push_back(static_cast<std::uint32_t>(relative_streaming_distance));
    for (const std::uint32_t word : reserved_words) {
      decoded.lod_words.push_back(word);
    }
  }
  decoded.lod_count = static_cast<std::uint32_t>(lod_count);
  status = reader.read_i32(decoded.z_order);
  if (!status) {
    return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                             "World tile ZOrder is truncated", GDecodeSection));
  }
  std::int32_t lod_name_count = 0;
  status = reader.read_i32(lod_name_count);
  if (!status || lod_name_count < 0 ||
      static_cast<std::uint32_t>(lod_name_count) > lod_limit) {
    return std::unexpected(bounded_limit_error(
        ErrorCategory::malformed_structure, "World composition LOD package count is invalid",
        GDecodeSection, "tile.lod_names", lod_limit));
  }
  const std::uint64_t lod_name_bytes =
      static_cast<std::uint64_t>(lod_name_count) * GLodNameRefBytes;
  if (lod_name_bytes > reader.remaining()) {
    return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                             "World composition LOD package names are truncated",
                                             GDecodeSection));
  }
  decoded.lod_names.reserve(static_cast<std::size_t>(lod_name_count));
  for (std::int32_t index = 0; index < lod_name_count; ++index) {
    NameRef name;
    status = reader.read_name_ref(name);
    if (!status) {
      return std::unexpected(composition_error(
          ErrorCategory::malformed_structure, "World composition LOD package name is truncated",
          GDecodeSection));
    }
    decoded.lod_names.push_back(name);
  }
  return {};
}

Status decode_tiles_impl(BinaryReader& reader, std::uint32_t flags, const ParseLimits& limits,
                         WorldCompositionTilesDecoded& decoded) {
  std::int32_t tile_count = 0;
  Status status = reader.read_i32(tile_count);
  const std::size_t max_tiles = max_composition_tiles(limits);
  if (!status || tile_count < 0 || static_cast<std::uint32_t>(tile_count) > max_tiles) {
    return std::unexpected(bounded_limit_error(ErrorCategory::malformed_structure,
                                               "World composition tile count is invalid",
                                               GDecodeSection, "composition.tiles", max_tiles));
  }
  const std::uint64_t needed = static_cast<std::uint64_t>(tile_count) * minimum_tile_bytes(flags);
  if (needed > reader.remaining()) {
    return std::unexpected(composition_error(ErrorCategory::malformed_structure,
                                             "World composition tile array is truncated",
                                             GDecodeSection));
  }
  decoded.tiles.reserve(static_cast<std::size_t>(tile_count));
  for (std::int32_t index = 0; index < tile_count; ++index) {
    WorldCompositionTileDecoded tile;
    status = decode_composition_tile_impl(reader, flags, limits, tile);
    if (!status) {
      return status;
    }
    decoded.tiles.push_back(std::move(tile));
  }
  return {};
}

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

Status validate_tile_for_encode(std::uint32_t flags, const WorldCompositionTileEncodeInput& input,
                                const ParseLimits& limits) {
  if ((flags & ~GKnownFlags) != 0U) {
    return std::unexpected(composition_error(
        ErrorCategory::unsupported_operation,
        "World composition tile gate flags contain unknown bits; older sub-gate ordinals "
        "and layouts are unspecified (specification U-006), only documented 2D/3D and "
        "hide/parent flags 0x1/0x2 are supported",
        GEncodeSection, "flags", "known=0x1|0x2"));
  }
  if (input.lod_count != input.lod_words.size() / GFieldsPerLod ||
      input.lod_words.size() % GFieldsPerLod != 0U) {
    return std::unexpected(composition_error(
        ErrorCategory::invalid_argument,
        "World composition tile lod_count disagrees with array", GEncodeSection,
        "info.lod_count"));
  }
  if (input.lod_count > bounded_entries(limits) ||
      input.lod_count > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
    return std::unexpected(composition_error(ErrorCategory::invalid_argument,
                                             "World composition LOD count exceeds limit",
                                             GEncodeSection, "info.lod_count",
                                             "maximum=1048576"));
  }
  if (input.lod_names.size() > bounded_entries(limits)) {
    return std::unexpected(composition_error(
        ErrorCategory::invalid_argument,
        "World composition LOD name count exceeds limit", GEncodeSection, "lod_names",
        "maximum=1048576"));
  }
  for (const NameRef& name : input.lod_names) {
    if (name.index < 0 || name.number < 0) {
      return std::unexpected(composition_error(
          ErrorCategory::invalid_argument, "World composition LOD name ref is negative",
          GEncodeSection, "lod_names"));
    }
  }
  const bool has_3d = (flags & GWorldTileFlagHas3DPosition) != 0U;
  const bool has_hide_parent = (flags & GWorldTileFlagHasHideAndParent) != 0U;
  if (!has_3d && input.position_z != 0) {
    return std::unexpected(composition_error(
        ErrorCategory::invalid_argument,
        "2D world composition tile gate cannot encode a nonzero Z position",
        GEncodeSection, "info.position_z"));
  }
  if (!has_hide_parent && (input.hide_in_tile_view || !input.parent_name.is_semantically_empty())) {
    return std::unexpected(composition_error(
        ErrorCategory::invalid_argument,
        "Hide/parent gate is disabled but hide flag or parent package name is present",
        GEncodeSection, "parent_name"));
  }
  const Status layer_valid = validate_fstring(input.layer_name, limits, "Layer.Name");
  if (!layer_valid) {
    return std::unexpected(layer_valid.error());
  }
  const Status parent_valid = validate_fstring(input.parent_name, limits, "ParentTilePackageName");
  if (!parent_valid) {
    return std::unexpected(parent_valid.error());
  }
  return {};
}

Status append_composition_tile(BinaryWriter& writer, std::uint32_t flags,
                               const WorldCompositionTileEncodeInput& input,
                               const ParseLimits& limits) {
  const Status valid = validate_tile_for_encode(flags, input, limits);
  if (!valid) {
    return std::unexpected(valid.error());
  }
  const bool has_3d = (flags & GWorldTileFlagHas3DPosition) != 0U;
  const bool has_hide_parent = (flags & GWorldTileFlagHasHideAndParent) != 0U;
  BinaryWriter staged(writer.byte_swapped());
  staged.write_name_ref(input.package_name);
  staged.write_i32(input.position_x);
  staged.write_i32(input.position_y);
  if (has_3d) {
    staged.write_i32(input.position_z);
  }
  for (std::size_t index = 0U; index < 6U; ++index) {
    staged.write_f32(input.bounds[index]);
  }
  Status written = staged.write_fstring(input.layer_name);
  if (!written) {
    return std::unexpected(written.error());
  }
  staged.write_i32(input.layer_reserved0);
  staged.write_i32(input.layer_reserved1_x);
  staged.write_i32(input.layer_reserved1_y);
  staged.write_i32(input.layer_streaming_distance);
  staged.write_bool32(input.layer_distance_streaming_enabled);
  if (has_hide_parent) {
    staged.write_bool32(input.hide_in_tile_view);
    written = staged.write_fstring(input.parent_name);
    if (!written) {
      return std::unexpected(written.error());
    }
  }
  staged.write_i32(static_cast<std::int32_t>(input.lod_count));
  for (std::size_t index = 0U; index < input.lod_count; ++index) {
    const std::size_t offset = index * GFieldsPerLod;
    staged.write_u32(input.lod_words[offset]);
    staged.write_u32(input.lod_words[offset + 1U]);
    staged.write_u32(input.lod_words[offset + 2U]);
    staged.write_u32(input.lod_words[offset + 3U]);
    staged.write_u32(input.lod_words[offset + 4U]);
  }
  staged.write_i32(input.z_order);
  staged.write_i32(static_cast<std::int32_t>(input.lod_names.size()));
  for (const NameRef& name : input.lod_names) {
    staged.write_name_ref(name);
  }
  writer.write_bytes(staged.view());
  return {};
}

} // namespace

Status decode_world_composition_tile(BinaryReader& reader, std::uint32_t flags,
                                     const ParseLimits& limits,
                                     WorldCompositionTileDecoded& out) {
  return decode_composition_tile_impl(reader, flags, limits, out);
}

Status decode_world_composition_tiles(BinaryReader& reader, std::uint32_t flags,
                                      const ParseLimits& limits,
                                      WorldCompositionTilesDecoded& out) {
  return decode_tiles_impl(reader, flags, limits, out);
}

ValueResult<WorldCompositionTileDecodeResult>
decode_world_composition_tile_wire(bool swapped, std::span<const std::uint8_t> bytes,
                                   std::uint32_t flags, const ParseLimits& limits) {
  BinaryReader reader(bytes, swapped);
  WorldCompositionTileDecodeResult result;
  const Status status = decode_composition_tile_impl(reader, flags, limits, result.tile);
  if (!status) {
    return std::unexpected(status.error());
  }
  result.consumed = static_cast<std::size_t>(reader.position());
  return result;
}

ValueResult<WorldCompositionTilesDecodeResult>
decode_world_composition_tiles_wire(bool swapped, std::span<const std::uint8_t> bytes,
                                    std::uint32_t flags, const ParseLimits& limits) {
  BinaryReader reader(bytes, swapped);
  WorldCompositionTilesDecodeResult result;
  const Status status = decode_tiles_impl(reader, flags, limits, result.tiles);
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
  BinaryWriter writer(swapped);
  const Status status = append_composition_tile(writer, flags, input, limits);
  if (!status) {
    return std::unexpected(status.error());
  }
  return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_world_composition_tiles(bool swapped, std::uint32_t flags,
                               std::span<const WorldCompositionTileEncodeInput> tiles,
                               const ParseLimits& limits) {
  if ((flags & ~GKnownFlags) != 0U) {
    return std::unexpected(composition_error(
        ErrorCategory::unsupported_operation,
        "World composition tile gate flags contain unknown bits; older sub-gate ordinals "
        "and layouts are unspecified (specification U-006), only documented 2D/3D and "
        "hide/parent flags 0x1/0x2 are supported",
        GEncodeSection, "flags", "known=0x1|0x2"));
  }
  if (tiles.size() > bounded_entries(limits) ||
      tiles.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
    return std::unexpected(composition_error(ErrorCategory::invalid_argument,
                                             "World composition tile count exceeds limit",
                                             GEncodeSection, "tile_count", "maximum=1048576"));
  }
  BinaryWriter writer(swapped);
  writer.write_i32(static_cast<std::int32_t>(tiles.size()));
  for (const WorldCompositionTileEncodeInput& tile : tiles) {
    const Status status = append_composition_tile(writer, flags, tile, limits);
    if (!status) {
      return std::unexpected(status.error());
    }
  }
  return writer.take_bytes();
}

ValueResult<std::vector<std::uint8_t>>
encode_world_tile_info_layout(const PackageFileVersion& versions, bool swapped,
                              const ParseLimits& limits, const WorldTileInfo& info) {
  if (versions.is_unversioned_native()) {
    return std::unexpected(make_error(ErrorCategory::unsupported_unversioned,
                                      "Unversioned packages are unsupported",
                                      "world-tile-info", 0U, "WorldTileInfoDataOffset",
                                      "versioned"));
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
  if (info.lod_info.size() >
      static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
    return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                      "World tile LOD list exceeds int32"));
  }
  if (info.lod_info.size() > limits.max_container_elements) {
    return std::unexpected(make_error(
        ErrorCategory::invalid_argument,
        "World tile LOD list exceeds configured limit", "world-tile-info", 0U, "LODInfo",
        "maximum=" + std::to_string(limits.max_container_elements)));
  }
  const auto validate_string = [&limits](const FString& value, const char* field) -> Status {
    if (value.encoded_as_zero_length && !value.is_semantically_empty()) {
      return std::unexpected(make_error(
          ErrorCategory::invalid_argument,
          std::string(field) + " is marked zero-length but carries non-empty contents",
          "world-tile-info", 0U, field, "zero-length-consistency"));
    }
    if (value.stored_character_units() > limits.max_string_characters) {
      return std::unexpected(make_error(
          ErrorCategory::invalid_argument,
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
  BinaryWriter staged(swapped);
  staged.write_i32(info.position_x);
  staged.write_i32(info.position_y);
  staged.write_i32(info.position_z);
  for (std::size_t index = 0U; index < 6U; ++index) {
    staged.write_f32(info.bounds[index]);
  }
  status = staged.write_fstring(info.layer.name);
  if (!status) {
    return std::unexpected(status.error());
  }
  staged.write_i32(info.layer.reserved0);
  staged.write_i32(info.layer.reserved1_x);
  staged.write_i32(info.layer.reserved1_y);
  staged.write_i32(info.layer.streaming_distance);
  staged.write_bool32(info.layer.distance_streaming_enabled);
  staged.write_bool32(info.hide_in_tile_view);
  status = staged.write_fstring(info.parent_tile_package_name);
  if (!status) {
    return std::unexpected(status.error());
  }
  staged.write_i32(static_cast<std::int32_t>(info.lod_info.size()));
  for (const WorldTileLodInfo& lod : info.lod_info) {
    staged.write_i32(lod.relative_streaming_distance);
    staged.write_f32(lod.reserved0);
    staged.write_f32(lod.reserved1);
    staged.write_i32(lod.reserved2);
    staged.write_i32(lod.reserved3);
  }
  staged.write_i32(info.z_order);
  if (staged.size() < GTileMinBytes) {
    return std::unexpected(make_error(
        ErrorCategory::internal_error, "World tile writer emitted a short section"));
  }
  return staged.take_bytes();
}

} // namespace libuasset
