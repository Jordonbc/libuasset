#include <libuasset/libuasset_world_composition.h>
#include <libuasset/libuasset_world_validation.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_tagged.h>
#include <libuasset/libuasset_values.h>

#include <bit>
#include <cstring>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "package_object_class.h"
#include "package_tables.h"
#include "versioning.h"

struct WorldTileLodEntry {
    std::int32_t relative_streaming_distance = 0;
    std::uint32_t reserved_words[4] = {0U, 0U, 0U, 0U};
};

struct lu_world_composition_tile {
    libuasset::NameRef package_name;
    lu_world_tile_info_data info{};
    std::string layer_name;
    std::string parent_name;
    std::vector<WorldTileLodEntry> lod_entries;
    std::vector<libuasset::NameRef> lod_names;
};

struct lu_world_composition_tiles {
    std::vector<lu_world_composition_tile> tiles;
};

struct lu_level_instance_validation_report {
    lu_level_instance_validation_summary summary{};
    std::vector<lu_level_instance_guid_finding_info> findings;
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
constexpr std::uint32_t GKnownFlags = GFlagHas3DPosition | GFlagHasHideAndParent;
constexpr std::size_t GLodEntryBytes = 20U;
constexpr std::uint64_t GLodNameRefBytes = 8U;
constexpr std::uint32_t GMaxLodCount = 1U << 20;
constexpr std::uint32_t GMaxCompositionTiles = 1U << 20;
/** Minimum 2D, no hide/parent FWorldCompositionTile size with empty data. */
constexpr std::uint64_t GTileMinBytes = 76U;
constexpr std::uint64_t GTile3DExtraBytes = 4U;
constexpr std::uint64_t GTileHideParentExtraBytes = 8U;
constexpr std::string_view GWorldCompositionClassPath = "/Script/Engine.WorldComposition";
constexpr std::string_view GTilesPropertyName = "Tiles";
constexpr std::string_view GArrayPropertyTypeName = "ArrayProperty";
constexpr std::uint32_t GCurrentTileFlags =
    LU_WORLD_TILE_FLAG_HAS_3D_POSITION | LU_WORLD_TILE_FLAG_HAS_HIDE_AND_PARENT;

/** Validates public gate flags. */
bool composition_flags_valid(std::uint32_t flags) noexcept {
    return (flags & ~GKnownFlags) == 0U;
}

/** Minimum encoded bytes for one FWorldCompositionTile under the given gates. */
std::uint64_t minimum_tile_bytes(std::uint32_t flags) noexcept {
    std::uint64_t bytes = GTileMinBytes;
    if ((flags & GFlagHas3DPosition) != 0U) {
        bytes += GTile3DExtraBytes;
    }
    if ((flags & GFlagHasHideAndParent) != 0U) {
        bytes += GTileHideParentExtraBytes;
    }
    return bytes;
}

/** Decodes one FWorldCompositionTile from an already-open reader. */
lu_status decode_composition_tile(libuasset::BinaryReader& reader, std::uint32_t flags,
                                  lu_world_composition_tile& decoded, lu_error* error) {
    libuasset::ParseLimits limits;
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
    decoded.lod_entries.reserve(static_cast<std::size_t>(lod_count));
    for (std::int32_t index = 0; index < lod_count; ++index) {
        WorldTileLodEntry entry;
        status = reader.read_i32(entry.relative_streaming_distance);
        status = status ? reader.read_u32(entry.reserved_words[0]) : status;
        status = status ? reader.read_u32(entry.reserved_words[1]) : status;
        status = status ? reader.read_u32(entry.reserved_words[2]) : status;
        status = status ? reader.read_u32(entry.reserved_words[3]) : status;
        if (!status) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                "World tile LOD entry is truncated", GSection);
        }
        decoded.lod_entries.push_back(entry);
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
    const std::uint64_t lod_name_bytes =
        static_cast<std::uint64_t>(lod_name_count) * GLodNameRefBytes;
    if (lod_name_bytes > reader.remaining()) {
        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                            "World composition LOD package names are truncated", GSection);
    }
    decoded.lod_names.reserve(static_cast<std::size_t>(lod_name_count));
    for (std::int32_t index = 0; index < lod_name_count; ++index) {
        libuasset::NameRef name;
        status = reader.read_name_ref(name);
        if (!status) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                "World composition LOD package name is truncated", GSection);
        }
        decoded.lod_names.push_back(name);
    }
    return LU_OK;
}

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
            if (!composition_flags_valid(flags)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "World composition tile gate flags contain unknown bits",
                                    GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::BinaryReader reader(bytes, swapped != 0U);
            lu_world_composition_tile decoded;
            const lu_status decode_status =
                decode_composition_tile(reader, flags, decoded, error);
            if (decode_status != LU_OK) {
                return decode_status;
            }
            std::unique_ptr<lu_world_composition_tile> handle =
                std::make_unique<lu_world_composition_tile>(std::move(decoded));
            *out_consumed = static_cast<size_t>(reader.position());
            *out_tile = handle.release();
            return LU_OK;
        },
        GSection, "Unexpected world composition tile decode failure");
}

lu_status lu_world_composition_tiles_decode(uint8_t swapped, const uint8_t* data, size_t size,
                                            uint32_t flags,
                                            lu_world_composition_tiles** out_tiles,
                                            size_t* out_consumed, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if ((data == nullptr && size != 0U) || out_tiles == nullptr ||
                out_consumed == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Input and outputs are required", GSection);
            }
            if (!composition_flags_valid(flags)) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "World composition tile gate flags contain unknown bits",
                                    GSection);
            }
            const std::span<const std::uint8_t> bytes =
                data == nullptr ? std::span<const std::uint8_t>()
                                : std::span<const std::uint8_t>(data, size);
            libuasset::BinaryReader reader(bytes, swapped != 0U);
            std::int32_t tile_count = 0;
            libuasset::Status status = reader.read_i32(tile_count);
            if (!status || tile_count < 0 ||
                static_cast<std::uint32_t>(tile_count) > GMaxCompositionTiles) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World composition tile count is invalid", GSection);
            }
            const std::uint64_t needed =
                static_cast<std::uint64_t>(tile_count) * minimum_tile_bytes(flags);
            if (needed > reader.remaining()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "World composition tile array is truncated", GSection);
            }
            lu_world_composition_tiles decoded;
            decoded.tiles.reserve(static_cast<std::size_t>(tile_count));
            for (std::int32_t index = 0; index < tile_count; ++index) {
                lu_world_composition_tile tile;
                const lu_status tile_status = decode_composition_tile(reader, flags, tile, error);
                if (tile_status != LU_OK) {
                    return tile_status;
                }
                decoded.tiles.push_back(std::move(tile));
            }
            std::unique_ptr<lu_world_composition_tiles> handle =
                std::make_unique<lu_world_composition_tiles>(std::move(decoded));
            *out_consumed = static_cast<size_t>(reader.position());
            *out_tiles = handle.release();
            return LU_OK;
        },
        GSection, "Unexpected world composition tiles decode failure");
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

lu_status lu_world_composition_tile_get_lod_info(const lu_world_composition_tile* tile,
                                                 uint32_t index, lu_world_tile_lod_info* out,
                                                 lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tile == nullptr || out == nullptr || index >= tile->lod_entries.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile, LOD index and output are required", GSection);
            }
            const WorldTileLodEntry& source = tile->lod_entries[index];
            lu_world_tile_lod_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.relative_streaming_distance = source.relative_streaming_distance;
            result.reserved0 = std::bit_cast<float>(source.reserved_words[0]);
            result.reserved1 = std::bit_cast<float>(source.reserved_words[1]);
            result.reserved2 = std::bit_cast<std::int32_t>(source.reserved_words[2]);
            result.reserved3 = std::bit_cast<std::int32_t>(source.reserved_words[3]);
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected world tile LOD info read failure");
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

uint32_t lu_world_composition_tile_lod_name_count(const lu_world_composition_tile* tile) {
    return tile == nullptr ? 0U : static_cast<uint32_t>(tile->lod_names.size());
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

uint32_t lu_world_composition_tiles_count(const lu_world_composition_tiles* tiles) {
    return tiles == nullptr ? 0U : static_cast<uint32_t>(tiles->tiles.size());
}
lu_status lu_world_composition_tiles_get_tile(const lu_world_composition_tiles* tiles,
                                              uint32_t index,
                                              lu_world_composition_tile** out_tile,
                                              lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (tiles == nullptr || out_tile == nullptr || index >= tiles->tiles.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Tile array, index and output are required", GSection);
            }
            lu_world_composition_tile* handle =
                new lu_world_composition_tile(tiles->tiles[index]);
            *out_tile = handle;
            return LU_OK;
        },
        GSection, "Unexpected world composition tile array lookup failure");
}

void lu_world_composition_tiles_release(lu_world_composition_tiles* tiles) {
    delete tiles;
}
lu_status lu_package_decode_world_composition_tiles(const lu_package* package,
                                                    lu_world_composition_tiles** out_tiles,
                                                    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_tiles == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output tile array are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (!source.summary.versions.ue4_at_least(libuasset::kCurrentUE4Version)) {
                return tagged_error(
                    error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "UWorldComposition Tiles requires the current UE4=522 tile layout; older "
                    "tile sub-gates are unspecified",
                    GSection);
            }
            std::optional<std::size_t> target_export;
            const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
            for (std::size_t export_index = 0U; export_index < exports.size(); ++export_index) {
                const libuasset::ExportEntry& entry = exports[export_index];
                const libuasset::ValueResult<std::string> class_path =
                    libuasset::resolve_object_path(source, entry.class_index, {});
                if (!class_path) {
                    return set_error(error, class_path.error());
                }
                if (!libuasset::package_ascii_name_equal(*class_path,
                                                         GWorldCompositionClassPath)) {
                    continue;
                }
                if (target_export.has_value()) {
                    return tagged_error(
                        error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Package contains multiple UWorldComposition exports; cannot choose one",
                        GSection);
                }
                target_export = export_index;
            }
            if (!target_export.has_value()) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Package has no UWorldComposition export", GSection);
            }
            lu_object_property_frame frame{};
            lu_tagged_property_list* list = nullptr;
            const lu_status read_status = lu_package_read_export_properties(
                const_cast<lu_package*>(package),
                static_cast<std::uint32_t>(*target_export), &frame, &list, error);
            if (read_status != LU_OK) {
                return read_status;
            }
            const std::unique_ptr<lu_tagged_property_list,
                                  decltype(&lu_tagged_property_list_release)>
                list_owner(list, lu_tagged_property_list_release);
            bool found = false;
            lu_tagged_property_info tiles_info{};
            const std::uint32_t tag_count = lu_tagged_property_list_count(list);
            for (std::uint32_t ordinal = 0U; ordinal < tag_count; ++ordinal) {
                lu_tagged_property_info info{};
                const lu_status get_status =
                    lu_tagged_property_list_get(list, ordinal, &info, error);
                if (get_status != LU_OK) {
                    return get_status;
                }
                const libuasset::ValueResult<std::string> property_name =
                    libuasset::resolve_name_ref(
                        source, {info.name.index, info.name.number});
                if (!property_name) {
                    return set_error(error, property_name.error());
                }
                if (*property_name != GTilesPropertyName) {
                    continue;
                }
                if (found) {
                    return tagged_error(
                        error, LU_ERROR_UNSUPPORTED_OPERATION,
                        "Package contains multiple top-level Tiles properties; cannot choose one",
                        GSection);
                }
                found = true;
                tiles_info = info;
            }
            if (!found) {
                *out_tiles = new lu_world_composition_tiles();
                return LU_OK;
            }
            const libuasset::ValueResult<std::string> root_type =
                libuasset::resolve_name_ref(
                    source, {tiles_info.root_type.index, tiles_info.root_type.number});
            if (!root_type) {
                return set_error(error, root_type.error());
            }
            if (!libuasset::package_ascii_name_equal(*root_type, GArrayPropertyTypeName)) {
                return tagged_error(
                    error, LU_ERROR_UNSUPPORTED_OPERATION,
                    "UWorldComposition Tiles property is not an ArrayProperty", GSection);
            }
            if (tiles_info.has_value_bytes == 0U) {
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition Tiles property has no serialized value "
                                    "bytes",
                                    GSection);
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(*target_export, payload)) {
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition export payload is unavailable", GSection);
            }
            if (tiles_info.value_offset > payload.size() ||
                tiles_info.value_size > payload.size() - tiles_info.value_offset) {
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition Tiles value exceeds its export payload",
                                    GSection);
            }
            const std::span<const std::uint8_t> value_bytes = payload.subspan(
                static_cast<std::size_t>(tiles_info.value_offset),
                static_cast<std::size_t>(tiles_info.value_size));
            lu_world_composition_tiles* decoded = nullptr;
            std::size_t consumed = 0U;
            const lu_status decode_status = lu_world_composition_tiles_decode(
                source.byte_swapped ? 1U : 0U, value_bytes.data(), value_bytes.size(),
                GCurrentTileFlags, &decoded, &consumed, error);
            if (decode_status != LU_OK) {
                return decode_status;
            }
            if (consumed != value_bytes.size()) {
                lu_world_composition_tiles_release(decoded);
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "UWorldComposition Tiles value has trailing bytes after the "
                                    "stored tile array",
                                    GSection);
            }
            *out_tiles = decoded;
            return LU_OK;
        },
        GSection, "Unexpected UWorldComposition package tile decode failure");
}

namespace {

constexpr const char* GValidationSection = "world-validation";
constexpr const char* GLevelInstanceClassPath = "/Script/Engine.LevelInstance";
constexpr const char* GLevelInstanceActorGuidProperty = "LevelInstanceActorGuid";
constexpr const char* GActorInstanceGuidProperty = "ActorInstanceGuid";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GActorInstanceGuidBytes = 32U;

void add_level_finding(lu_level_instance_validation_report& report, std::uint32_t kind,
                       std::uint32_t export_index, const std::uint32_t words[4],
                       const std::uint32_t second_words[4]) {
    lu_level_instance_guid_finding_info finding;
    std::memset(&finding, 0, sizeof(finding));
    finding.struct_size = sizeof(finding);
    finding.kind = kind;
    finding.export_index = export_index;
    for (std::size_t index = 0U; index < 4U; ++index) {
        finding.guid_words[index] = words == nullptr ? 0U : words[index];
        finding.second_guid_words[index] = second_words == nullptr ? 0U : second_words[index];
    }
    report.findings.push_back(finding);
    report.summary.issue_flags |= kind;
    ++report.summary.finding_count;
}

bool read_words(const std::uint8_t* bytes, bool swapped, std::uint32_t out[4]) {
    libuasset::BinaryReader reader(std::span<const std::uint8_t>(bytes, GGuidBytes), swapped);
    libuasset::Guid guid;
    if (!reader.read_guid(guid)) {
        return false;
    }
    out[0] = guid.a;
    out[1] = guid.b;
    out[2] = guid.c;
    out[3] = guid.d;
    return true;
}

} // namespace

lu_status lu_package_validate_level_instance_guids(
    const lu_package* package, lu_level_instance_validation_report** out_report,
    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GValidationSection);
            }
            const libuasset::Package& source = package->package;
            std::unique_ptr<lu_level_instance_validation_report> report(
                new lu_level_instance_validation_report());
            std::memset(&report->summary, 0, sizeof(report->summary));
            report->summary.struct_size = sizeof(report->summary);
            std::set<std::string> level_instance_guids;
            std::set<std::string> actor_instance_guids;
            const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
            report->summary.export_count = static_cast<std::uint32_t>(exports.size());
            for (std::uint32_t export_index = 0U; export_index < exports.size(); ++export_index) {
                bool is_level_instance = false;
                const libuasset::ValueResult<std::string> class_path =
                    libuasset::resolve_object_path(source, exports[export_index].class_index, {});
                if (class_path &&
                    libuasset::package_ascii_name_equal(*class_path, GLevelInstanceClassPath)) {
                    is_level_instance = true;
                    ++report->summary.level_instance_export_count;
                }
                lu_object_property_frame frame{};
                lu_tagged_property_list* list = nullptr;
                lu_error local{};
                lu_status read_status = lu_package_read_export_properties(
                    const_cast<lu_package*>(package), export_index, &frame, &list, &local);
                if (read_status != LU_OK) {
                    if (is_level_instance) {
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MISSING_LEVEL_INSTANCE_ACTOR_GUID,
                            export_index, nullptr, nullptr);
                    }
                    continue;
                }
                const std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>
                    list_owner(list, &lu_tagged_property_list_release);
                std::span<const std::uint8_t> export_payload;
                if (!source.get_export_payload(export_index, export_payload)) {
                    if (is_level_instance) {
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MISSING_LEVEL_INSTANCE_ACTOR_GUID,
                            export_index, nullptr, nullptr);
                    }
                    continue;
                }
                bool saw_level_instance_guid = false;
                const std::uint32_t property_count = lu_tagged_property_list_count(list);
                for (std::uint32_t ordinal = 0U; ordinal < property_count; ++ordinal) {
                    lu_tagged_property_info property{};
                    local = lu_error{};
                    if (lu_tagged_property_list_get(list, ordinal, &property, &local) != LU_OK) {
                        continue;
                    }
                    const libuasset::ValueResult<std::string> property_name =
                        libuasset::resolve_name_ref(
                            source, {property.name.index, property.name.number});
                    if (!property_name) {
                        continue;
                    }
                    const bool is_level_guid =
                        *property_name == GLevelInstanceActorGuidProperty;
                    const bool is_actor_instance =
                        *property_name == GActorInstanceGuidProperty;
                    if (!is_level_guid && !is_actor_instance) {
                        continue;
                    }
                    if (is_level_guid) {
                        saw_level_instance_guid = true;
                    }
                    const std::size_t expected =
                        is_level_guid ? GGuidBytes : GActorInstanceGuidBytes;
                    if (property.has_value_bytes == 0U ||
                        property.value_offset > export_payload.size() ||
                        property.value_size > export_payload.size() - property.value_offset ||
                        property.value_size != expected) {
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY,
                            export_index, nullptr, nullptr);
                        continue;
                    }
                    const std::uint8_t* wire_data =
                        export_payload.data() + static_cast<std::size_t>(property.value_offset);
                    std::uint32_t words[4] = {};
                    std::uint32_t second_words[4] = {};
                    if ((is_level_guid &&
                         !read_words(wire_data, source.byte_swapped, words)) ||
                        (is_actor_instance &&
                         (!read_words(wire_data, source.byte_swapped, words) ||
                          !read_words(wire_data + GGuidBytes, source.byte_swapped,
                                      second_words)))) {
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY,
                            export_index, nullptr, nullptr);
                        continue;
                    }
                    const std::string key(reinterpret_cast<const char*>(wire_data),
                                          expected);
                    if (is_level_guid) {
                        ++report->summary.level_instance_actor_guid_count;
                        if (!level_instance_guids.insert(key).second) {
                            add_level_finding(
                                *report,
                                LU_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_LEVEL_INSTANCE_ACTOR_GUID,
                                export_index, words, nullptr);
                        }
                    } else {
                        ++report->summary.actor_instance_guid_count;
                        if (!actor_instance_guids.insert(key).second) {
                            add_level_finding(
                                *report,
                                LU_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_ACTOR_INSTANCE_GUID,
                                export_index, words, second_words);
                        }
                    }
                }
                if (is_level_instance && !saw_level_instance_guid) {
                    add_level_finding(
                        *report,
                        LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MISSING_LEVEL_INSTANCE_ACTOR_GUID,
                        export_index, nullptr, nullptr);
                }
            }
            *out_report = report.release();
            return LU_OK;
        },
        GValidationSection, "Unexpected level-instance GUID validation failure");
}
lu_status lu_level_instance_validation_report_get_summary(
    const lu_level_instance_validation_report* report,
    lu_level_instance_validation_summary* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Report and output are required", GValidationSection);
            }
            *out = report->summary;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GValidationSection, "Unexpected level-instance summary read failure");
}
uint32_t lu_level_instance_validation_report_finding_count(
    const lu_level_instance_validation_report* report) {
    return report == nullptr ? 0U : static_cast<uint32_t>(report->findings.size());
}
lu_status lu_level_instance_validation_report_get_finding(
    const lu_level_instance_validation_report* report, uint32_t index,
    lu_level_instance_guid_finding_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_info == nullptr ||
                index >= report->findings.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Report, index and output are required",
                                    GValidationSection);
            }
            *out_info = report->findings[index];
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GValidationSection, "Unexpected level-instance finding read failure");
}
void lu_level_instance_validation_report_release(
    lu_level_instance_validation_report* report) {
    delete report;
}
