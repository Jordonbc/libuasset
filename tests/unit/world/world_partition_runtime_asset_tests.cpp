// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/level_fields.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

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

void test_runtime_decoders() {
    std::vector<uint8_t> cell;
    put_fstring(cell, "CellA");
    uasset_wp_cell_data_info cell_info;
    std::memset(&cell_info, 0, sizeof(cell_info));
    uasset_string debug_name = {nullptr, 0U};
    size_t consumed = 0U;
    CHECK(uasset_wp_runtime_cell_data_decode(0U, cell.data(), cell.size(), &cell_info, &debug_name,
                                             &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == cell.size() && cell_info.opaque_tail_offset == cell.size() &&
          cell_info.debug_name_length == 5U && debug_name.data != nullptr &&
          std::string(debug_name.data, debug_name.length) == "CellA");
    uasset_string_release(&debug_name);

    std::vector<uint8_t> layers;
    put_bool32(layers, true);
    put32(layers, 2U);
    put_name(layers, 3);
    put_name(layers, 4);
    uasset_wp_data_layer_names* names = nullptr;
    CHECK(uasset_wp_data_layer_names_decode(0U, layers.data(), layers.size(), &names, &consumed,
                                            nullptr) == UASSET_OK);
    CHECK(names != nullptr && consumed == layers.size() &&
          uasset_wp_data_layer_names_count(names) == 2U);
    if (names != nullptr) {
        uint8_t flag = 0U;
        uasset_name_ref name;
        CHECK(uasset_wp_data_layer_names_flag(names, &flag, nullptr) == UASSET_OK && flag == 1U);
        CHECK(uasset_wp_data_layer_names_get(names, 0U, &name, nullptr) == UASSET_OK &&
              name.index == 3);
        CHECK(uasset_wp_data_layer_names_get(names, 1U, &name, nullptr) == UASSET_OK &&
              name.index == 4);
        CHECK(uasset_wp_data_layer_names_get(names, 2U, &name, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_wp_data_layer_names_release(names);
    }
    CHECK(uasset_wp_data_layer_names_decode(0U, layers.data(), 3U, &names, &consumed, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);

    // Runtime cell object mapping (nested tagged struct value).
    std::vector<std::string> extra = {"PkgName",
                                      "PathName",
                                      "BasePkg",
                                      "BaseAsset",
                                      "NativePkg",
                                      "NativeAsset",
                                      "ContainerPkg",
                                      "WorldPkg",
                                      "LoadedPath",
                                      "Package",
                                      "Path",
                                      "BaseClass",
                                      "NativeClass",
                                      "ContainerID",
                                      "ContainerTransform",
                                      "EditorOnlyParentTransform",
                                      "ContainerPackage",
                                      "WorldPackage",
                                      "ActorInstanceGuid",
                                      "LoadedPathField",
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
    std::vector<uint8_t> empty_payload;
    PackageOwner package =
        make_class_package("/Script/Engine", "RuntimeCellObjectMapping", empty_payload, 0, extra);
    CHECK(package != nullptr);
    if (!package)
        return;
    uasset_wp_cell_mapping_encode_input encode_input{};
    encode_input.struct_size = sizeof(encode_input);
    encode_input.package = {5, 0};
    encode_input.path = {6, 0};
    encode_input.base_class_package_name = {7, 0};
    encode_input.base_class_name = {8, 0};
    encode_input.native_class_package_name = {9, 0};
    encode_input.native_class_name = {10, 0};
    encode_input.container_id_words[0] = 0xA1U;
    encode_input.container_id_words[1] = 0xB2U;
    encode_input.container_id_words[2] = 0xC3U;
    encode_input.container_id_words[3] = 0xD4U;
    for (unsigned i = 0U; i < 4U; ++i) {
        encode_input.container_rotation[i] = i + 1.0;
        encode_input.editor_parent_rotation[i] = i + 21.0;
    }
    for (unsigned i = 0U; i < 3U; ++i) {
        encode_input.container_translation[i] = i + 5.0;
        encode_input.container_scale[i] = i + 8.0;
        encode_input.editor_parent_translation[i] = i + 24.0;
        encode_input.editor_parent_scale[i] = i + 27.0;
    }
    encode_input.container_package = {11, 0};
    encode_input.world_package = {12, 0};
    encode_input.actor_instance_guid_words[0] = 1U;
    encode_input.actor_instance_guid_words[1] = 2U;
    encode_input.actor_instance_guid_words[2] = 3U;
    encode_input.actor_instance_guid_words[3] = 4U;
    encode_input.loaded_path = {13, 0};
    encode_input.is_editor_only = 1U;
    encode_input.property_override_count = 1U;
    const uint32_t path_words[4] = {0x41U, 0x42U, 0x43U, 0x44U};
    const uasset_wp_cell_property_override override_input = {
        sizeof(uasset_wp_cell_property_override),
        0U,
        {0x31U, 0x32U, 0x33U, 0x34U},
        nullptr,
        {5, 0},
        path_words,
        4U};
    encode_input.property_overrides = &override_input;
    uasset_wp_cell_mapping_info info;
    std::memset(&info, 0, sizeof(info));
    const uint8_t* opaque = nullptr;
    size_t opaque_size = 0U;
    uint8_t* mapping = nullptr;
    size_t mapping_size = 0U;
    CHECK(uasset_package_encode_wp_runtime_cell_object_mapping(
              package.get(), &encode_input, &mapping, &mapping_size, nullptr) == UASSET_OK);
    CHECK(mapping != nullptr && mapping_size != 0U);
    if (mapping == nullptr) {
        return;
    }
    CHECK(uasset_package_decode_wp_runtime_cell_object_mapping(package.get(), mapping, mapping_size,
                                                               &info, &consumed, &opaque,
                                                               &opaque_size, nullptr) == UASSET_OK);
    CHECK(consumed == mapping_size && info.struct_size == sizeof(info));
    CHECK(info.package.index == 5 && info.path.index == 6 &&
          info.base_class_package_name.index == 7 && info.base_class_name.index == 8 &&
          info.native_class_name.index == 10);
    CHECK(info.container_id_words[0] == 0xA1U && info.has_container_transform == 1U &&
          info.container_rotation[0] == 1.0 && info.container_scale[2] == 10.0);
    CHECK(info.has_editor_only_parent_transform == 1U && info.editor_parent_rotation[0] == 21.0 &&
          info.editor_parent_translation[0] == 24.0);
    CHECK(info.container_package.index == 11 && info.world_package.index == 12 &&
          info.loaded_path.index == 13 && info.is_editor_only == 1U);
    CHECK(info.has_property_overrides == 1U && info.property_override_count == 1U);
    CHECK(opaque_size == 0U);
    uasset_buffer_release(mapping);
}

void test_data_table_rows_and_inspection() {
    std::vector<std::string> extra = {"Row1", "A", "IntProperty", "ObjectProperty"};
    const uint32_t kRow1 = 5U, kA = 6U, kInt = 7U;
    std::vector<uint8_t> row_stream;
    tag_int(row_stream, kA, kInt, 5);
    tag_terminator(row_stream);
    std::vector<uint8_t> tail;
    put32(tail, 1U);
    put_name(tail, kRow1);
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());
    std::vector<uint8_t> tags;
    std::size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, tail, &script_end);
    PackageOwner package =
        make_class_package("/Script/Engine", "DataTable", payload, script_end, extra);
    CHECK(package != nullptr);
    if (!package)
        return;
    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr && uasset_data_table_rows_count(rows) == 1U);
    if (rows != nullptr) {
        uasset_name_ref name;
        std::uint64_t offset = 0U, length = 0U;
        CHECK(uasset_data_table_rows_get(rows, 0U, &name, &offset, &length, nullptr) == UASSET_OK);
        CHECK(name.index == static_cast<int32_t>(kRow1) && length == row_stream.size());
        const uasset_tagged_stream_range range{offset, length, 0U, 0U};
        uasset_property_value* value = nullptr;
        CHECK(uasset_package_decode_property_value(package.get(), &range, 0U, &value, nullptr) ==
              UASSET_OK);
        CHECK(value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info node;
            std::memset(&node, 0, sizeof(node));
            CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
            CHECK(node.kind == UASSET_VALUE_INT32 && node.numeric.value.i32 == 5);
            uasset_property_value_release(value);
        }
        uasset_data_table_rows_release(rows);
    }
    uasset_asset_export_inspection inspection;
    std::memset(&inspection, 0, sizeof(inspection));
    CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &inspection, nullptr) ==
          UASSET_OK);
    CHECK(inspection.family == UASSET_ASSET_FAMILY_DATA_TABLE &&
          inspection.has_property_frame == 1U && inspection.has_data_table_section == 1U &&
          inspection.data_table_row_count == 1 && inspection.data_table_size == tail.size() &&
          inspection.has_opaque_native_block == 1U && inspection.opaque_native_size == tail.size());
}

void test_asset_inspections() {
    std::vector<uint8_t> empty_tail;
    std::vector<uint8_t> empty_tags;
    std::size_t script_end = 0U;
    {
        std::vector<uint8_t> tail;
        put32(tail, 1U);
        put32(tail, 2U);
        tail.push_back('a');
        tail.push_back('b');
        tail.push_back(0xEEU);
        const std::vector<uint8_t> payload = build_payload(empty_tags, tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "Material", payload, script_end);
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_MATERIAL && info.has_shader_map_blocks == 1U &&
              info.shader_map_block_count == 1U && info.has_opaque_native_block == 1U &&
              info.opaque_native_size == 1U);
    }
    {
        std::vector<uint8_t> tail = {0x01U, 0x82U};
        put_bool32(tail, true);
        const std::vector<uint8_t> payload = build_payload(empty_tags, tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "Texture2D", payload, script_end);
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_TEXTURE2D && info.has_strip_flags == 1U &&
              info.global_strip_flags == 0x01U && info.class_strip_flags == 0x82U &&
              info.has_cooked_flag == 1U && info.is_cooked == 1U &&
              info.opaque_is_cooked_only == 1U && info.opaque_native_size == tail.size());
    }
    {
        std::vector<uint8_t> tail = {0x04U, 0x08U};
        put_bool32(tail, true);
        const std::vector<uint8_t> payload = build_payload(empty_tags, tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "StaticMesh", payload, script_end);
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_STATIC_MESH && info.has_strip_flags == 1U &&
              info.is_cooked == 1U && info.opaque_is_cooked_only == 1U);
    }
    {
        std::vector<uint8_t> tail;
        put32(tail, 0x1U);
        const std::vector<uint8_t> payload = build_payload(empty_tags, tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "SoundWave", payload, script_end);
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_SOUND_WAVE && info.has_sound_wave_flags == 1U &&
              info.sound_wave_flags == 0x1U && info.is_cooked == 1U);
    }
    {
        std::vector<uint8_t> tail;
        put_bool32(tail, true);
        const std::vector<uint8_t> payload = build_payload(empty_tags, tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "AnimSequence", payload, script_end);
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_ANIM_SEQUENCE &&
              info.has_anim_compressed_flag == 1U && info.anim_compressed == 1U &&
              info.has_opaque_native_block == 0U);
    }
    {
        const std::vector<uint8_t> payload = build_payload(empty_tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "DataAsset", payload, script_end);
        uasset_asset_export_inspection info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_inspect_asset_export(package.get(), 0U, &info, nullptr) == UASSET_OK);
        CHECK(info.family == UASSET_ASSET_FAMILY_DATA_ASSET && info.has_property_frame == 1U &&
              info.has_opaque_native_block == 0U);
    }
}

void test_level_fields() {
    std::vector<uint8_t> empty_tail;
    std::vector<uint8_t> tags;
    std::size_t script_end = 0U;
    // UDataLayerInstance
    {
        std::vector<std::string> extra = {"InitialRuntimeState", "NameProperty",
                                          "InitialRuntimeStateOverrideCVarName", "ELoaded",
                                          "MyCVar"};
        tag_name(tags, 5U, 6U, 8);
        tag_name(tags, 7U, 6U, 9);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "DataLayerInstance", payload, script_end, extra);
        uasset_data_layer_instance_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_string state = {nullptr, 0U}, cvar = {nullptr, 0U};
        CHECK(uasset_package_decode_data_layer_instance(package.get(), 0U, &info, &state, &cvar,
                                                        nullptr) == UASSET_OK);
        CHECK(info.has_initial_runtime_state == 1U && info.initial_runtime_state_name.index == 8 &&
              info.has_override_cvar_name == 1U && info.override_cvar_name.index == 9);
        CHECK(state.data != nullptr && std::string(state.data, state.length) == "ELoaded");
        CHECK(cvar.data != nullptr && std::string(cvar.data, cvar.length) == "MyCVar");
        uasset_string_release(&state);
        uasset_string_release(&cvar);
    }
    tags.clear();
    // AWorldDataLayers
    {
        std::vector<std::string> extra = {"bUseExternalPackageDataLayerInstances",
                                          "bAllowRuntimeDataLayerEditing",
                                          "DataLayerInstances",
                                          "RootExternalDataLayerInstance",
                                          "BoolProperty",
                                          "SetProperty",
                                          "ObjectProperty"};
        tag_bool(tags, 5U, 9U, true);
        tag_bool(tags, 6U, 9U, false);
        std::vector<uint8_t> set_value;
        put32(set_value, 1U); /* one removal entry */
        put32(set_value, 1U);
        put32(set_value, 2U); /* two retained set elements */
        put32(set_value, static_cast<uint32_t>(-1));
        put32(set_value, 0U);
        tag_array(tags, 7U, 10U, 11U, set_value);
        tag_object(tags, 8U, 11U, 0);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "WorldDataLayers", payload, script_end, extra);
        uasset_world_data_layers_fields* fields = nullptr;
        uasset_error err;
        std::memset(&err, 0, sizeof(err));
        const uasset_status layers_status =
            uasset_package_decode_world_data_layers(package.get(), 0U, &fields, &err);
        if (layers_status != UASSET_OK)
            std::fprintf(stderr, "layers err: %s\n", err.message);
        CHECK(layers_status == UASSET_OK);
        CHECK(fields != nullptr);
        if (fields != nullptr) {
            uasset_world_data_layers_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_world_data_layers_get_info(fields, &info, nullptr) == UASSET_OK);
            CHECK(info.has_use_external_package == 1U && info.use_external_package == 1U &&
                  info.has_allow_runtime_editing == 1U && info.allow_runtime_editing == 0U &&
                  info.has_data_layer_instances == 1U && info.data_layer_instance_count == 2U &&
                  info.has_root_external_data_layer == 1U &&
                  info.root_external_data_layer_ref == 0);
            int32_t ref = 0;
            CHECK(uasset_world_data_layers_get_data_layer_instance(fields, 0U, &ref, nullptr) ==
                      UASSET_OK &&
                  ref == -1);
            CHECK(uasset_world_data_layers_get_data_layer_instance(fields, 1U, &ref, nullptr) ==
                      UASSET_OK &&
                  ref == 0);
            uasset_world_data_layers_release(fields);
        }
    }
    tags.clear();
    // ULevelStreaming
    {
        std::vector<std::string> extra = {"PackageName_DEPRECATED",
                                          "PackageNameToLoad",
                                          "WorldAsset",
                                          "StreamingPriority",
                                          "LODPackageNames",
                                          "bClientOnlyVisible",
                                          "bShouldBeVisibleInEditor",
                                          "bShouldBeVisible",
                                          "bShouldBeLoaded",
                                          "NameProperty",
                                          "SoftObjectProperty",
                                          "IntProperty",
                                          "BoolProperty",
                                          "ArrayProperty",
                                          "LodA",
                                          "LodB",
                                          "/Game/Map",
                                          "Map"};
        tag_name(tags, 5U, 14U, 21);
        tag_name(tags, 6U, 14U, 22);
        std::vector<uint8_t> soft_value;
        put_name(soft_value, 21);
        put_name(soft_value, 22);
        put_utf8_string(soft_value, "sub");
        tag_leaf(tags, 7U, 15U, static_cast<uint32_t>(soft_value.size()), 0U);
        tags.insert(tags.end(), soft_value.begin(), soft_value.end());
        tag_int(tags, 8U, 16U, 7);
        std::vector<uint8_t> lods;
        put32(lods, 2U);
        put_name(lods, 19);
        put_name(lods, 20);
        tag_array(tags, 9U, 18U, 14U, lods);
        tag_bool(tags, 10U, 17U, true);
        tag_bool(tags, 11U, 17U, true);
        tag_bool(tags, 12U, 17U, false);
        tag_bool(tags, 13U, 17U, true);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package = make_class_package("/Script/Engine", "LevelStreaming", payload,
                                                  script_end, extra, true, 192U);
        uasset_level_streaming_fields* fields = nullptr;
        CHECK(uasset_package_decode_level_streaming(package.get(), 0U, &fields, nullptr) ==
              UASSET_OK);
        CHECK(fields != nullptr);
        if (fields != nullptr) {
            uasset_level_streaming_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_level_streaming_get_info(fields, &info, nullptr) == UASSET_OK);
            CHECK(info.has_package_name_deprecated == 1U &&
                  info.package_name_deprecated.index == 21 && info.has_package_name_to_load == 1U &&
                  info.package_name_to_load.index == 22);
            CHECK(info.has_world_asset == 1U && info.world_asset_package_name.index == 21 &&
                  info.world_asset_asset_name.index == 22);
            CHECK(info.has_streaming_priority == 1U && info.streaming_priority == 7 &&
                  info.has_lod_package_names == 1U && info.lod_package_count == 2U);
            CHECK(info.has_client_only_visible == 1U && info.client_only_visible == 1U &&
                  info.has_should_be_visible_in_editor == 1U &&
                  info.should_be_visible_in_editor == 1U && info.has_should_be_visible == 1U &&
                  info.should_be_visible == 0U && info.has_should_be_loaded == 1U &&
                  info.should_be_loaded == 1U && info.has_level_transform == 0U);
            uasset_name_ref lod;
            CHECK(uasset_level_streaming_get_lod_name(fields, 1U, &lod, nullptr) == UASSET_OK &&
                  lod.index == 20);
            uasset_string sub = {nullptr, 0U};
            CHECK(uasset_level_streaming_get_world_asset_subpath(fields, &sub, nullptr) ==
                      UASSET_OK &&
                  sub.data != nullptr && std::string(sub.data, sub.length) == "sub");
            uasset_string_release(&sub);
            uasset_level_streaming_release(fields);
        }
    }
    tags.clear();
    // AWorldSettings
    {
        std::vector<std::string> extra = {"WorldPartition",
                                          "NavigationSystemConfig",
                                          "KillZDamageType",
                                          "AISystemClass",
                                          "WorldToMeters",
                                          "KillZ",
                                          "bEnableWorldComposition",
                                          "ObjectProperty",
                                          "ClassProperty",
                                          "FloatProperty",
                                          "BoolProperty"};
        tag_object(tags, 5U, 12U, -1);
        tag_object(tags, 6U, 12U, 0);
        tag_object(tags, 7U, 12U, -1);
        tag_object(tags, 8U, 12U, -1);
        tag_float(tags, 9U, 14U, 100.0F);
        tag_float(tags, 10U, 14U, -500.0F);
        tag_bool(tags, 11U, 15U, true);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "WorldSettings", payload, script_end, extra);
        uasset_world_settings_info info;
        std::memset(&info, 0, sizeof(info));
        uint8_t found = 1U;
        int32_t version = 99;
        uasset_error err;
        std::memset(&err, 0, sizeof(err));
        const uasset_status settings_status =
            uasset_package_decode_world_settings(package.get(), 0U, &info, &found, &version, &err);
        if (settings_status != UASSET_OK)
            std::fprintf(stderr, "settings err: %s\n", err.message);
        CHECK(settings_status == UASSET_OK);
        CHECK(info.has_world_partition == 1U && info.world_partition_ref == -1);
        CHECK(info.has_navigation_system_config == 1U && info.navigation_system_config_ref == 0 &&
              info.has_kill_z_damage_type == 1U && info.kill_z_damage_type_ref == -1 &&
              info.has_ai_system_class == 1U && info.ai_system_class_ref == -1);
        CHECK(info.has_world_to_meters == 1U && info.world_to_meters == 100.0 &&
              info.has_kill_z == 1U && info.kill_z == -500.0);
        CHECK(info.has_enable_world_composition == 1U && info.enable_world_composition == 1U);
        CHECK(found == 0U && version == 0);
    }
}

void tag_struct_value(std::vector<uint8_t>& tags, uint32_t name, uint32_t type,
                      uint32_t struct_type, uint32_t outer_name,
                      const std::vector<uint8_t>& value) {
    put_name(tags, name);
    put_name(tags, type);
    put32(tags, 1U); // One type child.
    put_name(tags, struct_type);
    put32(tags, 1U); // One outer child.
    put_name(tags, outer_name);
    put32(tags, 0U);
    put32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

void put_guid_bytes(std::vector<uint8_t>& out, uint32_t base) {
    put32(out, base + 1U);
    put32(out, base + 2U);
    put32(out, base + 3U);
    put32(out, base + 4U);
}

void test_world_members_and_level_reflected() {
    std::vector<uint8_t> empty_tail;
    std::vector<uint8_t> tags;
    std::size_t script_end = 0U;
    // UWorld StreamingLevels and ExtraReferencedObjects.
    {
        std::vector<std::string> extra = {"StreamingLevels", "ExtraReferencedObjects",
                                          "ArrayProperty", "ObjectProperty"};
        std::vector<uint8_t> streaming;
        put32(streaming, 2U);
        put32(streaming, static_cast<uint32_t>(-1));
        put32(streaming, 0U);
        tag_array(tags, 5U, 7U, 8U, streaming);
        std::vector<uint8_t> extra_refs;
        put32(extra_refs, 1U);
        put32(extra_refs, static_cast<uint32_t>(-1));
        tag_array(tags, 6U, 7U, 8U, extra_refs);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "World", payload, script_end, extra);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_world_members* members = nullptr;
            CHECK(uasset_package_decode_world_members(package.get(), 0U, &members, nullptr) ==
                  UASSET_OK);
            CHECK(members != nullptr);
            if (members != nullptr) {
                uasset_world_members_info info;
                std::memset(&info, 0, sizeof(info));
                CHECK(uasset_world_members_get_info(members, &info, nullptr) == UASSET_OK);
                CHECK(info.struct_size == sizeof(info) && info.has_streaming_levels == 1U &&
                      info.streaming_level_count == 2U && info.has_extra_referenced_objects == 1U &&
                      info.extra_referenced_object_count == 1U);
                int32_t ref = 0;
                CHECK(uasset_world_members_get_streaming_level(members, 1U, &ref, nullptr) ==
                          UASSET_OK &&
                      ref == 0);
                CHECK(uasset_world_members_get_extra_referenced_object(members, 0U, &ref,
                                                                       nullptr) == UASSET_OK &&
                      ref == -1);
                CHECK(uasset_world_members_get_streaming_level(members, 2U, &ref, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT);
                uasset_world_members_release(members);
            }
        }
    }
    tags.clear();
    // ULevel reflected fields.
    {
        std::vector<std::string> extra = {"LevelScriptActor",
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
                                          "FloatProperty"};
        tag_object(tags, 5U, 12U, -1);
        tag_object(tags, 6U, 12U, 0);
        tag_object(tags, 7U, 12U, -1);
        std::vector<uint8_t> guid_value;
        put_guid_bytes(guid_value, 0x10U);
        tag_struct_value(tags, 8U, 13U, 14U, 15U, guid_value);
        std::vector<uint8_t> int_vector;
        put32(int_vector, 7U);
        put32(int_vector, 8U);
        put32(int_vector, 9U);
        tag_struct_value(tags, 9U, 13U, 16U, 15U, int_vector);
        tag_float(tags, 10U, 17U, 12.5F);
        tag_float(tags, 11U, 17U, 34.0F);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "Level", payload, script_end, extra);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_level_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_level_reflected(package.get(), 0U, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_level_script_actor == 1U &&
                  info.level_script_actor_ref == -1 && info.has_world_settings == 1U &&
                  info.world_settings_ref == 0 && info.has_world_data_layers == 1U &&
                  info.world_data_layers_ref == -1 && info.has_level_build_data_id == 1U &&
                  info.level_build_data_id_words[0] == 0x11U &&
                  info.level_build_data_id_words[3] == 0x14U &&
                  info.has_light_build_level_offset == 1U &&
                  info.light_build_level_offset[0] == 7 && info.light_build_level_offset[2] == 9 &&
                  info.has_lightmap_total_size == 1U && info.lightmap_total_size == 12.5 &&
                  info.has_shadowmap_total_size == 1U && info.shadowmap_total_size == 34.0);
        }
    }
    tags.clear();
    // Partition discovery across local Level -> WorldSettings exports.
    {
        PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
        CHECK(package != nullptr);
        if (package != nullptr) {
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
            tag_object(level_tags, 5U, 7U, 2);
            std::size_t level_end = 0U;
            const std::vector<uint8_t> level_payload =
                build_payload(level_tags, empty_tail, &level_end);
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
            tag_object(settings_tags, 6U, 7U, -1);
            std::size_t settings_end = 0U;
            const std::vector<uint8_t> settings_payload =
                build_payload(settings_tags, empty_tail, &settings_end);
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

void test_actor_and_component_fields() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    {
        std::vector<std::string> extra = {"RootComponent",  "ParentComponent",   "FolderPath",
                                          "ActorGuid",      "ContentBundleGuid", "Tags",
                                          "ObjectProperty", "NameProperty",      "StructProperty",
                                          "Guid",           "CoreUObject",       "ArrayProperty"};
        tag_object(tags, 5U, 11U, -1);
        tag_object(tags, 6U, 11U, 0);
        tag_name(tags, 7U, 12U, 3);
        std::vector<uint8_t> actor_guid;
        put_guid_bytes(actor_guid, 0x20U);
        tag_struct_value(tags, 8U, 13U, 14U, 15U, actor_guid);
        std::vector<uint8_t> content_guid;
        put_guid_bytes(content_guid, 0x30U);
        tag_struct_value(tags, 9U, 13U, 14U, 15U, content_guid);
        std::vector<uint8_t> names;
        put32(names, 2U);
        put_name(names, 3, 0);
        put_name(names, 4, 1);
        tag_array(tags, 10U, 16U, 12U, names);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "Actor", payload, script_end, extra);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_actor_fields* actor = nullptr;
            CHECK(uasset_package_decode_actor_fields(package.get(), 0U, &actor, nullptr) ==
                  UASSET_OK);
            CHECK(actor != nullptr);
            if (actor != nullptr) {
                uasset_actor_fields_info info;
                std::memset(&info, 0, sizeof(info));
                CHECK(uasset_actor_fields_get_info(actor, &info, nullptr) == UASSET_OK);
                CHECK(info.has_root_component == 1U && info.root_component_ref == -1 &&
                      info.has_parent_component == 1U && info.parent_component_ref == 0 &&
                      info.has_folder_path == 1U && info.folder_path.index == 3 &&
                      info.has_actor_guid == 1U && info.actor_guid_words[0] == 0x21U &&
                      info.has_content_bundle_guid == 1U &&
                      info.content_bundle_guid_words[3] == 0x34U && info.has_tags == 1U &&
                      info.tag_count == 2U);
                uasset_name_ref tag;
                CHECK(uasset_actor_fields_get_tag(actor, 1U, &tag, nullptr) == UASSET_OK &&
                      tag.index == 4 && tag.number == 1);
                CHECK(uasset_actor_fields_get_tag(actor, 2U, &tag, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT);
                uasset_actor_fields_release(actor);
            }
        }
    }
    tags.clear();
    {
        std::vector<std::string> extra = {"CreationMethod", "bIsEditorOnly", "NameProperty",
                                          "BoolProperty"};
        tag_name(tags, 5U, 7U, 3);
        tag_bool(tags, 6U, 8U, true);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "ActorComponent", payload, script_end, extra);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_actor_component_fields_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_actor_component_fields(package.get(), 0U, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_creation_method == 1U &&
                  info.has_creation_method_name == 1U && info.creation_method_name.index == 3 &&
                  info.has_creation_method_numeric == 0U && info.has_is_editor_only == 1U &&
                  info.is_editor_only == 1U);
        }
    }
    tags.clear();
    {
        std::vector<std::string> extra = {"CreationMethod", "IntProperty"};
        tag_int(tags, 5U, 6U, 2);
        const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
        PackageOwner package =
            make_class_package("/Script/Engine", "ActorComponent", payload, script_end, extra);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_actor_component_fields_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_actor_component_fields(package.get(), 0U, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.has_creation_method == 1U && info.has_creation_method_numeric == 1U &&
                  info.creation_method_numeric == 2 && info.has_is_editor_only == 0U);
        }
    }
}

} // namespace

int main() {
    test_runtime_decoders();
    test_data_table_rows_and_inspection();
    test_asset_inspections();
    test_level_fields();
    test_world_members_and_level_reflected();
    test_actor_and_component_fields();
    return GFailures == 0 ? 0 : 1;
}
