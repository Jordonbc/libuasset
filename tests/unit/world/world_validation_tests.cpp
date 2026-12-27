// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_validation.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "support/world/world_asset_fixture.h"

namespace {

using namespace world_asset_fixture;

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void tag_guid_struct(std::vector<uint8_t>& tags, uint32_t name, uint32_t struct_property,
                     uint32_t struct_type, uint32_t outer_name, const std::vector<uint8_t>& value) {
    put_name(tags, static_cast<int32_t>(name));
    put_name(tags, static_cast<int32_t>(struct_property));
    put32(tags, 1U);
    put_name(tags, static_cast<int32_t>(struct_type));
    put32(tags, 1U);
    put_name(tags, static_cast<int32_t>(outer_name));
    put32(tags, 0U);
    put32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

uint32_t add_class_import(uasset_package* package, uint32_t core_pkg, uint32_t class_word,
                          uint32_t engine_pkg, uint32_t class_object) {
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<int32_t>(core_pkg);
    imported.class_name.index = static_cast<int32_t>(class_word);
    imported.object_name.index = static_cast<int32_t>(class_object);
    imported.package_name.index = static_cast<int32_t>(engine_pkg);
    imported.has_package_name = 1U;
    uint32_t import_index = 0U;
    if (uasset_package_add_import(package, &imported, &import_index, nullptr) != UASSET_OK) {
        return UINT32_MAX;
    }
    return import_index;
}

bool add_export(uasset_package* package, int32_t class_ref, uint32_t object_name,
                const std::vector<uint8_t>& payload, std::size_t script_end) {
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_ref;
    entry.object_name.index = static_cast<int32_t>(object_name);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<int64_t>(script_end);
    uint32_t export_index = 0U;
    return uasset_package_add_export(package, &entry, payload.data(), payload.size(), &export_index,
                                     nullptr) == UASSET_OK;
}

PackageOwner make_level_instance_package() {
    std::vector<std::string> names = {"None",
                                      "/Script/CoreUObject",
                                      "Class",
                                      "/Script/Engine",
                                      "LevelInstance",
                                      "ActorInstanceGuid",
                                      "LevelInstanceActorGuid",
                                      "Guid",
                                      "CoreUObject",
                                      "StructProperty",
                                      "InstA",
                                      "InstB",
                                      "InstC",
                                      "InstD",
                                      "InstE",
                                      "InstF"};
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    for (const std::string& name : names) {
        if (add_name(package.get(), name.c_str()) == 0xFFFFFFFFU) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    if (add_class_import(package.get(), 1U, 2U, 3U, 4U) != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

void test_level_instance_guid_validation() {
    PackageOwner package = make_level_instance_package();
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    std::vector<uint8_t> guid_a;
    put_guid(guid_a, 1U, 2U, 3U, 4U);
    std::vector<uint8_t> guid_b;
    put_guid(guid_b, 5U, 6U, 7U, 8U);
    std::vector<uint8_t> actor_instance;
    put_guid(actor_instance, 9U, 10U, 11U, 12U);
    put_guid(actor_instance, 13U, 14U, 15U, 16U);
    std::vector<uint8_t> malformed(8U, 0U);
    std::vector<uint8_t> short_tail(8U, 0U);
    std::vector<uint8_t> long_tail(32U, 0x22U);
    for (uint32_t export_index = 0U; export_index < 6U; ++export_index) {
        std::vector<uint8_t> tags;
        std::vector<uint8_t> tail;
        if (export_index == 0U) {
            tail = guid_a;
        } else if (export_index == 1U) {
            tail = guid_a;
        } else if (export_index == 2U) {
            tail = guid_b;
            tag_guid_struct(tags, 5U, 9U, 5U, 8U, actor_instance);
        } else if (export_index == 3U) {
            // Tagged-only LevelInstanceActorGuid is bogus; native tail is absent.
            tag_guid_struct(tags, 6U, 9U, 7U, 8U, guid_a);
        } else if (export_index == 4U) {
            tail = short_tail;
            tag_guid_struct(tags, 5U, 9U, 5U, 8U, actor_instance);
        } else {
            tail = long_tail;
            tag_guid_struct(tags, 5U, 9U, 5U, 8U, malformed);
        }
        std::size_t script_end = 0U;
        const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
        CHECK(add_export(package.get(), -1, 10U + export_index, payload, script_end));
    }
    uasset_level_instance_validation_report* report = nullptr;
    CHECK(uasset_package_validate_level_instance_guids(package.get(), &report, nullptr) ==
          UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        uasset_level_instance_validation_summary summary;
        std::memset(&summary, 0, sizeof(summary));
        CHECK(uasset_level_instance_validation_report_get_summary(report, &summary, nullptr) ==
              UASSET_OK);
        CHECK(summary.export_count == 6U && summary.level_instance_export_count == 6U &&
              summary.level_instance_actor_guid_count == 3U &&
              summary.actor_instance_guid_count == 2U &&
              summary.unverified_level_instance_export_count == 2U && summary.finding_count == 6U &&
              summary.issue_flags ==
                  (UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_LEVEL_INSTANCE_ACTOR_GUID |
                   UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_ACTOR_INSTANCE_GUID |
                   UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY |
                   UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_MISSING_LEVEL_INSTANCE_ACTOR_GUID |
                   UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY));
        bool saw_duplicate_level = false;
        bool saw_unverified = false;
        bool saw_malformed = false;
        const uint32_t finding_count =
            uasset_level_instance_validation_report_finding_count(report);
        CHECK(finding_count == 6U);
        for (uint32_t index = 0U; index < finding_count; ++index) {
            uasset_level_instance_guid_finding_info finding;
            std::memset(&finding, 0, sizeof(finding));
            CHECK(uasset_level_instance_validation_report_get_finding(report, index, &finding,
                                                                      nullptr) == UASSET_OK);
            if (finding.kind ==
                UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_DUPLICATE_LEVEL_INSTANCE_ACTOR_GUID) {
                saw_duplicate_level = finding.guid_words[0] == 1U && finding.export_index == 1U;
            }
            if (finding.kind ==
                UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_UNVERIFIED_LEVEL_INSTANCE_BOUNDARY) {
                saw_unverified = saw_unverified || finding.export_index == 3U ||
                                 finding.export_index == 4U || finding.export_index == 5U;
            }
            if (finding.kind == UASSET_LEVEL_INSTANCE_VALIDATION_ISSUE_MALFORMED_GUID_PROPERTY) {
                saw_malformed = finding.export_index == 5U;
            }
        }
        CHECK(saw_duplicate_level && saw_unverified && saw_malformed);
        uasset_level_instance_validation_report_release(report);
    }
    // Unique native GUID only produces no findings.
    {
        PackageOwner unique_package = make_level_instance_package();
        CHECK(unique_package != nullptr);
        if (unique_package) {
            std::vector<uint8_t> empty_tags;
            std::size_t script_end = 0U;
            const std::vector<uint8_t> payload = build_payload(empty_tags, guid_b, &script_end);
            CHECK(add_export(unique_package.get(), -1, 10U, payload, script_end));
            report = nullptr;
            CHECK(uasset_package_validate_level_instance_guids(unique_package.get(), &report,
                                                               nullptr) == UASSET_OK);
            CHECK(report != nullptr);
            if (report) {
                uasset_level_instance_validation_summary summary;
                std::memset(&summary, 0, sizeof(summary));
                CHECK(uasset_level_instance_validation_report_get_summary(report, &summary,
                                                                          nullptr) == UASSET_OK);
                CHECK(summary.issue_flags == 0U && summary.finding_count == 0U &&
                      summary.level_instance_actor_guid_count == 1U &&
                      summary.unverified_level_instance_export_count == 0U);
                uasset_level_instance_validation_report_release(report);
            }
        }
    }
    CHECK(uasset_package_validate_level_instance_guids(nullptr, &report, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_level_instance_validation_report_finding_count(nullptr) == 0U);
    uasset_level_instance_validation_report_release(nullptr);
}

std::vector<uint8_t> build_tile_value(uint32_t package_name_index, uint32_t lod_name_count) {
    std::vector<uint8_t> out;
    put_name(out, static_cast<int32_t>(package_name_index));
    put32(out, 0U);
    put32(out, 0U);
    put32(out, 0U);
    for (uint32_t index = 0U; index < 6U; ++index) {
        putf32(out, 0.0F);
    }
    put32(out, 0U); /* empty layer FString */
    put32(out, 0U);
    put32(out, 0U);
    put32(out, 0U);
    put32(out, 0U);
    put_bool32(out, false);
    put_bool32(out, false);
    put32(out, 0U); /* empty parent FString */
    put32(out, 0U); /* lod_count */
    put32(out, 0U); /* z_order */
    put32(out, lod_name_count);
    for (uint32_t index = 0U; index < lod_name_count; ++index) {
        put_name(out, 15);
    }
    return out;
}

PackageOwner build_consistency_package(bool world_tile_present, bool include_composition,
                                       bool settings_enabled, uint32_t tile_count,
                                       bool lod_name_mismatch) {
    std::vector<std::string> names = {"None",
                                      "/Script/CoreUObject",
                                      "Class",
                                      "/Script/Engine",
                                      "WorldComposition",
                                      "WorldSettings",
                                      "Tiles",
                                      "ArrayProperty",
                                      "StructProperty",
                                      "WorldCompositionTile",
                                      "bEnableWorldComposition",
                                      "BoolProperty",
                                      "TilePkg",
                                      "MapExport",
                                      "SettingsExport",
                                      "CompExport",
                                      "LodPkg"};
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    for (const std::string& name : names) {
        if (add_name(package.get(), name.c_str()) == 0xFFFFFFFFU) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    const uint32_t composition_import = add_class_import(package.get(), 1U, 2U, 3U, 4U);
    const uint32_t settings_import = add_class_import(package.get(), 1U, 2U, 3U, 5U);
    if (composition_import == UINT32_MAX || settings_import == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    {
        std::vector<uint8_t> tags;
        tag_bool(tags, 10U, 11U, settings_enabled);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        if (!add_export(package.get(), -static_cast<int32_t>(settings_import) - 1, 14U, payload,
                        script_end)) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    if (include_composition) {
        std::vector<uint8_t> tiles_value;
        put32(tiles_value, tile_count);
        for (uint32_t index = 0U; index < tile_count; ++index) {
            const std::vector<uint8_t> tile =
                build_tile_value(12U, lod_name_mismatch && index == 0U ? 1U : 0U);
            tiles_value.insert(tiles_value.end(), tile.begin(), tile.end());
        }
        std::vector<uint8_t> tags;
        tag_array(tags, 6U, 7U, 8U, tiles_value);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        if (!add_export(package.get(), -static_cast<int32_t>(composition_import) - 1, 15U, payload,
                        script_end)) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    libuasset::ValueResult<libuasset::FString> package_name =
        libuasset::FString::from_ascii("/Game/Maps/TilePkg");
    if (!package_name) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package->package.summary.package_name = *package_name;
    package->package.summary.versions.ue4 = libuasset::kCurrentUE4Version;
    package->package.summary.versions.ue5 = libuasset::kCurrentUE5Version;
    package->package.world_tile_info.present = world_tile_present;
    package->package.world_tile_info.info = libuasset::WorldTileInfo{};
    return package;
}

void test_world_composition_consistency() {
    {
        PackageOwner package = build_consistency_package(true, true, true, 1U, false);
        CHECK(package != nullptr);
        if (package) {
            uasset_world_composition_validation validation;
            std::memset(&validation, 0, sizeof(validation));
            CHECK(uasset_package_validate_world_composition_consistency(package.get(), &validation,
                                                                        nullptr) == UASSET_OK);
            CHECK(validation.struct_size == sizeof(validation) && validation.issue_flags == 0U &&
                  validation.export_count == 2U && validation.composition_export_count == 1U &&
                  validation.world_settings_export_count == 1U && validation.tile_count == 1U &&
                  validation.has_world_tile_section == 1U &&
                  validation.has_composition_export == 1U &&
                  validation.has_composition_tiles == 1U && validation.has_world_settings == 1U &&
                  validation.has_enable_world_composition == 1U &&
                  validation.enable_world_composition == 1U &&
                  validation.cross_package_existence_unverified == 1U);
        }
    }
    {
        PackageOwner package = build_consistency_package(false, true, false, 2U, true);
        CHECK(package != nullptr);
        if (package) {
            uasset_world_composition_validation validation;
            std::memset(&validation, 0, sizeof(validation));
            CHECK(uasset_package_validate_world_composition_consistency(package.get(), &validation,
                                                                        nullptr) == UASSET_OK);
            CHECK((validation.issue_flags &
                   UASSET_WORLD_COMPOSITION_ISSUE_COMPOSITION_WITHOUT_WORLD_TILE) != 0U);
            CHECK((validation.issue_flags & UASSET_WORLD_COMPOSITION_ISSUE_DISABLED_WITH_TILES) !=
                  0U);
            CHECK((validation.issue_flags &
                   UASSET_WORLD_COMPOSITION_ISSUE_DUPLICATE_TILE_PACKAGE_NAME) != 0U);
            CHECK((validation.issue_flags &
                   UASSET_WORLD_COMPOSITION_ISSUE_TILE_LOD_COUNT_MISMATCH) != 0U);
            CHECK(validation.duplicate_tile_name_count == 1U &&
                  validation.lod_mismatch_count == 1U);
        }
    }
    {
        PackageOwner package = build_consistency_package(true, false, true, 0U, false);
        CHECK(package != nullptr);
        if (package) {
            uasset_world_composition_validation validation;
            std::memset(&validation, 0, sizeof(validation));
            CHECK(uasset_package_validate_world_composition_consistency(package.get(), &validation,
                                                                        nullptr) == UASSET_OK);
            CHECK((validation.issue_flags &
                   UASSET_WORLD_COMPOSITION_ISSUE_WORLD_TILE_WITHOUT_COMPOSITION) != 0U);
            CHECK((validation.issue_flags &
                   UASSET_WORLD_COMPOSITION_ISSUE_ENABLED_WITHOUT_COMPOSITION) != 0U);
        }
    }
    CHECK(uasset_package_validate_world_composition_consistency(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_level_instance_guid_validation();
    test_world_composition_consistency();
    return GFailures == 0 ? 0 : 1;
}
