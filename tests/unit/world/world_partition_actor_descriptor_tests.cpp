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

std::vector<uint8_t> build_gate_probe_payload(bool swapped, bool multi_component = false) {
    OrderedWriter w;
    w.swapped = swapped;
    w.bool32(false); // bIsDefaultActorDesc (FMB 88)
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
    if (!multi_component) {
        w.i32(1); // one component descriptor init entry + its ComponentDesc payload
        w.name(1);
        w.name(2);
        w.name(3);
        w.name(1); // ComponentDesc BaseClass FTopLevelAssetPath
        w.name(2);
        return w.data;
    }
    w.i32(2);
    w.name(1); // component 0 init: Type package/asset + Name
    w.name(2);
    w.name(3);
    w.name(1); // component 0 ComponentDesc BaseClass
    w.name(2);
    w.name(4); // component 1 init
    w.name(5);
    w.name(6);
    w.name(4); // component 1 ComponentDesc BaseClass
    w.name(5);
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
        CHECK(info.has_base_class == 0U && info.has_native_class == 0U);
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
        CHECK(info.component_init_count == 1U && info.has_component_payload_tail == 0U &&
              info.stopped_at == UASSET_WP_STOP_NONE && info.opaque_tail_size == 0U);
        uasset_name_ref type_package;
        uasset_name_ref type_asset;
        CHECK(uasset_wp_actor_descriptor_get_component_init(
                  descriptor, 0U, &type_package, &type_asset, &name, nullptr) == UASSET_OK &&
              type_package.index == 1 && type_asset.index == 2 && name.index == 3);
        uasset_wp_asset_path_ref component_base;
        CHECK(uasset_wp_actor_descriptor_get_component_base_class(descriptor, 0U, &component_base,
                                                                  nullptr) == UASSET_OK &&
              component_base.has_package_name == 1U && component_base.package_name.index == 1 &&
              component_base.asset_name.index == 2);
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
              tail_size == 0U && tail == nullptr);
        uasset_string reason = {nullptr, 0U};
        CHECK(uasset_wp_actor_descriptor_get_tail_reason(descriptor, &reason, nullptr) ==
                  UASSET_OK &&
              reason.data != nullptr && reason.length == 0U);
        uasset_string_release(&reason);
        uasset_wp_actor_descriptor_release(descriptor);
    }
    package->package.byte_swapped = false;
}

void test_component_entries_interleaved_both_endian() {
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
        const std::vector<uint8_t> payload = build_gate_probe_payload(swapped, true);
        uasset_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
        uasset_error err = {};
        const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
            package.get(), payload.data(), payload.size(), &versions, &descriptor, &consumed, &err);
        if (status != UASSET_OK)
            std::fprintf(stderr, "interleaved components err: %s\n", err.message);
        CHECK(status == UASSET_OK);
        CHECK(descriptor != nullptr && consumed == payload.size());
        if (descriptor != nullptr) {
            uasset_wp_actor_descriptor_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
            CHECK(info.component_init_count == 2U && info.stopped_at == UASSET_WP_STOP_NONE &&
                  info.opaque_tail_size == 0U);
            uasset_name_ref type_package;
            uasset_name_ref type_asset;
            uasset_name_ref name;
            uasset_wp_asset_path_ref base;
            CHECK(uasset_wp_actor_descriptor_get_component_init(
                      descriptor, 0U, &type_package, &type_asset, &name, nullptr) == UASSET_OK &&
                  type_package.index == 1 && type_asset.index == 2 && name.index == 3);
            CHECK(uasset_wp_actor_descriptor_get_component_init(
                      descriptor, 1U, &type_package, &type_asset, &name, nullptr) == UASSET_OK &&
                  type_package.index == 4 && type_asset.index == 5 && name.index == 6);
            CHECK(uasset_wp_actor_descriptor_get_component_base_class(descriptor, 0U, &base,
                                                                      nullptr) == UASSET_OK &&
                  base.package_name.index == 1 && base.asset_name.index == 2);
            CHECK(uasset_wp_actor_descriptor_get_component_base_class(descriptor, 1U, &base,
                                                                      nullptr) == UASSET_OK &&
                  base.package_name.index == 4 && base.asset_name.index == 5);
            uasset_wp_actor_descriptor_release(descriptor);
        }
        // Count 2 with only one complete init+ComponentDesc entry is truncated.
        const std::vector<uint8_t> truncated(payload.begin(),
                                             payload.end() - static_cast<std::ptrdiff_t>(40));
        descriptor = nullptr;
        CHECK(uasset_package_decode_world_partition_actor_descriptor(
                  package.get(), truncated.data(), truncated.size(), &versions, &descriptor,
                  &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(descriptor == nullptr);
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
        CHECK(info.has_base_class == 0U && info.has_native_class == 0U);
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
        CHECK(info.has_base_class == 0U && info.has_native_class == 0U);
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

    // Historical branch: FBox pair, spatial enum byte, pre-99 FName HLOD.
    std::vector<uint8_t> old;
    put_guid(old, 0xCAFEU, 0xBABEU, 3U, 4U);
    for (unsigned index = 0U; index < 3U; ++index)
        putf64(old, static_cast<double>(index));
    for (unsigned index = 0U; index < 3U; ++index)
        putf64(old, 20.0 + static_cast<double>(index));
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
        CHECK(info.has_default_actor_desc == 0U && info.has_base_class == 0U &&
              info.has_native_class == 0U);
        CHECK(info.has_discarded_guid == 0U && info.guid_words[0] == 0xCAFEU);
        CHECK(info.has_transform == 0U &&
              info.bounds_form == UASSET_WP_BOUNDS_VALIDITY_PLUS_VECTORS &&
              info.has_editor_bounds_valid_flag == 0U && info.bounds_runtime_location[0] == 0.0 &&
              info.bounds_runtime_extent[0] == 20.0);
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
        versions.ue5_main = 128;
        uasset_wp_actor_descriptor* descriptor = nullptr;
        size_t consumed = 0U;
        err = uasset_error{};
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
        {libuasset::kFortniteSeasonBranchObjectVersionKey, 15},
        {libuasset::kUe5MainStreamObjectVersionKey, 127},
        {libuasset::kUe5ReleaseStreamObjectVersionKey, 68},
        {libuasset::kUe5SpecialProjectStreamObjectVersionKey, 9},
        {libuasset::kFortniteReleaseBranchCustomObjectVersionKey, 21},
        {libuasset::kReleaseObjectVersionKey, 44},
        {libuasset::kBlueprintsObjectVersionKey, 10},
        {libuasset::kEditorObjectVersionKey, 40},
        {libuasset::kCoreObjectVersionKey, 4},
        {libuasset::kWorldSettingVersionKey, 1}};
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(current_entries, payload)));

    uasset_actor_registry_metadata_validation info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.version_count == 11U &&
          info.known_version_count == 11U && info.unknown_version_count == 0U &&
          info.historical_gate_count == 0U && info.descriptor_size == payload.size());
    CHECK(info.has_class_path == 1U && info.has_descriptor_payload == 1U &&
          info.opaque_required == 1U && info.consistency_checked == 1U &&
          info.has_descriptor_class_fields == 0U && info.class_path_matches_base_class == 0U &&
          info.class_path_matches_native_class == 0U);

    std::vector<VersionInput> missing_entries = current_entries;
    missing_entries.pop_back();
    CHECK(set_tags(package, "BasePkg.BaseAsset", encode_metadata(missing_entries, payload)));
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_validate_actor_registry_metadata(package.get(), 0U, &versions, &info,
                                                          nullptr) == UASSET_OK);
    CHECK(info.opaque_required == 1U && info.consistency_checked == 0U &&
          info.known_version_count == 10U);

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
    newer_entries[1].version = 16;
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

void test_default_descriptor_and_component_boundaries() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_world_partition_versions versions = modern_versions();
    versions.fortnite_main = 99; // Discarded ClassDescGuid present for default desc.
    OrderedWriter w;
    w.bool32(true);                   // bIsDefaultActorDesc
    w.guid(0xDEADU, 0xBEEFU, 1U, 2U); // discarded ClassDescGuid
    // Default descriptor writes zero bounds and no transform, no Guid.
    w.u8(1U);
    w.bool32(true); // spatially loaded delta
    w.u8(1U);
    w.name(5); // runtime grid
    w.u8(1U);
    w.bool32(false); // editor only
    w.u8(0U);        // runtime only absent
    w.i32(0U);       // references
    w.i32(0U);       // editor-only references
    w.u8(0U);        // tags absent
    w.u8(0U);        // data layers absent
    w.u8(0U);        // uses data layer asset absent
    w.u8(0U);        // actor label absent
    w.u8(0U);        // HLOD relevant absent
    w.u8(0U);        // HLOD layer absent
    w.u8(0U);        // ContentBundleGuid delta absent (FM 77 < 101: no MainWorldOnly)
    w.u8(0U);        // ListedInSceneOutliner delta absent
    w.u8(0U);        // ExternalDataLayerAsset delta absent (FM 99 < 222: no ComponentDesc)
    uasset_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    uasset_error err = {};
    const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
        package.get(), w.data.data(), w.data.size(), &versions, &descriptor, &consumed, &err);
    if (status != UASSET_OK)
        std::fprintf(stderr, "default desc err: %s\n", err.message);
    CHECK(status == UASSET_OK && descriptor != nullptr && consumed == w.data.size());
    if (descriptor != nullptr) {
        uasset_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
        CHECK(info.has_default_actor_desc == 1U && info.is_default_actor_desc == 1U);
        CHECK(info.has_discarded_guid == 1U && info.discarded_guid_words[0] == 0xDEADU);
        CHECK(info.has_guid == 0U && info.has_transform == 0U &&
              info.bounds_form == UASSET_WP_BOUNDS_NONE);
        CHECK(info.has_component_payload_tail == 0U && info.stopped_at == UASSET_WP_STOP_NONE &&
              info.opaque_tail_size == 0U);
        uasset_wp_actor_descriptor_release(descriptor);
    }

    // Truncated ComponentDesc BaseClass fails closed.
    OrderedWriter bad;
    std::vector<uint8_t> payload = build_modern_payload(false, true);
    // Replace the final component count (just before "XYZ") with one init + truncated BaseClass.
    while (!payload.empty() && payload.back() == 'Z') {
        payload.pop_back();
    }
    while (!payload.empty() && payload.back() == 'Y') {
        payload.pop_back();
    }
    while (!payload.empty() && payload.back() == 'X') {
        payload.pop_back();
    }
    payload.back() = 1U; // component count = 1
    bad.data = payload;
    bad.u32(1U); // init type package
    bad.u32(2U);
    bad.u32(3U); // init type asset
    bad.u32(4U);
    bad.u32(5U); // init name
    bad.u32(6U);
    bad.u32(7U); // BaseClass package only; asset name missing
    bad.u32(8U);
    versions = modern_versions();
    descriptor = nullptr;
    CHECK(uasset_package_decode_world_partition_actor_descriptor(
              package.get(), bad.data.data(), bad.data.size(), &versions, &descriptor, &consumed,
              nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(descriptor == nullptr);
}

void append_bounds_probe_suffix(OrderedWriter& w, int32_t fmb, int32_t release) {
    w.u8(0U);  // bIsSpatiallyLoaded delta (absent)
    w.u8(0U);  // RuntimeGrid delta (absent)
    w.u8(0U);  // editor-only delta (absent)
    w.u8(0U);  // runtime-only delta (absent)
    w.u32(0U); // References count
    if (fmb >= 98) {
        w.u32(0U); // EditorOnlyReferences count
    }
    w.u8(0U); // DataLayers delta (absent)
    w.u8(0U); // ActorLabel delta (absent)
    w.u8(0U); // HLOD relevant delta (absent)
    w.u8(0U); // HLOD layer delta (absent)
    if (release >= 6) {
        w.name(0); // FolderPath
    }
    if (release >= 17) {
        w.guid(0U, 0U, 0U, 0U); // ParentActor
    }
    if (release >= 21) {
        w.guid(0U, 0U, 0U, 0U); // FolderGuid
    }
    w.u8(0U); // ContentBundleGuid delta (absent)
    if (fmb >= 101) {
        w.u8(0U); // MainWorldOnly delta (absent)
    }
    if (release >= 46) {
        w.u8(0U); // SceneOutliner delta (absent)
    }
    if (release >= 48) {
        w.u8(0U); // ExternalDataLayerAsset delta (absent)
    }
    if (fmb >= 222) {
        w.i32(0); // component descriptor count
    }
}

void test_bounds_gate_boundaries() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package)
        return;
    struct Case {
        int32_t release;
        int32_t fmb;
        uint32_t expected_form;
        bool has_valid_flag;
        bool valid_value;
    };
    const Case cases[] = {{27, 95, UASSET_WP_BOUNDS_VECTOR3F_LOCATION_EXTENT, false, false},
                          {28, 94, UASSET_WP_BOUNDS_VALIDITY_PLUS_VECTORS, false, false},
                          {28, 95, UASSET_WP_BOUNDS_VALIDITY_PLUS_VECTORS, false, false},
                          {28, 155, UASSET_WP_BOUNDS_VALIDITY_PLUS_VECTORS, true, true},
                          {28, 156, UASSET_WP_BOUNDS_FBOX_RUNTIME_EDITOR, false, false},
                          {28, 176, UASSET_WP_BOUNDS_FBOX_RUNTIME_EDITOR, false, false}};
    for (const bool swapped : {false, true}) {
        package->package.byte_swapped = swapped;
        for (const Case& item : cases) {
            OrderedWriter w;
            w.swapped = swapped;
            w.bool32(false); // bIsDefaultActorDesc
            w.guid(0x11U, 0x22U, 0x33U, 0x44U);
            const bool lwc = item.release >= 28;
            if (item.fmb >= 96 && item.fmb < 156) {
                w.bool32(item.valid_value);
                for (unsigned i = 0U; i < 3U; ++i)
                    w.f64(1.0 + i);
                for (unsigned i = 0U; i < 3U; ++i)
                    w.f64(11.0 + i);
            } else if (item.fmb >= 156) {
                for (unsigned base = 0U; base < 2U; ++base) {
                    const double origin = base == 0U ? 1.0 : 21.0;
                    for (unsigned i = 0U; i < 3U; ++i)
                        w.f64(origin + i);
                    for (unsigned i = 0U; i < 3U; ++i)
                        w.f64(origin + 10.0 + i);
                    w.u8(1U);
                }
            } else if (lwc) {
                for (unsigned i = 0U; i < 3U; ++i)
                    w.f64(1.0 + i);
                for (unsigned i = 0U; i < 3U; ++i)
                    w.f64(11.0 + i);
            } else {
                for (unsigned i = 0U; i < 3U; ++i) {
                    const float value = static_cast<float>(1.0 + i);
                    uint32_t bits = 0U;
                    std::memcpy(&bits, &value, sizeof(bits));
                    w.u32(bits);
                }
                for (unsigned i = 0U; i < 3U; ++i) {
                    const float value = static_cast<float>(11.0 + i);
                    uint32_t bits = 0U;
                    std::memcpy(&bits, &value, sizeof(bits));
                    w.u32(bits);
                }
            }
            append_bounds_probe_suffix(w, item.fmb, item.release);
            uasset_world_partition_versions versions;
            std::memset(&versions, 0, sizeof(versions));
            versions.struct_size = sizeof(versions);
            versions.has_fortnite_main = 1U;
            versions.fortnite_main = item.fmb;
            versions.has_fortnite_season = 1U;
            versions.fortnite_season = 0;
            versions.has_ue5_release = 1U;
            versions.ue5_release = item.release;
            versions.has_ue5_main = 1U;
            versions.ue5_main = 88;
            uasset_wp_actor_descriptor* descriptor = nullptr;
            size_t consumed = 0U;
            uasset_error err;
            std::memset(&err, 0, sizeof(err));
            const uasset_status status = uasset_package_decode_world_partition_actor_descriptor(
                package.get(), w.data.data(), w.data.size(), &versions, &descriptor, &consumed,
                &err);
            if (status != UASSET_OK)
                std::fprintf(stderr, "bounds gate err (%d/%d): %s\n", item.release, item.fmb,
                             err.message);
            CHECK(status == UASSET_OK && descriptor != nullptr && consumed == w.data.size());
            if (descriptor == nullptr)
                continue;
            uasset_wp_actor_descriptor_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == UASSET_OK);
            CHECK(info.bounds_form == item.expected_form);
            CHECK(info.has_editor_bounds_valid_flag == (item.has_valid_flag ? 1U : 0U));
            if (item.has_valid_flag) {
                CHECK(info.editor_bounds_valid == (item.valid_value ? 1U : 0U));
            }
            if (item.expected_form == UASSET_WP_BOUNDS_FBOX_RUNTIME_EDITOR) {
                CHECK(info.bounds_runtime_location[0] == 1.0 &&
                      info.bounds_runtime_extent[0] == 11.0 && info.bounds_editor_min[0] == 21.0 &&
                      info.bounds_editor_max[0] == 31.0);
            } else {
                CHECK(info.bounds_runtime_location[0] == 1.0 &&
                      info.bounds_runtime_extent[0] == 11.0);
            }
            CHECK(info.opaque_tail_size == 0U);
            uasset_wp_actor_descriptor_release(descriptor);
        }
    }
}

void test_actor_metadata_encode_and_consistency() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    const std::vector<uint8_t> payload = build_modern_payload(false, false);
    uasset_world_partition_versions versions = modern_versions();
    versions.fortnite_season = 7;
    std::vector<uasset_actor_metadata_version> entries;
    const uasset_custom_version_key keys[] = {
        {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU, 0x0DEAC7D6U},
        {0x5B4C06B7U, 0x24634AF8U, 0x805BBF70U, 0xCDF5D0DDU},
        {0x697DD581U, 0xE64F41ABU, 0xAA4A51ECU, 0xBEB7B628U},
        {0xD89B5E42U, 0x24BD4D46U, 0x8412ACA8U, 0xDF641779U},
        {0x59DA5D52U, 0x12324948U, 0xB8785978U, 0x70B8E98BU},
        {0xE7086368U, 0x6B234C58U, 0x84391B70U, 0x16265E91U},
        {0x9C54D522U, 0xA8264FBEU, 0x94210746U, 0x61B482D0U},
        {0xB0D832E4U, 0x1F894F0DU, 0xACCF7EB7U, 0x36FD4AA2U},
        {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU, 0x2E46BB41U},
        {0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU},
        {0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU},
    };
    const int32_t values[] = {273, 15, 127, 68, 9, 21, 44, 10, 40, 4, 1};
    for (size_t i = 0U; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        uasset_actor_metadata_version entry{};
        entry.struct_size = sizeof(entry);
        entry.key_words[0] = keys[i].a;
        entry.key_words[1] = keys[i].b;
        entry.key_words[2] = keys[i].c;
        entry.key_words[3] = keys[i].d;
        entry.version = values[i];
        entries.push_back(entry);
    }
    uasset_string base64{};
    CHECK(uasset_actor_metadata_encode(payload.data(), payload.size(), entries.data(),
                                       static_cast<uint32_t>(entries.size()), &base64,
                                       nullptr) == UASSET_OK);
    CHECK(base64.data != nullptr && base64.length > 0U);
    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_actor_metadata_parse(base64.data, &metadata, nullptr) == UASSET_OK);
    uasset_string_release(&base64);
    CHECK(metadata != nullptr);
    if (metadata != nullptr) {
        CHECK(uasset_actor_metadata_version_count(metadata) == 11U);
        const uint8_t* decoded = nullptr;
        size_t decoded_size = 0U;
        CHECK(uasset_actor_metadata_get_descriptor(metadata, &decoded, &decoded_size, nullptr) ==
              UASSET_OK);
        CHECK(decoded_size == payload.size() &&
              std::memcmp(decoded, payload.data(), payload.size()) == 0);

        uasset_actor_metadata_consistency consistency{};
        CHECK(uasset_actor_metadata_check_consistency(package.get(), "BasePkg.BaseAsset", metadata,
                                                      &versions, &consistency,
                                                      nullptr) == UASSET_OK);
        CHECK(consistency.struct_size == sizeof(consistency) && consistency.has_class_path == 1U &&
              consistency.descriptor_decoded == 1U && consistency.has_descriptor_base_class == 0U &&
              consistency.has_descriptor_native_class == 0U &&
              consistency.class_matches_base_class == 0U &&
              consistency.class_matches_native_class == 0U);

        uasset_world_partition_versions incomplete = versions;
        incomplete.has_ue5_main = 0U;
        uasset_actor_metadata_consistency blocked{};
        CHECK(uasset_actor_metadata_check_consistency(package.get(), "BasePkg.BaseAsset", metadata,
                                                      &incomplete, &blocked,
                                                      nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
        CHECK(blocked.struct_size == 0U);
        uasset_actor_metadata_release(metadata);
    }

    // Mutation: duplicate version and negative version fail closed, outputs unchanged.
    std::vector<uasset_actor_metadata_version> mutated = entries;
    mutated.push_back(entries[0]);
    uasset_string untouched = {nullptr, 0U};
    CHECK(uasset_actor_metadata_encode(payload.data(), payload.size(), mutated.data(),
                                       static_cast<uint32_t>(mutated.size()), &untouched,
                                       nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(untouched.data == nullptr);
    mutated.pop_back();
    mutated[0].version = -1;
    CHECK(uasset_actor_metadata_encode(payload.data(), payload.size(), mutated.data(),
                                       static_cast<uint32_t>(mutated.size()), &untouched,
                                       nullptr) == UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(untouched.data == nullptr);
}

} // namespace

int main() {
    test_gate_probe_both_endian();
    test_component_entries_interleaved_both_endian();
    test_modern_descriptor();
    test_property_map_stop_and_historical();
    test_gate_stream_fail_closed();
    test_actor_registry_validation();
    test_default_descriptor_and_component_boundaries();
    test_bounds_gate_boundaries();
    test_actor_metadata_encode_and_consistency();
    return GFailures == 0 ? 0 : 1;
}
