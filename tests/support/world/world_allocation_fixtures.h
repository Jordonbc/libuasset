// SPDX-License-Identifier: MPL-2.0

#ifndef LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_FIXTURES_H
#define LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_FIXTURES_H

/**
 * Synthetic world-family packages and byte fixtures shared by allocation sweep
 * tests. Every builder exercises a real success path without external assets.
 */

#include <libuasset/advanced/assets/umg.h>
#include <libuasset/advanced/world/data_layers.h>
#include <libuasset/advanced/world/level_fields.h>
#include <libuasset/advanced/world/world.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>
#include <libuasset/advanced/world/world_partition_registry.h>
#include <libuasset/advanced/world/world_partition_runtime.h>
#include <libuasset/advanced/world/world_partition_validation.h>
#include <libuasset/advanced/world/world_semantics.h>
#include <libuasset/advanced/world/world_validation.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "support/world/world_allocation_sweep_support.h"

namespace world_allocation {

using world_asset_fixture::PackageOwner;

using world_asset_fixture::build_payload;
using world_asset_fixture::put32;
using world_asset_fixture::put_bool32;
using world_asset_fixture::put_fstring;
using world_asset_fixture::put_guid;
using world_asset_fixture::put_name;
using world_asset_fixture::put_utf8_string;

/** Sets the synthetic package versions and little-endian byte order. */
inline void set_modern_versions(uasset_package* package) {
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    package->package.byte_swapped = false;
    package->package.summary.byte_swapped = false;
}

/** Builds a single-export package with modern versions and optional Fortnite gate. */
inline PackageOwner make_class_world_package(const char* package_path, const char* class_name,
                                             const std::vector<uint8_t>& payload, size_t script_end,
                                             const std::vector<std::string>& extra = {},
                                             bool fortnite = false, uint32_t fmb_version = 0U) {
    PackageOwner package = world_asset_fixture::make_class_package(
        package_path, class_name, payload, script_end, extra, fortnite, fmb_version);
    if (package) {
        set_modern_versions(package.get());
    }
    return package;
}

/** Builds one tagged StructProperty value node. */
inline void tag_struct_value(std::vector<uint8_t>& tags, uint32_t name, uint32_t type,
                             uint32_t struct_type, uint32_t outer_name,
                             const std::vector<uint8_t>& value) {
    put_name(tags, static_cast<int32_t>(name));
    put_name(tags, static_cast<int32_t>(type));
    put32(tags, 1U);
    put_name(tags, static_cast<int32_t>(struct_type));
    put32(tags, 1U);
    put_name(tags, static_cast<int32_t>(outer_name));
    put32(tags, 0U);
    put32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

/** Builds a synthetic UWorld members package. */
inline PackageOwner make_world_members_package() {
    constexpr uint32_t kStreaming = 5U;
    constexpr uint32_t kExtra = 6U;
    constexpr uint32_t kArray = 7U;
    constexpr uint32_t kObject = 8U;
    constexpr uint32_t kLayers = 9U;
    std::vector<uint8_t> tags;
    std::vector<int32_t> streaming = {-1, 0};
    std::vector<int32_t> extra = {-1};
    std::vector<int32_t> layers = {-1};
    world_asset_fixture::tag_array(tags, kStreaming, kArray, kObject, object_array(streaming));
    world_asset_fixture::tag_array(tags, kExtra, kArray, kObject, object_array(extra));
    world_asset_fixture::tag_array(tags, kLayers, kArray, kObject, object_array(layers));
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/Engine", "World", payload, script_end,
        {"StreamingLevels", "ExtraReferencedObjects", "ArrayProperty", "ObjectProperty", "Layers"});
}

/** Builds a synthetic ULevel reflected package with variable payloads. */
inline PackageOwner make_level_reflected_package() {
    constexpr uint32_t kLevelScriptActor = 5U;
    constexpr uint32_t kWorldSettings = 6U;
    constexpr uint32_t kWorldDataLayers = 7U;
    constexpr uint32_t kLevelGuid = 8U;
    constexpr uint32_t kLightOffset = 9U;
    constexpr uint32_t kLightmap = 10U;
    constexpr uint32_t kShadowmap = 11U;
    constexpr uint32_t kMapBuildData = 18U;
    constexpr uint32_t kGeometry = 19U;
    constexpr uint32_t kNavChunks = 20U;
    constexpr uint32_t kRuntimeCell = 21U;
    constexpr uint32_t kObject = 12U;
    constexpr uint32_t kStruct = 13U;
    constexpr uint32_t kGuidType = 14U;
    constexpr uint32_t kIntVectorType = 15U;
    constexpr uint32_t kFloatType = 17U;
    constexpr uint32_t kByteType = 22U;
    constexpr uint32_t kSoftType = 23U;
    constexpr uint32_t kArrayType = 24U;
    constexpr uint32_t kIntType = 27U;
    constexpr uint32_t kCellPkg = 25U;
    constexpr uint32_t kCellAsset = 26U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_object(tags, kLevelScriptActor, kObject, -1);
    world_asset_fixture::tag_object(tags, kWorldSettings, kObject, 0);
    world_asset_fixture::tag_object(tags, kWorldDataLayers, kObject, -1);
    std::vector<uint8_t> guid_value;
    put_guid(guid_value, 0x11U, 0x22U, 0x33U, 0x44U);
    tag_struct_value(tags, kLevelGuid, kStruct, kGuidType, kIntVectorType, guid_value);
    std::vector<uint8_t> offset_value;
    put32(offset_value, 7U);
    put32(offset_value, 8U);
    put32(offset_value, 9U);
    tag_struct_value(tags, kLightOffset, kStruct, kIntVectorType, 15U, offset_value);
    world_asset_fixture::tag_float(tags, kLightmap, kFloatType, 12.5F);
    world_asset_fixture::tag_float(tags, kShadowmap, kFloatType, 34.0F);
    world_asset_fixture::tag_object(tags, kMapBuildData, kObject, -1);
    std::vector<uint8_t> geometry;
    put32(geometry, 3U);
    geometry.push_back(1U);
    geometry.push_back(2U);
    geometry.push_back(3U);
    world_asset_fixture::tag_array(tags, kGeometry, kArrayType, kByteType, geometry);
    std::vector<uint8_t> nav;
    put32(nav, 2U);
    put32(nav, 10U);
    put32(nav, 20U);
    world_asset_fixture::tag_array(tags, kNavChunks, kArrayType, kIntType, nav);
    std::vector<uint8_t> soft_value;
    put_name(soft_value, kCellPkg);
    put_name(soft_value, kCellAsset);
    put_utf8_string(soft_value, "sub");
    world_asset_fixture::tag_leaf(tags, kRuntimeCell, kSoftType,
                                  static_cast<uint32_t>(soft_value.size()), 0U);
    tags.insert(tags.end(), soft_value.begin(), soft_value.end());
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "Level", payload, script_end,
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
}

/** Builds a synthetic non-loading UWorld native package. */
inline PackageOwner make_world_native_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const uint32_t class_import = package.add_class_import("World");
    const uint32_t object_name = package.name("World");
    std::vector<uint8_t> payload;
    put32(payload, 0U); // Super script placeholder.
    put32(payload, 0U); // Absent lazy-GUID marker.
    put32(payload, 0U); // PersistentLevel.
    put32(payload, 1U); // Levels count.
    put32(payload, 0U); // Levels[0].
    put32(payload, 0U); // CurrentLevel.
    put_fstring(payload, "Map");
    for (unsigned index = 0U; index < 8U; ++index) {
        put32(payload, 0U); // NetDriver, LineBatchers and transient refs.
    }
    put32(payload, 0U); // ExtraReferencedObjects count.
    put32(payload, 0U); // StreamingLevels count.
    const uint32_t export_index = package.add_export(class_import, object_name, payload, 0, 4);
    if (export_index == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package.release();
}

/** Builds a synthetic UWorld prefix package with four-byte PersistentLevel. */
inline PackageOwner make_world_prefix_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const uint32_t class_import = package.add_class_import("World");
    const uint32_t object_name = package.name("World");
    std::vector<uint8_t> payload;
    put32(payload, 0U); // Super script placeholder.
    put32(payload, 0U); // Absent lazy-GUID marker.
    put32(payload, 0U); // PersistentLevel.
    put32(payload, 0U); // ExtraReferencedObjects count.
    put32(payload, 0U); // StreamingLevels count.
    const uint32_t export_index = package.add_export(class_import, object_name, payload, 0, 4);
    if (export_index == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package.release();
}

/** Builds a synthetic AActor reflected-fields package. */
inline PackageOwner make_actor_fields_package() {
    constexpr uint32_t kRoot = 5U;
    constexpr uint32_t kParent = 6U;
    constexpr uint32_t kFolder = 7U;
    constexpr uint32_t kActorGuid = 8U;
    constexpr uint32_t kContentGuid = 9U;
    constexpr uint32_t kTags = 10U;
    constexpr uint32_t kObject = 11U;
    constexpr uint32_t kName = 12U;
    constexpr uint32_t kStruct = 13U;
    constexpr uint32_t kGuidType = 14U;
    constexpr uint32_t kCore = 15U;
    constexpr uint32_t kArray = 16U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_object(tags, kRoot, kObject, -1);
    world_asset_fixture::tag_object(tags, kParent, kObject, 0);
    world_asset_fixture::tag_name(tags, kFolder, kName, 3);
    std::vector<uint8_t> actor_guid;
    put_guid(actor_guid, 0x21U, 0x22U, 0x23U, 0x24U);
    tag_struct_value(tags, kActorGuid, kStruct, kGuidType, kCore, actor_guid);
    std::vector<uint8_t> content_guid;
    put_guid(content_guid, 0x31U, 0x32U, 0x33U, 0x34U);
    tag_struct_value(tags, kContentGuid, kStruct, kGuidType, kCore, content_guid);
    std::vector<uint8_t> tag_names;
    put32(tag_names, 2U);
    put_name(tag_names, 3, 0);
    put_name(tag_names, 4, 1);
    world_asset_fixture::tag_array(tags, kTags, kArray, kName, tag_names);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "Actor", payload, script_end,
                                    {"RootComponent", "ParentComponent", "FolderPath", "ActorGuid",
                                     "ContentBundleGuid", "Tags", "ObjectProperty", "NameProperty",
                                     "StructProperty", "Guid", "CoreUObject", "ArrayProperty"});
}

/** Builds a synthetic UActorComponent reflected-fields package. */
inline PackageOwner make_actor_component_fields_package() {
    constexpr uint32_t kCreationMethod = 5U;
    constexpr uint32_t kEditorOnly = 6U;
    constexpr uint32_t kName = 7U;
    constexpr uint32_t kBool = 8U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_name(tags, kCreationMethod, kName, 3);
    world_asset_fixture::tag_bool(tags, kEditorOnly, kBool, true);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/Engine", "ActorComponent", payload, script_end,
        {"CreationMethod", "bIsEditorOnly", "NameProperty", "BoolProperty"});
}

/** Builds a synthetic AActor member-arrays package with two exports. */
inline PackageOwner make_actor_member_arrays_package() {
    SyntheticPackage package;
    if (!package.valid()) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    const uint32_t class_import = package.add_class_import("Actor");
    const uint32_t nChildren = package.name("Children");
    const uint32_t nInstance = package.name("InstanceComponents");
    const uint32_t nBlueprint = package.name("BlueprintCreatedComponents");
    const uint32_t nLayers = package.name("Layers");
    const uint32_t nAssets = package.name("DataLayerAssets");
    const uint32_t nObject = package.name("ObjectProperty");
    const uint32_t nArray = package.name("ArrayProperty");
    const uint32_t nName = package.name("NameProperty");
    const uint32_t nSoft = package.name("SoftObjectProperty");
    const uint32_t nDlPkg = package.name("DataLayerPkg");
    const uint32_t nDlAsset = package.name("DataLayerAsset");
    const uint32_t nLayerA = package.name("LayerA");
    const uint32_t nLayerB = package.name("LayerB");
    const uint32_t nExport = package.name("ActorExport");
    const uint32_t nTarget = package.name("Target");
    std::vector<uint8_t> tags;
    std::vector<int32_t> children = {1, 2};
    std::vector<int32_t> instance = {0, 1, -1};
    std::vector<int32_t> blueprint = {2};
    world_asset_fixture::tag_array(tags, nChildren, nArray, nObject, object_array(children));
    world_asset_fixture::tag_array(tags, nInstance, nArray, nObject, object_array(instance));
    world_asset_fixture::tag_array(tags, nBlueprint, nArray, nObject, object_array(blueprint));
    world_asset_fixture::tag_array(tags, nLayers, nArray, nName,
                                   name_array({{nLayerA, 0U}, {nLayerB, 1U}}));
    std::vector<uint8_t> soft;
    put32(soft, 2U);
    put_name(soft, nDlPkg, 0);
    put_name(soft, nDlAsset, 0);
    put32(soft, 0U);
    put_name(soft, nDlAsset, 0);
    put_name(soft, nDlAsset, 0);
    put32(soft, 0U);
    world_asset_fixture::tag_array(tags, nAssets, nArray, nSoft, soft);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    if (package.add_export(class_import, nExport, payload, 0, static_cast<int64_t>(script_end)) ==
        UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::vector<uint8_t> target_tags;
    std::vector<uint8_t> target_tail;
    size_t target_script_end = 0U;
    const std::vector<uint8_t> target_payload =
        build_payload(target_tags, target_tail, &target_script_end);
    if (package.add_export(class_import, nTarget, target_payload, 0,
                           static_cast<int64_t>(target_script_end)) == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package.release();
}

/** Builds a synthetic UActorComponent member-arrays package. */
inline PackageOwner make_component_member_arrays_package() {
    constexpr uint32_t kAssetUserData = 5U;
    constexpr uint32_t kArray = 6U;
    constexpr uint32_t kObject = 7U;
    std::vector<uint8_t> tags;
    std::vector<int32_t> user_data = {1, 0};
    world_asset_fixture::tag_array(tags, kAssetUserData, kArray, kObject, object_array(user_data));
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "ActorComponent", payload, script_end,
                                    {"AssetUserData", "ArrayProperty", "ObjectProperty"});
}

/** Builds a synthetic UMG widget-holder package with a WidgetTree reference. */
inline PackageOwner make_umg_ref_package() {
    constexpr uint32_t kWidgetTree = 5U;
    constexpr uint32_t kObject = 6U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_object(tags, kWidgetTree, kObject, 1);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/UMG", "WidgetBlueprint", payload, script_end,
                                    {"WidgetTree", "ObjectProperty"});
}

/** Builds a synthetic UMG WidgetTree package with RootWidget and AllWidgets. */
inline PackageOwner make_umg_tree_package() {
    constexpr uint32_t kRoot = 5U;
    constexpr uint32_t kAll = 6U;
    constexpr uint32_t kObject = 7U;
    constexpr uint32_t kArray = 8U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_object(tags, kRoot, kObject, 1);
    std::vector<uint8_t> all = object_array({1, 0, 1});
    world_asset_fixture::tag_array(tags, kAll, kArray, kObject, all);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/UMG", "WidgetTree", payload, script_end,
        {"RootWidget", "AllWidgets", "ObjectProperty", "ArrayProperty"});
}

/** Builds a synthetic AWorldSettings package. */
inline PackageOwner make_world_settings_package() {
    constexpr uint32_t kWorldPartition = 5U;
    constexpr uint32_t kNavConfig = 6U;
    constexpr uint32_t kKillZType = 7U;
    constexpr uint32_t kAiClass = 8U;
    constexpr uint32_t kWorldToMeters = 9U;
    constexpr uint32_t kKillZ = 10U;
    constexpr uint32_t kComposition = 11U;
    constexpr uint32_t kObject = 12U;
    constexpr uint32_t kFloat = 14U;
    constexpr uint32_t kBool = 15U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_object(tags, kWorldPartition, kObject, -1);
    world_asset_fixture::tag_object(tags, kNavConfig, kObject, 0);
    world_asset_fixture::tag_object(tags, kKillZType, kObject, -1);
    world_asset_fixture::tag_object(tags, kAiClass, kObject, -1);
    world_asset_fixture::tag_float(tags, kWorldToMeters, kFloat, 100.0F);
    world_asset_fixture::tag_float(tags, kKillZ, kFloat, -500.0F);
    world_asset_fixture::tag_bool(tags, kComposition, kBool, true);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "WorldSettings", payload, script_end,
                                    {"WorldPartition", "NavigationSystemConfig", "KillZDamageType",
                                     "AISystemClass", "WorldToMeters", "KillZ",
                                     "bEnableWorldComposition", "ObjectProperty", "ClassProperty",
                                     "FloatProperty", "BoolProperty"});
}

/** Builds a synthetic UDataLayerInstance package with resolved name text. */
inline PackageOwner make_data_layer_instance_package() {
    constexpr uint32_t kState = 5U;
    constexpr uint32_t kType = 6U;
    constexpr uint32_t kOverride = 7U;
    constexpr uint32_t kLoaded = 8U;
    constexpr uint32_t kCvar = 9U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_name(tags, kState, kType, kLoaded);
    world_asset_fixture::tag_name(tags, kOverride, kType, kCvar);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "DataLayerInstance", payload, script_end,
                                    {"InitialRuntimeState", "NameProperty",
                                     "InitialRuntimeStateOverrideCVarName", "ELoaded", "MyCVar"});
}

/** Builds a synthetic AWorldDataLayers package with set-encoded instances. */
inline PackageOwner make_world_data_layers_package() {
    constexpr uint32_t kUseExternal = 5U;
    constexpr uint32_t kAllowRuntime = 6U;
    constexpr uint32_t kInstances = 7U;
    constexpr uint32_t kRoot = 8U;
    constexpr uint32_t kBool = 9U;
    constexpr uint32_t kSet = 10U;
    constexpr uint32_t kObject = 11U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_bool(tags, kUseExternal, kBool, true);
    world_asset_fixture::tag_bool(tags, kAllowRuntime, kBool, false);
    std::vector<uint8_t> set_value;
    put32(set_value, 1U);
    put32(set_value, 1U);
    put32(set_value, 2U);
    put32(set_value, static_cast<uint32_t>(-1));
    put32(set_value, 0U);
    world_asset_fixture::tag_array(tags, kInstances, kSet, kObject, set_value);
    world_asset_fixture::tag_object(tags, kRoot, kObject, 0);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package("/Script/Engine", "WorldDataLayers", payload, script_end,
                                    {"bUseExternalPackageDataLayerInstances",
                                     "bAllowRuntimeDataLayerEditing", "DataLayerInstances",
                                     "RootExternalDataLayerInstance", "BoolProperty", "SetProperty",
                                     "ObjectProperty"});
}

/** Builds a synthetic ULevelStreaming package with fields and soft paths. */
inline PackageOwner make_level_streaming_package() {
    constexpr uint32_t kPackageDeprecated = 5U;
    constexpr uint32_t kPackageToLoad = 6U;
    constexpr uint32_t kWorldAsset = 7U;
    constexpr uint32_t kPriority = 8U;
    constexpr uint32_t kLods = 9U;
    constexpr uint32_t kClient = 10U;
    constexpr uint32_t kEditorVisible = 11U;
    constexpr uint32_t kShouldVisible = 12U;
    constexpr uint32_t kShouldLoad = 13U;
    constexpr uint32_t kName = 14U;
    constexpr uint32_t kSoft = 15U;
    constexpr uint32_t kInt = 16U;
    constexpr uint32_t kBool = 17U;
    constexpr uint32_t kArray = 18U;
    constexpr uint32_t kLodA = 19U;
    constexpr uint32_t kLodB = 20U;
    constexpr uint32_t kMap = 21U;
    constexpr uint32_t kMapAsset = 22U;
    std::vector<uint8_t> tags;
    world_asset_fixture::tag_name(tags, kPackageDeprecated, kName, kMap);
    world_asset_fixture::tag_name(tags, kPackageToLoad, kName, kMapAsset);
    std::vector<uint8_t> soft;
    put_name(soft, kMap);
    put_name(soft, kMapAsset);
    put_utf8_string(soft, "sub");
    world_asset_fixture::tag_leaf(tags, kWorldAsset, kSoft, static_cast<uint32_t>(soft.size()), 0U);
    tags.insert(tags.end(), soft.begin(), soft.end());
    world_asset_fixture::tag_int(tags, kPriority, kInt, 7);
    std::vector<uint8_t> lods;
    put32(lods, 2U);
    put_name(lods, kLodA);
    put_name(lods, kLodB);
    world_asset_fixture::tag_array(tags, kLods, kArray, kName, lods);
    world_asset_fixture::tag_bool(tags, kClient, kBool, true);
    world_asset_fixture::tag_bool(tags, kEditorVisible, kBool, true);
    world_asset_fixture::tag_bool(tags, kShouldVisible, kBool, false);
    world_asset_fixture::tag_bool(tags, kShouldLoad, kBool, true);
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/Engine", "LevelStreaming", payload, script_end,
        {"PackageName_DEPRECATED", "PackageNameToLoad", "WorldAsset", "StreamingPriority",
         "LODPackageNames", "bClientOnlyVisible", "bShouldBeVisibleInEditor", "bShouldBeVisible",
         "bShouldBeLoaded", "NameProperty", "SoftObjectProperty", "IntProperty", "BoolProperty",
         "ArrayProperty", "LodA", "LodB", "/Game/Map", "Map"},
        true, 192U);
}

/** Shared FWorldCompositionTile fixture field values and metadata names. */
constexpr std::int32_t GCompositionTilePositionX = 1;
constexpr std::int32_t GCompositionTilePositionY = 2;
constexpr std::int32_t GCompositionTilePositionZ = 3;
constexpr float GCompositionTileBoundsBase = 1.0F;
constexpr std::uint32_t GCompositionTileBoundsCount = 6U;
constexpr std::int32_t GCompositionTileLayerReserved0 = 5;
constexpr std::int32_t GCompositionTileLayerReserved1X = 6;
constexpr std::int32_t GCompositionTileLayerReserved1Y = 7;
constexpr std::int32_t GCompositionTileLayerStreamingDistance = 8;
constexpr std::int32_t GCompositionTileZOrder = 9;
constexpr std::uint32_t GCompositionTileLodCount = 1U;
constexpr std::int32_t GCompositionTileLodRelativeStreamingDistance = 11;
constexpr const char* GCompositionTileDefaultLayerName = "LayerA";
constexpr const char* GCompositionTileDefaultParentName = "ParentPkg";
constexpr const char* GCompositionTileLongLayerName = "WorldCompositionLayerPrimary";
constexpr const char* GCompositionTileLongParentName = "WorldCompositionParentPackage";

/** Builds synthetic tile wire bytes for one FWorldCompositionTile record. */
inline std::vector<uint8_t>
make_composition_tile_bytes(uint32_t package_name, uint32_t lod_name,
                            const char* layer_name = GCompositionTileDefaultLayerName,
                            const char* parent_name = GCompositionTileDefaultParentName) {
    std::vector<uint8_t> out;
    put_name(out, package_name);
    put32(out, static_cast<uint32_t>(GCompositionTilePositionX));
    put32(out, static_cast<uint32_t>(GCompositionTilePositionY));
    put32(out, static_cast<uint32_t>(GCompositionTilePositionZ));
    for (uint32_t index = 0U; index < GCompositionTileBoundsCount; ++index) {
        world_asset_fixture::putf32(out, GCompositionTileBoundsBase + static_cast<float>(index));
    }
    put_fstring(out, layer_name);
    put32(out, static_cast<uint32_t>(GCompositionTileLayerReserved0));
    put32(out, static_cast<uint32_t>(GCompositionTileLayerReserved1X));
    put32(out, static_cast<uint32_t>(GCompositionTileLayerReserved1Y));
    put32(out, static_cast<uint32_t>(GCompositionTileLayerStreamingDistance));
    put_bool32(out, true);
    put_bool32(out, true);
    put_fstring(out, parent_name);
    put32(out, GCompositionTileLodCount);
    put32(out, static_cast<uint32_t>(GCompositionTileLodRelativeStreamingDistance));
    put32(out, 0U);
    put32(out, 0U);
    put32(out, 0U);
    put32(out, 0U);
    put32(out, static_cast<uint32_t>(GCompositionTileZOrder));
    put32(out, 1U);
    put_name(out, lod_name, static_cast<int32_t>(2U));
    return out;
}

/** Builds synthetic composition tile array bytes (count followed by one record). */
inline std::vector<uint8_t>
make_composition_tiles_bytes(uint32_t package_name, uint32_t lod_name,
                             const char* layer_name = GCompositionTileDefaultLayerName,
                             const char* parent_name = GCompositionTileDefaultParentName) {
    std::vector<uint8_t> out;
    put32(out, 1U);
    const std::vector<uint8_t> record =
        make_composition_tile_bytes(package_name, lod_name, layer_name, parent_name);
    out.insert(out.end(), record.begin(), record.end());
    return out;
}

/** Builds a synthetic UWorldComposition package containing one Tiles array entry. */
inline PackageOwner
make_composition_package(const char* layer_name = GCompositionTileDefaultLayerName,
                         const char* parent_name = GCompositionTileDefaultParentName) {
    constexpr uint32_t kTiles = 5U;
    constexpr uint32_t kArray = 6U;
    constexpr uint32_t kStruct = 7U;
    constexpr uint32_t kTileStruct = 8U;
    constexpr uint32_t kTilePackage = 9U;
    constexpr uint32_t kLodPackage = 10U;
    std::vector<uint8_t> tile =
        make_composition_tiles_bytes(kTilePackage, kLodPackage, layer_name, parent_name);
    std::vector<uint8_t> tags;
    put_name(tags, kTiles);
    put_name(tags, kArray);
    put32(tags, 1U);
    put_name(tags, kStruct);
    put32(tags, 1U);
    put_name(tags, kTileStruct);
    put32(tags, 1U);
    put_name(tags, 3U);
    put32(tags, 0U);
    put32(tags, static_cast<uint32_t>(tile.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), tile.begin(), tile.end());
    std::vector<uint8_t> tail;
    size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    return make_class_world_package(
        "/Script/Engine", "WorldComposition", payload, script_end,
        {"Tiles", "ArrayProperty", "StructProperty", "WorldCompositionTile", "TilePkgA", "LodPkg"});
}

/**
 * Builds a synthetic UWorldComposition package with a matching WorldTileInfo
 * summary section for composition consistency validation.
 */
inline PackageOwner make_world_composition_consistency_package() {
    PackageOwner package =
        make_composition_package(GCompositionTileLongLayerName, GCompositionTileLongParentName);
    if (!package) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (!set_fstring(package->package.summary.package_name, "/Game/TilePkgA")) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    libuasset::WorldTileInfo& info = package->package.world_tile_info.info;
    info = libuasset::WorldTileInfo{};
    info.position_x = GCompositionTilePositionX;
    info.position_y = GCompositionTilePositionY;
    info.position_z = GCompositionTilePositionZ;
    for (std::uint32_t index = 0U; index < GCompositionTileBoundsCount; ++index) {
        info.bounds[index] = GCompositionTileBoundsBase + static_cast<float>(index);
    }
    if (!set_fstring(info.layer.name, GCompositionTileLongLayerName) ||
        !set_fstring(info.parent_tile_package_name, GCompositionTileLongParentName)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    info.layer.reserved0 = GCompositionTileLayerReserved0;
    info.layer.reserved1_x = GCompositionTileLayerReserved1X;
    info.layer.reserved1_y = GCompositionTileLayerReserved1Y;
    info.layer.streaming_distance = GCompositionTileLayerStreamingDistance;
    info.layer.distance_streaming_enabled = true;
    info.hide_in_tile_view = true;
    info.lod_info.resize(GCompositionTileLodCount);
    info.z_order = GCompositionTileZOrder;
    package->package.world_tile_info.present = true;
    return package;
}

} // namespace world_allocation

#endif // LIBUASSET_TESTS_SUPPORT_WORLD_ALLOCATION_FIXTURES_H
