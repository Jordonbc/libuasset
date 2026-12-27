// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_descriptor.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"
#include <libuasset/advanced/property/values.h>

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

std::string text_of(const uasset_string& value) {
    return value.data == nullptr ? std::string() : std::string(value.data, value.length);
}

void put32_order(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    if (!swapped) {
        put32(out, value);
        return;
    }
    for (unsigned shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

void put_bool32_order(std::vector<uint8_t>& out, bool value, bool swapped) {
    put32_order(out, value ? 1U : 0U, swapped);
}

bool set_fstring(libuasset::FString& out, const char* text) {
    libuasset::ValueResult<libuasset::FString> parsed = libuasset::FString::from_ascii(text);
    if (!parsed) {
        return false;
    }
    out = *parsed;
    return true;
}

void test_actor_registry_selection() {
    {
        uasset_package package{};
        package.package.asset_registry.objects.resize(2U);
        libuasset::RegistryObjectEntry& first = package.package.asset_registry.objects[0];
        first.tags.resize(1U);
        CHECK(set_fstring(first.tags[0].key, "OtherTag"));
        CHECK(set_fstring(first.tags[0].value, "Value"));
        libuasset::RegistryObjectEntry& second = package.package.asset_registry.objects[1];
        second.tags.resize(2U);
        CHECK(set_fstring(second.tags[0].key, "ActorMetaDataClass"));
        CHECK(set_fstring(second.tags[0].value, "/Script/Engine.Actor"));
        CHECK(set_fstring(second.tags[1].key, "ActorMetaData"));
        CHECK(set_fstring(second.tags[1].value, "AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw=="));
        uint8_t found = 0U;
        uint32_t object_index = 77U;
        uasset_string class_path = {nullptr, 0U};
        uasset_actor_metadata* metadata = nullptr;
        CHECK(uasset_package_find_actor_registry_metadata(
                  &package, &found, &object_index, &class_path, &metadata, nullptr) == UASSET_OK);
        CHECK(found == 1U && object_index == 1U && metadata != nullptr &&
              text_of(class_path) == "/Script/Engine.Actor");
        if (metadata != nullptr) {
            CHECK(uasset_actor_metadata_version_count(metadata) == 1U);
            uasset_actor_metadata_release(metadata);
        }
        uasset_string_release(&class_path);
    }
    {
        uasset_package package{};
        uint8_t found = 9U;
        uint32_t object_index = 77U;
        uasset_string class_path = {nullptr, 0U};
        uasset_actor_metadata* metadata = nullptr;
        CHECK(uasset_package_find_actor_registry_metadata(
                  &package, &found, &object_index, &class_path, &metadata, nullptr) == UASSET_OK);
        CHECK(found == 0U && object_index == 77U && class_path.data == nullptr &&
              metadata == nullptr);
    }
    {
        uasset_package package{};
        package.package.asset_registry.objects.resize(1U);
        libuasset::RegistryObjectEntry& entry = package.package.asset_registry.objects[0];
        entry.tags.resize(2U);
        CHECK(set_fstring(entry.tags[0].key, "ActorMetaDataClass"));
        CHECK(set_fstring(entry.tags[0].value, "/Script/Engine.Actor"));
        CHECK(set_fstring(entry.tags[1].key, "ActorMetaData"));
        CHECK(set_fstring(entry.tags[1].value, "not-base64!"));
        uint8_t found = 9U;
        uint32_t object_index = 77U;
        uasset_string class_path = {nullptr, 0U};
        uasset_actor_metadata* metadata = nullptr;
        CHECK(uasset_package_find_actor_registry_metadata(&package, &found, &object_index,
                                                          &class_path, &metadata, nullptr) ==
              UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(found == 9U && object_index == 77U && class_path.data == nullptr &&
              metadata == nullptr);
    }
}

void test_wp_native_export_both_endian() {
    for (int endian = 0; endian < 2; ++endian) {
        const bool swapped = endian != 0;
        std::vector<uint8_t> payload;
        payload.push_back(0U);             /* root class control */
        put32_order(payload, 0U, swapped); /* None name index */
        put32_order(payload, 0U, swapped); /* None name number */
        const std::size_t script_end = payload.size();
        put_bool32_order(payload, false, swapped); /* lazy marker without GUID */
        const std::size_t native_offset = payload.size();
        put_bool32_order(payload, true, swapped);                 /* bCooked */
        put32_order(payload, static_cast<uint32_t>(-1), swapped); /* StreamingPolicy ref */
        payload.push_back(0xA5U);                                 /* opaque trailing byte */
        PackageOwner package = make_class_package("/Script/Engine", "WorldPartition", payload,
                                                  static_cast<int64_t>(script_end));
        CHECK(package != nullptr);
        if (!package)
            return;
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        uasset_wp_native_state* state = nullptr;
        uasset_wp_native_export_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_world_partition_native_export(
                  package.get(), 0U, UASSET_WP_NATIVE_ARCHIVE_NORMAL, 1U, &state, &info, nullptr) ==
              UASSET_OK);
        CHECK(state != nullptr && info.struct_size == sizeof(info) && info.export_index == 0U &&
              info.native_tail_offset == native_offset &&
              info.native_tail_size == payload.size() - native_offset && info.consumed_size == 8U &&
              info.opaque_tail_offset == native_offset + 8U && info.opaque_tail_size == 1U);
        if (state != nullptr) {
            uasset_wp_native_info native_info;
            std::memset(&native_info, 0, sizeof(native_info));
            CHECK(uasset_wp_native_state_get_info(state, &native_info, nullptr) == UASSET_OK);
            CHECK(native_info.archive_mode == UASSET_WP_NATIVE_ARCHIVE_NORMAL &&
                  native_info.is_cooked == 1U && native_info.has_cooked_streaming_policy == 1U &&
                  native_info.streaming_policy_ref == -1);
            uasset_wp_native_state_release(state);
        }
        CHECK(uasset_package_decode_world_partition_native_export(
                  package.get(), 9U, UASSET_WP_NATIVE_ARCHIVE_NORMAL, 1U, &state, &info, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_wp_native() {
    std::vector<uint8_t> empty_payload;
    PackageOwner package = make_class_package("/Script/Engine", "WorldPartition", empty_payload, 0);
    CHECK(package != nullptr);
    if (!package)
        return;
    uasset_wp_native_state* state = nullptr;
    size_t consumed = 0U;
    // Normal cooked with gate: bCooked=true + StreamingPolicy=-1.
    std::vector<uint8_t> data;
    put_bool32(data, true);
    put32(data, static_cast<uint32_t>(-1));
    CHECK(uasset_package_decode_world_partition_native(package.get(), data.data(), data.size(),
                                                       UASSET_WP_NATIVE_ARCHIVE_NORMAL, 1U, &state,
                                                       &consumed, nullptr) == UASSET_OK);
    CHECK(state != nullptr && consumed == data.size());
    if (state != nullptr) {
        uasset_wp_native_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_native_state_get_info(state, &info, nullptr) == UASSET_OK);
        CHECK(info.archive_mode == UASSET_WP_NATIVE_ARCHIVE_NORMAL && info.has_cooked == 1U &&
              info.is_cooked == 1U && info.has_streaming_policy == 1U &&
              info.has_cooked_streaming_policy == 1U && info.streaming_policy_ref == -1 &&
              info.native_end_offset == data.size());
        CHECK(info.has_generated_package_names == 0U && info.has_is_pie == 0U);
        uasset_wp_native_state_release(state);
    }
    // Normal cooked without gate: only bCooked.
    state = nullptr;
    std::vector<uint8_t> cooked_only;
    put_bool32(cooked_only, true);
    CHECK(uasset_package_decode_world_partition_native(
              package.get(), cooked_only.data(), cooked_only.size(),
              UASSET_WP_NATIVE_ARCHIVE_NORMAL, 0U, &state, &consumed, nullptr) == UASSET_OK);
    CHECK(state != nullptr && consumed == 4U);
    if (state != nullptr) {
        uasset_wp_native_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_native_state_get_info(state, &info, nullptr) == UASSET_OK);
        CHECK(info.is_cooked == 1U && info.has_cooked_streaming_policy == 0U);
        uasset_wp_native_state_release(state);
    }
    // PIE duplicate branch.
    std::vector<uint8_t> pie;
    put32(pie, static_cast<uint32_t>(-1));
    put32(pie, static_cast<uint32_t>(-1));
    put32(pie, 2U);
    put_fstring(pie, "PkgA");
    put_fstring(pie, "PkgB");
    put_bool32(pie, true);
    state = nullptr;
    CHECK(uasset_package_decode_world_partition_native(package.get(), pie.data(), pie.size(),
                                                       UASSET_WP_NATIVE_ARCHIVE_PIE_DUPLICATE, 0U,
                                                       &state, &consumed, nullptr) == UASSET_OK);
    CHECK(state != nullptr && consumed == pie.size());
    if (state != nullptr) {
        uasset_wp_native_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_wp_native_state_get_info(state, &info, nullptr) == UASSET_OK);
        CHECK(info.archive_mode == UASSET_WP_NATIVE_ARCHIVE_PIE_DUPLICATE &&
              info.has_external_data_layer_manager == 1U &&
              info.external_data_layer_manager_ref == -1 && info.has_streaming_policy == 1U &&
              info.streaming_policy_ref == -1 && info.generated_package_name_count == 2U &&
              info.has_is_pie == 1U && info.is_pie == 1U);
        uasset_string name = {nullptr, 0U};
        CHECK(uasset_wp_native_state_get_generated_package_name(state, 1U, &name, nullptr) ==
              UASSET_OK);
        CHECK(text_of(name) == "PkgB");
        uasset_string_release(&name);
        CHECK(uasset_wp_native_state_get_generated_package_name(state, 2U, &name, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_wp_native_state_release(state);
    }
    // Invalid mode, out-of-range reference, truncation.
    state = nullptr;
    CHECK(uasset_package_decode_world_partition_native(package.get(), pie.data(), pie.size(), 9U,
                                                       0U, &state, &consumed,
                                                       nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    std::vector<uint8_t> bad_ref;
    put_bool32(bad_ref, true);
    put32(bad_ref, 999U);
    CHECK(uasset_package_decode_world_partition_native(
              package.get(), bad_ref.data(), bad_ref.size(), UASSET_WP_NATIVE_ARCHIVE_NORMAL, 1U,
              &state, &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_package_decode_world_partition_native(
              package.get(), cooked_only.data(), 2U, UASSET_WP_NATIVE_ARCHIVE_NORMAL, 0U, &state,
              &consumed, nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_ofpa_helpers() {
    uint8_t keep = 1U;
    CHECK(uasset_ofpa_should_level_keep_ref_if_external("/Script/Engine.WorldDataLayers", &keep,
                                                        nullptr) == UASSET_OK &&
          keep == 1U);
    CHECK(uasset_ofpa_should_level_keep_ref_if_external("/Script/Engine.Actor", &keep, nullptr) ==
              UASSET_OK &&
          keep == 0U);
    CHECK(uasset_ofpa_should_level_keep_ref_if_external(nullptr, &keep, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uint32_t kind = 0U, scheme = 0U;
    uint8_t has_scheme = 0U;
    uasset_string prefix = {nullptr, 0U}, base = {nullptr, 0U};
    CHECK(uasset_ofpa_classify_package_path(
              "/Game/__ExternalActors__/Maps/MyMap/5K/6U/13DYS1L4SFVIB861F35D7", &kind, &scheme,
              &has_scheme, &prefix, &base, nullptr) == UASSET_OK);
    CHECK(kind == UASSET_OFPA_PACKAGE_EXTERNAL_ACTORS &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_ORIGINAL && has_scheme == 1U &&
          text_of(prefix) == "/Game/__ExternalActors__/Maps/MyMap/5K/6U" &&
          text_of(base) == "13DYS1L4SFVIB861F35D7");
    uasset_string_release(&prefix);
    uasset_string_release(&base);
    CHECK(uasset_ofpa_classify_package_path(
              "/Game/__ExternalActors__/ContentBundle/GUID-1/Maps/Map/5/K6/U13DYS1L4SFVIB861F35D7",
              &kind, &scheme, &has_scheme, &prefix, &base, nullptr) == UASSET_OK);
    CHECK(kind == UASSET_OFPA_PACKAGE_CONTENT_BUNDLE &&
          scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED &&
          text_of(base) == "U13DYS1L4SFVIB861F35D7");
    uasset_string_release(&prefix);
    uasset_string_release(&base);
    CHECK(uasset_ofpa_classify_package_path(
              "/Game/__ExternalActors__/EDL/GUID-2/Maps/Map/5/K6/U13DYS1L4SFVIB861F35D7", &kind,
              &scheme, &has_scheme, &prefix, &base, nullptr) == UASSET_OK);
    CHECK(kind == UASSET_OFPA_PACKAGE_EDL && scheme == UASSET_OFPA_PACKAGING_SCHEME_REDUCED);
    uasset_string_release(&prefix);
    uasset_string_release(&base);
    CHECK(uasset_ofpa_classify_package_path("/Game/Maps/Map", &kind, &scheme, &has_scheme, &prefix,
                                            &base, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    uint8_t matches = 0U;
    CHECK(uasset_ofpa_validate_external_package_name(
              "/Game/__ExternalActors__/Maps/MyMap/5K/6U/13DYS1L4SFVIB861F35D7",
              "/Game/Map.Map:PersistentLevel.Actor_1", &matches, nullptr) == UASSET_OK &&
          matches == 1U);
    CHECK(uasset_ofpa_validate_external_package_name(
              "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7",
              "/Game/Map.Map:PersistentLevel.Actor_1", &matches, nullptr) == UASSET_OK &&
          matches == 1U);
    CHECK(uasset_ofpa_validate_external_package_name(
              "/Game/__ExternalObjects__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7",
              "/Game/Map.Map:PersistentLevel.Actor_1", &matches, nullptr) == UASSET_OK &&
          matches == 1U);
    CHECK(uasset_ofpa_validate_external_package_name(
              "/Game/__ExternalActors__/Maps/MyMap/5/K6/U13DYS1L4SFVIB861F35D7",
              "/Game/Map.Map:PersistentLevel.OtherActor", &matches, nullptr) == UASSET_OK &&
          matches == 0U);
    CHECK(uasset_ofpa_validate_external_package_name(
              "/Game/__ExternalObjects__/Maps/MyMap/5K/6U/13DYS1L4SFVIB861F35D7",
              "/Game/Map.Map:PersistentLevel.Actor_1", &matches,
              nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);

    uint8_t allow_objects = 0U, allow_folders = 0U;
    CHECK(uasset_ofpa_loading_tags_allow_external(nullptr, 0U, &allow_objects, &allow_folders,
                                                  nullptr) == UASSET_OK);
    CHECK(allow_objects == 1U && allow_folders == 1U);
    const char* tags[] = {"DontLoadExternalObjectsTag", "OtherTag"};
    CHECK(uasset_ofpa_loading_tags_allow_external(tags, 2U, &allow_objects, &allow_folders,
                                                  nullptr) == UASSET_OK);
    CHECK(allow_objects == 0U && allow_folders == 1U);
    const char* tags2[] = {"DontLoadExternalFoldersTag"};
    CHECK(uasset_ofpa_loading_tags_allow_external(tags2, 1U, &allow_objects, &allow_folders,
                                                  nullptr) == UASSET_OK);
    CHECK(allow_objects == 1U && allow_folders == 0U);
}

void test_asset_fields_and_prefixes() {
    // Resolver maps documented keys.
    uasset_actor_metadata* metadata = nullptr;
    CHECK(uasset_actor_metadata_parse("AQAAAIYYHWCET2Ss3tMWqtbH6g0RAQAAREVTQw==", &metadata,
                                      nullptr) == UASSET_OK);
    if (metadata != nullptr) {
        uasset_world_partition_versions versions;
        std::memset(&versions, 0, sizeof(versions));
        uint8_t complete = 1U;
        CHECK(uasset_actor_metadata_resolve_wp_versions(metadata, &versions, &complete, nullptr) ==
              UASSET_OK);
        CHECK(versions.struct_size == sizeof(versions) && versions.has_fortnite_main == 1U &&
              versions.fortnite_main == 273 && complete == 0U);
        uasset_actor_metadata_release(metadata);
    }

    uasset_material_instance_prefix_info prefix;
    std::memset(&prefix, 0, sizeof(prefix));
    size_t consumed = 0U;
    const uint8_t saved[4] = {1U, 0U, 0U, 0U};
    CHECK(uasset_material_instance_prefix_decode(0U, saved, sizeof(saved), 1U, &prefix, &consumed,
                                                 nullptr) == UASSET_OK);
    CHECK(consumed == 4U && prefix.has_saved_cached_data == 1U && prefix.saved_cached_data == 1U &&
          prefix.has_opaque_cached_data == 1U && prefix.opaque_tail_offset == 4U);
    std::memset(&prefix, 0, sizeof(prefix));
    CHECK(uasset_material_instance_prefix_decode(0U, saved, sizeof(saved), 0U, &prefix, &consumed,
                                                 nullptr) == UASSET_OK);
    CHECK(consumed == 0U && prefix.has_saved_cached_data == 0U && prefix.opaque_tail_offset == 0U);
    CHECK(uasset_material_instance_prefix_decode(0U, saved, 3U, 1U, &prefix, &consumed, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    // Named tagged property helper across families.
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    std::vector<std::string> data_asset_names = {"AssetBundleData", "NameProperty", "BundleName"};
    tag_name(tags, 5U, 6U, 7);
    const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
    {
        PackageOwner package = make_class_package("/Script/Engine", "DataAsset", payload,
                                                  script_end, data_asset_names);
        uint8_t present = 0U;
        uint32_t ordinal = 0U;
        uasset_tagged_property_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "AssetBundleData",
                                                        &present, &ordinal, &info,
                                                        nullptr) == UASSET_OK);
        CHECK(present == 1U && ordinal == 0U && info.name.index == 5);
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_export_property_value(package.get(), 0U, ordinal, &value,
                                                          nullptr) == UASSET_OK);
        if (value != nullptr) {
            uasset_value_node_info node;
            std::memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_NAME && node.name_ref.index == 7);
            uasset_property_value_release(value);
        }
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "MissingField", &present,
                                                        &ordinal, &info, nullptr) == UASSET_OK &&
              present == 0U);
        uasset_asset_export_inspection inspection;
        std::memset(&inspection, 0, sizeof(inspection));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &inspection, nullptr) ==
              UASSET_OK);
        CHECK(inspection.tagged_property_count == 1U &&
              inspection.family == UASSET_ASSET_FAMILY_DATA_ASSET);
    }
    tags.clear();
    {
        std::vector<std::string> names = {"RootWidget",    "AllWidgets", "ObjectProperty",
                                          "ArrayProperty", "WidgetA",    "WidgetB"};
        tag_object(tags, 5U, 7U, -1);
        std::vector<uint8_t> widgets;
        put32(widgets, 2U);
        put32(widgets, static_cast<uint32_t>(-1));
        put32(widgets, static_cast<uint32_t>(-1));
        tag_array(tags, 6U, 8U, 7U, widgets);
        const std::vector<uint8_t> widget_payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/UMG", "WidgetTree", widget_payload, script_end, names);
        uint8_t present = 0U;
        uint32_t ordinal = 0U;
        uasset_tagged_property_info info;
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "AllWidgets", &present,
                                                        &ordinal, &info, nullptr) == UASSET_OK &&
              present == 1U);
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_export_property_value(package.get(), 0U, ordinal, &value,
                                                          nullptr) == UASSET_OK);
        if (value != nullptr) {
            uasset_value_node_info node;
            std::memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_ARRAY && node.element_count == 2U);
            uasset_property_value_release(value);
        }
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "RootWidget", &present,
                                                        &ordinal, &info, nullptr) == UASSET_OK &&
              present == 1U);
    }
    tags.clear();
    {
        std::vector<std::string> names = {"RootNode", "BlackboardAsset", "ObjectProperty"};
        tag_object(tags, 5U, 7U, -1);
        tag_object(tags, 6U, 7U, -1);
        // Reuse payload with a BehaviorTree class; names indices start at 5.
        const std::vector<uint8_t> tree_payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/AIModule", "BehaviorTree", tree_payload, script_end, names);
        uint8_t present = 0U;
        uint32_t ordinal = 0U;
        uasset_tagged_property_info info;
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "RootNode", &present,
                                                        &ordinal, &info, nullptr) == UASSET_OK &&
              present == 1U);
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "BlackboardAsset",
                                                        &present, &ordinal, &info,
                                                        nullptr) == UASSET_OK &&
              present == 1U);
    }
    tags.clear();
    {
        std::vector<std::string> names = {"Triggers", "Modifiers", "ObjectProperty",
                                          "ArrayProperty"};
        std::vector<uint8_t> one;
        put32(one, 1U);
        put32(one, static_cast<uint32_t>(-1));
        tag_array(tags, 5U, 8U, 7U, one);
        std::vector<uint8_t> two;
        put32(two, 1U);
        put32(two, static_cast<uint32_t>(-1));
        tag_array(tags, 6U, 8U, 7U, two);
        const std::vector<uint8_t> action_payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package = make_class_package("/Script/EnhancedInput", "InputAction",
                                                  action_payload, script_end, names);
        uint8_t present = 0U;
        uint32_t ordinal = 0U;
        uasset_tagged_property_info info;
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "Triggers", &present,
                                                        &ordinal, &info, nullptr) == UASSET_OK &&
              present == 1U);
        CHECK(uasset_package_find_asset_tagged_property(package.get(), 0U, "Modifiers", &present,
                                                        &ordinal, &info, nullptr) == UASSET_OK &&
              present == 1U);
    }
}

void test_bulk_placement_validation() {
    uasset_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) == UASSET_OK);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) == UASSET_OK);
    record.flags = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_SEGMENT);
    record.flags = UASSET_BULK_FLAG_MEMORY_MAPPED_PAYLOAD;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);
    record.flags = UASSET_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    record.flags = UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    record.flags = 0x80000000U;
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    record.flags = 0x00080000U; /* Unknown non-runtime bit remains accepted. */
    CHECK(uasset_bulk_record_validate_placement_support(&record, nullptr) == UASSET_OK);
    CHECK(uasset_bulk_record_validate_placement_support(nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_wp_native();
    test_wp_native_export_both_endian();
    test_ofpa_helpers();
    test_asset_fields_and_prefixes();
    test_bulk_placement_validation();
    test_actor_registry_selection();
    return GFailures == 0 ? 0 : 1;
}
