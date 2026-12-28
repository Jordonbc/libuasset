// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>

#include "format/section_parse_util.h"
#include "format/section_util.h"
#include "package/package_section_validation.h"

namespace libuasset {

namespace {

/** Minimum fixed bytes of a world tile info section before variable strings. */
constexpr std::uint64_t GWorldTileMinSize = 76U;
/** Serialized size of one world tile LOD info entry. */
constexpr std::uint64_t GWorldTileLodEntrySize = 20U;
constexpr const char* GWorldTileSection = "world-tile-info";
constexpr const char* GWorldTileOffsetPath = "WorldTileInfoDataOffset";

/** Builds the precise unsupported-gate diagnostic for older UE4 layouts. */
Error world_tile_older_gate_error(const PackageFileVersion& versions, std::uint64_t offset) {
    Error error = make_error(
        ErrorCategory::unsupported_operation,
        "World tile info is present for UE4 version " + std::to_string(versions.ue4) +
            ", but older sub-gates (VER_UE4_WORLD_LEVEL_INFO_UPDATED, "
            "VER_UE4_WORLD_LAYER_ENABLE_DISTANCE_STREAMING, "
            "VER_UE4_WORLD_LEVEL_INFO_LOD_LIST, VER_UE4_WORLD_LEVEL_INFO_ZORDER) and the "
            "legacy FIntPoint/WorldCompositionTile3DOffset path have no enumerated numeric "
            "ordinals in the specification; only the current UE4=522 layout is specified. "
            "PIE AbsolutePosition is not persisted in normal package files",
        GWorldTileSection, offset);
    error.path = GWorldTileOffsetPath;
    error.limit = "minimum-ue4=" + std::to_string(kCurrentUE4Version);
    error.no_output = true;
    return error;
}

/** Validates one writer FString against configured character limits. */
Status validate_world_tile_string(const FString& value, const ParseLimits& limits,
                                  const char* field) {
    if (value.encoded_as_zero_length && !value.is_semantically_empty()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       std::string(field) + " is marked zero-length but carries non-empty contents",
                       GWorldTileSection, 0U, field, "zero-length-consistency"));
    }
    if (value.stored_character_units() > limits.max_string_characters) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       std::string(field) + " stored length exceeds configured string limit",
                       GWorldTileSection, 0U, field,
                       "maximum=" + std::to_string(limits.max_string_characters)));
    }
    return {};
}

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
        return std::unexpected(world_tile_older_gate_error(versions, parsed.offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, parsed.offset, header_limit, "world-tile-info", GWorldTileMinSize, section_reader);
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
    status = read_bounded_collection_count(section_reader, lod_count, GWorldTileLodEntrySize,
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

Status WorldTileInfoSection::write(BinaryWriter& writer, const PackageFileVersion& versions,
                                   const ParseLimits& limits) const {
    if (versions.is_unversioned_native()) {
        return std::unexpected(make_error(ErrorCategory::unsupported_unversioned,
                                          "Unversioned packages are unsupported", GWorldTileSection,
                                          0U, GWorldTileOffsetPath, "versioned"));
    }
    if (versions.ue4 < kCurrentUE4Version) {
        return std::unexpected(world_tile_older_gate_error(versions, 0U));
    }
    if (versions.ue4 > kMaxSupportedUE4Version) {
        return std::unexpected(make_error(
            ErrorCategory::unsupported_version,
            "World tile info writer supports only the UE4=522 layout; stored UE4 version " +
                std::to_string(versions.ue4) + " is newer",
            GWorldTileSection, 0U, GWorldTileOffsetPath,
            "maximum=" + std::to_string(kMaxSupportedUE4Version)));
    }
    if (info.lod_info.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "World tile LOD list exceeds int32"));
    }
    if (info.lod_info.size() > limits.max_container_elements) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "World tile LOD list exceeds configured limit", GWorldTileSection, 0U,
                       "LODInfo", "maximum=" + std::to_string(limits.max_container_elements)));
    }
    Status status = validate_world_tile_string(info.layer.name, limits, "Layer.Name");
    if (!status) {
        return status;
    }
    status =
        validate_world_tile_string(info.parent_tile_package_name, limits, "ParentTilePackageName");
    if (!status) {
        return status;
    }
    BinaryWriter staged(writer.byte_swapped());
    staged.write_i32(info.position_x);
    staged.write_i32(info.position_y);
    staged.write_i32(info.position_z);
    for (const float value : info.bounds) {
        staged.write_f32(value);
    }
    status = staged.write_fstring(info.layer.name);
    if (!status) {
        return status;
    }
    staged.write_i32(info.layer.reserved0);
    staged.write_i32(info.layer.reserved1_x);
    staged.write_i32(info.layer.reserved1_y);
    staged.write_i32(info.layer.streaming_distance);
    staged.write_bool32(info.layer.distance_streaming_enabled);
    staged.write_bool32(info.hide_in_tile_view);
    status = staged.write_fstring(info.parent_tile_package_name);
    if (!status) {
        return status;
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
    if (staged.size() < GWorldTileMinSize) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "World tile writer emitted a short section"));
    }
    writer.write_bytes(staged.view());
    return {};
}

} // namespace libuasset
