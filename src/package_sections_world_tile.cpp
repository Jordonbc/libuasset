#include "package_sections.h"

#include <cstdint>
#include <string>
#include <utility>

#include "package_section_validation.h"
#include "section_parse_util.h"
#include "section_util.h"

namespace libuasset {

namespace {

/** Minimum fixed bytes of a world tile info section before variable strings. */
constexpr std::uint64_t kWorldTileMinSize = 76U;
/** Serialized size of one world tile LOD info entry. */
constexpr std::uint64_t kWorldTileLodEntrySize = 20U;

} // namespace

Status WorldTileInfoSection::read(BinaryReader& reader, std::int32_t section_offset,
                                  const PackageFileVersion& versions, std::uint64_t header_limit,
                                  const ParseLimits& limits, Diagnostics& diagnostics) {
    WorldTileInfoSection parsed;
    parsed.present = section_offset != 0;
    parsed.offset = static_cast<std::uint64_t>(section_offset < 0 ? 0 : section_offset);
    parsed.end_offset = parsed.offset;
    (void)diagnostics;
    if (!parsed.present) {
        *this = std::move(parsed);
        return {};
    }
    const Status offset_status = validate_section_field_offset(
        section_offset, header_limit, "world-tile-info", "WorldTileInfoDataOffset");
    if (!offset_status) {
        return offset_status;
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
            "world-tile-info", parsed.offset);
        error.path = "WorldTileInfoDataOffset";
        error.limit = "minimum-ue4=" + std::to_string(kCurrentUE4Version);
        return std::unexpected(std::move(error));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, parsed.offset, header_limit, "world-tile-info", kWorldTileMinSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    Status status = section_reader.read_i32(parsed.info.position_x);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(parsed.info.position_y);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(parsed.info.position_z);
    if (!status) {
        return status;
    }
    for (float& value : parsed.info.bounds) {
        status = section_reader.read_f32(value);
        if (!status) {
            return status;
        }
    }
    ValueResult<FString> layer_name = section_reader.read_fstring(limits);
    if (!layer_name) {
        return std::unexpected(layer_name.error());
    }
    parsed.info.layer.name = std::move(*layer_name);
    status = section_reader.read_i32(parsed.info.layer.reserved0);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(parsed.info.layer.reserved1_x);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(parsed.info.layer.reserved1_y);
    if (!status) {
        return status;
    }
    status = section_reader.read_i32(parsed.info.layer.streaming_distance);
    if (!status) {
        return status;
    }
    status = section_reader.read_bool32(parsed.info.layer.distance_streaming_enabled);
    if (!status) {
        return status;
    }
    status = section_reader.read_bool32(parsed.info.hide_in_tile_view);
    if (!status) {
        return status;
    }
    ValueResult<FString> parent_name = section_reader.read_fstring(limits);
    if (!parent_name) {
        return std::unexpected(parent_name.error());
    }
    parsed.info.parent_tile_package_name = std::move(*parent_name);
    std::int32_t lod_count = 0;
    status = read_bounded_collection_count(section_reader, lod_count, kWorldTileLodEntrySize,
                                           limits.max_container_elements, "world-tile-info");
    if (!status) {
        return status;
    }
    parsed.info.lod_info.resize(static_cast<std::size_t>(lod_count));
    for (WorldTileLodInfo& lod : parsed.info.lod_info) {
        status = section_reader.read_i32(lod.relative_streaming_distance);
        if (!status) {
            return status;
        }
        status = section_reader.read_f32(lod.reserved0);
        if (!status) {
            return status;
        }
        status = section_reader.read_f32(lod.reserved1);
        if (!status) {
            return status;
        }
        status = section_reader.read_i32(lod.reserved2);
        if (!status) {
            return status;
        }
        status = section_reader.read_i32(lod.reserved3);
        if (!status) {
            return status;
        }
    }
    status = section_reader.read_i32(parsed.info.z_order);
    if (!status) {
        return status;
    }
    parsed.end_offset = parsed.offset + section_reader.position();
    *this = std::move(parsed);
    return {};
}

} // namespace libuasset
