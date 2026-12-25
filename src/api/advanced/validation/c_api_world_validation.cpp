#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_validation.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_owned_string.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_object_class.h"
#include "package/package_tables.h"

#include "world/level_property_access.h"

struct lu_level_instance_validation_report {
    lu_level_instance_validation_summary summary{};
    std::vector<lu_level_instance_guid_finding_info> findings;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::OwnedLuString;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GValidationSection = "world-composition-validation";
constexpr const char* GWorldCompositionClassPath = "/Script/Engine.WorldComposition";
constexpr const char* GWorldSettingsClassPath = "/Script/Engine.WorldSettings";
constexpr std::size_t GBoundsCoordinateCount = 6U;
constexpr std::uint32_t GIssueTileWithoutComposition =
    LU_WORLD_COMPOSITION_ISSUE_WORLD_TILE_WITHOUT_COMPOSITION;
constexpr std::uint32_t GIssueCompositionWithoutTile =
    LU_WORLD_COMPOSITION_ISSUE_COMPOSITION_WITHOUT_WORLD_TILE;
constexpr std::uint32_t GIssueDuplicateTile =
    LU_WORLD_COMPOSITION_ISSUE_DUPLICATE_TILE_PACKAGE_NAME;
constexpr std::uint32_t GIssueEmptyTile = LU_WORLD_COMPOSITION_ISSUE_EMPTY_TILE_PACKAGE_NAME;
constexpr std::uint32_t GIssueLodMismatch = LU_WORLD_COMPOSITION_ISSUE_TILE_LOD_COUNT_MISMATCH;
constexpr std::uint32_t GIssueDisabledWithTiles = LU_WORLD_COMPOSITION_ISSUE_DISABLED_WITH_TILES;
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
                           const lu_world_tile_info_data& tile, const lu_string& layer_name,
                           const lu_string& parent_name) {
    if (summary.position_x != tile.position_x || summary.position_y != tile.position_y ||
        summary.position_z != tile.position_z || summary.z_order != tile.z_order ||
        summary.hide_in_tile_view != (tile.hide_in_tile_view != 0U) ||
        summary.layer.distance_streaming_enabled != (tile.layer_distance_streaming_enabled != 0U) ||
        summary.layer.reserved0 != tile.layer_reserved0 ||
        summary.layer.reserved1_x != tile.layer_reserved1_x ||
        summary.layer.reserved1_y != tile.layer_reserved1_y ||
        summary.layer.streaming_distance != tile.layer_streaming_distance ||
        summary.lod_info.size() != tile.lod_count) {
        return false;
    }
    for (std::size_t index = 0U; index < GBoundsCoordinateCount; ++index) {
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

lu_status lu_package_validate_world_composition_consistency(const lu_package* package,
                                                            lu_world_composition_validation* out,
                                                            lu_error* error) {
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
            result.has_world_tile_section = source.world_tile_info.present ? 1U : 0U;
            const std::vector<libuasset::ExportEntry>& exports = source.exports.entries();
            result.export_count = static_cast<std::uint32_t>(exports.size());
            for (std::uint32_t export_index = 0U; export_index < exports.size(); ++export_index) {
                const ValueResult<std::string> class_path =
                    libuasset::resolve_object_path(source, exports[export_index].class_index, {});
                if (!class_path) {
                    continue;
                }
                if (libuasset::package_ascii_name_equal(*class_path, GWorldCompositionClassPath)) {
                    ++result.composition_export_count;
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
                const lu_status decode_status =
                    lu_package_decode_world_composition_tiles(package, &tiles, error);
                if (decode_status != LU_OK) {
                    return decode_status;
                }
            }
            const std::unique_ptr<lu_world_composition_tiles,
                                  decltype(&lu_world_composition_tiles_release)>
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
                result.enable_world_composition != 0U && result.has_composition_export == 0U) {
                result.issue_flags |= GIssueEnabledWithoutComposition;
            }
            // Current decoder only accepts documented 2D/3D and hide/parent gates
            // (U-006); any unsupported historical flag combination already fails
            // the tile decode above with an explicit unsupported-operation error.
            const std::string full_package_name = source.summary.package_name.to_utf8();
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
                    package_ref.index <= 0 ? std::string() : resolve_name_text(source, package_ref);
                if (tile_name.empty()) {
                    result.issue_flags |= GIssueEmptyTile;
                }
                const std::string key = tile_name.empty()
                                            ? std::string("#") + std::to_string(package_ref.index) +
                                                  ":" + std::to_string(package_ref.number)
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
                const std::uint32_t lod_name_count = lu_world_composition_tile_lod_name_count(tile);
                if (tile_info.lod_count != lod_name_count) {
                    result.issue_flags |= GIssueLodMismatch;
                    ++result.lod_mismatch_count;
                }
                if (result.has_world_tile_section != 0U && tile_name == short_name) {
                    OwnedLuString layer_name;
                    OwnedLuString parent_name;
                    status = lu_world_composition_tile_layer_name(tile, layer_name.out(), error);
                    if (status == LU_OK) {
                        status =
                            lu_world_composition_tile_parent_name(tile, parent_name.out(), error);
                    }
                    if (status != LU_OK) {
                        return status;
                    }
                    const bool matches =
                        tile_metadata_matches(source.world_tile_info.info, tile_info,
                                              layer_name.value(), parent_name.value());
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

namespace {

constexpr const char* GLevelValidationSection = "level-instance-validation";
constexpr const char* GLevelInstanceClassPath = "/Script/Engine.LevelInstance";
constexpr const char* GActorInstanceGuidProperty = "ActorInstanceGuid";
constexpr std::size_t GGuidBytes = 16U;
constexpr std::size_t GActorInstanceGuidBytes = 32U;

/** Appends one level-instance validation finding and summary bit. */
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

/** Reads a 16-byte FGuid into four words in native byte order. */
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

/** Builds an endian-independent uniqueness key from GUID words. */
std::string guid_key(const std::uint32_t words[4]) {
    std::string key;
    key.reserve(GGuidBytes);
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            key.push_back(static_cast<char>((words[word] >> (byte * 8U)) & 0xFFU));
        }
    }
    return key;
}

} // namespace

lu_status lu_package_validate_level_instance_guids(const lu_package* package,
                                                   lu_level_instance_validation_report** out_report,
                                                   lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GLevelValidationSection);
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
                const lu_status read_status = lu_package_read_export_properties(
                    const_cast<lu_package*>(package), export_index, &frame, &list, &local);
                if (read_status != LU_OK) {
                    if (is_level_instance) {
                        ++report->summary.unverified_level_instance_export_count;
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY,
                            export_index, nullptr, nullptr);
                    }
                    continue;
                }
                const std::unique_ptr<lu_tagged_property_list,
                                      decltype(&lu_tagged_property_list_release)>
                    list_owner(list, &lu_tagged_property_list_release);
                std::span<const std::uint8_t> export_payload;
                if (!source.get_export_payload(export_index, export_payload)) {
                    if (is_level_instance) {
                        ++report->summary.unverified_level_instance_export_count;
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY,
                            export_index, nullptr, nullptr);
                    }
                    continue;
                }
                if (is_level_instance) {
                    const std::uint64_t boundary = frame.native_tail_offset;
                    if (boundary > export_payload.size()) {
                        ++report->summary.unverified_level_instance_export_count;
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY,
                            export_index, nullptr, nullptr);
                    } else if (export_payload.size() - boundary == 0U) {
                        // The native LevelInstanceActorGuid is required by 20.2 §1;
                        // an otherwise valid frame with no trailing bytes lacks it.
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MISSING_LEVEL_INSTANCE_ACTOR_GUID,
                            export_index, nullptr, nullptr);
                    } else if (export_payload.size() - boundary != GGuidBytes) {
                        ++report->summary.unverified_level_instance_export_count;
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY,
                            export_index, nullptr, nullptr);
                    } else {
                        std::uint32_t words[4] = {};
                        const std::uint8_t* wire =
                            export_payload.data() + static_cast<std::size_t>(boundary);
                        if (!read_words(wire, source.byte_swapped, words)) {
                            add_level_finding(
                                *report, LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY,
                                export_index, nullptr, nullptr);
                        } else {
                            ++report->summary.level_instance_actor_guid_count;
                            if (!level_instance_guids.insert(guid_key(words)).second) {
                                add_level_finding(
                                    *report,
                                    LU_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_LEVEL_INSTANCE_ACTOR_GUID,
                                    export_index, words, nullptr);
                            }
                        }
                    }
                }
                const std::uint32_t property_count = lu_tagged_property_list_count(list);
                for (std::uint32_t ordinal = 0U; ordinal < property_count; ++ordinal) {
                    lu_tagged_property_info property{};
                    local = lu_error{};
                    if (lu_tagged_property_list_get(list, ordinal, &property, &local) != LU_OK) {
                        continue;
                    }
                    const libuasset::ValueResult<std::string> property_name =
                        libuasset::resolve_name_ref(source,
                                                    {property.name.index, property.name.number});
                    if (!property_name || *property_name != GActorInstanceGuidProperty) {
                        continue;
                    }
                    if (property.has_value_bytes == 0U ||
                        property.value_offset > export_payload.size() ||
                        property.value_size > export_payload.size() - property.value_offset ||
                        property.value_size != GActorInstanceGuidBytes) {
                        add_level_finding(
                            *report, LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY,
                            export_index, nullptr, nullptr);
                        continue;
                    }
                    const std::uint8_t* wire_data =
                        export_payload.data() + static_cast<std::size_t>(property.value_offset);
                    std::uint32_t words[4] = {};
                    std::uint32_t second_words[4] = {};
                    if (!read_words(wire_data, source.byte_swapped, words) ||
                        !read_words(wire_data + GGuidBytes, source.byte_swapped, second_words)) {
                        add_level_finding(
                            *report, LU_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY,
                            export_index, nullptr, nullptr);
                        continue;
                    }
                    ++report->summary.actor_instance_guid_count;
                    const std::string key = guid_key(words) + guid_key(second_words);
                    if (!actor_instance_guids.insert(key).second) {
                        add_level_finding(
                            *report,
                            LU_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_ACTOR_INSTANCE_GUID,
                            export_index, words, second_words);
                    }
                }
            }
            *out_report = report.release();
            return LU_OK;
        },
        GLevelValidationSection, "Unexpected level-instance GUID validation failure");
}

lu_status
lu_level_instance_validation_report_get_summary(const lu_level_instance_validation_report* report,
                                                lu_level_instance_validation_summary* out,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Report and output are required", GLevelValidationSection);
            }
            *out = report->summary;
            out->struct_size = sizeof(*out);
            return LU_OK;
        },
        GLevelValidationSection, "Unexpected level-instance summary read failure");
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
            if (report == nullptr || out_info == nullptr || index >= report->findings.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Report, index and output are required",
                                    GLevelValidationSection);
            }
            *out_info = report->findings[index];
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GLevelValidationSection, "Unexpected level-instance finding read failure");
}

void lu_level_instance_validation_report_release(lu_level_instance_validation_report* report) {
    delete report;
}
