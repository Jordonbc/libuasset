// SPDX-License-Identifier: MPL-2.0

#include "package/package_sections.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

#include "format/section_util.h"
#include "format/serialization_archive.h"
#include "package/package_section_validation.h"
#include "package/package_sections_archive.h"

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

/**
 * Transfers the world tile info record through one ordered layout.
 *
 * The field order and LOD gate are shared between the load and save paths; the
 * count helper and string limit context provide the direction-specific checks.
 *
 * @tparam Archive Shared archive type.
 * @tparam Info Mutable or const world tile info type.
 * @param archive Shared archive.
 * @param info World tile info record to transfer.
 * @param limits Parsing limits for count validation and strings on load.
 * @return Empty Status or the first error.
 */
template <SerializationArchive Archive, typename Info>
Status archive_world_tile_info(Archive& archive, Info& info, const ParseLimits& limits)
    requires std::same_as<std::remove_cvref_t<Info>, WorldTileInfo>
{
    Status status = archive.i32(info.position_x);
    if (!status) {
        return status;
    }
    status = archive.i32(info.position_y);
    if (!status) {
        return status;
    }
    status = archive.i32(info.position_z);
    if (!status) {
        return status;
    }
    for (std::size_t bound_index = 0; bound_index < info.bounds.size(); ++bound_index) {
        status = archive.f32(info.bounds[bound_index]);
        if (!status) {
            return status;
        }
    }
    status = archive.fstring(info.layer.name);
    if (!status) {
        return status;
    }
    status = archive.i32(info.layer.reserved0);
    if (!status) {
        return status;
    }
    status = archive.i32(info.layer.reserved1_x);
    if (!status) {
        return status;
    }
    status = archive.i32(info.layer.reserved1_y);
    if (!status) {
        return status;
    }
    status = archive.i32(info.layer.streaming_distance);
    if (!status) {
        return status;
    }
    status = archive.bool32(info.layer.distance_streaming_enabled);
    if (!status) {
        return status;
    }
    status = archive.bool32(info.hide_in_tile_view);
    if (!status) {
        return status;
    }
    status = archive.fstring(info.parent_tile_package_name);
    if (!status) {
        return status;
    }
    std::int32_t lod_count = 0;
    status = package_sections_archive::serialize_collection_count(
        archive, lod_count, GWorldTileLodEntrySize, limits.max_container_elements,
        GWorldTileSection, info.lod_info.size(), "World tile LOD list exceeds int32");
    if (!status) {
        return status;
    }
    if constexpr (Archive::is_loading) {
        info.lod_info.resize(static_cast<std::size_t>(lod_count));
    }
    for (std::size_t lod_index = 0; lod_index < info.lod_info.size(); ++lod_index) {
        status = archive.i32(info.lod_info[lod_index].relative_streaming_distance);
        if (!status) {
            return status;
        }
        status = archive.f32(info.lod_info[lod_index].reserved0);
        if (!status) {
            return status;
        }
        status = archive.f32(info.lod_info[lod_index].reserved1);
        if (!status) {
            return status;
        }
        status = archive.i32(info.lod_info[lod_index].reserved2);
        if (!status) {
            return status;
        }
        status = archive.i32(info.lod_info[lod_index].reserved3);
        if (!status) {
            return status;
        }
    }
    return archive.i32(info.z_order);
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
        section_offset, header_limit, GWorldTileSection, GWorldTileOffsetPath);
    if (!offset_status) {
        return offset_status;
    }
    if (versions.ue4 < kCurrentUE4Version) {
        return std::unexpected(world_tile_older_gate_error(versions, parsed.offset));
    }
    BinaryReader section_reader;
    const Status reader_status = make_header_reader(
        reader, parsed.offset, header_limit, GWorldTileSection, GWorldTileMinSize, section_reader);
    if (!reader_status) {
        return reader_status;
    }
    LoadArchive archive(section_reader, SerializationContext(versions, limits, nullptr));
    const Status status = archive_world_tile_info(archive, parsed.info, limits);
    if (!status) {
        return status;
    }
    parsed.end_offset = parsed.offset + archive.position();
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
    SaveArchive archive(staged, SerializationContext(versions, limits, nullptr));
    status = archive_world_tile_info(archive, info, limits);
    if (!status) {
        return status;
    }
    if (staged.size() < GWorldTileMinSize) {
        return std::unexpected(
            make_error(ErrorCategory::internal_error, "World tile writer emitted a short section"));
    }
    writer.write_bytes(staged.view());
    return {};
}

} // namespace libuasset
