#include <libuasset/libuasset_world_partition_descriptor.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "unit/world_asset_fixture.h"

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
    for (unsigned i = 0U; i < 3U; ++i) putf64(out, base + i);
    for (unsigned i = 0U; i < 4U; ++i) putf64(out, base + 10.0 + i);
    for (unsigned i = 0U; i < 3U; ++i) putf64(out, base + 20.0 + i);
    put_bool32(out, valid);
}

void put_box(std::vector<uint8_t>& out, double base) {
    for (unsigned i = 0U; i < 3U; ++i) putf64(out, base + i);
    for (unsigned i = 0U; i < 3U; ++i) putf64(out, base + 10.0 + i);
    out.push_back(1U);
}

lu_world_partition_versions modern_versions() {
    lu_world_partition_versions v;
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
    PackageOwner package(lu_package_create(nullptr), lu_package_release);
    const char* names[] = {"None",      "BasePkg",   "BaseAsset", "NativePkg", "NativeAsset",
                           "RuntimeGrid", "TagA",    "DataLayerA", "ActorLabel", "HlodaName",
                           "FolderPath", "ActorPkg", "ActorPath",  "EdlPkg",    "EdlAsset",
                           "HlodPkg",   "HlodAsset"};
    for (const char* name : names) {
        if (add_name(package.get(), name) == 0xFFFFFFFFU) {
            return PackageOwner(nullptr, lu_package_release);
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
        for (unsigned i = 0U; i < 10U; ++i) putf64(data, static_cast<double>(i + 1U));
    }
    put_rel_bounds(data, 100.0, true);
    put_rel_bounds(data, 200.0, false);
    data.push_back(1U); put_bool32(data, true); // spatially loaded delta
    data.push_back(1U); put_name(data, 5);      // runtime grid delta
    data.push_back(1U); put_bool32(data, true); // editor only
    data.push_back(1U); put_bool32(data, false); // runtime only
    put32(data, 2U);                            // references
    put_guid(data, 1U, 2U, 3U, 4U);
    put_guid(data, 5U, 6U, 7U, 8U);
    put32(data, 1U); // editor only references
    put_guid(data, 9U, 10U, 11U, 12U);
    data.push_back(1U); put32(data, 1U); put_name(data, 6); // tags delta
    data.push_back(1U); put32(data, 1U); put_name(data, 7); // data layers delta
    data.push_back(1U); put_bool32(data, true); // uses data layer asset delta
    data.push_back(1U); put_name(data, 8);      // actor label delta
    data.push_back(1U); put_bool32(data, true); // hlod relevant delta
    data.push_back(1U);                         // hlod layer soft path delta
    put_name(data, 15); put_name(data, 16); put_utf8_string(data, "hlodsub");
    put_name(data, 10); // folder path
    put_guid(data, 0xAAU, 0xBBU, 0xCCU, 0xDDU); // parent actor
    put_bool32(data, true); put_bool32(data, false); put_bool32(data, true);
    put_guid(data, 0x10U, 0x20U, 0x30U, 0x40U); // folder guid
    if (!include_late_fields) {
        data.insert(data.end(), {'M', 'A', 'P', '!'});
        return data;
    }
    data.push_back(1U); put_guid(data, 0x55U, 0x66U, 0x77U, 0x88U);
    data.push_back(1U); put_bool32(data, true);  // main world only
    data.push_back(1U); put_bool32(data, false); // scene outliner
    data.push_back(1U); put_name(data, 13); put_name(data, 14);
    put_utf8_string(data, "edlsub");
    put32(data, 0U); // component descriptors count
    data.insert(data.end(), {'X', 'Y', 'Z'});
    return data;
}

void test_modern_descriptor() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package) return;
    // Current-with-transform variant stops at the unspecified FPropertyPairsMap.
    const std::vector<uint8_t> data = build_modern_payload(true, false);
    lu_world_partition_versions versions = modern_versions();
    versions.fortnite_season = 11; // Enables ActorTransformSerialization and property map gate.
    lu_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    lu_error err;
    std::memset(&err, 0, sizeof(err));
    const lu_status status = lu_package_decode_world_partition_actor_descriptor(
        package.get(), data.data(), data.size(), &versions, &descriptor, &consumed, &err);
    if (status != LU_OK) std::fprintf(stderr, "descriptor modern err: %s\n", err.message);
    CHECK(status == LU_OK);
    CHECK(descriptor != nullptr && consumed == data.size());
    if (descriptor != nullptr) {
        lu_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(lu_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == LU_OK);
        CHECK(info.has_default_actor_desc == 1U && info.is_default_actor_desc == 0U);
        CHECK(info.has_base_class == 1U && info.base_class_is_top_level_asset_path == 1U &&
              info.base_class.package_name.index == 1 && info.base_class.asset_name.index == 2);
        CHECK(info.native_class.asset_name.index == 4);
        CHECK(info.has_guid == 1U && info.guid_words[0] == 0x11111111U &&
              info.guid_words[3] == 0x44444444U && info.has_discarded_guid == 0U);
        CHECK(info.has_transform == 1U && info.transform_is_relative == 1U &&
              info.transform.rotation[0] == 1.0 && info.transform.scale[2] == 10.0);
        CHECK(info.bounds_form == LU_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR &&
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
        CHECK(lu_wp_actor_descriptor_get_reference(descriptor, 1U, words, nullptr) == LU_OK);
        CHECK(words[0] == 5U && words[3] == 8U);
        CHECK(lu_wp_actor_descriptor_get_editor_only_reference(descriptor, 0U, words, nullptr) ==
              LU_OK);
        CHECK(words[0] == 9U);
        lu_name_ref name;
        CHECK(lu_wp_actor_descriptor_get_tag(descriptor, 0U, &name, nullptr) == LU_OK &&
              name.index == 6);
        CHECK(lu_wp_actor_descriptor_get_data_layer(descriptor, 0U, &name, nullptr) == LU_OK &&
              name.index == 7);
        CHECK(info.has_uses_data_layer_asset == 1U && info.uses_data_layer_asset == 1U);
        CHECK(info.has_actor_label == 1U && info.actor_label.index == 8);
        CHECK(info.has_hlod_relevant == 1U && info.hlod_relevant == 1U &&
              info.has_hlod_layer == 1U && info.hlod_layer_is_soft_path == 1U &&
              info.hlod_layer_soft.package_name.index == 15);
        lu_string sub = {0};
        CHECK(lu_wp_actor_descriptor_get_soft_path_subpath(descriptor, 1U, &sub, nullptr) ==
                  LU_OK &&
              sub.data != nullptr && std::string(sub.data, sub.length) == "hlodsub");
        lu_string_release(&sub);
        CHECK(info.has_folder_path == 1U && info.folder_path.index == 10);
        CHECK(info.has_parent_actor == 1U && info.parent_actor_words[0] == 0xAAU);
        CHECK(info.has_absolute_flags == 1U && info.absolute_location == 1U &&
              info.absolute_rotation == 0U && info.absolute_scale == 1U);
        CHECK(info.has_folder_guid == 1U && info.folder_guid_words[0] == 0x10U);
        CHECK(info.stopped_at == LU_WP_STOP_PROPERTY_PAIRS_MAP && info.opaque_tail_size == 4U);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(lu_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  LU_OK &&
              tail_size == 4U && std::memcmp(tail, "MAP!", 4U) == 0);
        lu_string reason = {0};
        CHECK(lu_wp_actor_descriptor_get_tail_reason(descriptor, &reason, nullptr) == LU_OK &&
              reason.length > 0U);
        lu_string_release(&reason);
        lu_wp_actor_descriptor_release(descriptor);
    }

    // Late fields (content bundle, main-world-only, outliner, EDL, components)
    // are reachable when the property-map gate is inactive (older season stream).
    const std::vector<uint8_t> late_payload = build_modern_payload(false, true);
    lu_world_partition_versions late_versions = modern_versions();
    late_versions.fortnite_season = 6;
    descriptor = nullptr;
    memset(&err, 0, sizeof(err));
    const lu_status late_status = lu_package_decode_world_partition_actor_descriptor(
        package.get(), late_payload.data(), late_payload.size(), &late_versions, &descriptor,
        &consumed, &err);
    if (late_status != LU_OK) std::fprintf(stderr, "descriptor late err: %s\n", err.message);
    CHECK(late_status == LU_OK);
    CHECK(descriptor != nullptr && consumed == late_payload.size());
    if (descriptor != nullptr) {
        lu_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(lu_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == LU_OK);
        CHECK(info.has_transform == 0U && info.bounds_form == LU_WP_BOUNDS_RELATIVE_RUNTIME_EDITOR);
        CHECK(info.has_content_bundle_guid == 1U && info.content_bundle_guid_derived == 0U &&
              info.content_bundle_guid_words[0] == 0x55U);
        CHECK(info.has_main_world_only == 1U && info.main_world_only == 1U &&
              info.has_listed_in_scene_outliner == 1U && info.listed_in_scene_outliner == 0U);
        CHECK(info.has_external_data_layer_asset == 1U &&
              info.external_data_layer_asset.asset_name.index == 14);
        CHECK(info.component_init_count == 0U);
        CHECK(info.stopped_at == LU_WP_STOP_UNKNOWN_TAIL && info.opaque_tail_size == 3U);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(lu_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  LU_OK &&
              tail_size == 3U && std::memcmp(tail, "XYZ", 3U) == 0);
        lu_wp_actor_descriptor_release(descriptor);
    }
}

void test_property_map_stop_and_historical() {
    uint32_t name_count = 0U;
    PackageOwner package = make_names_package(name_count);
    CHECK(package != nullptr);
    if (!package) return;
    lu_world_partition_versions versions = modern_versions();
    versions.fortnite_season = 7;
    const std::vector<uint8_t> map_payload = build_modern_payload(false, false);
    lu_wp_actor_descriptor* descriptor = nullptr;
    size_t consumed = 0U;
    lu_error err;
    std::memset(&err, 0, sizeof(err));
    const lu_status status = lu_package_decode_world_partition_actor_descriptor(
        package.get(), map_payload.data(), map_payload.size(), &versions, &descriptor, &consumed,
        &err);
    if (status != LU_OK) std::fprintf(stderr, "descriptor map err: %s\n", err.message);
    CHECK(status == LU_OK);
    CHECK(descriptor != nullptr);
    if (descriptor != nullptr) {
        lu_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(lu_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == LU_OK);
        CHECK(info.stopped_at == LU_WP_STOP_PROPERTY_PAIRS_MAP && info.opaque_tail_size == 4U &&
              info.has_folder_guid == 1U);
        const uint8_t* tail = nullptr;
        size_t tail_size = 0U;
        CHECK(lu_wp_actor_descriptor_get_opaque_tail(descriptor, &tail, &tail_size, nullptr) ==
                  LU_OK &&
              tail_size == 4U && std::memcmp(tail, "MAP!", 4U) == 0);
        lu_string reason = {0};
        CHECK(lu_wp_actor_descriptor_get_tail_reason(descriptor, &reason, nullptr) == LU_OK);
        CHECK(reason.data != nullptr && std::strstr(reason.data, "FPropertyPairsMap") != nullptr);
        lu_string_release(&reason);
        lu_wp_actor_descriptor_release(descriptor);
    }

    // Historical branch: FName classes, pre-transient discarded Guid, FBox pair, pre-99 FName HLOD.
    std::vector<uint8_t> old;
    put_name(old, 1); // BaseClass FName
    put_name(old, 3); // NativeClass FName
    put_guid(old, 0xDEADU, 0xBEEFU, 1U, 2U); // discarded
    put_guid(old, 0xCAFEU, 0xBABEU, 3U, 4U);
    put_box(old, 0.0);
    put_box(old, 20.0);
    put_bool32(old, true); // spatial direct bool
    put_name(old, 5);      // RuntimeGrid direct
    put_bool32(old, false); // editor only direct
    put_bool32(old, true);  // discarded level bounds relevant
    put32(old, 0U);         // deprecated layers array (empty)
    put32(old, 0U);         // references
    put_name(old, 11);      // actor package
    put_name(old, 12);      // actor path FName
    put_bool32(old, true);  // uses data layer asset direct
    put_bool32(old, false); // HLOD relevant direct
    put_name(old, 9);       // HLOD layer FName
    put_name(old, 10);      // folder path
    put_guid(old, 0x01U, 0x02U, 0x03U, 0x04U); // parent actor
    put_guid(old, 0x05U, 0x06U, 0x07U, 0x08U); // folder guid
    put_bool32(old, true);  // outliner direct
    put_name(old, 13); put_name(old, 14); put_utf8_string(old, "e"); // external EDL
    lu_world_partition_versions old_versions;
    std::memset(&old_versions, 0, sizeof(old_versions));
    old_versions.struct_size = sizeof(old_versions);
    old_versions.has_fortnite_main = old_versions.has_fortnite_season =
        old_versions.has_ue5_release = old_versions.has_ue5_main = old_versions.has_ue5_special =
            old_versions.has_fortnite_release = 1U;
    old_versions.fortnite_main = 7;
    old_versions.fortnite_season = 5;
    old_versions.ue5_release = 55;
    old_versions.ue5_main = 50;
    old_versions.ue5_special = 1;
    old_versions.fortnite_release = 10;
    descriptor = nullptr;
    std::memset(&err, 0, sizeof(err));
    const lu_status old_status = lu_package_decode_world_partition_actor_descriptor(
        package.get(), old.data(), old.size(), &old_versions, &descriptor, &consumed, &err);
    if (old_status != LU_OK) std::fprintf(stderr, "descriptor old err: %s\n", err.message);
    CHECK(old_status == LU_OK);
    CHECK(descriptor != nullptr && consumed == old.size());
    if (descriptor != nullptr) {
        lu_wp_actor_descriptor_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(lu_wp_actor_descriptor_get_info(descriptor, &info, nullptr) == LU_OK);
        CHECK(info.has_default_actor_desc == 0U && info.has_base_class == 1U &&
              info.base_class_is_top_level_asset_path == 0U &&
              info.base_class.asset_name.index == 1);
        CHECK(info.has_discarded_guid == 1U && info.discarded_guid_words[0] == 0xDEADU &&
              info.guid_words[0] == 0xCAFEU);
        CHECK(info.has_transform == 0U && info.bounds_form == LU_WP_BOUNDS_FBOX_RUNTIME_EDITOR &&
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
        CHECK(info.opaque_tail_size == 0U && info.stopped_at == LU_WP_STOP_NONE);
        lu_wp_actor_descriptor_release(descriptor);
    }

    // Malformed/truncated descriptor and invalid version classification.
    descriptor = nullptr;
    const uint8_t short_data[4] = {1U, 0U, 0U, 0U};
    CHECK(lu_package_decode_world_partition_actor_descriptor(
              package.get(), short_data, sizeof(short_data), &versions, &descriptor, &consumed,
              nullptr) == LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(descriptor == nullptr);
    lu_actor_metadata_version bad_version;
    std::memset(&bad_version, 0, sizeof(bad_version));
    bad_version.struct_size = sizeof(bad_version);
    bad_version.key_words[0] = 0x601D1886U;
    bad_version.key_words[1] = 0xAC644F84U;
    bad_version.key_words[2] = 0xAA16D3DEU;
    bad_version.key_words[3] = 0x0DEAC7D6U;
    bad_version.version = -1;
    uint8_t opaque = 0U;
    CHECK(lu_world_partition_descriptor_classify(nullptr, 0U, &bad_version, 1U, &opaque, nullptr,
                                                 nullptr) == LU_ERROR_UNSUPPORTED_VERSION);
}

} // namespace

int main() {
    test_modern_descriptor();
    test_property_map_stop_and_historical();
    return GFailures == 0 ? 0 : 1;
}
