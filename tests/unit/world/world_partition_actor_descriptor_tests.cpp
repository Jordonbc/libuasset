// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/base64.h"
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

void put_rel_bounds(std::vector<uint8_t>& out, double base, bool valid) {
    for (unsigned i = 0U; i < 3U; ++i)
        putf64(out, base + i);
    for (unsigned i = 0U; i < 4U; ++i)
        putf64(out, base + 10.0 + i);
    for (unsigned i = 0U; i < 3U; ++i)
        putf64(out, base + 20.0 + i);
    put_bool32(out, valid);
}

void put_box(std::vector<uint8_t>& out, double base) {
    for (unsigned i = 0U; i < 3U; ++i)
        putf64(out, base + i);
    for (unsigned i = 0U; i < 3U; ++i)
        putf64(out, base + 10.0 + i);
    out.push_back(1U);
}

PackageOwner make_names_package(uint32_t& count);

struct OrderedWriter {
    std::vector<uint8_t> data;
    bool swapped = false;

    void u8(uint8_t value) {
        data.push_back(value);
    }

    void u32(uint32_t value) {
        if (swapped) {
            for (unsigned shift = 32U; shift > 0U; shift -= 8U) {
                data.push_back(static_cast<uint8_t>((value >> (shift - 8U)) & 0xFFU));
            }
        } else {
            for (unsigned shift = 0U; shift < 32U; shift += 8U) {
                data.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
            }
        }
    }

    void i32(int32_t value) {
        u32(static_cast<uint32_t>(value));
    }

    void u64(uint64_t value) {
        if (swapped) {
            for (unsigned shift = 64U; shift > 0U; shift -= 8U) {
                data.push_back(static_cast<uint8_t>((value >> (shift - 8U)) & 0xFFU));
            }
        } else {
            for (unsigned shift = 0U; shift < 64U; shift += 8U) {
                data.push_back(static_cast<uint8_t>((value >> shift) & 0xFFU));
            }
        }
    }

    void f64(double value) {
        uint64_t bits = 0U;
        std::memcpy(&bits, &value, sizeof(bits));
        u64(bits);
    }

    void bool32(bool value) {
        u32(value ? 1U : 0U);
    }

    void name(int32_t index, int32_t number = 0) {
        i32(index);
        i32(number);
    }

    void guid(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
        u32(a);
        u32(b);
        u32(c);
        u32(d);
    }

    void utf8_string(const std::string& text) {
        i32(static_cast<int32_t>(text.size()));
        data.insert(data.end(), text.begin(), text.end());
    }

    void relative_bounds(double base, bool valid) {
        for (unsigned i = 0U; i < 3U; ++i)
            f64(base + i);
        for (unsigned i = 0U; i < 4U; ++i)
            f64(base + 10.0 + i);
        for (unsigned i = 0U; i < 3U; ++i)
            f64(base + 20.0 + i);
        bool32(valid);
    }
};

std::vector<uint8_t> build_gate_probe_payload(bool swapped) {
    OrderedWriter w;
    w.swapped = swapped;
    w.bool32(false); // bIsDefaultActorDesc (FMB 88)
    w.name(1);       // BaseClass FName (UE5Main 88 inactive)
    w.name(3);       // NativeClass FName
    w.guid(0x11U, 0x22U, 0x33U, 0x44U);
    w.relative_bounds(100.0, true);
    w.relative_bounds(200.0, false);
    w.u8(1U);
    w.bool32(true); // spatially loaded delta
    w.u8(1U);
    w.name(5); // runtime grid delta
    w.u8(1U);
    w.bool32(true); // editor-only delta
    w.u8(1U);
    w.bool32(false); // runtime-only delta
    w.bool32(true);  // discarded bLevelBoundsRelevant (UE5Main 75 inactive)
    w.i32(1);
    w.name(9); // deprecated layers (UE5Main 8 inactive)
    w.i32(1);
    w.guid(1U, 2U, 3U, 4U); // references
    w.i32(1);
    w.guid(5U, 6U, 7U, 8U); // editor-only references
    // Tags are absent because season 5 < 6.
    w.name(11); // ActorPackage (UE5Main 23 inactive)
    w.name(12); // ActorPath FName (UE5Main 88 inactive)
    // DataLayers are absent because UE5Main 7 < 8.
    w.u8(1U);
    w.bool32(true); // bIsUsingDataLayerAsset delta (season 3 active)
    // ActorLabel is absent because UE5Main 7 < 22.
    w.u8(1U);
    w.bool32(true); // HLOD relevant delta (release 2 active)
    w.u8(1U);
    w.name(15);
    w.name(16);
    w.utf8_string("hlodsub");
    w.name(10);                         // FolderPath (release 6)
    w.guid(0xAAU, 0xBBU, 0xCCU, 0xDDU); // ParentActor (release 17)
    w.bool32(true);
    w.bool32(false);
    w.bool32(true);                     // absolute flags (FMB 271)
    w.guid(0x10U, 0x20U, 0x30U, 0x40U); // FolderGuid (release 21)
    // Properties are absent because season 5 < 7.
    w.u8(1U);
    w.guid(0x55U, 0x66U, 0x77U, 0x88U); // ContentBundleGuid delta
    w.u8(1U);
    w.bool32(true); // MainWorldOnly delta
    w.u8(1U);
    w.bool32(false); // ListedInSceneOutliner delta
    w.u8(1U);
    w.name(13);
    w.name(14);
    w.utf8_string("edlsub"); // EDL delta
    w.i32(1);                // one component descriptor init entry
    w.name(1);
    w.name(2);
    w.name(3);
    w.data.insert(w.data.end(), {'C', 'P', 'A', 'Y'});
    return w.data;
}

void test_gate_probe_both_endian() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package)
        return;
    uasset_world_partition_versions versions;
    std::memset(&versions, 0, sizeof(versions));
    versions.struct_size = sizeof(versions);
    versions.has_fortnite_main = 1U;
    versions.fortnite_main = 273;
    versions.has_fortnite_season = 1U;
    versions.fortnite_season = 5;
    versions.has_ue5_release = 1U;
    versions.ue5_release = 55;
    versions.has_ue5_main = 1U;
    versions.ue5_main = 7;
    for (unsigned endian = 0U; endian < 2U; ++endian) {
        const bool swapped = endian != 0U;
        package->package.byte_swapped = swapped;
        const std::vector<uint8_t> payload = build_gate_probe_payload(swapped);
        uasset_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
        uasset_error err;
        std::memset(&err, 0, sizeof(err));
        const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
            package.get(), payload.data(), payload.size(), &versions, &descriptor, &consumed, &err);
        if (status != UASSET_OK)
            std::fprintf(stderr, "gate probe err: %s\n", err.message);
        CHECK(status == UASSET_OK);
        CHECK(descriptor != nullptr && consumed == payload.size());
        if (descriptor == nullptr)
            continue;
        uasset_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
        CHECK(info.has_default_actor_desc == 1U && info.is_default_actor_desc == 0U);
        CHECK(info.has_base_class == 1U && info.base_class_is_top_level_asset_path == 0U &&
              info.base_class.asset_name.index == 1);
        CHECK(info.has_native_class == 1U && info.native_class.asset_name.index == 3);
        CHECK(info.has_discarded_guid == 0U && info.has_guid == 1U && info.guid_words[0] == 0x11U &&
              info.guid_words[3] == 0x44U);
        CHECK(info.has_transform == 0U &&
              info.bounds_form == UASSET_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR);
        CHECK(info.bounds_runtime_relative.center[0] == 100.0 &&
              info.bounds_runtime_relative.is_valid == 1U &&
              info.bounds_editor_relative.center[0] == 200.0 &&
              info.bounds_editor_relative.is_valid == 0U);
        CHECK(info.has_spatially_loaded == 1U && info.spatially_loaded == 1U &&
              info.has_runtime_grid == 1U && info.runtime_grid.index == 5);
        CHECK(info.has_actor_is_editor_only == 1U && info.actor_is_editor_only == 1U &&
              info.has_actor_is_runtime_only == 1U && info.actor_is_runtime_only == 0U);
        CHECK(info.has_discarded_level_bounds_relevant == 1U &&
              info.discarded_level_bounds_relevant == 1U);
        CHECK(info.deprecated_layer_count == 1U && info.reference_count == 1U &&
              info.editor_only_reference_count == 1U && info.tag_count == 0U);
        uasset_name_ref name;
        CHECK(uasset_wp_actor_descriptor_get_deprecated_layer(descriptor, 0U, &name, nullptr) ==
                  UASSET_OK &&
              name.index == 9);
        uint32_t words[4] = {0U, 0U, 0U, 0U};
        CHECK(uasset_wp_actor_descriptor_get_reference(descriptor, 0U, words, nullptr) ==
                  UASSET_OK &&
              words[0] == 1U && words[3] == 4U);
        CHECK(uasset_wp_actor_descriptor_get_editor_only_reference(descriptor, 0U, words,
                                                                   nullptr) == UASSET_OK &&
              words[0] == 5U && words[3] == 8U);
        CHECK(info.has_actor_package == 1U && info.actor_package.index == 11 &&
              info.has_actor_path == 1U && info.actor_path_is_soft_path == 0U &&
              info.actor_path_name.index == 12);
        CHECK(info.data_layer_count == 0U && info.has_uses_data_layer_asset == 1U &&
              info.uses_data_layer_asset == 1U && info.has_actor_label == 0U);
        CHECK(info.has_hlod_relevant == 1U && info.hlod_relevant == 1U &&
              info.has_hlod_layer == 1U && info.hlod_layer_is_soft_path == 1U &&
              info.hlod_layer_soft.package_name.index == 15 &&
              info.hlod_layer_soft.asset_name.index == 16);
        CHECK(info.has_folder_path == 1U && info.folder_path.index == 10 &&
              info.has_parent_actor == 1U && info.parent_actor_words[0] == 0xAAU &&
              info.has_absolute_flags == 1U && info.absolute_location == 1U &&
              info.absolute_rotation == 0U && info.absolute_scale == 1U &&
              info.has_folder_guid == 1U && info.folder_guid_words[0] == 0x10U);
        CHECK(info.has_content_bundle_guid == 1U && info.content_bundle_guid_words[0] == 0x55U &&
              info.content_bundle_guid_derived == 0U && info.has_main_world_only == 1U &&
              info.main_world_only == 1U && info.has_listed_in_scene_outliner == 1U &&
              info.listed_in_scene_outliner == 0U && info.has_external_data_layer_asset == 1U &&
              info.external_data_layer_asset.package_name.index == 13 &&
              info.external_data_layer_asset.asset_name.index == 14);
        CHECK(info.component_init_count == 1U && info.has_component_payload_tail == 1U &&
              info.stopped_at == UASSET_WP_STOP_COMPONENT_PAYLOADS && info.opaque_tail_size == 4U);
        uasset_name_ref type_package;
        uasset_name_ref type_asset;
        CHECK(uasset_wp_actor_descriptor_get_component_init(
                  descriptor, 0U, &type_package, &type_asset, &name, nullptr) == UASSET_OK &&
              type_package.index == 1 && type_asset.index == 2 && name.index == 3);
        uasset_string subpath = {nullptr, 0U};
        CHECK(uasset_wp_actor_descriptor_get_soft_path_subpath(descriptor, 1U, &subpath, nullptr) ==
                  UASSET_OK &&
              subpath.data != nullptr && std::string(subpath.data, subpath.length) == "hlodsub");
        uasset_string_release(&subpath);
        CHECK(uasset_wp_actor_descriptor_get_soft_path_subpath(descriptor, 2U, &subpath, nullptr) ==
                  UASSET_OK &&
              subpath.data != nullptr && std::string(subpath.data, subpath.length) == "edlsub");
        uasset_string_release(&subpath);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(uasset_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  UASSET_OK &&
              tail_size == 4U && tail != nullptr && std::memcmp(tail, "CPAY", 4U) == 0);
        uasset_string reason = {nullptr, 0U};
        CHECK(uasset_wp_actor_descriptor_get_tail_reason(descriptor, &reason, nullptr) ==
                  UASSET_OK &&
              reason.data != nullptr && std::strstr(reason.data, "component") != nullptr);
        uasset_string_release(&reason);
        uasset_wp_actor_descriptor_release(descriptor);
    }
    package->package.byte_swapped = false;
}

uasset_world_partition_versions modern_versions() {
    uasset_world_partition_versions v;
    std::memset(&v, 0, sizeof(v));
    v.struct_size = sizeof(v);
    v.has_fortnite_main = v.has_fortnite_season = v.has_ue5_release = v.has_ue5_main =
        v.has_ue5_special = v.has_fortnite_release = 1U;
    v.fortnite_main = 273;
    v.fortnite_season = 6;
    v.ue5_release = 55;
    v.ue5_main = 88;
    v.ue5_special = 5;
    v.fortnite_release = 30;
    return v;
}

PackageOwner make_names_package(uint32_t& count) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    const char* names[] = {"None",        "BasePkg",  "BaseAsset",  "NativePkg",  "NativeAsset",
                           "RuntimeGrid", "TagA",     "DataLayerA", "ActorLabel", "HlodaName",
                           "FolderPath",  "ActorPkg", "ActorPath",  "EdlPkg",     "EdlAsset",
                           "HlodPkg",     "HlodAsset"};
    for (const char* name : names) {
        if (add_name(package.get(), name) == 0xFFFFFFFFU) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    count = static_cast<uint32_t>(sizeof(names) / sizeof(names[0]));
    return package;
}

std::vector<uint8_t> build_modern_payload(bool include_transform, bool include_late_fields) {
    std::vector<uint8_t> data;
    put_bool32(data, false); // bIsDefaultActorDesc
    put_name(data, 1);
    put_name(data, 2); // BaseClass
    put_name(data, 3);
    put_name(data, 4); // NativeClass
    put_guid(data, 0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U);
    if (include_transform) {
        for (unsigned i = 0U; i < 10U; ++i)
            putf64(data, static_cast<double>(i + 1U));
    }
    put_rel_bounds(data, 100.0, true);
    put_rel_bounds(data, 200.0, false);
    data.push_back(1U);
    put_bool32(data, true); // spatially loaded delta
    data.push_back(1U);
    put_name(data, 5); // runtime grid delta
    data.push_back(1U);
    put_bool32(data, true); // editor only
    data.push_back(1U);
    put_bool32(data, false); // runtime only
    put32(data, 2U);         // references
    put_guid(data, 1U, 2U, 3U, 4U);
    put_guid(data, 5U, 6U, 7U, 8U);
    put32(data, 1U); // editor only references
    put_guid(data, 9U, 10U, 11U, 12U);
    data.push_back(1U);
    put32(data, 1U);
    put_name(data, 6); // tags delta
    data.push_back(1U);
    put32(data, 1U);
    put_name(data, 7); // data layers delta
    data.push_back(1U);
    put_bool32(data, true); // uses data layer asset delta
    data.push_back(1U);
    put_name(data, 8); // actor label delta
    data.push_back(1U);
    put_bool32(data, true); // hlod relevant delta
    data.push_back(1U);     // hlod layer soft path delta
    put_name(data, 15);
    put_name(data, 16);
    put_utf8_string(data, "hlodsub");
    put_name(data, 10);                         // folder path
    put_guid(data, 0xAAU, 0xBBU, 0xCCU, 0xDDU); // parent actor
    put_bool32(data, true);
    put_bool32(data, false);
    put_bool32(data, true);
    put_guid(data, 0x10U, 0x20U, 0x30U, 0x40U); // folder guid
    if (!include_late_fields) {
        data.insert(data.end(), {'M', 'A', 'P', '!'});
        return data;
    }
    data.push_back(1U);
    put_guid(data, 0x55U, 0x66U, 0x77U, 0x88U);
    data.push_back(1U);
    put_bool32(data, true); // main world only
    data.push_back(1U);
    put_bool32(data, false); // scene outliner
    data.push_back(1U);
    put_name(data, 13);
    put_name(data, 14);
    put_utf8_string(data, "edlsub");
    put32(data, 0U); // component descriptors count
    data.insert(data.end(), {'X', 'Y', 'Z'});
    return data;
}

void test_modern_descriptor() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package)
        return;
    // Current-with-transform variant stops at the unspecified FPropertyPairsMap.
    const std::vector<uint8_t> data = build_modern_payload(true, false);
    uasset_world_partition_versions versions = modern_versions();
    versions.fortnite_season = 11; // Enables ActorTransformSerialization and property map gate.
    uasset_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    uasset_error err;
    std::memset(&err, 0, sizeof(err));
    const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
        package.get(), data.data(), data.size(), &versions, &descriptor, &consumed, &err);
    if (status != UASSET_OK)
        std::fprintf(stderr, "descriptor modern err: %s\n", err.message);
    CHECK(status == UASSET_OK);
    CHECK(descriptor != nullptr && consumed == data.size());
    if (descriptor != nullptr) {
        uasset_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
        CHECK(info.has_default_actor_desc == 1U && info.is_default_actor_desc == 0U);
        CHECK(info.has_base_class == 1U && info.base_class_is_top_level_asset_path == 1U &&
              info.base_class.package_name.index == 1 && info.base_class.asset_name.index == 2);
        CHECK(info.native_class.asset_name.index == 4);
        CHECK(info.has_guid == 1U && info.guid_words[0] == 0x11111111U &&
              info.guid_words[3] == 0x44444444U && info.has_discarded_guid == 0U);
        CHECK(info.has_transform == 1U && info.transform_is_relative == 1U &&
              info.transform.rotation[0] == 1.0 && info.transform.scale[2] == 10.0);
        CHECK(info.bounds_form == UASSET_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR &&
              info.bounds_runtime_relative.center[0] == 100.0 &&
              info.bounds_runtime_relative.is_valid == 1U &&
              info.bounds_editor_relative.is_valid == 0U);
        CHECK(info.has_spatially_loaded == 1U && info.spatially_loaded == 1U &&
              info.spatially_loaded_is_enum == 0U);
        CHECK(info.has_runtime_grid == 1U && info.runtime_grid.index == 5);
        CHECK(info.has_actor_is_editor_only == 1U && info.actor_is_editor_only == 1U);
        CHECK(info.has_actor_is_runtime_only == 1U && info.actor_is_runtime_only == 0U);
        CHECK(info.reference_count == 2U && info.editor_only_reference_count == 1U &&
              info.tag_count == 1U && info.data_layer_count == 1U);
        uint32_t words[4] = {0, 0, 0, 0};
        CHECK(uasset_wp_actor_descriptor_get_reference(descriptor, 1U, words, nullptr) ==
              UASSET_OK);
        CHECK(words[0] == 5U && words[3] == 8U);
        CHECK(uasset_wp_actor_descriptor_get_editor_only_reference(descriptor, 0U, words,
                                                                   nullptr) == UASSET_OK);
        CHECK(words[0] == 9U);
        uasset_name_ref name;
        CHECK(uasset_wp_actor_descriptor_get_tag(descriptor, 0U, &name, nullptr) == UASSET_OK &&
              name.index == 6);
        CHECK(uasset_wp_actor_descriptor_get_data_layer(descriptor, 0U, &name, nullptr) ==
                  UASSET_OK &&
              name.index == 7);
        CHECK(info.has_uses_data_layer_asset == 1U && info.uses_data_layer_asset == 1U);
        CHECK(info.has_actor_label == 1U && info.actor_label.index == 8);
        CHECK(info.has_hlod_relevant == 1U && info.hlod_relevant == 1U &&
              info.has_hlod_layer == 1U && info.hlod_layer_is_soft_path == 1U &&
              info.hlod_layer_soft.package_name.index == 15);
        uasset_string sub = {nullptr, 0U};
        CHECK(uasset_wp_actor_descriptor_get_soft_path_subpath(descriptor, 1U, &sub, nullptr) ==
                  UASSET_OK &&
              sub.data != nullptr && std::string(sub.data, sub.length) == "hlodsub");
        uasset_string_release(&sub);
        CHECK(info.has_folder_path == 1U && info.folder_path.index == 10);
        CHECK(info.has_parent_actor == 1U && info.parent_actor_words[0] == 0xAAU);
        CHECK(info.has_absolute_flags == 1U && info.absolute_location == 1U &&
              info.absolute_rotation == 0U && info.absolute_scale == 1U);
        CHECK(info.has_folder_guid == 1U && info.folder_guid_words[0] == 0x10U);
        CHECK(info.stopped_at == UASSET_WP_STOP_PROPERTY_PAIRS_MAP && info.opaque_tail_size == 4U);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(uasset_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  UASSET_OK &&
              tail_size == 4U && std::memcmp(tail, "MAP!", 4U) == 0);
        uasset_string reason = {nullptr, 0U};
        CHECK(uasset_wp_actor_descriptor_get_tail_reason(descriptor, &reason, nullptr) ==
                  UASSET_OK &&
              reason.length > 0U);
        uasset_string_release(&reason);
        uasset_wp_actor_descriptor_release(descriptor);
    }

    // Late fields (content bundle, main-world-only, outliner, EDL, components)
    // are reachable when the property-map gate is inactive (older season stream).
    const std::vector<uint8_t> late_payload = build_modern_payload(false, true);
    uasset_world_partition_versions late_versions = modern_versions();
    late_versions.fortnite_season = 6;
    descriptor = nullptr;
    memset(&err, 0, sizeof(err));
    const uasset_status late_status = uasset_package_decode_world_partition_actor_descriptor(
        package.get(), late_payload.data(), late_payload.size(), &late_versions, &descriptor,
        &consumed, &err);
    if (late_status != UASSET_OK)
        std::fprintf(stderr, "descriptor late err: %s\n", err.message);
    CHECK(late_status == UASSET_OK);
    CHECK(descriptor != nullptr && consumed == late_payload.size());
    if (descriptor != nullptr) {
        uasset_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
        CHECK(info.has_transform == 0U &&
              info.bounds_form == UASSET_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR);
        CHECK(info.has_content_bundle_guid == 1U && info.content_bundle_guid_derived == 0U &&
              info.content_bundle_guid_words[0] == 0x55U);
        CHECK(info.has_main_world_only == 1U && info.main_world_only == 1U &&
              info.has_listed_in_scene_outliner == 1U && info.listed_in_scene_outliner == 0U);
        CHECK(info.has_external_data_layer_asset == 1U &&
              info.external_data_layer_asset.asset_name.index == 14);
        CHECK(info.component_init_count == 0U);
        CHECK(info.stopped_at == UASSET_WP_STOP_UNKNOWN_TAIL && info.opaque_tail_size == 3U);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(uasset_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  UASSET_OK &&
              tail_size == 3U && std::memcmp(tail, "XYZ", 3U) == 0);
        uasset_wp_actor_descriptor_release(descriptor);
    }
}

void test_property_map_stop_and_historical() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package)
        return;
    uasset_world_partition_versions versions = modern_versions();
    versions.fortnite_season = 7;
    const std::vector<uint8_t> map_payload = build_modern_payload(false, false);
    uasset_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    uasset_error err;
    std::memset(&err, 0, sizeof(err));
    const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
        package.get(), map_payload.data(), map_payload.size(), &versions, &descriptor, &consumed,
        &err);
    if (status != UASSET_OK)
        std::fprintf(stderr, "descriptor map err: %s\n", err.message);
    CHECK(status == UASSET_OK);
    CHECK(descriptor != nullptr);
    if (descriptor != nullptr) {
        uasset_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
        CHECK(info.stopped_at == UASSET_WP_STOP_PROPERTY_PAIRS_MAP && info.opaque_tail_size == 4U &&
              info.has_folder_guid == 1U);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(uasset_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  UASSET_OK &&
              tail_size == 4U && std::memcmp(tail, "MAP!", 4U) == 0);
        uasset_string reason = {nullptr, 0U};
        CHECK(uasset_wp_actor_descriptor_get_tail_reason(descriptor, &reason, nullptr) ==
              UASSET_OK);
        CHECK(reason.data != nullptr && std::strstr(reason.data, "FPropertyPairsMap") != nullptr);
        uasset_string_release(&reason);
        uasset_wp_actor_descriptor_release(descriptor);
    }

    // Historical branch: FName classes, pre-transient discarded Guid, FBox pair, pre-99 FName HLOD.
    std::vector<uint8_t> old;
    put_name(old, 1);                        // BaseClass FName
    put_name(old, 3);                        // NativeClass FName
    put_guid(old, 0xDEADU, 0xBEEFU, 1U, 2U); // discarded
    put_guid(old, 0xCAFEU, 0xBABEU, 3U, 4U);
    put_box(old, 0.0);
    put_box(old, 20.0);
    put_bool32(old, true);                     // spatial direct bool
    put_name(old, 5);                          // RuntimeGrid direct
    put_bool32(old, false);                    // editor only direct
    put_bool32(old, true);                     // discarded level bounds relevant
    put32(old, 0U);                            // deprecated layers array (empty)
    put32(old, 0U);                            // references
    put_name(old, 11);                         // actor package
    put_name(old, 12);                         // actor path FName
    put_bool32(old, true);                     // uses data layer asset direct
    put_bool32(old, false);                    // HLOD relevant direct
    put_name(old, 9);                          // HLOD layer FName
    put_name(old, 10);                         // folder path
    put_guid(old, 0x01U, 0x02U, 0x03U, 0x04U); // parent actor
    put_guid(old, 0x05U, 0x06U, 0x07U, 0x08U); // folder guid
    put_bool32(old, true);                     // outliner direct
    put_name(old, 13);
    put_name(old, 14);
    put_utf8_string(old, "e"); // external EDL
    uasset_world_partition_versions old_versions;
    std::memset(&old_versions, 0, sizeof(old_versions));
    old_versions.struct_size = sizeof(old_versions);
    old_versions.has_fortnite_main = old_versions.has_fortnite_season =
        old_versions.has_ue5_release = old_versions.has_ue5_main = old_versions.has_ue5_special =
            old_versions.has_fortnite_release = 1U;
    old_versions.fortnite_main = 7;
    old_versions.fortnite_season = 5;
    old_versions.ue5_release = 55;
    old_versions.ue5_main = 7;
    old_versions.ue5_special = 1;
    old_versions.fortnite_release = 10;
    descriptor = nullptr;
    std::memset(&err, 0, sizeof(err));
    const uasset_status old_status = uasset_package_decode_world_partition_actor_descriptor(
        package.get(), old.data(), old.size(), &old_versions, &descriptor, &consumed, &err);
    if (old_status != UASSET_OK)
        std::fprintf(stderr, "descriptor old err: %s\n", err.message);
    CHECK(old_status == UASSET_OK);
    CHECK(descriptor != nullptr && consumed == old.size());
    if (descriptor != nullptr) {
        uasset_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
        CHECK(info.has_default_actor_desc == 0U && info.has_base_class == 1U &&
              info.base_class_is_top_level_asset_path == 0U &&
              info.base_class.asset_name.index == 1);
        CHECK(info.has_discarded_guid == 1U && info.discarded_guid_words[0] == 0xDEADU &&
              info.guid_words[0] == 0xCAFEU);
        CHECK(info.has_transform == 0U &&
              info.bounds_form == UASSET_WP_BOUNDS_FBOX_RUNTIME_EDITOR &&
              info.bounds_runtime_location[0] == 0.0 && info.bounds_editor_max[0] == 30.0);
        CHECK(info.has_spatially_loaded == 1U && info.spatially_loaded_is_enum == 0U &&
              info.spatially_loaded == 1U);
        CHECK(info.has_discarded_level_bounds_relevant == 1U &&
              info.discarded_level_bounds_relevant == 1U);
        CHECK(info.has_actor_package == 1U && info.actor_package.index == 11 &&
              info.has_actor_path == 1U && info.actor_path_is_soft_path == 0U &&
              info.actor_path_name.index == 12);
        CHECK(info.has_uses_data_layer_asset == 1U && info.uses_data_layer_asset == 1U);
        CHECK(info.has_hlod_relevant == 1U && info.hlod_relevant == 0U &&
              info.has_hlod_layer == 1U && info.hlod_layer_is_soft_path == 0U &&
              info.hlod_layer_name.index == 9);
        CHECK(info.has_folder_path == 1U && info.folder_path.index == 10 &&
              info.has_folder_guid == 1U && info.has_parent_actor == 1U);
        CHECK(info.content_bundle_guid_derived == 1U && info.has_content_bundle_guid == 0U);
        CHECK(info.has_listed_in_scene_outliner == 1U && info.listed_in_scene_outliner == 1U);
        CHECK(info.has_external_data_layer_asset == 1U &&
              info.external_data_layer_asset.asset_name.index == 14);
        CHECK(info.opaque_tail_size == 0U && info.stopped_at == UASSET_WP_STOP_NONE);
        uasset_wp_actor_descriptor_release(descriptor);
    }

    // Malformed/truncated descriptor and invalid version classification.
    descriptor = nullptr;
    const uint8_t short_data[4] = {1U, 0U, 0U, 0U};
    CHECK(uasset_package_decode_world_partition_actor_descriptor(
              package.get(), short_data, sizeof(short_data), &versions, &descriptor, &consumed,
              nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(descriptor == nullptr);
    uasset_actor_metadata_version bad_version;
    std::memset(&bad_version, 0, sizeof(bad_version));
    bad_version.struct_size = sizeof(bad_version);
    bad_version.key_words[0] = 0x601D1886U;
    bad_version.key_words[1] = 0xAC644F84U;
    bad_version.key_words[2] = 0xAA16D3DEU;
    bad_version.key_words[3] = 0x0DEAC7D6U;
    bad_version.version = -1;
    uint8_t opaque = 0U;
    CHECK(uasset_world_partition_descriptor_classify(nullptr, 0U, &bad_version, 1U, &opaque,
                                                     nullptr,
                                                     nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
}

void test_gate_stream_fail_closed() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package)
        return;
    const uint8_t payload[4] = {0U, 0U, 0U, 0U};
    uasset_error err;
    {
        uasset_world_partition_versions versions = modern_versions();
        versions.has_ue5_main = 0U;
        uasset_wp_actor_descriptor* descriptor = reinterpret_cast<uasset_wp_actor_descriptor*>(0x1);
        size_t consumed = 99U;
        std::memset(&err, 0, sizeof(err));
        CHECK(uasset_package_decode_world_partition_actor_descriptor(
                  package.get(), payload, sizeof(payload), &versions, &descriptor, &consumed,
                  &err) == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(descriptor == reinterpret_cast<uasset_wp_actor_descriptor*>(0x1) && consumed == 99U);
    }
    {
        uasset_world_partition_versions versions = modern_versions();
        versions.has_fortnite_season = 0U;
        uasset_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
        std::memset(&err, 0, sizeof(err));
        CHECK(uasset_package_decode_world_partition_actor_descriptor(
                  package.get(), payload, sizeof(payload), &versions, &descriptor, &consumed,
                  &err) == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(descriptor == nullptr);
    }
    {
        uasset_world_partition_versions versions = modern_versions();
        versions.fortnite_main = -1;
        uasset_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
        std::memset(&err, 0, sizeof(err));
        CHECK(uasset_package_decode_world_partition_actor_descriptor(
                  package.get(), payload, sizeof(payload), &versions, &descriptor, &consumed,
                  &err) == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(descriptor == nullptr);
    }
    {
        uasset_world_partition_versions versions = modern_versions();
        versions.ue5_main = 89;
        uasset_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
        std::memset(&err, 0, sizeof(err));
        CHECK(uasset_package_decode_world_partition_actor_descriptor(
                  package.get(), payload, sizeof(payload), &versions, &descriptor, &consumed,
                  &err) == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(descriptor == nullptr);
    }
}

void test_actor_registry_validation() {
    struct VersionInput {
        libuasset::Guid key;
        std::int32_t version;
    };
    auto encode_metadata = [](const std::vector<VersionInput>& entries,
                              const std::vector<std::uint8_t>& descriptor) {
        std::vector<std::uint8_t> raw;
        put32(raw, static_cast<std::uint32_t>(entries.size()));
        for (const VersionInput& entry : entries) {
            put32(raw, entry.key.a);
            put32(raw, entry.key.b);
            put32(raw, entry.key.c);
            put32(raw, entry.key.d);
            put32(raw, static_cast<std::uint32_t>(entry.version));
        }
        raw.insert(raw.end(), descriptor.begin(), descriptor.end());
        return libuasset::encode_base64(raw);
    };
    auto set_tags = [](PackageOwner& package, const std::string& class_path,
                       const std::string& metadata) {
        package->package.asset_registry.objects.resize(1U);
        libuasset::RegistryObjectEntry& entry = package->package.asset_registry.objects[0];
        entry.tags.resize(2U);
        libuasset::ValueResult<libuasset::FString> key =
            libuasset::FString::from_ascii("ActorMetaDataClass");
        libuasset::ValueResult<libuasset::FString> value =
            libuasset::FString::from_ascii(class_path.c_str());
        libuasset::ValueResult<libuasset::FString> data_key =
            libuasset::FString::from_ascii("ActorMetaData");
        libuasset::ValueResult<libuasset::FString> data_value =
            libuasset::FString::from_ascii(metadata.c_str());
        if (!key || !value || !data_key || !data_value) {
            return false;
        }
        entry.tags[0].key = *key;
        entry.tags[0].value = *value;
        entry.tags[1].key = *data_key;
        entry.tags[1].value = *data_value;
        return true;
    };

    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package)
        return;
    uasset_world_partition_versions versions = modern_versions();
    versions.fortnite_season = 7;
    const std::vector<std::uint8_t> payload = build_modern_payload(false, false);
    const std::vector<VersionInput> current_entries = {
        {libuasset::kFortniteMainBranchObjectVersionKey, 273},
        {libuasset::kReleaseObjectVersionKey, 32},
        {libuasset::kBlueprintsObjectVersionKey, 6},
        {libuasset::kEditorObjectVersionKey, 32},
        {libuasset::kCoreObjectVersionKey, 4},
        {libuasset::kWorldSettingVersionKey, 1}};
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(current_entries, payload)));

    uasset_actor_registry_metadata_validation info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.version_count == 6U &&
          info.known_version_count == 6U && info.unknown_version_count == 0U &&
          info.historical_gate_count == 0U && info.descriptor_size == payload.size());
    CHECK(info.has_class_path == 1U && info.has_descriptor_payload == 1U &&
          info.opaque_required == 1U && info.consistency_checked == 1U &&
          info.has_descriptor_class_fields == 1U && info.class_path_matches_base_class == 1U &&
          info.class_path_matches_native_class == 0U);

    std::vector<VersionInput> missing_entries = current_entries;
    missing_entries.pop_back();
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(missing_entries, payload)));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.opaque_required == 1U && info.consistency_checked == 0U &&
          info.known_version_count == 5U);

    CHECK(set_tags(package, "Other.Class", encode_metadata(current_entries, payload)));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.consistency_checked == 1U && info.class_path_matches_base_class == 0U &&
          info.class_path_matches_native_class == 0U);

    uasset_world_partition_versions missing_stream = modern_versions();
    missing_stream.has_ue5_main = 0U;
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &missing_stream, &info,
                                                          nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);

    std::vector<VersionInput> old_entries = current_entries;
    old_entries[0].version = 272;
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(old_entries, payload)));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.historical_gate_count == 1U && info.opaque_required == 1U &&
          info.consistency_checked == 0U && info.has_descriptor_class_fields == 0U);

    std::vector<VersionInput> unknown_entries = current_entries;
    unknown_entries.push_back({libuasset::Guid{1U, 2U, 3U, 4U}, 1});
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(unknown_entries, payload)));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.unknown_version_count == 1U && info.opaque_required == 1U &&
          info.consistency_checked == 0U);

    std::vector<VersionInput> duplicate_entries = current_entries;
    duplicate_entries.push_back(current_entries[0]);
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(duplicate_entries, payload)));
    CHECK(uasset_package_validate_actor_registry_metadata(
              package.get(), 0U, &versions, &info, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);

    std::vector<VersionInput> newer_entries = current_entries;
    newer_entries[0].version = 274;
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(newer_entries, payload)));
    CHECK(uasset_package_validate_actor_registry_metadata(
              package.get(), 0U, &versions, &info, nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);

    CHECK(uasset_package_validate_actor_registry_metadata(nullptr, 0U, &versions, &info, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_actor_registry_metadata(
              package.get(), 0U, &versions, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_validate_actor_registry_metadata(
              package.get(), 9U, &versions, &info, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_gate_probe_both_endian();
    test_modern_descriptor();
    test_property_map_stop_and_historical();
    test_gate_stream_fail_closed();
    test_actor_registry_validation();
    return GFailures == 0 ? 0 : 1;
}
