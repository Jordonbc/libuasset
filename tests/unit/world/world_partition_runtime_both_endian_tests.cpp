// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_runtime.h>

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

void put32_order(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    if (!swapped) {
        put32(out, value);
        return;
    }
    for (unsigned shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

void put_name_order(std::vector<uint8_t>& out, int32_t index, int32_t number, bool swapped) {
    put32_order(out, static_cast<uint32_t>(index), swapped);
    put32_order(out, static_cast<uint32_t>(number), swapped);
}

void put_bool32_order(std::vector<uint8_t>& out, bool value, bool swapped) {
    put32_order(out, value ? 1U : 0U, swapped);
}

void put_fstring_order(std::vector<uint8_t>& out, const std::string& text, bool swapped) {
    put32_order(out, static_cast<uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

void put_utf8_string_order(std::vector<uint8_t>& out, const std::string& text, bool swapped) {
    put32_order(out, static_cast<uint32_t>(text.size()), swapped);
    out.insert(out.end(), text.begin(), text.end());
}

void putf64_order(std::vector<uint8_t>& out, double value, bool swapped) {
    uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    if (!swapped) {
        put64(out, bits);
        return;
    }
    for (unsigned shift = 64U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<uint8_t>((bits >> (shift - 8U)) & 0xFFU));
    }
}

void put_guid_order(std::vector<uint8_t>& out, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                    bool swapped) {
    put32_order(out, a, swapped);
    put32_order(out, b, swapped);
    put32_order(out, c, swapped);
    put32_order(out, d, swapped);
}

void test_runtime_decoders_both_endian() {
    for (int endian = 0; endian < 2; ++endian) {
        const bool swapped = endian != 0;
        std::vector<uint8_t> cell;
        put_fstring_order(cell, "CellB", swapped);
        uasset_wp_cell_data_info cell_info;
        std::memset(&cell_info, 0, sizeof(cell_info));
        uasset_string debug_name = {nullptr, 0U};
        size_t consumed = 0U;
        CHECK(uasset_wp_runtime_cell_data_decode(swapped ? 1U : 0U, cell.data(), cell.size(),
                                                 &cell_info, &debug_name, &consumed,
                                                 nullptr) == UASSET_OK);
        CHECK(consumed == cell.size() && cell_info.debug_name_length == 5U &&
              debug_name.data != nullptr &&
              std::string(debug_name.data, debug_name.length) == "CellB");
        uasset_string_release(&debug_name);

        std::vector<uint8_t> layers;
        put_bool32_order(layers, true, swapped);
        put32_order(layers, 2U, swapped);
        put_name_order(layers, 3, 0, swapped);
        put_name_order(layers, 4, 0, swapped);
        uasset_wp_data_layer_names* names = nullptr;
        CHECK(uasset_wp_data_layer_names_decode(swapped ? 1U : 0U, layers.data(), layers.size(),
                                                &names, &consumed, nullptr) == UASSET_OK);
        CHECK(names != nullptr && consumed == layers.size() &&
              uasset_wp_data_layer_names_count(names) == 2U);
        if (names != nullptr) {
            uint8_t flag = 0U;
            uasset_name_ref name;
            CHECK(uasset_wp_data_layer_names_flag(names, &flag, nullptr) == UASSET_OK &&
                  flag == 1U);
            CHECK(uasset_wp_data_layer_names_get(names, 0U, &name, nullptr) == UASSET_OK &&
                  name.index == 3 && name.number == 0);
            CHECK(uasset_wp_data_layer_names_get(names, 1U, &name, nullptr) == UASSET_OK &&
                  name.index == 4 && name.number == 0);
            uasset_wp_data_layer_names_release(names);
        }

        std::vector<std::string> extra = {"CellPkg", "CellAsset"};
        std::vector<uint8_t> empty_payload;
        PackageOwner package = make_class_package("/Script/Engine", "WorldPartition", empty_payload,
                                                  0, extra, true, 193);
        CHECK(package != nullptr);
        if (!package)
            return;
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        std::vector<uint8_t> stream;
        put_fstring_order(stream, "CellPkg", swapped);
        put_name_order(stream, 5, 0, swapped);
        put_name_order(stream, 6, 0, swapped);
        put_utf8_string_order(stream, "Sub", swapped);
        uasset_string package_name = {nullptr, 0U};
        uasset_string world_asset = {nullptr, 0U};
        size_t stream_consumed = 0U;
        CHECK(uasset_package_decode_world_partition_cell_streaming_data(
                  package.get(), stream.data(), stream.size(), &package_name, &world_asset,
                  &stream_consumed, nullptr) == UASSET_OK);
        CHECK(stream_consumed == stream.size() && package_name.data != nullptr &&
              std::string(package_name.data, package_name.length) == "CellPkg" &&
              world_asset.data != nullptr &&
              std::string(world_asset.data, world_asset.length).find("CellAsset") !=
                  std::string::npos);
        uasset_string_release(&package_name);
        uasset_string_release(&world_asset);

        std::vector<std::string> mapping_extra = {"PkgName",      "PathName",  "BasePkg",
                                                  "BaseAsset",    "NativePkg", "NativeAsset",
                                                  "ContainerPkg", "WorldPkg",  "LoadedPath"};
        PackageOwner mapping_package = make_class_package(
            "/Script/Engine", "RuntimeCellObjectMapping", empty_payload, 0, mapping_extra);
        CHECK(mapping_package != nullptr);
        if (!mapping_package)
            return;
        mapping_package->package.byte_swapped = swapped;
        mapping_package->package.summary.byte_swapped = swapped;
        std::vector<uint8_t> mapping;
        put_name_order(mapping, 5, 0, swapped);
        put_name_order(mapping, 6, 0, swapped);
        put_name_order(mapping, 7, 0, swapped);
        put_name_order(mapping, 8, 0, swapped);
        put_name_order(mapping, 9, 0, swapped);
        put_name_order(mapping, 10, 0, swapped);
        put_guid_order(mapping, 0xA1U, 0xB2U, 0xC3U, 0xD4U, swapped);
        for (unsigned i = 0U; i < 10U; ++i)
            putf64_order(mapping, i + 1.0, swapped);
        for (unsigned i = 0U; i < 10U; ++i)
            putf64_order(mapping, i + 21.0, swapped);
        put_name_order(mapping, 11, 0, swapped);
        put_name_order(mapping, 12, 0, swapped);
        put_guid_order(mapping, 1U, 2U, 3U, 4U, swapped);
        put_name_order(mapping, 13, 0, swapped);
        put_bool32_order(mapping, true, swapped);
        put32_order(mapping, 1U, swapped);
        mapping.insert(mapping.end(), {'P', 'R', 'O', 'P'});
        uasset_wp_cell_mapping_info mapping_info;
        std::memset(&mapping_info, 0, sizeof(mapping_info));
        const uint8_t* opaque = nullptr;
        size_t opaque_size = 0U;
        CHECK(uasset_package_decode_wp_runtime_cell_object_mapping(
                  mapping_package.get(), mapping.data(), mapping.size(), &mapping_info, &consumed,
                  &opaque, &opaque_size, nullptr) == UASSET_OK);
        CHECK(consumed == mapping.size() && mapping_info.package.index == 5 &&
              mapping_info.container_id_words[0] == 0xA1U &&
              mapping_info.container_rotation[0] == 1.0 && mapping_info.loaded_path.index == 13 &&
              mapping_info.is_editor_only == 1U && mapping_info.property_override_count == 1U &&
              opaque_size == 4U && opaque != nullptr && std::memcmp(opaque, "PROP", 4U) == 0);
    }
}

} // namespace

int main() {
    test_runtime_decoders_both_endian();
    return GFailures == 0 ? 0 : 1;
}
