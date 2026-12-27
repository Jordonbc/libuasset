// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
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

void tag_struct_value(std::vector<uint8_t>& tags, uint32_t name, uint32_t type,
                      uint32_t struct_type, uint32_t outer_name,
                      const std::vector<uint8_t>& value) {
    put_name(tags, name);
    put_name(tags, type);
    put32(tags, 1U);
    put_name(tags, struct_type);
    put32(tags, 1U);
    put_name(tags, outer_name);
    put32(tags, 0U);
    put32(tags, static_cast<uint32_t>(value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), value.begin(), value.end());
}

void be32(std::vector<uint8_t>& out, uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<uint8_t>((value >> (24U - shift)) & 0xFFU));
    }
}

void be_name(std::vector<uint8_t>& out, uint32_t index, uint32_t number = 0U) {
    be32(out, index);
    be32(out, number);
}

void be_leaf(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, uint32_t size,
             uint8_t flags) {
    be_name(tags, name);
    be_name(tags, type);
    be32(tags, 0U);
    be32(tags, size);
    tags.push_back(flags);
}

void be_bool(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, bool value) {
    be_leaf(tags, name, type, 0U, value ? 0x10U : 0U);
}

void be_int(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t value) {
    be_leaf(tags, name, type, 4U, 0U);
    be32(tags, static_cast<uint32_t>(value));
}

void be_float(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, float value) {
    uint32_t bits = 0U;
    std::memcpy(&bits, &value, 4U);
    be_leaf(tags, name, type, 4U, 0U);
    be32(tags, bits);
}

void be_name_value(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t value,
                   int32_t number = 0) {
    be_leaf(tags, name, type, 8U, 0U);
    be_name(tags, static_cast<uint32_t>(value), static_cast<uint32_t>(number));
}

void be_object(std::vector<uint8_t>& tags, uint32_t name, uint32_t type, int32_t ref) {
    be_leaf(tags, name, type, 4U, 0U);
    be32(tags, static_cast<uint32_t>(ref));
}

void test_world_partition_reflected_properties() {
    const std::vector<std::string> extra = {"RuntimeHash",
                                            "bEnableStreaming",
                                            "DataLayersLogicOperator",
                                            "bHasStandaloneHLOD",
                                            "bExternalizeHLODAssets",
                                            "bIsStandaloneHLODWorld",
                                            "bDisableContentBundles",
                                            "RuntimeCellsTransformerStack",
                                            "DefaultHLODLayer",
                                            "EditorHash",
                                            "UnknownOption",
                                            "ObjectProperty",
                                            "BoolProperty",
                                            "NameProperty",
                                            "IntProperty",
                                            "OperatorValue"};
    std::vector<uint8_t> tags;
    tag_object(tags, 5U, 16U, -1);
    tag_bool(tags, 6U, 17U, true);
    tag_name(tags, 7U, 18U, 20);
    tag_bool(tags, 8U, 17U, true);
    tag_bool(tags, 9U, 17U, false);
    tag_bool(tags, 10U, 17U, true);
    tag_bool(tags, 11U, 17U, false);
    tag_int(tags, 12U, 19U, 123);
    tag_bool(tags, 13U, 17U, true);
    tag_bool(tags, 14U, 17U, false);
    tag_int(tags, 15U, 19U, 7);
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
    PackageOwner package =
        make_class_package("/Script/Engine", "WorldPartition", payload, script_end, extra);
    CHECK(package != nullptr);
    if (package != nullptr) {
        uasset_world_partition_reflected_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_package_decode_world_partition_reflected(package.get(), 0U, &info, nullptr) ==
              UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_runtime_hash == 1U &&
              info.runtime_hash_ref == -1 && info.has_enable_streaming == 1U &&
              info.enable_streaming == 1U && info.has_data_layers_logic_operator == 1U &&
              info.has_data_layers_logic_operator_name == 1U &&
              info.data_layers_logic_operator_name.index == 20 &&
              info.has_data_layers_logic_operator_numeric == 0U &&
              info.has_has_standalone_hlod == 1U && info.has_standalone_hlod == 1U &&
              info.has_externalize_hlod_assets == 1U && info.externalize_hlod_assets == 0U &&
              info.has_is_standalone_hlod_world == 1U && info.is_standalone_hlod_world == 1U &&
              info.has_disable_content_bundles == 1U && info.disable_content_bundles == 0U &&
              info.has_runtime_cells_transformer_stack == 1U && info.has_default_hlod_layer == 1U &&
              info.has_editor_hash == 1U && info.opaque_property_count == 3U &&
              info.unknown_property_count == 1U && info.unknown_value_size == 4U);
    }
    {
        std::vector<uint8_t> be_tags;
        be_object(be_tags, 5U, 16U, -1);
        be_bool(be_tags, 6U, 17U, true);
        be_int(be_tags, 7U, 19U, 2);
        be_bool(be_tags, 8U, 17U, true);
        be_bool(be_tags, 9U, 17U, true);
        be_bool(be_tags, 10U, 17U, false);
        be_bool(be_tags, 11U, 17U, true);
        be_int(be_tags, 12U, 19U, 5);
        be_bool(be_tags, 13U, 17U, false);
        be_bool(be_tags, 14U, 17U, true);
        be_int(be_tags, 15U, 19U, 9);
        std::vector<uint8_t> be_payload = build_payload(be_tags, empty_tail, &script_end);
        PackageOwner be_package =
            make_class_package("/Script/Engine", "WorldPartition", be_payload, script_end, extra);
        CHECK(be_package != nullptr);
        if (be_package != nullptr) {
            be_package->package.byte_swapped = true;
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(be_package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_runtime_hash == 1U && info.runtime_hash_ref == -1 &&
                  info.has_enable_streaming == 1U && info.enable_streaming == 1U &&
                  info.has_data_layers_logic_operator == 1U &&
                  info.has_data_layers_logic_operator_name == 0U &&
                  info.has_data_layers_logic_operator_numeric == 1U &&
                  info.data_layers_logic_operator_numeric == 2 && info.has_standalone_hlod == 1U &&
                  info.externalize_hlod_assets == 1U && info.is_standalone_hlod_world == 0U &&
                  info.disable_content_bundles == 1U && info.opaque_property_count == 3U &&
                  info.unknown_property_count == 1U && info.unknown_value_size == 4U);
        }
    }
    {
        std::vector<uint8_t> duplicate_tags;
        tag_bool(duplicate_tags, 6U, 17U, true);
        tag_bool(duplicate_tags, 6U, 17U, false);
        std::vector<uint8_t> duplicate_payload =
            build_payload(duplicate_tags, empty_tail, &script_end);
        PackageOwner duplicate_package = make_class_package("/Script/Engine", "WorldPartition",
                                                            duplicate_payload, script_end, extra);
        CHECK(duplicate_package != nullptr);
        if (duplicate_package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0x5A, sizeof(info));
            const uasset_world_partition_reflected_info sentinel = info;
            CHECK(uasset_package_decode_world_partition_reflected(duplicate_package.get(), 0U,
                                                                  &info, nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
        }
    }
    {
        std::vector<uint8_t> bad_ref_tags;
        tag_object(bad_ref_tags, 5U, 16U, 99);
        std::vector<uint8_t> bad_ref_payload = build_payload(bad_ref_tags, empty_tail, &script_end);
        PackageOwner bad_ref_package = make_class_package("/Script/Engine", "WorldPartition",
                                                          bad_ref_payload, script_end, extra);
        CHECK(bad_ref_package != nullptr);
        if (bad_ref_package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0x5A, sizeof(info));
            const uasset_world_partition_reflected_info sentinel = info;
            CHECK(uasset_package_decode_world_partition_reflected(bad_ref_package.get(), 0U, &info,
                                                                  nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(std::memcmp(&info, &sentinel, sizeof(info)) == 0);
        }
    }
    {
        std::vector<uint8_t> empty_tags;
        std::vector<uint8_t> empty_payload = build_payload(empty_tags, empty_tail, &script_end);
        PackageOwner other_package =
            make_class_package("/Script/Engine", "Actor", empty_payload, script_end, extra);
        CHECK(other_package != nullptr);
        if (other_package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(other_package.get(), 0U, &info,
                                                                  nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
        }
    }
    {
        std::vector<uint8_t> empty_tags;
        std::vector<uint8_t> empty_payload = build_payload(empty_tags, empty_tail, &script_end);
        PackageOwner empty_package = make_class_package("/Script/Engine", "WorldPartition",
                                                        empty_payload, script_end, extra);
        CHECK(empty_package != nullptr);
        if (empty_package != nullptr) {
            uasset_world_partition_reflected_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_reflected(empty_package.get(), 0U, &info,
                                                                  nullptr) == UASSET_OK);
            CHECK(info.has_runtime_hash == 0U && info.has_enable_streaming == 0U &&
                  info.has_data_layers_logic_operator == 0U && info.has_has_standalone_hlod == 0U &&
                  info.has_externalize_hlod_assets == 0U &&
                  info.has_is_standalone_hlod_world == 0U &&
                  info.has_disable_content_bundles == 0U &&
                  info.has_runtime_cells_transformer_stack == 0U &&
                  info.has_default_hlod_layer == 0U && info.has_editor_hash == 0U &&
                  info.opaque_property_count == 0U && info.unknown_property_count == 0U &&
                  info.opaque_value_size == 0U && info.unknown_value_size == 0U);
        }
    }
}

void test_runtime_cell_properties() {
    std::vector<uint8_t> tags;
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    std::vector<std::string> extra = {"bIsAlwaysLoaded",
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
                                      "GridName",
                                      "CellSize",
                                      "LoadingRange",
                                      "bBlockOnSlowStreaming",
                                      "IntProperty",
                                      "FloatProperty",
                                      "UnknownOption",
                                      "ByteProperty",
                                      "GridNameValue",
                                      "LayerA",
                                      "LayerB",
                                      "Color"};
    tag_bool(tags, 5U, 16U, true);
    tag_bool(tags, 6U, 16U, false);
    std::vector<uint8_t> layers;
    put_bool32(layers, true);
    put32(layers, 2U);
    put_name(layers, 31);
    put_name(layers, 32);
    put_name(tags, 7U);
    put_name(tags, 17U);
    put32(tags, 1U);
    put_name(tags, 18U);
    put32(tags, 1U);
    put_name(tags, 19U);
    put32(tags, 0U);
    put32(tags, static_cast<uint32_t>(layers.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), layers.begin(), layers.end());
    tag_bool(tags, 8U, 16U, true);
    tag_bool(tags, 9U, 16U, true);
    tag_bool(tags, 10U, 16U, false);
    tag_bool(tags, 11U, 16U, true);
    std::vector<uint8_t> content_guid;
    put_guid(content_guid, 0x11U, 0x22U, 0x33U, 0x44U);
    tag_struct_value(tags, 12U, 17U, 20U, 19U, content_guid);
    std::vector<uint8_t> color = {0x10U, 0x20U, 0x30U, 0x40U};
    tag_struct_value(tags, 13U, 17U, 29U, 19U, color);
    std::vector<uint8_t> cell_guid;
    put_guid(cell_guid, 0x51U, 0x52U, 0x53U, 0x54U);
    tag_struct_value(tags, 14U, 17U, 20U, 19U, cell_guid);
    std::vector<uint8_t> source_guid;
    put_guid(source_guid, 0x61U, 0x62U, 0x63U, 0x64U);
    tag_struct_value(tags, 15U, 17U, 20U, 19U, source_guid);
    const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
    PackageOwner package = make_class_package("/Script/Engine", "WorldPartitionRuntimeCell",
                                              payload, script_end, extra);
    CHECK(package != nullptr);
    if (package != nullptr) {
        uasset_wp_runtime_cell* cell = nullptr;
        CHECK(uasset_package_decode_world_partition_runtime_cell(package.get(), 0U, 1U, 83, &cell,
                                                                 nullptr) == UASSET_OK);
        CHECK(cell != nullptr);
        if (cell != nullptr) {
            uasset_wp_runtime_cell_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_wp_runtime_cell_get_info(cell, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_is_always_loaded == 1U &&
                  info.is_always_loaded == 1U && info.has_is_spatially_loaded == 1U &&
                  info.is_spatially_loaded == 0U && info.has_data_layers == 1U &&
                  info.data_layers_flag == 1 && info.data_layers_name_count == 2U &&
                  info.has_client_only_visible == 1U && info.client_only_visible == 1U &&
                  info.has_is_hlod == 1U && info.is_hlod == 1U &&
                  info.has_is_custom_hlod_placeholder_cell == 1U &&
                  info.is_custom_hlod_placeholder_cell == 0U &&
                  info.has_block_on_slow_loading == 1U && info.block_on_slow_loading == 1U &&
                  info.has_content_bundle_id == 1U && info.content_bundle_id_words[0] == 0x11U &&
                  info.has_cell_debug_color == 1U && info.cell_debug_color_size == 4U &&
                  info.has_cell_guid == 1U && info.cell_guid_words[3] == 0x54U &&
                  info.has_source_cell_guid_property == 1U &&
                  info.source_cell_guid_gate_active == 1U && info.has_source_cell_guid == 1U &&
                  info.source_cell_guid_words[3] == 0x64U);
            uint8_t flag = 0U;
            CHECK(uasset_wp_runtime_cell_get_data_layers_flag(cell, &flag, nullptr) == UASSET_OK &&
                  flag == 1U);
            CHECK(uasset_wp_runtime_cell_data_layer_count(cell) == 2U);
            uasset_name_ref name{};
            CHECK(uasset_wp_runtime_cell_get_data_layer(cell, 1U, &name, nullptr) == UASSET_OK &&
                  name.index == 32);
            const uint8_t* raw = nullptr;
            size_t raw_size = 0U;
            CHECK(uasset_wp_runtime_cell_get_debug_color_raw(cell, &raw, &raw_size, nullptr) ==
                      UASSET_OK &&
                  raw_size == 4U && raw[0] == 0x10U && raw[3] == 0x40U);
            uasset_wp_runtime_cell_release(cell);
        }
        cell = nullptr;
        CHECK(uasset_package_decode_world_partition_runtime_cell(package.get(), 0U, 1U, 82, &cell,
                                                                 nullptr) == UASSET_OK);
        CHECK(cell != nullptr);
        if (cell != nullptr) {
            uasset_wp_runtime_cell_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_wp_runtime_cell_get_info(cell, &info, nullptr) == UASSET_OK);
            CHECK(info.source_cell_guid_gate_active == 0U &&
                  info.has_source_cell_guid_property == 1U && info.has_source_cell_guid == 0U);
            uasset_wp_runtime_cell_release(cell);
        }
    }
    {
        std::vector<uint8_t> grid_tags;
        std::size_t grid_end = 0U;
        std::vector<std::string> grid_extra = {
            "GridName",      "CellSize",     "LoadingRange", "bBlockOnSlowStreaming",
            "UnknownOption", "NameProperty", "IntProperty",  "FloatProperty",
            "BoolProperty",  "GridValue"};
        tag_name(grid_tags, 5U, 10U, 9);
        tag_int(grid_tags, 6U, 11U, 25600);
        tag_float(grid_tags, 7U, 12U, 12800.5F);
        tag_bool(grid_tags, 8U, 13U, true);
        tag_int(grid_tags, 9U, 11U, 7);
        const std::vector<uint8_t> grid_payload = build_payload(grid_tags, empty_tail, &grid_end);
        PackageOwner grid_package =
            make_class_package("/Script/Engine", "WorldPartitionRuntimeSpatialHash", grid_payload,
                               grid_end, grid_extra);
        CHECK(grid_package != nullptr);
        if (grid_package != nullptr) {
            uasset_wp_spatial_hash_grid_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_spatial_hash_grid(
                      grid_package.get(), 0U, 1U, 103, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_grid_name == 1U &&
                  info.grid_name.index == 9 && info.has_cell_size == 1U &&
                  info.cell_size == 25600 && info.has_loading_range == 1U &&
                  info.loading_range == 12800.5 && info.has_block_on_slow_streaming == 1U &&
                  info.block_on_slow_streaming == 1U && info.cvar_overrides_gate_active == 0U &&
                  info.unknown_property_count == 1U && info.unknown_value_size == 4U);
            CHECK(uasset_package_decode_world_partition_spatial_hash_grid(
                      grid_package.get(), 0U, 1U, 104, &info, nullptr) == UASSET_OK &&
                  info.cvar_overrides_gate_active == 1U);
        }
    }
    {
        std::vector<uint8_t> be_tags;
        be_name_value(be_tags, 5U, 9U, 13);
        be_int(be_tags, 6U, 10U, 6400);
        be_float(be_tags, 7U, 11U, 3200.25F);
        be_bool(be_tags, 8U, 12U, true);
        std::vector<uint8_t> payload = build_payload(be_tags, empty_tail, &script_end);
        PackageOwner package = make_class_package(
            "/Script/Engine", "WorldPartitionRuntimeSpatialHash", payload, script_end,
            {"GridName", "CellSize", "LoadingRange", "bBlockOnSlowStreaming", "NameProperty",
             "IntProperty", "FloatProperty", "BoolProperty", "GridValue"});
        CHECK(package != nullptr);
        if (package != nullptr) {
            package->package.byte_swapped = true;
            uasset_wp_spatial_hash_grid_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_package_decode_world_partition_spatial_hash_grid(
                      package.get(), 0U, 1U, 104, &info, nullptr) == UASSET_OK);
            CHECK(info.has_grid_name == 1U && info.grid_name.index == 13 &&
                  info.cell_size == 6400 && info.loading_range == 3200.25 &&
                  info.block_on_slow_streaming == 1U && info.cvar_overrides_gate_active == 1U);
        }
    }
}

PackageOwner make_grid_cell_package(uint32_t type_index, const std::vector<uint8_t>& value,
                                    bool swapped) {
    std::vector<std::string> extra = {"GridName",      "CellSize",       "NameProperty",
                                      "IntProperty",   "DoubleProperty", "UInt32Property",
                                      "Int64Property", "Int16Property"};
    std::vector<uint8_t> tags;
    if (swapped) {
        be_leaf(tags, 6U, type_index, static_cast<uint32_t>(value.size()), 0U);
    } else {
        tag_leaf(tags, 6U, type_index, static_cast<uint32_t>(value.size()), 0U);
    }
    tags.insert(tags.end(), value.begin(), value.end());
    std::vector<uint8_t> empty_tail;
    std::size_t script_end = 0U;
    const std::vector<uint8_t> payload = build_payload(tags, empty_tail, &script_end);
    PackageOwner package =
        make_class_package("/Script/Engine", "WorldPartitionGrid", payload, script_end, extra);
    if (package && swapped) {
        package->package.byte_swapped = true;
    }
    return package;
}

void check_grid_cell_valid(int32_t value, bool swapped) {
    std::vector<uint8_t> bytes;
    if (swapped) {
        be32(bytes, static_cast<uint32_t>(value));
    } else {
        put32(bytes, static_cast<uint32_t>(value));
    }
    PackageOwner package = make_grid_cell_package(8U, bytes, swapped);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_wp_spatial_hash_grid_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_world_partition_spatial_hash_grid(package.get(), 0U, 1U, 104, &info,
                                                                  nullptr) == UASSET_OK);
    CHECK(info.has_cell_size == 1U && info.cell_size == value);
}

void check_grid_cell_rejected(uint32_t type_index, const std::vector<uint8_t>& bytes) {
    PackageOwner package = make_grid_cell_package(type_index, bytes, false);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_wp_spatial_hash_grid_info info;
    std::memset(&info, 0x5A, sizeof(info));
    const uasset_wp_spatial_hash_grid_info before = info;
    CHECK(uasset_package_decode_world_partition_spatial_hash_grid(
              package.get(), 0U, 1U, 104, &info, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::memcmp(&info, &before, sizeof(info)) == 0);
}

void test_grid_cell_size_validation() {
    check_grid_cell_valid(std::numeric_limits<std::int32_t>::min(), false);
    check_grid_cell_valid(std::numeric_limits<std::int32_t>::max(), false);
    check_grid_cell_valid(std::numeric_limits<std::int32_t>::min(), true);
    check_grid_cell_valid(std::numeric_limits<std::int32_t>::max(), true);
    {
        const std::vector<uint8_t> int16_bytes = {0x00U, 0x01U};
        check_grid_cell_rejected(12U, int16_bytes);
    }
    {
        std::vector<uint8_t> uint32_small;
        put32(uint32_small, 25600U);
        check_grid_cell_rejected(10U, uint32_small);
    }
    {
        std::vector<uint8_t> int64_small;
        put64(int64_small, 25600U);
        check_grid_cell_rejected(11U, int64_small);
    }
    {
        std::vector<uint8_t> nan_bytes;
        putf64(nan_bytes, std::numeric_limits<double>::quiet_NaN());
        check_grid_cell_rejected(9U, nan_bytes);
    }
    {
        std::vector<uint8_t> range_bytes;
        putf64(range_bytes, 1.0e300);
        check_grid_cell_rejected(9U, range_bytes);
    }
    {
        std::vector<uint8_t> double_integral;
        putf64(double_integral, 25600.0);
        check_grid_cell_rejected(9U, double_integral);
    }
    {
        std::vector<uint8_t> double_out_of_int32;
        putf64(double_out_of_int32, 2147483648.0);
        check_grid_cell_rejected(9U, double_out_of_int32);
    }
    {
        std::vector<uint8_t> uint32_bytes;
        put32(uint32_bytes, 0x80000000U);
        check_grid_cell_rejected(10U, uint32_bytes);
    }
    {
        std::vector<uint8_t> int64_bytes;
        put64(int64_bytes, static_cast<uint64_t>(std::numeric_limits<std::int64_t>::max()));
        check_grid_cell_rejected(11U, int64_bytes);
    }
}

} // namespace

int main() {
    test_world_partition_reflected_properties();
    test_runtime_cell_properties();
    test_grid_cell_size_validation();
    return GFailures == 0 ? 0 : 1;
}
