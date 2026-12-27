// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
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

void sput32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<uint8_t>((value >> (24U - shift)) & 0xFFU));
    }
}

void sput_name(std::vector<uint8_t>& out, uint32_t index, uint32_t number = 0U) {
    sput32(out, index);
    sput32(out, number);
}

void stag_leaf(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, uint32_t size,
               uint8_t flags) {
    sput_name(tags, name);
    sput_name(tags, type);
    sput32(tags, 0U);
    sput32(tags, size);
    tags.push_back(flags);
}

void stag_bool(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, bool value) {
    stag_leaf(tags, name, type, 0U, value ? 0x10U : 0x00U);
}

void stag_int(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t value) {
    stag_leaf(tags, name, type, 4U, 0U);
    sput32(tags, static_cast<uint32_t>(value));
}

void stag_float(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, float value) {
    uint32_t bits = 0U;
    std::memcpy(&bits, &value, 4U);
    stag_leaf(tags, name, type, 4U, 0U);
    sput32(tags, bits);
}

void stag_name(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t value_index,
               int32_t value_number = 0) {
    stag_leaf(tags, name, type, 8U, 0U);
    sput_name(tags, static_cast<uint32_t>(value_index), static_cast<uint32_t>(value_number));
}

void stag_object(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t ref) {
    stag_leaf(tags, name, type, 4U, 0U);
    sput32(tags, static_cast<uint32_t>(ref));
}

void stag_array(std::vector<uint8_t>& tags, uint32_t name, uint32_t array_type, uint32_t child_type,
                const std::vector<uint8_t>& value) {
    sput_name(tags, name);
    sput_name(tags, array_type);
    sput32(tags, 1U);
    sput_name(tags, child_type);
    sput32(tags, 0U);
    sput32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

void stag_struct(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, uint32_t struct_type,
                 uint32_t outer_name, const std::vector<uint8_t>& value) {
    sput_name(tags, name);
    sput_name(tags, type);
    sput32(tags, 1U);
    sput_name(tags, struct_type);
    sput32(tags, 1U);
    sput_name(tags, outer_name);
    sput32(tags, 0U);
    sput32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

std::vector<uint8_t> sbuild_payload(const std::vector<uint8_t>& tags,
                                    const std::vector<uint8_t>& tail, std::size_t& script_end) {
    std::vector<uint8_t> payload;
    payload.push_back(0U);
    payload.insert(payload.end(), tags.begin(), tags.end());
    sput_name(payload, 0U);
    script_end = payload.size();
    sput32(payload, 0U);
    payload.insert(payload.end(), tail.begin(), tail.end());
    return payload;
}

PackageOwner make_swapped_package(const std::string& package_path, const std::string& class_name,
                                  const std::vector<uint8_t>& payload, std::int64_t script_end,
                                  const std::vector<std::string>& extra, bool fortnite = false,
                                  uint32_t fmb_version = 0U) {
    PackageOwner package = make_class_package(package_path, class_name, payload, script_end, extra,
                                              fortnite, fmb_version);
    if (package) {
        package->package.byte_swapped = true;
    }
    return package;
}

void test_world_members_cases() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    std::vector<uint8_t> streaming;
    sput32(streaming, 2U);
    sput32(streaming, static_cast<uint32_t>(-1));
    sput32(streaming, 0U);
    stag_array(tags, 5U, 7U, 8U, streaming);
    std::vector<uint8_t> extra_refs;
    sput32(extra_refs, 1U);
    sput32(extra_refs, static_cast<uint32_t>(-1));
    stag_array(tags, 6U, 7U, 8U, extra_refs);
    std::vector<uint8_t> layers;
    sput32(layers, 1U);
    sput32(layers, static_cast<uint32_t>(-1));
    stag_array(tags, 9U, 7U, 8U, layers);
    const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
    PackageOwner package = make_swapped_package(
        "/Script/Engine", "World", payload, static_cast<std::int64_t>(script_end),
        {"StreamingLevels", "ExtraReferencedObjects", "ArrayProperty", "ObjectProperty", "Layers"});
    CHECK(package != nullptr);
    uasset_world_members* valid = nullptr;
    if (package) {
        CHECK(uasset_package_decode_world_members(package.get(), 0U, &valid, nullptr) == UASSET_OK);
        CHECK(valid != nullptr);
        if (valid != nullptr) {
            uasset_world_members_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_world_members_get_info(valid, &info, nullptr) == UASSET_OK);
            CHECK(info.has_streaming_levels == 1U && info.streaming_level_count == 2U &&
                  info.has_extra_referenced_objects == 1U &&
                  info.extra_referenced_object_count == 1U && info.has_layers == 1U &&
                  info.layer_count == 1U);
            int32_t ref = 0;
            CHECK(uasset_world_members_get_streaming_level(valid, 1U, &ref, nullptr) == UASSET_OK &&
                  ref == 0);
            CHECK(uasset_world_members_get_extra_referenced_object(valid, 0U, &ref, nullptr) ==
                      UASSET_OK &&
                  ref == -1);
            CHECK(uasset_world_members_get_layer(valid, 0U, &ref, nullptr) == UASSET_OK &&
                  ref == -1);
            CHECK(uasset_world_members_get_layer(valid, 1U, &ref, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_world_members_get_streaming_level(valid, 2U, &ref, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
    // Absent fields.
    std::vector<uint8_t> empty_tags;
    const std::vector<uint8_t> empty_payload = sbuild_payload(empty_tags, empty_tail, script_end);
    PackageOwner empty = make_swapped_package("/Script/Engine", "World", empty_payload,
                                              static_cast<std::int64_t>(script_end), {});
    CHECK(empty != nullptr);
    if (empty) {
        uasset_world_members* members = nullptr;
        CHECK(uasset_package_decode_world_members(empty.get(), 0U, &members, nullptr) == UASSET_OK);
        CHECK(members != nullptr);
        if (members != nullptr) {
            uasset_world_members_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_world_members_get_info(members, &info, nullptr) == UASSET_OK);
            CHECK(info.has_streaming_levels == 0U && info.streaming_level_count == 0U &&
                  info.has_extra_referenced_objects == 0U &&
                  info.extra_referenced_object_count == 0U && info.has_layers == 0U &&
                  info.layer_count == 0U);
            int32_t ref = 9;
            CHECK(uasset_world_members_get_streaming_level(members, 0U, &ref, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT &&
                  ref == 9);
            uasset_world_members_release(members);
        }
    }
    // Wrong identity: actor export carrying world property names is refused.
    const std::vector<uint8_t> wrong_payload = sbuild_payload(tags, empty_tail, script_end);
    PackageOwner wrong = make_swapped_package(
        "/Script/Engine", "Actor", wrong_payload, static_cast<std::int64_t>(script_end),
        {"StreamingLevels", "ExtraReferencedObjects", "ArrayProperty", "ObjectProperty"});
    CHECK(wrong != nullptr);
    if (wrong) {
        uasset_world_members* sentinel = valid;
        CHECK(uasset_package_decode_world_members(wrong.get(), 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              sentinel == valid);
    }
    // Wrong property type.
    std::vector<uint8_t> bad_tags;
    stag_int(bad_tags, 5U, 6U, 1);
    const std::vector<uint8_t> bad_payload = sbuild_payload(bad_tags, empty_tail, script_end);
    PackageOwner bad = make_swapped_package("/Script/Engine", "World", bad_payload,
                                            static_cast<std::int64_t>(script_end),
                                            {"StreamingLevels", "IntProperty"});
    CHECK(bad != nullptr);
    if (bad) {
        uasset_world_members* sentinel = valid;
        CHECK(uasset_package_decode_world_members(bad.get(), 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              sentinel == valid);
        CHECK(uasset_package_decode_world_members(bad.get(), 2U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_world_members(NULL, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_world_members(bad.get(), 0U, NULL, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    CHECK(uasset_world_members_get_info(NULL, NULL, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_world_members_release(valid);
    uasset_world_members_release(NULL);
}

void test_level_reflected_cases() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    stag_object(tags, 5U, 12U, -1);
    stag_object(tags, 6U, 12U, 0);
    stag_object(tags, 7U, 12U, -1);
    std::vector<uint8_t> guid;
    sput32(guid, 0x11U);
    sput32(guid, 0x22U);
    sput32(guid, 0x33U);
    sput32(guid, 0x44U);
    stag_struct(tags, 8U, 13U, 14U, 15U, guid);
    std::vector<uint8_t> vector;
    sput32(vector, 7U);
    sput32(vector, 8U);
    sput32(vector, 9U);
    stag_struct(tags, 9U, 13U, 16U, 15U, vector);
    stag_float(tags, 10U, 17U, 12.5F);
    stag_float(tags, 11U, 17U, 34.0F);
    stag_object(tags, 18U, 12U, -1);
    std::vector<uint8_t> geometry;
    sput32(geometry, 3U);
    geometry.push_back(1U);
    geometry.push_back(2U);
    geometry.push_back(3U);
    stag_array(tags, 19U, 24U, 22U, geometry);
    std::vector<uint8_t> nav;
    sput32(nav, 2U);
    sput32(nav, 10U);
    sput32(nav, 20U);
    stag_array(tags, 20U, 24U, 27U, nav);
    std::vector<uint8_t> soft_value;
    sput_name(soft_value, 25U);
    sput_name(soft_value, 26U);
    sput32(soft_value, 3U);
    soft_value.push_back('s');
    soft_value.push_back('u');
    soft_value.push_back('b');
    stag_leaf(tags, 21U, 23U, static_cast<uint32_t>(soft_value.size()), 0U);
    tags.insert(tags.end(), soft_value.begin(), soft_value.end());
    const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
    PackageOwner package = make_swapped_package("/Script/Engine", "Level", payload,
                                                static_cast<std::int64_t>(script_end),
                                                {"LevelScriptActor",
                                                 "WorldSettings",
                                                 "WorldDataLayers",
                                                 "LevelBuildDataId",
                                                 "LightBuildLevelOffset",
                                                 "LightmapTotalSize",
                                                 "ShadowmapTotalSize",
                                                 "ObjectProperty",
                                                 "StructProperty",
                                                 "Guid",
                                                 "IntVector",
                                                 "CoreUObject",
                                                 "FloatProperty",
                                                 "MapBuildData",
                                                 "StaticNavigableGeometry",
                                                 "NavDataChunks",
                                                 "WorldPartitionRuntimeCell",
                                                 "ByteProperty",
                                                 "SoftObjectProperty",
                                                 "ArrayProperty",
                                                 "/Game/CellPkg",
                                                 "CellAsset",
                                                 "IntProperty"},
                                                true, 192U);
    CHECK(package != nullptr);
    if (package) {
        uasset_level_reflected_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_level_reflected(package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_level_script_actor == 1U && info.level_script_actor_ref == -1 &&
              info.has_world_settings == 1U && info.world_settings_ref == 0 &&
              info.has_world_data_layers == 1U && info.world_data_layers_ref == -1 &&
              info.has_level_build_data_id == 1U && info.level_build_data_id_words[0] == 0x11U &&
              info.level_build_data_id_words[3] == 0x44U &&
              info.has_light_build_level_offset == 1U && info.light_build_level_offset[0] == 7 &&
              info.light_build_level_offset[2] == 9 && info.has_lightmap_total_size == 1U &&
              info.lightmap_total_size == 12.5 && info.has_shadowmap_total_size == 1U &&
              info.shadowmap_total_size == 34.0 && info.has_map_build_data == 1U &&
              info.map_build_data_ref == -1 && info.has_static_navigable_geometry == 1U &&
              info.static_navigable_geometry_decoded == 1U &&
              info.static_navigable_geometry_size == 3U && info.has_nav_data_chunks == 1U &&
              info.nav_data_chunks_kind == UASSET_VALUE_ARRAY && info.nav_data_chunks_count == 2U &&
              info.nav_data_chunks_value_size > 0U && info.has_world_partition_runtime_cell == 1U &&
              info.world_partition_runtime_cell_decoded == 1U &&
              info.world_partition_runtime_cell_has_soft_path_names == 1U &&
              info.world_partition_runtime_cell_package_name.index == 25 &&
              info.world_partition_runtime_cell_asset_name.index == 26);
        uasset_level_reflected_extras* extras = nullptr;
        CHECK(uasset_package_decode_level_reflected_extras(package.get(), 0U, &extras, nullptr) ==
              UASSET_OK);
        CHECK(extras != nullptr);
        if (extras != nullptr) {
            const uint8_t* raw = nullptr;
            size_t raw_size = 0U;
            CHECK(uasset_level_reflected_extras_get_nav_data_chunks_raw(extras, &raw, &raw_size,
                                                                        nullptr) == UASSET_OK &&
                  raw != nullptr && raw_size > 0U);
            CHECK(uasset_level_reflected_extras_get_static_navigable_geometry(
                      extras, &raw, &raw_size, nullptr) == UASSET_OK &&
                  raw != nullptr && raw_size == 3U && raw[0] == 1U && raw[2] == 3U);
            uasset_string path = {nullptr, 0U};
            CHECK(uasset_level_reflected_extras_get_world_partition_runtime_cell_path(
                      extras, &path, nullptr) == UASSET_OK &&
                  path.data != nullptr &&
                  std::string(path.data, path.length).find("Cell") != std::string::npos);
            uasset_string_release(&path);
            uasset_level_reflected_extras_release(extras);
        }
    }
    // Absent fields.
    std::vector<uint8_t> empty_tags;
    const std::vector<uint8_t> empty_payload = sbuild_payload(empty_tags, empty_tail, script_end);
    PackageOwner empty = make_swapped_package("/Script/Engine", "Level", empty_payload,
                                              static_cast<std::int64_t>(script_end), {});
    if (empty) {
        uasset_level_reflected_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_level_reflected(empty.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_level_script_actor == 0U &&
              info.has_world_settings == 0U && info.has_world_data_layers == 0U &&
              info.has_level_build_data_id == 0U && info.has_light_build_level_offset == 0U &&
              info.has_lightmap_total_size == 0U && info.has_shadowmap_total_size == 0U);
    }
    // Malformed present GUID value.
    std::vector<uint8_t> bad_tags;
    std::vector<uint8_t> short_guid(8U, 0U);
    stag_struct(bad_tags, 5U, 6U, 7U, 8U, short_guid);
    const std::vector<uint8_t> bad_payload = sbuild_payload(bad_tags, empty_tail, script_end);
    PackageOwner bad = make_swapped_package(
        "/Script/Engine", "Level", bad_payload, static_cast<std::int64_t>(script_end),
        {"LevelBuildDataId", "StructProperty", "Guid", "CoreUObject"});
    if (bad) {
        uasset_level_reflected_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_level_reflected_info unchanged = sentinel;
        CHECK(uasset_package_decode_level_reflected(bad.get(), 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
        CHECK(uasset_package_decode_level_reflected(bad.get(), 3U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_level_reflected(NULL, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_level_reflected(bad.get(), 0U, NULL, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_partition_discovery_cases() {
    std::vector<uint8_t> empty_tail;
    // Absent WorldSettings on a Level export.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Level", payload,
                                                    static_cast<std::int64_t>(script_end), {});
        if (package) {
            uint8_t has_settings = 9U, is_local = 9U, has_partition = 9U;
            int32_t settings_ref = 9, partition_ref = 9;
            uint32_t settings_export = 9U;
            CHECK(uasset_package_discover_world_partition(
                      package.get(), 0U, &has_settings, &settings_ref, &is_local, &settings_export,
                      &has_partition, &partition_ref, nullptr) == UASSET_OK);
            CHECK(has_settings == 0U && settings_ref == 0 && is_local == 0U &&
                  settings_export == 0U && has_partition == 0U && partition_ref == 0);
        }
    }
    // Imported WorldSettings reference is reported non-local without fabricated partition.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        stag_object(tags, 5U, 6U, -1);
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Level", payload,
                                                    static_cast<std::int64_t>(script_end),
                                                    {"WorldSettings", "ObjectProperty"});
        if (package) {
            uint8_t has_settings = 0U, is_local = 9U, has_partition = 9U;
            int32_t settings_ref = 0, partition_ref = 9;
            uint32_t settings_export = 9U;
            CHECK(uasset_package_discover_world_partition(
                      package.get(), 0U, &has_settings, &settings_ref, &is_local, &settings_export,
                      &has_partition, &partition_ref, nullptr) == UASSET_OK);
            CHECK(has_settings == 1U && settings_ref == -1 && is_local == 0U &&
                  settings_export == 0U && has_partition == 0U && partition_ref == 0);
        }
    }
    // Invalid local WorldSettings reference and null arguments preserve outputs.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        stag_object(tags, 5U, 6U, 999);
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Level", payload,
                                                    static_cast<std::int64_t>(script_end),
                                                    {"WorldSettings", "ObjectProperty"});
        if (package) {
            uint8_t has_settings = 9U, is_local = 9U, has_partition = 9U;
            int32_t settings_ref = 9, partition_ref = 9;
            uint32_t settings_export = 9U;
            CHECK(uasset_package_discover_world_partition(
                      package.get(), 0U, &has_settings, &settings_ref, &is_local, &settings_export,
                      &has_partition, &partition_ref, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
                  has_settings == 9U && settings_ref == 9 && is_local == 9U &&
                  settings_export == 9U && has_partition == 9U && partition_ref == 9);
            CHECK(uasset_package_discover_world_partition(
                      NULL, 0U, &has_settings, &settings_ref, &is_local, &settings_export,
                      &has_partition, &partition_ref, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
    // Swapped Level -> local WorldSettings -> WorldPartition chain.
    {
        PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
        CHECK(package != nullptr);
        if (package) {
            const char* names[] = {
                "None",        "/Script/CoreUObject", "Class",          "/Script/Engine",
                "Level",       "WorldSettings",       "WorldPartition", "ObjectProperty",
                "LevelExport", "SettingsExport"};
            for (const char* name : names) {
                CHECK(add_name(package.get(), name) != 0xFFFFFFFFU);
            }
            uasset_import_info import;
            std::memset(&import, 0, sizeof(import));
            import.class_package.index = 1;
            import.class_name.index = 2;
            import.object_name.index = 4;
            import.package_name.index = 3;
            import.has_package_name = 1U;
            uint32_t import_index = 0U;
            CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) ==
                  UASSET_OK);
            std::vector<uint8_t> level_tags;
            stag_object(level_tags, 5U, 7U, 2);
            std::size_t level_end = 0U;
            const std::vector<uint8_t> level_payload =
                sbuild_payload(level_tags, empty_tail, level_end);
            uasset_export_info level_export;
            std::memset(&level_export, 0, sizeof(level_export));
            level_export.class_index = -static_cast<int32_t>(import_index) - 1;
            level_export.object_name.index = 8;
            level_export.first_export_dependency = -1;
            level_export.has_script_offsets = 1U;
            level_export.script_serialization_start_offset = 0;
            level_export.script_serialization_end_offset = static_cast<int64_t>(level_end);
            uint32_t level_index = 0U;
            CHECK(uasset_package_add_export(package.get(), &level_export, level_payload.data(),
                                            level_payload.size(), &level_index,
                                            nullptr) == UASSET_OK);
            std::vector<uint8_t> settings_tags;
            stag_object(settings_tags, 6U, 7U, -1);
            std::size_t settings_end = 0U;
            const std::vector<uint8_t> settings_payload =
                sbuild_payload(settings_tags, empty_tail, settings_end);
            uasset_export_info settings_export;
            std::memset(&settings_export, 0, sizeof(settings_export));
            settings_export.class_index = -static_cast<int32_t>(import_index) - 1;
            settings_export.object_name.index = 9;
            settings_export.first_export_dependency = -1;
            settings_export.has_script_offsets = 1U;
            settings_export.script_serialization_start_offset = 0;
            settings_export.script_serialization_end_offset = static_cast<int64_t>(settings_end);
            uint32_t settings_index = 0U;
            CHECK(uasset_package_add_export(package.get(), &settings_export,
                                            settings_payload.data(), settings_payload.size(),
                                            &settings_index, nullptr) == UASSET_OK);
            package->package.byte_swapped = true;
            uint8_t has_settings = 0U, is_local = 0U, has_partition = 0U;
            int32_t settings_ref = 0, partition_ref = 0;
            uint32_t settings_export_index = 0U;
            CHECK(uasset_package_discover_world_partition(package.get(), level_index, &has_settings,
                                                          &settings_ref, &is_local,
                                                          &settings_export_index, &has_partition,
                                                          &partition_ref, nullptr) == UASSET_OK);
            CHECK(has_settings == 1U && settings_ref == 2 && is_local == 1U &&
                  settings_export_index == settings_index && has_partition == 1U &&
                  partition_ref == -1);
        }
    }
}

void test_actor_fields_cases() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    stag_object(tags, 5U, 11U, -1);
    stag_object(tags, 6U, 11U, 0);
    stag_name(tags, 7U, 12U, 3);
    std::vector<uint8_t> actor_guid;
    sput32(actor_guid, 0x21U);
    sput32(actor_guid, 0x22U);
    sput32(actor_guid, 0x23U);
    sput32(actor_guid, 0x24U);
    stag_struct(tags, 8U, 13U, 14U, 15U, actor_guid);
    std::vector<uint8_t> content_guid;
    sput32(content_guid, 0x31U);
    sput32(content_guid, 0x32U);
    sput32(content_guid, 0x33U);
    sput32(content_guid, 0x34U);
    stag_struct(tags, 9U, 13U, 14U, 15U, content_guid);
    std::vector<uint8_t> names;
    sput32(names, 2U);
    sput_name(names, 3U, 0U);
    sput_name(names, 4U, 1U);
    stag_array(tags, 10U, 16U, 12U, names);
    const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
    PackageOwner package = make_swapped_package(
        "/Script/Engine", "Actor", payload, static_cast<std::int64_t>(script_end),
        {"RootComponent", "ParentComponent", "FolderPath", "ActorGuid", "ContentBundleGuid", "Tags",
         "ObjectProperty", "NameProperty", "StructProperty", "Guid", "CoreUObject",
         "ArrayProperty"});
    CHECK(package != nullptr);
    uasset_actor_fields* valid = nullptr;
    if (package) {
        CHECK(uasset_package_decode_actor_fields(package.get(), 0U, &valid, nullptr) == UASSET_OK);
        CHECK(valid != nullptr);
        if (valid != nullptr) {
            uasset_actor_fields_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_actor_fields_get_info(valid, &info, nullptr) == UASSET_OK);
            CHECK(info.has_root_component == 1U && info.root_component_ref == -1 &&
                  info.has_parent_component == 1U && info.parent_component_ref == 0 &&
                  info.has_folder_path == 1U && info.folder_path.index == 3 &&
                  info.has_actor_guid == 1U && info.actor_guid_words[0] == 0x21U &&
                  info.has_content_bundle_guid == 1U &&
                  info.content_bundle_guid_words[3] == 0x34U && info.has_tags == 1U &&
                  info.tag_count == 2U);
            uasset_name_ref tag;
            CHECK(uasset_actor_fields_get_tag(valid, 1U, &tag, nullptr) == UASSET_OK &&
                  tag.index == 4 && tag.number == 1);
            CHECK(uasset_actor_fields_get_tag(valid, 2U, &tag, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
    // Absent fields.
    std::vector<uint8_t> empty_tags;
    const std::vector<uint8_t> empty_payload = sbuild_payload(empty_tags, empty_tail, script_end);
    PackageOwner empty = make_swapped_package("/Script/Engine", "Actor", empty_payload,
                                              static_cast<std::int64_t>(script_end), {});
    if (empty) {
        uasset_actor_fields* actor = nullptr;
        CHECK(uasset_package_decode_actor_fields(empty.get(), 0U, &actor, nullptr) == UASSET_OK);
        CHECK(actor != nullptr);
        if (actor != nullptr) {
            uasset_actor_fields_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_actor_fields_get_info(actor, &info, nullptr) == UASSET_OK);
            CHECK(info.has_root_component == 0U && info.has_parent_component == 0U &&
                  info.has_folder_path == 0U && info.has_actor_guid == 0U &&
                  info.has_content_bundle_guid == 0U && info.has_tags == 0U &&
                  info.tag_count == 0U);
            uasset_actor_fields_release(actor);
        }
    }
    // Wrong field value type fails without replacing a prior handle.
    std::vector<uint8_t> bad_tags;
    stag_int(bad_tags, 5U, 6U, 1);
    const std::vector<uint8_t> bad_payload = sbuild_payload(bad_tags, empty_tail, script_end);
    PackageOwner bad = make_swapped_package("/Script/Engine", "Actor", bad_payload,
                                            static_cast<std::int64_t>(script_end),
                                            {"RootComponent", "IntProperty"});
    if (bad) {
        uasset_actor_fields* sentinel = valid;
        CHECK(uasset_package_decode_actor_fields(bad.get(), 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              sentinel == valid);
        CHECK(uasset_package_decode_actor_fields(NULL, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_actor_fields(bad.get(), 0U, NULL, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
    CHECK(uasset_actor_fields_get_info(NULL, NULL, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_actor_fields_release(valid);
    uasset_actor_fields_release(NULL);
}

void test_main_package_actor_cases() {
    std::vector<uint8_t> empty_tail;
    // Absent ParentComponent: any external actor is a main-package actor.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Actor", payload,
                                                    static_cast<std::int64_t>(script_end),
                                                    {"ParentComponent", "ObjectProperty"});
        if (package) {
            uint8_t result = 9U;
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 1U, &result, nullptr) ==
                      UASSET_OK &&
                  result == 1U);
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 0U, &result, nullptr) ==
                      UASSET_OK &&
                  result == 0U);
        }
    }
    // Present null ParentComponent also counts as no explicit parent.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        stag_object(tags, 5U, 6U, 0);
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Actor", payload,
                                                    static_cast<std::int64_t>(script_end),
                                                    {"ParentComponent", "ObjectProperty"});
        if (package) {
            uint8_t result = 9U;
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 1U, &result, nullptr) ==
                      UASSET_OK &&
                  result == 1U);
        }
    }
    // Present non-null ParentComponent: never a main-package actor.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        stag_object(tags, 5U, 6U, -1);
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Actor", payload,
                                                    static_cast<std::int64_t>(script_end),
                                                    {"ParentComponent", "ObjectProperty"});
        if (package) {
            uint8_t result = 9U;
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 1U, &result, nullptr) ==
                      UASSET_OK &&
                  result == 0U);
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 2U, &result, nullptr) ==
                      UASSET_OK &&
                  result == 0U);
        }
    }
    // Malformed ParentComponent and argument validation preserve output.
    {
        std::size_t script_end = 0U;
        std::vector<uint8_t> tags;
        stag_int(tags, 5U, 6U, 1);
        const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
        PackageOwner package = make_swapped_package("/Script/Engine", "Actor", payload,
                                                    static_cast<std::int64_t>(script_end),
                                                    {"ParentComponent", "IntProperty"});
        if (package) {
            uint8_t result = 9U;
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 1U, &result, nullptr) ==
                      UASSET_ERROR_MALFORMED_PROPERTY &&
                  result == 9U);
            CHECK(uasset_actor_is_main_package_actor(package.get(), 0U, 1U, nullptr, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(uasset_actor_is_main_package_actor(nullptr, 0U, 1U, &result, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT);
        }
    }
}

void test_actor_component_cases() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    stag_name(tags, 5U, 7U, 3);
    stag_bool(tags, 6U, 8U, true);
    const std::vector<uint8_t> payload = sbuild_payload(tags, empty_tail, script_end);
    PackageOwner package = make_swapped_package(
        "/Script/Engine", "ActorComponent", payload, static_cast<std::int64_t>(script_end),
        {"CreationMethod", "bIsEditorOnly", "NameProperty", "BoolProperty"});
    CHECK(package != nullptr);
    if (package) {
        uasset_actor_component_fields_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_actor_component_fields(package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.has_creation_method == 1U && info.has_creation_method_name == 1U &&
              info.creation_method_name.index == 3 && info.has_creation_method_numeric == 0U &&
              info.has_is_editor_only == 1U && info.is_editor_only == 1U);
    }
    // Absent fields.
    std::vector<uint8_t> empty_tags;
    const std::vector<uint8_t> empty_payload = sbuild_payload(empty_tags, empty_tail, script_end);
    PackageOwner empty = make_swapped_package("/Script/Engine", "ActorComponent", empty_payload,
                                              static_cast<std::int64_t>(script_end), {});
    if (empty) {
        uasset_actor_component_fields_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_package_decode_actor_component_fields(empty.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_creation_method == 0U &&
              info.has_creation_method_name == 0U && info.has_creation_method_numeric == 0U &&
              info.has_is_editor_only == 0U && info.is_editor_only == 0U);
    }
    // Wrong CreationMethod value kind preserves outputs.
    std::vector<uint8_t> bad_tags;
    stag_bool(bad_tags, 5U, 6U, true);
    const std::vector<uint8_t> bad_payload = sbuild_payload(bad_tags, empty_tail, script_end);
    PackageOwner bad = make_swapped_package("/Script/Engine", "ActorComponent", bad_payload,
                                            static_cast<std::int64_t>(script_end),
                                            {"CreationMethod", "BoolProperty"});
    if (bad) {
        uasset_actor_component_fields_info sentinel;
        std::memset(&sentinel, 0x5A, sizeof(sentinel));
        const uasset_actor_component_fields_info unchanged = sentinel;
        CHECK(uasset_package_decode_actor_component_fields(bad.get(), 0U, &sentinel, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              std::memcmp(&sentinel, &unchanged, sizeof(sentinel)) == 0);
        CHECK(uasset_package_decode_actor_component_fields(NULL, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_actor_component_fields(bad.get(), 0U, NULL, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

} // namespace

int main() {
    test_world_members_cases();
    test_level_reflected_cases();
    test_partition_discovery_cases();
    test_actor_fields_cases();
    test_main_package_actor_cases();
    test_actor_component_cases();
    return GFailures == 0 ? 0 : 1;
}
