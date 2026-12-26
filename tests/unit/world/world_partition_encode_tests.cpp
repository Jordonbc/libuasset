#include <libuasset/advanced/property/fstring.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/property/soft_path.h>
#include <libuasset/advanced/world/world_partition.h>
#include <libuasset/advanced/world/world_partition_runtime.h>
#include <libuasset/advanced/world/world_serialization.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "unit/world/world_asset_fixture.h"

namespace {
using namespace world_asset_fixture;

int GFailures = 0;
#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

void put32_order(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (unsigned index = 0U; index < 4U; ++index) {
        const unsigned byte = swapped ? 3U - index : index;
        out.push_back(static_cast<uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void put_name_order(std::vector<uint8_t>& out, int32_t index, bool swapped, int32_t number = 0) {
    put32_order(out, static_cast<uint32_t>(index), swapped);
    put32_order(out, static_cast<uint32_t>(number), swapped);
}

void put_fstring_order(std::vector<uint8_t>& out, const std::string& text, bool swapped) {
    put32_order(out, static_cast<uint32_t>(text.size() + 1U), swapped);
    out.insert(out.end(), text.begin(), text.end());
    out.push_back(0U);
}

void put_utf8_order(std::vector<uint8_t>& out, const std::string& text, bool swapped) {
    put32_order(out, static_cast<uint32_t>(text.size()), swapped);
    out.insert(out.end(), text.begin(), text.end());
}

void put_double_order(std::vector<uint8_t>& out, double value, bool swapped) {
    uint64_t bits = 0U;
    std::memcpy(&bits, &value, sizeof(bits));
    for (unsigned index = 0U; index < 8U; ++index) {
        const unsigned byte = swapped ? 7U - index : index;
        out.push_back(static_cast<uint8_t>((bits >> (8U * byte)) & 0xFFU));
    }
}

void put_guid_order(std::vector<uint8_t>& out, uint32_t a, uint32_t b, uint32_t c, uint32_t d,
                    bool swapped) {
    put32_order(out, a, swapped);
    put32_order(out, b, swapped);
    put32_order(out, c, swapped);
    put32_order(out, d, swapped);
}

using FStringOwner = std::unique_ptr<uasset_fstring_value, decltype(&uasset_fstring_release)>;

FStringOwner ascii(const char* text) {
    uasset_fstring_view view{};
    view.form = UASSET_FSTRING_ANSI;
    view.units = std::strlen(text);
    view.ansi = reinterpret_cast<const uint8_t*>(text);
    uasset_fstring_value* value = nullptr;
    CHECK(uasset_fstring_create(&view, &value, nullptr) == UASSET_OK);
    return {value, uasset_fstring_release};
}

struct BytesOwner {
    uint8_t* data = nullptr;
    size_t size = 0U;
    ~BytesOwner() {
        uasset_buffer_release(data);
    }
};

void test_cell_data_and_data_layers(bool swapped) {
    const FStringOwner name = ascii("CellB");
    BytesOwner bytes;
    CHECK(uasset_wp_runtime_cell_data_encode(swapped ? 1U : 0U, name.get(), &bytes.data, &bytes.size,
                                         nullptr) == UASSET_OK);
    std::vector<uint8_t> expected;
    put_fstring_order(expected, "CellB", swapped);
    CHECK(bytes.data != nullptr && bytes.size == expected.size() &&
          std::memcmp(bytes.data, expected.data(), expected.size()) == 0);
    uasset_wp_cell_data_info info{};
    uasset_string decoded_name{};
    size_t consumed = 0U;
    CHECK(uasset_wp_runtime_cell_data_decode(swapped ? 1U : 0U, bytes.data, bytes.size, &info,
                                         &decoded_name, &consumed, nullptr) == UASSET_OK);
    CHECK(consumed == expected.size() && decoded_name.length == 5U);
    uasset_string_release(&decoded_name);

    const uasset_name_ref names[2] = {{3, 0}, {4, 1}};
    BytesOwner layers;
    CHECK(uasset_wp_data_layer_names_encode(swapped ? 1U : 0U, 1U, names, 2U, &layers.data,
                                        &layers.size, nullptr) == UASSET_OK);
    expected.clear();
    put32_order(expected, 1U, swapped);
    put32_order(expected, 2U, swapped);
    put_name_order(expected, 3, swapped);
    put32_order(expected, 4U, swapped);
    put32_order(expected, 1U, swapped);
    CHECK(layers.data != nullptr && layers.size == expected.size() &&
          std::memcmp(layers.data, expected.data(), expected.size()) == 0);

    uint8_t sentinel = 0xAAU;
    uint8_t* unchanged = &sentinel;
    size_t unchanged_size = 99U;
    CHECK(uasset_wp_runtime_cell_data_encode(2U, name.get(), &unchanged, &unchanged_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == &sentinel && unchanged_size == 99U);
    CHECK(uasset_wp_data_layer_names_encode(swapped ? 1U : 0U, 2U, names, 1U, &unchanged,
                                        &unchanged_size, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == &sentinel && unchanged_size == 99U);
}

void test_cell_streaming_data(bool swapped) {
    std::vector<uint8_t> empty_payload;
    std::vector<std::string> extra = {"CellPkg", "CellAsset"};
    PackageOwner package =
        make_class_package("/Script/Engine", "WorldPartition", empty_payload, 0, extra, true, 193);
    CHECK(package != nullptr);
    if (!package)
        return;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    const FStringOwner package_name = ascii("CellPkg");
    uasset_string subpath{};
    subpath.data = const_cast<char*>("Sub");
    subpath.length = 3U;
    uasset_soft_path_value path{};
    path.table_index = -1;
    path.package_name = {5, 0};
    path.asset_name = {6, 0};
    path.sub_path = subpath;
    BytesOwner bytes;
    CHECK(uasset_package_encode_world_partition_cell_streaming_data(package.get(), package_name.get(),
                                                                &path, &bytes.data, &bytes.size,
                                                                nullptr) == UASSET_OK);
    std::vector<uint8_t> expected;
    put_fstring_order(expected, "CellPkg", swapped);
    put_name_order(expected, 5, swapped, 0);
    put_name_order(expected, 6, swapped, 0);
    put_utf8_order(expected, "Sub", swapped);
    CHECK(bytes.data != nullptr && bytes.size == expected.size() &&
          std::memcmp(bytes.data, expected.data(), expected.size()) == 0);

    uasset_string decoded_package{};
    uasset_string decoded_asset{};
    size_t consumed = 0U;
    CHECK(uasset_package_decode_world_partition_cell_streaming_data(
              package.get(), bytes.data, bytes.size, &decoded_package, &decoded_asset, &consumed,
              nullptr) == UASSET_OK);
    CHECK(consumed == expected.size() &&
          std::string(decoded_package.data, decoded_package.length) == "CellPkg" &&
          std::string(decoded_asset.data, decoded_asset.length).find("CellAsset") !=
              std::string::npos);
    uasset_string_release(&decoded_package);
    uasset_string_release(&decoded_asset);

    /* Old versions refuse modern soft path encoding. */
    package->package.summary.versions.ue5 = 1006;
    uint8_t sentinel = 0xBBU;
    uint8_t* unchanged = &sentinel;
    size_t unchanged_size = 77U;
    CHECK(uasset_package_encode_world_partition_cell_streaming_data(
              package.get(), package_name.get(), &path, &unchanged, &unchanged_size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_VERSION);
    CHECK(unchanged == &sentinel && unchanged_size == 77U);
}

void test_cell_mapping(bool swapped) {
    std::vector<uint8_t> empty_payload;
    std::vector<std::string> extra = {"PkgName",      "PathName",  "BasePkg",
                                      "BaseAsset",    "NativePkg", "NativeAsset",
                                      "ContainerPkg", "WorldPkg",  "LoadedPath"};
    PackageOwner package =
        make_class_package("/Script/Engine", "RuntimeCellObjectMapping", empty_payload, 0, extra);
    CHECK(package != nullptr);
    if (!package)
        return;
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    uasset_wp_cell_mapping_encode_input input{};
    input.struct_size = sizeof(input);
    input.package = {5, 0};
    input.path = {6, 0};
    input.base_class_package_name = {7, 0};
    input.base_class_name = {8, 0};
    input.native_class_package_name = {9, 0};
    input.native_class_name = {10, 0};
    input.container_id_words[0] = 0xA1U;
    input.container_id_words[1] = 0xB2U;
    input.container_id_words[2] = 0xC3U;
    input.container_id_words[3] = 0xD4U;
    for (unsigned i = 0U; i < 4U; ++i)
        input.container_rotation[i] = i + 1.0;
    for (unsigned i = 0U; i < 3U; ++i) {
        input.container_translation[i] = i + 5.0;
        input.container_scale[i] = i + 8.0;
        input.editor_parent_translation[i] = i + 21.0;
        input.editor_parent_scale[i] = i + 24.0;
    }
    for (unsigned i = 0U; i < 4U; ++i)
        input.editor_parent_rotation[i] = i + 11.0;
    input.container_package = {11, 0};
    input.world_package = {12, 0};
    input.actor_instance_guid_words[0] = 1U;
    input.actor_instance_guid_words[1] = 2U;
    input.actor_instance_guid_words[2] = 3U;
    input.actor_instance_guid_words[3] = 4U;
    input.loaded_path = {13, 0};
    input.is_editor_only = 1U;
    input.property_override_count = 1U;
    const uint8_t opaque[4] = {'P', 'R', 'O', 'P'};
    input.opaque_override_bytes = opaque;
    input.opaque_override_size = sizeof(opaque);
    BytesOwner bytes;
    CHECK(uasset_package_encode_wp_runtime_cell_object_mapping(package.get(), &input, &bytes.data,
                                                           &bytes.size, nullptr) == UASSET_OK);

    std::vector<uint8_t> expected;
    put_name_order(expected, 5, swapped, 0);
    put_name_order(expected, 6, swapped, 0);
    put_name_order(expected, 7, swapped, 0);
    put_name_order(expected, 8, swapped, 0);
    put_name_order(expected, 9, swapped, 0);
    put_name_order(expected, 10, swapped, 0);
    put_guid_order(expected, 0xA1U, 0xB2U, 0xC3U, 0xD4U, swapped);
    /* ContainerTransform follows the container GUID. */
    for (unsigned i = 0U; i < 4U; ++i)
        put_double_order(expected, static_cast<double>(i + 1U), swapped);
    for (unsigned i = 0U; i < 3U; ++i)
        put_double_order(expected, static_cast<double>(i + 5U), swapped);
    for (unsigned i = 0U; i < 3U; ++i)
        put_double_order(expected, static_cast<double>(i + 8U), swapped);
    for (unsigned i = 0U; i < 4U; ++i)
        put_double_order(expected, static_cast<double>(i + 11U), swapped);
    for (unsigned i = 0U; i < 3U; ++i)
        put_double_order(expected, static_cast<double>(i + 21U), swapped);
    for (unsigned i = 0U; i < 3U; ++i)
        put_double_order(expected, static_cast<double>(i + 24U), swapped);
    put_name_order(expected, 11, swapped, 0);
    put_name_order(expected, 12, swapped, 0);
    put_guid_order(expected, 1U, 2U, 3U, 4U, swapped);
    put_name_order(expected, 13, swapped, 0);
    put32_order(expected, 1U, swapped);
    put32_order(expected, 1U, swapped);
    expected.insert(expected.end(), opaque, opaque + sizeof(opaque));
    CHECK(bytes.data != nullptr && bytes.size == expected.size() &&
          std::memcmp(bytes.data, expected.data(), expected.size()) == 0);

    uasset_wp_cell_mapping_info info{};
    const uint8_t* decoded_opaque = nullptr;
    size_t decoded_opaque_size = 0U;
    size_t consumed = 0U;
    CHECK(uasset_package_decode_wp_runtime_cell_object_mapping(package.get(), bytes.data, bytes.size,
                                                           &info, &consumed, &decoded_opaque,
                                                           &decoded_opaque_size, nullptr) == UASSET_OK);
    CHECK(consumed == expected.size() && info.package.index == 5 &&
          info.container_id_words[0] == 0xA1U && info.container_rotation[0] == 1.0 &&
          info.loaded_path.index == 13 && info.is_editor_only == 1U &&
          info.property_override_count == 1U && decoded_opaque_size == 4U &&
          std::memcmp(decoded_opaque, opaque, sizeof(opaque)) == 0);

    uasset_wp_cell_mapping_encode_input bad = input;
    bad.package = {99, 0};
    uint8_t sentinel = 0xCCU;
    uint8_t* unchanged = &sentinel;
    size_t unchanged_size = 55U;
    CHECK(uasset_package_encode_wp_runtime_cell_object_mapping(package.get(), &bad, &unchanged,
                                                           &unchanged_size,
                                                           nullptr) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged == &sentinel && unchanged_size == 55U);
}

} // namespace

int main() {
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const bool sw = swapped != 0;
        test_cell_data_and_data_layers(sw);
        test_cell_streaming_data(sw);
        test_cell_mapping(sw);
    }
    return GFailures != 0 ? 1 : 0;
}
