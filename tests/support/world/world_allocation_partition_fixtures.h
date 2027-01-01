// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_PARTITION_FIXTURES_H
#define LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_PARTITION_FIXTURES_H

/**
 * Synthetic World Partition, descriptor, registry and validation fixtures for
 * allocation sweep tests.
 */

#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/advanced/world/world_partition_runtime.h>
#include <libuasset/advanced/world/world_partition_validation.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "support/world/world_allocation_fixtures.h"

namespace world_allocation {

using world_asset_fixture::putf64;

/** Builds one relative bounds pair used by descriptor payloads. */
inline void put_relative_bounds(std::vector<uint8_t>& out, double base, bool valid) {
    for (unsigned index = 0U; index < 3U; ++index) {
        putf64(out, base + static_cast<double>(index));
    }
    for (unsigned index = 0U; index < 4U; ++index) {
        putf64(out, base + 10.0 + static_cast<double>(index));
    }
    for (unsigned index = 0U; index < 3U; ++index) {
        putf64(out, base + 20.0 + static_cast<double>(index));
    }
    put_bool32(out, valid);
}

/** Synthetic descriptor package plus payload and gate values. */
struct WpDescriptorFixture {
    PackageOwner package{nullptr, uasset_package_release};
    std::vector<uint8_t> payload;
    uasset_world_partition_versions versions{};
};

/** Adds unique placeholder names so descriptor fixture name indices 0..16 exist. */
inline void add_descriptor_fixture_names(SyntheticPackage& package) {
    for (uint32_t index = 4U; index <= 16U; ++index) {
        const std::string name = "FixtureName" + std::to_string(index);
        package.name(name.c_str());
    }
}

/**
 * Builds an older-gate descriptor fixture whose payload exercises references,
 * deprecated layers, soft-path subpaths and component init entries.
 */
inline WpDescriptorFixture make_wp_descriptor_old_fixture() {
    WpDescriptorFixture fixture;
    SyntheticPackage package;
    if (!package.valid()) {
        return fixture;
    }
    add_descriptor_fixture_names(package);
    std::memset(&fixture.versions, 0, sizeof(fixture.versions));
    fixture.versions.struct_size = sizeof(fixture.versions);
    fixture.versions.has_fortnite_main = 1U;
    fixture.versions.fortnite_main = 273;
    fixture.versions.has_fortnite_season = 1U;
    fixture.versions.fortnite_season = 5;
    fixture.versions.has_ue5_release = 1U;
    fixture.versions.ue5_release = 55;
    fixture.versions.has_ue5_main = 1U;
    fixture.versions.ue5_main = 7;
    std::vector<uint8_t>& data = fixture.payload;
    put_bool32(data, false);
    put_guid(data, 0x11U, 0x22U, 0x33U, 0x44U);
    put_relative_bounds(data, 100.0, true);
    put_relative_bounds(data, 200.0, false);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_name(data, 5);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_bool32(data, false);
    put_bool32(data, true);
    put32(data, 1U);
    put_name(data, 9);
    put32(data, 1U);
    put_guid(data, 1U, 2U, 3U, 4U);
    put32(data, 1U);
    put_guid(data, 5U, 6U, 7U, 8U);
    put_name(data, 11);
    put_name(data, 12);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_name(data, 15);
    put_name(data, 16);
    put_utf8_string(data, "hlodsub");
    put_name(data, 10);
    put_guid(data, 0xAAU, 0xBBU, 0xCCU, 0xDDU);
    put_bool32(data, true);
    put_bool32(data, false);
    put_bool32(data, true);
    put_guid(data, 0x10U, 0x20U, 0x30U, 0x40U);
    data.push_back(1U);
    put_guid(data, 0x55U, 0x66U, 0x77U, 0x88U);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_bool32(data, false);
    data.push_back(1U);
    put_name(data, 13);
    put_name(data, 14);
    put_utf8_string(data, "edlsub");
    put32(data, 1U);
    put_name(data, 1);
    put_name(data, 2);
    put_name(data, 3);
    put_name(data, 1);
    put_name(data, 2);
    fixture.package = package.release();
    return fixture;
}

/**
 * Builds a modern descriptor fixture whose payload exercises tags, data layer
 * names, references, soft-path subpaths, EDL data and an opaque tail.
 */
inline WpDescriptorFixture make_wp_descriptor_modern_fixture() {
    WpDescriptorFixture fixture;
    SyntheticPackage package;
    if (!package.valid()) {
        return fixture;
    }
    add_descriptor_fixture_names(package);
    std::memset(&fixture.versions, 0, sizeof(fixture.versions));
    fixture.versions.struct_size = sizeof(fixture.versions);
    fixture.versions.has_fortnite_main = 1U;
    fixture.versions.fortnite_main = 273;
    fixture.versions.has_fortnite_season = 1U;
    fixture.versions.fortnite_season = 6;
    fixture.versions.has_ue5_release = 1U;
    fixture.versions.ue5_release = 55;
    fixture.versions.has_ue5_main = 1U;
    fixture.versions.ue5_main = 88;
    fixture.versions.has_ue5_special = 1U;
    fixture.versions.ue5_special = 5;
    fixture.versions.has_fortnite_release = 1U;
    fixture.versions.fortnite_release = 30;
    std::vector<uint8_t>& data = fixture.payload;
    put_bool32(data, false);
    put_guid(data, 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U);
    put_relative_bounds(data, 100.0, true);
    put_relative_bounds(data, 200.0, false);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_name(data, 5);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_bool32(data, false);
    put32(data, 2U);
    put_guid(data, 1U, 2U, 3U, 4U);
    put_guid(data, 5U, 6U, 7U, 8U);
    put32(data, 1U);
    put_guid(data, 9U, 10U, 11U, 12U);
    data.push_back(1U);
    put32(data, 1U);
    put_name(data, 6);
    data.push_back(1U);
    put32(data, 1U);
    put_name(data, 7);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_name(data, 8);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_name(data, 15);
    put_name(data, 16);
    put_utf8_string(data, "hlodsub");
    put_name(data, 10);
    put_guid(data, 0xAAU, 0xBBU, 0xCCU, 0xDDU);
    put_bool32(data, true);
    put_bool32(data, false);
    put_bool32(data, true);
    put_guid(data, 0x10U, 0x20U, 0x30U, 0x40U);
    data.push_back(1U);
    put_guid(data, 0x55U, 0x66U, 0x77U, 0x88U);
    data.push_back(1U);
    put_bool32(data, true);
    data.push_back(1U);
    put_bool32(data, false);
    data.push_back(1U);
    put_name(data, 13);
    put_name(data, 14);
    put_utf8_string(data, "edlsub");
    put32(data, 0U);
    data.insert(data.end(), {'X', 'Y', 'Z'});
    fixture.package = package.release();
    return fixture;
}

/** Builds a synthetic registry metadata package with one valid object. */
inline PackageOwner make_registry_metadata_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package.set_package_name("/Game/Map");
    add_registry_object(*package.get(),
                        {{"ActorMetaDataClass", "/Script/Engine.Actor"},
                         {"ActorMetaData", "AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw=="}});
    return package.release();
}

/** External package probe reporting every path as missing. */
inline uasset_status missing_package_probe(void*, const char*, uint8_t* out_exists, uasset_error*) {
    if (out_exists != nullptr) {
        *out_exists = 0U;
    }
    return UASSET_OK;
}

/** Builds a synthetic package referencing one missing OFPA external actor package. */
inline PackageOwner make_ofpa_external_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package.set_package_name("/Game/Maps/MyMap");
    const uint32_t external =
        package.name("/Game/__ExternalActors__/Maps/MyMap/3/QE/UH505691Z3P9SLL1LLJ95R");
    package.add_import(1U, external, 1U, 0);
    return package.release();
}

/** Builds a package providing names for runtime cell object mapping. */
inline PackageOwner make_wp_mapping_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package.name("PkgName");
    package.name("PathName");
    package.name("BasePkg");
    package.name("BaseAsset");
    package.name("NativePkg");
    package.name("NativeAsset");
    package.name("ContainerPkg");
    package.name("WorldPkg");
    package.name("LoadedPath");
    package.name("WorldPartitionRuntimeCellObjectMapping");
    package.add_class_import("WorldPartitionRuntimeCellObjectMapping");
    const char* const tag_names[] = {"Package",
                                     "Path",
                                     "BaseClass",
                                     "NativeClass",
                                     "ContainerID",
                                     "ContainerTransform",
                                     "EditorOnlyParentTransform",
                                     "ContainerPackage",
                                     "WorldPackage",
                                     "ActorInstanceGuid",
                                     "bIsEditorOnly",
                                     "PropertyOverrides",
                                     "OwnerContainerID",
                                     "AssetPath",
                                     "PackageName",
                                     "ContainerPath",
                                     "NameProperty",
                                     "StructProperty",
                                     "BoolProperty",
                                     "ArrayProperty",
                                     "StrProperty",
                                     "TopLevelAssetPath",
                                     "AssetName",
                                     "Guid",
                                     "Transform",
                                     "Quat",
                                     "Vector",
                                     "Rotation",
                                     "Translation",
                                     "Scale3D",
                                     "WorldPartitionRuntimeCellPropertyOverride",
                                     "/Script/CoreUObject"};
    for (const char* tag_name : tag_names) {
        package.name(tag_name);
    }
    return package.release();
}

/** Builds one runtime cell object mapping tagged struct byte stream. */
inline std::vector<uint8_t> make_wp_mapping_bytes() {
    PackageOwner package = make_wp_mapping_package();
    if (package == nullptr) {
        return {};
    }
    uasset_wp_cell_mapping_encode_input input{};
    input.struct_size = sizeof(input);
    input.package = {4, 0};
    input.path = {5, 0};
    input.base_class_package_name = {6, 0};
    input.base_class_name = {7, 0};
    input.native_class_package_name = {8, 0};
    input.native_class_name = {9, 0};
    input.container_id_words[0] = 0xA1U;
    input.container_id_words[1] = 0xB2U;
    input.container_id_words[2] = 0xC3U;
    input.container_id_words[3] = 0xD4U;
    for (unsigned index = 0U; index < 4U; ++index) {
        input.container_rotation[index] = static_cast<double>(index) + 1.0;
        input.editor_parent_rotation[index] = static_cast<double>(index) + 21.0;
    }
    for (unsigned index = 0U; index < 3U; ++index) {
        input.container_translation[index] = static_cast<double>(index) + 5.0;
        input.container_scale[index] = static_cast<double>(index) + 8.0;
        input.editor_parent_translation[index] = static_cast<double>(index) + 25.0;
        input.editor_parent_scale[index] = static_cast<double>(index) + 28.0;
    }
    input.container_package = {10, 0};
    input.world_package = {11, 0};
    input.actor_instance_guid_words[0] = 1U;
    input.actor_instance_guid_words[1] = 2U;
    input.actor_instance_guid_words[2] = 3U;
    input.actor_instance_guid_words[3] = 4U;
    input.loaded_path = {12, 0};
    input.is_editor_only = 1U;
    input.property_override_count = 1U;
    const uint32_t path_words[4] = {0x41U, 0x42U, 0x43U, 0x44U};
    const uasset_wp_cell_property_override override_input = {
        sizeof(uasset_wp_cell_property_override),
        0U,
        {0x31U, 0x32U, 0x33U, 0x34U},
        nullptr,
        {4, 0},
        path_words,
        4U};
    input.property_overrides = &override_input;
    uint8_t* encoded = nullptr;
    size_t encoded_size = 0U;
    if (uasset_package_encode_wp_runtime_cell_object_mapping(package.get(), &input, &encoded,
                                                             &encoded_size, nullptr) != UASSET_OK ||
        encoded == nullptr) {
        return {};
    }
    std::vector<uint8_t> mapping(encoded, encoded + encoded_size);
    uasset_buffer_release(encoded);
    return mapping;
}

/** Builds a synthetic WorldDataLayers package with one local instance reference. */
inline PackageOwner make_consistency_report_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package.set_package_name("/Game/Map");
    const uint32_t wdl_class = package.add_class_import("WorldDataLayers");
    const uint32_t dli_class = package.add_class_import("DataLayerInstance");
    const uint32_t nInstances = package.name("DataLayerInstances");
    const uint32_t nSet = package.name("SetProperty");
    const uint32_t nObject = package.name("ObjectProperty");
    const uint32_t nWdl = package.name("WDL");
    const uint32_t nDli = package.name("DLI");
    std::vector<uint8_t> tags;
    std::vector<uint8_t> set_value;
    put32(set_value, 0U);
    put32(set_value, 1U);
    put32(set_value, 2U);
    world_asset_fixture::tag_array(tags, nInstances, nSet, nObject, set_value);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> wdl_payload = build_payload(tags, tail, &script_end);
    if (package.add_export(wdl_class, nWdl, wdl_payload, 0, static_cast<int64_t>(script_end)) ==
        UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::vector<uint8_t> empty_tags;
    std::vector<uint8_t> dli_payload = build_payload(empty_tags, tail, &script_end);
    if (package.add_export(dli_class, nDli, dli_payload, 0, static_cast<int64_t>(script_end)) ==
        UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package.release();
}

/** Builds a synthetic LevelInstance package that produces one report finding. */
inline PackageOwner make_level_instance_report_package() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> tail(8U, 0U);
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "LevelInstance", payload, script_end);
}

/** Builds a synthetic package whose UWorld PersistentLevel is external. */
inline PackageOwner make_ownership_report_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    package.set_package_name("/Game/Maps/Map");
    const uint32_t world_class = package.add_class_import("World");
    const uint32_t world_name = package.name("WorldExport");
    std::vector<uint8_t> payload;
    put32(payload, 0U);                        // Super script placeholder.
    put32(payload, 0U);                        // Absent lazy-GUID marker.
    put32(payload, static_cast<uint32_t>(-1)); // PersistentLevel.
    put32(payload, 0U);                        // ExtraReferencedObjects count.
    put32(payload, 0U);                        // StreamingLevels count.
    if (package.add_export(world_class, world_name, payload, 0, 4) == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package.release();
}

/** Builds a synthetic partitioned Level/WorldSettings package. */
inline PackageOwner make_world_partition_class_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const uint32_t level_class = package.add_class_import("Level");
    const uint32_t settings_class = package.add_class_import("WorldSettings");
    const uint32_t partition_class = package.add_class_import("WorldPartition");
    const uint32_t nWorldSettings = package.name("WorldSettings");
    const uint32_t nWorldPartition = package.name("WorldPartition");
    const uint32_t nObject = package.name("ObjectProperty");
    const uint32_t nLevel = package.name("LevelExport");
    const uint32_t nSettings = package.name("SettingsExport");
    std::vector<uint8_t> level_tags;
    world_asset_fixture::tag_object(level_tags, nWorldSettings, nObject, 2);
    std::vector<uint8_t> tail;
    size_t level_end = 0U;
    const std::vector<uint8_t> level_payload = build_payload(level_tags, tail, &level_end);
    if (package.add_export(level_class, nLevel, level_payload, 0,
                           static_cast<int64_t>(level_end)) == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::vector<uint8_t> settings_tags;
    world_asset_fixture::tag_object(settings_tags, nWorldPartition, nObject,
                                    -static_cast<int32_t>(partition_class) - 1);
    size_t settings_end = 0U;
    const std::vector<uint8_t> settings_payload = build_payload(settings_tags, tail, &settings_end);
    if (package.add_export(settings_class, nSettings, settings_payload, 0,
                           static_cast<int64_t>(settings_end)) == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package.release();
}

/** Builds a synthetic WorldPartition reflected package. */
inline PackageOwner make_world_partition_reflected_package() {
    constexpr uint32_t kRuntimeHash = 5U;
    constexpr uint32_t kEnableStreaming = 6U;
    constexpr uint32_t kObject = 7U;
    constexpr uint32_t kBool = 8U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_object(tags, kRuntimeHash, kObject, -1);
    world_asset_fixture::tag_bool(tags, kEnableStreaming, kBool, true);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/Engine", "WorldPartition", payload, script_end,
        {"RuntimeHash", "bEnableStreaming", "ObjectProperty", "BoolProperty"});
}

/** Builds a synthetic runtime cell package with every reflected field. */
inline PackageOwner make_runtime_cell_package() {
    constexpr uint32_t kAlways = 5U;
    constexpr uint32_t kSpatial = 6U;
    constexpr uint32_t kDataLayers = 7U;
    constexpr uint32_t kClient = 8U;
    constexpr uint32_t kHlod = 9U;
    constexpr uint32_t kCustomHlod = 10U;
    constexpr uint32_t kBlock = 11U;
    constexpr uint32_t kContentGuid = 12U;
    constexpr uint32_t kDebugColor = 13U;
    constexpr uint32_t kCellGuid = 14U;
    constexpr uint32_t kSourceGuid = 15U;
    constexpr uint32_t kBool = 16U;
    constexpr uint32_t kStruct = 17U;
    constexpr uint32_t kDataLayerNames = 18U;
    constexpr uint32_t kCore = 19U;
    constexpr uint32_t kGuid = 20U;
    constexpr uint32_t kLayerA = 22U;
    constexpr uint32_t kLayerB = 23U;
    constexpr uint32_t kByte = 24U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_bool(tags, kAlways, kBool, true);
    world_asset_fixture::tag_bool(tags, kSpatial, kBool, false);
    std::vector<uint8_t> layers;
    put_bool32(layers, true);
    put32(layers, 2U);
    put_name(layers, kLayerA);
    put_name(layers, kLayerB);
    tag_struct_value(tags, kDataLayers, kStruct, kDataLayerNames, kCore, layers);
    world_asset_fixture::tag_bool(tags, kClient, kBool, true);
    world_asset_fixture::tag_bool(tags, kHlod, kBool, true);
    world_asset_fixture::tag_bool(tags, kCustomHlod, kBool, false);
    world_asset_fixture::tag_bool(tags, kBlock, kBool, true);
    std::vector<uint8_t> content;
    put_guid(content, 0x11U, 0x22U, 0x33U, 0x44U);
    tag_struct_value(tags, kContentGuid, kStruct, kGuid, kCore, content);
    std::vector<uint8_t> color = {0x10U, 0x20U, 0x30U, 0x40U};
    tag_struct_value(tags, kDebugColor, kStruct, kByte, kCore, color);
    std::vector<uint8_t> cell;
    put_guid(cell, 0x51U, 0x52U, 0x53U, 0x54U);
    tag_struct_value(tags, kCellGuid, kStruct, kGuid, kCore, cell);
    std::vector<uint8_t> source;
    put_guid(source, 0x61U, 0x62U, 0x63U, 0x64U);
    tag_struct_value(tags, kSourceGuid, kStruct, kGuid, kCore, source);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "WorldPartitionRuntimeCell", payload,
                                    script_end,
                                    {"bIsAlwaysLoaded",
                                     "bIsSpatiallyLoaded",
                                     "DataLayers",
                                     "bClientOnlyVisible",
                                     "bIsHLOD",
                                     "bIsCustomHLODPlaceholderCell",
                                     "bBlockOnSlowLoading",
                                     "ContentBundleID",
                                     "CellDebugColor",
                                     "CellGuid",
                                     "SourceCellGuid",
                                     "BoolProperty",
                                     "StructProperty",
                                     "DataLayerNames",
                                     "CoreUObject",
                                     "Guid",
                                     "NameProperty",
                                     "LayerA",
                                     "LayerB",
                                     "ByteProperty"});
}

/** Builds a synthetic spatial-hash grid configuration package. */
inline PackageOwner make_spatial_hash_grid_package() {
    constexpr uint32_t kGridName = 5U;
    constexpr uint32_t kCellSize = 6U;
    constexpr uint32_t kLoadingRange = 7U;
    constexpr uint32_t kBlock = 8U;
    constexpr uint32_t kUnknown = 9U;
    constexpr uint32_t kName = 10U;
    constexpr uint32_t kInt = 11U;
    constexpr uint32_t kFloat = 12U;
    constexpr uint32_t kBool = 13U;
    constexpr uint32_t kGridValue = 14U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_name(tags, kGridName, kName, kGridValue);
    world_asset_fixture::tag_int(tags, kCellSize, kInt, 25600);
    world_asset_fixture::tag_float(tags, kLoadingRange, kFloat, 12800.5F);
    world_asset_fixture::tag_bool(tags, kBlock, kBool, true);
    world_asset_fixture::tag_int(tags, kUnknown, kInt, 7);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/Engine", "WorldPartitionRuntimeSpatialHash", payload, script_end,
        {"GridName", "CellSize", "LoadingRange", "bBlockOnSlowStreaming", "UnknownOption",
         "NameProperty", "IntProperty", "FloatProperty", "BoolProperty", "GridValue"});
}

/** Builds a synthetic WorldPartition package for cell streaming data. */
inline PackageOwner make_cell_streaming_package() {
    std::vector<uint8_t> payload(1U, 0U);
    return make_class_world_package("/Script/Engine", "WorldPartition", payload, 0,
                                    {"CellPkg", "CellAsset"}, true, 193U);
}

/** Builds one encoded cell streaming data stream. */
inline std::vector<uint8_t> make_cell_streaming_bytes() {
    std::vector<uint8_t> stream;
    put_fstring(stream, "CellPkg");
    put_name(stream, 5);
    put_name(stream, 6);
    put_utf8_string(stream, "Sub");
    return stream;
}

/** Builds a synthetic WorldPartition package for native-export decoding. */
inline PackageOwner make_wp_native_export_package() {
    std::vector<uint8_t> payload;
    payload.push_back(0U);
    put32(payload, 0U);
    put32(payload, 0U);
    const size_t script_end = payload.size();
    put_bool32(payload, false);
    put_bool32(payload, true);
    put32(payload, static_cast<uint32_t>(-1));
    payload.push_back(0xA5U);
    return make_class_world_package("/Script/Engine", "WorldPartition", payload, script_end);
}

/** Builds a minimal WorldPartition package for native prefix decoding. */
inline PackageOwner make_wp_native_plain_package() {
    std::vector<uint8_t> payload(1U, 0U);
    return make_class_world_package("/Script/Engine", "WorldPartition", payload, 0);
}

/** Builds normal cooked native bytes with policy reference. */
inline std::vector<uint8_t> make_wp_native_normal_bytes() {
    std::vector<uint8_t> data;
    put_bool32(data, true);
    put32(data, static_cast<uint32_t>(-1));
    return data;
}

/** Builds PIE-duplicate native bytes with two generated package names. */
inline std::vector<uint8_t> make_wp_native_pie_bytes() {
    std::vector<uint8_t> data;
    put32(data, static_cast<uint32_t>(-1));
    put32(data, static_cast<uint32_t>(-1));
    put32(data, 2U);
    put_fstring(data, "PkgA");
    put_fstring(data, "PkgB");
    put_bool32(data, true);
    return data;
}

} // namespace world_allocation

#endif // LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_PARTITION_FIXTURES_H
