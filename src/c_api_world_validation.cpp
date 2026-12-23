#include <libuasset/libuasset_world_validation.h>
#include <libuasset/libuasset_world_composition.h>
#include <libuasset/libuasset_object_properties.h>
#include <libuasset/libuasset_tagged.h>
#include <libuasset/libuasset_values.h>

#include <cstdint>
#include <cstring>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "package.h"
#include "package_object_class.h"
#include "package_tables.h"

#include "level_property_access.h"

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GValidationSection = "world-composition-validation";
constexpr const char* GWorldCompositionClassPath = "/Script/Engine.WorldComposition";
constexpr const char* GWorldSettingsClassPath = "/Script/Engine.WorldSettings";
constexpr std::uint32_t GIssueTileWithoutComposition =
    LU_WORLD_COMPOSITION_ISSUE_WORLD_TILE_WITHOUT_COMPOSITION;
constexpr std::uint32_t GIssueCompositionWithoutTile =
    LU_WORLD_COMPOSITION_ISSUE_COMPOSITION_WITHOUT_WORLD_TILE;
constexpr std::uint32_t GIssueDuplicateTile =
    LU_WORLD_COMPOSITION_ISSUE_DUPLICATE_TILE_PACKAGE_NAME;
constexpr std::uint32_t GIssueEmptyTile =
    LU_WORLD_COMPOSITION_ISSUE_EMPTY_TILE_PACKAGE_NAME;
constexpr std::uint32_t GIssueLodMismatch =
    LU_WORLD_COMPOSITION_ISSUE_TILE_LOD_COUNT_MISMATCH;
constexpr std::uint32_t GIssueDisabledWithTiles =
    LU_WORLD_COMPOSITION_ISSUE_DISABLED_WITH_TILES;
constexpr std::uint32_t GIssueEnabledWithoutComposition =
    LU_WORLD_COMPOSITION_ISSUE_ENABLED_WITHOUT_COMPOSITION;
constexpr std::uint32_t GIssueTileMetadataMismatch =
    LU_WORLD_COMPOSITION_ISSUE_TILE_METADATA_MISMATCH;
constexpr std::uint32_t GIssueMultipleExports =
    LU_WORLD_COMPOSITION_ISSUE_MULTIPLE_COMPOSITION_EXPORTS;

/** Returns the final slash-delimited package short name. */
std::string package_short_name(const std::string& package_path) {
    const std::size_t slash = package_path.find_last_of('/');
    if (slash == std::string::npos) {
        return package_path;
    }
    return package_path.substr(slash + 1U);
}

/** Resolves an FName reference to text when possible. */
std::string resolve_name_text(const libuasset::Package& package, lu_name_ref name) {
    const ValueResult<std::string> resolved =
        libuasset::resolve_name_ref(package, {name.index, name.number});
    return resolved ? *resolved : std::string();
}

/** Compares tile numeric metadata against the local summary tile info. */
bool tile_metadata_matches(const libuasset::WorldTileInfo& summary,
                           const lu_world_tile_info_data& tile,
                           const lu_string& layer_name, const lu_string& parent_name) {
    if (summary.position_x != tile.position_x || summary.position_y != tile.position_y ||
        summary.position_z != tile.position_z || summary.z_order != tile.z_order ||
        summary.hide_in_tile_view != (tile.hide_in_tile_view != 0U) ||
        summary.layer.distance_streaming_enabled !=
            (tile.layer_distance_streaming_enabled != 0U) ||
        summary.layer.reserved0 != tile.layer_reserved0 ||
        summary.layer.reserved1_x != tile.layer_reserved1_x ||
        summary.layer.reserved1_y != tile.layer_reserved1_y ||
        summary.layer.streaming_distance != tile.layer_streaming_distance ||
        summary.lod_info.size() != tile.lod_count) {
        return false;
    }
    for (std::size_t index = 0U; index < 6U; ++index) {
        if (summary.bounds[index] != tile.bounds[index]) {
            return false;
        }
    }
    const std::string summary_layer = summary.layer.name.to_utf8();
    const std::string summary_parent = summary.parent_tile_package_name.to_utf8();
    if (layer_name.data != nullptr &&
        std::string(layer_name.data, layer_name.length) != summary_layer) {
        return false;
    }
    if (parent_name.data != nullptr &&
        std::string(parent_name.data, parent_name.length) != summary_parent) {
        return false;
    }
    return true;
}

} // namespace

lu_status lu_package_validate_world_composition_consistency(
    const lu_package* package, lu_world_composition_validation* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GValidationSection);
            }
            const libuasset::Package& source = package->package;
            lu_world_composition_validation result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.cross_package_existence_unverified = 1U;
            result.has_world_tile_section =
                source.world_tile_info.present ? 1U : 0U;
            const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
            result.export_count = static_cast<std::uint32_t>(exports.size());
            std::uint32_t composition_export = 0U;
            for (std::uint32_t export_index = 0U; export_index < exports.size(); ++export_index) {
                const ValueResult<std::string> class_path = libuasset::resolve_object_path(
                    source, exports[export_index].class_index, {});
                if (!class_path) {
                    continue;
                }
                if (libuasset::package_ascii_name_equal(*class_path,
                                                         GWorldCompositionClassPath)) {
                    ++result.composition_export_count;
                    composition_export = export_index;
                } else if (libuasset::package_ascii_name_equal(*class_path,
                                                                GWorldSettingsClassPath)) {
                    ++result.world_settings_export_count;
                    result.has_world_settings = 1U;
                    PropertyAccessor accessor(source, export_index);
                    lu_status status = accessor.open(package, error);
                    if (status != LU_OK) {
                        return status;
                    }
                    lu_property_value* raw = nullptr;
                    bool found = false;
                    status = accessor.decode("bEnableWorldComposition", &raw, found, error);
                    if (status != LU_OK) {
                        return status;
                    }
                    if (found) {
                        const std::unique_ptr<lu_property_value,
                                              decltype(&lu_property_value_release)>
                            owner(raw, &lu_property_value_release);
                        lu_value_node_info info;
                        libuasset::Status node_status = node_info(raw, 0U, info);
                        bool value = false;
                        node_status = node_status ? node_bool(raw, info, value) : node_status;
                        if (!node_status) {
                            return set_error(error, node_status.error());
                        }
                        result.has_enable_world_composition = 1U;
                        result.enable_world_composition = value ? 1U : 0U;
                    }
                }
            }
            result.has_composition_export = result.composition_export_count != 0U ? 1U : 0U;
            if (result.composition_export_count > 1U) {
                result.issue_flags |= GIssueMultipleExports;
            }
            lu_world_composition_tiles* tiles = nullptr;
            if (result.composition_export_count == 1U) {
                const lu_status decode_status = lu_package_decode_world_composition_tiles(
                    package, &tiles, error);
                if (decode_status != LU_OK) {
                    return decode_status;
                }
            }
            const std::unique_ptr<lu_world_composition_tiles, decltype(&lu_world_composition_tiles_release)>
                tiles_owner(tiles, &lu_world_composition_tiles_release);
            result.tile_count = lu_world_composition_tiles_count(tiles);
            result.has_composition_tiles = result.tile_count != 0U ? 1U : 0U;
            if (result.has_world_tile_section != 0U && result.has_composition_tiles == 0U) {
                result.issue_flags |= GIssueTileWithoutComposition;
            }
            if (result.has_world_tile_section == 0U && result.has_composition_tiles != 0U) {
                result.issue_flags |= GIssueCompositionWithoutTile;
            }
            if (result.has_enable_world_composition != 0U &&
                result.enable_world_composition == 0U && result.tile_count != 0U) {
                result.issue_flags |= GIssueDisabledWithTiles;
            }
            if (result.has_enable_world_composition != 0U &&
                result.enable_world_composition != 0U &&
                result.has_composition_export == 0U) {
                result.issue_flags |= GIssueEnabledWithoutComposition;
            }
            const std::string full_package_name =
                source.summary.package_name.to_utf8();
            const std::string short_name = package_short_name(full_package_name);
            std::set<std::string> seen_package_names;
            const std::uint32_t tile_count = lu_world_composition_tiles_count(tiles);
            for (std::uint32_t index = 0U; index < tile_count; ++index) {
                lu_world_composition_tile* tile = nullptr;
                const lu_status tile_status =
                    lu_world_composition_tiles_get_tile(tiles, index, &tile, error);
                if (tile_status != LU_OK) {
                    return tile_status;
                }
                const std::unique_ptr<lu_world_composition_tile,
                                      decltype(&lu_world_composition_tile_release)>
                    tile_owner(tile, &lu_world_composition_tile_release);
                lu_name_ref package_ref{};
                lu_status status =
                    lu_world_composition_tile_package_name(tile, &package_ref, error);
                if (status != LU_OK) {
                    return status;
                }
                const std::string tile_name =
                    package_ref.index <= 0 ? std::string()
                                           : resolve_name_text(source, package_ref);
                if (tile_name.empty()) {
                    result.issue_flags |= GIssueEmptyTile;
                }
                const std::string key =
                    tile_name.empty()
                        ? std::string("#") + std::to_string(package_ref.index) + ":" +
                              std::to_string(package_ref.number)
                        : tile_name;
                if (!seen_package_names.insert(key).second) {
                    result.issue_flags |= GIssueDuplicateTile;
                    ++result.duplicate_tile_name_count;
                }
                lu_world_tile_info_data tile_info{};
                status = lu_world_composition_tile_info(tile, &tile_info, error);
                if (status != LU_OK) {
                    return status;
                }
                const std::uint32_t lod_name_count =
                    lu_world_composition_tile_lod_name_count(tile);
                if (tile_info.lod_count != lod_name_count) {
                    result.issue_flags |= GIssueLodMismatch;
                    ++result.lod_mismatch_count;
                }
                if (result.has_world_tile_section != 0U &&
                    tile_name == short_name) {
                    lu_string layer_name{nullptr, 0U};
                    lu_string parent_name{nullptr, 0U};
                    status = lu_world_composition_tile_layer_name(tile, &layer_name, error);
                    if (status == LU_OK) {
                        status =
                            lu_world_composition_tile_parent_name(tile, &parent_name, error);
                    }
                    if (status != LU_OK) {
                        lu_string_release(&layer_name);
                        lu_string_release(&parent_name);
                        return status;
                    }
                    const bool matches = tile_metadata_matches(
                        source.world_tile_info.info, tile_info, layer_name, parent_name);
                    lu_string_release(&layer_name);
                    lu_string_release(&parent_name);
                    if (!matches) {
                        result.issue_flags |= GIssueTileMetadataMismatch;
                    }
                }
            }
            *out = result;
            return LU_OK;
        },
        GValidationSection, "Unexpected world composition consistency validation failure");
}
