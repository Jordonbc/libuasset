// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ENGINE,
    N_ACTOR,
    N_ACTOR_COMPONENT,
    N_EXPORT,
    N_TARGET,
    N_CHILDREN,
    N_INSTANCE_COMPONENTS,
    N_BLUEPRINT_CREATED_COMPONENTS,
    N_LAYERS,
    N_DATA_LAYER_ASSETS,
    N_ASSET_USER_DATA,
    N_OBJECT_PROPERTY,
    N_ARRAY_PROPERTY,
    N_NAME_PROPERTY,
    N_SOFT_OBJECT_PROPERTY,
    N_INT_PROPERTY,
    N_DL_PACKAGE,
    N_DL_ASSET,
    N_LAYER_A,
    N_LAYER_B,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "/Script/Engine",
                                     "Actor",
                                     "ActorComponent",
                                     "Export",
                                     "Target",
                                     "Children",
                                     "InstanceComponents",
                                     "BlueprintCreatedComponents",
                                     "Layers",
                                     "DataLayerAssets",
                                     "AssetUserData",
                                     "ObjectProperty",
                                     "ArrayProperty",
                                     "NameProperty",
                                     "SoftObjectProperty",
                                     "IntProperty",
                                     "DataLayerPkg",
                                     "DataLayerAsset",
                                     "LayerA",
                                     "LayerB"};

constexpr std::uint8_t GSkippedFlag = 0x20U;

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void put_word(std::vector<std::uint8_t>& out, std::uint32_t word, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(word >> (8U * byte)));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped,
              std::uint32_t number = 0U) {
    put_word(out, index, swapped);
    put_word(out, number, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, std::uint32_t name, std::uint32_t children,
                   bool swapped) {
    put_name(out, name, swapped);
    put_word(out, children, swapped);
}

void put_none(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

void put_array_property(std::vector<std::uint8_t>& out, std::uint32_t field,
                        std::uint32_t child_type, const std::vector<std::uint8_t>& value,
                        bool swapped, bool skipped = false) {
    put_name(out, field, swapped);
    put_type_node(out, N_ARRAY_PROPERTY, 1U, swapped);
    put_type_node(out, child_type, 0U, swapped);
    put_word(out, skipped ? 0U : static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(skipped ? GSkippedFlag : 0U);
    if (!skipped) {
        out.insert(out.end(), value.begin(), value.end());
    }
}

std::vector<std::uint8_t> object_array(const std::int32_t* refs, std::size_t count, bool swapped) {
    std::vector<std::uint8_t> value;
    put_word(value, static_cast<std::uint32_t>(count), swapped);
    for (std::size_t index = 0U; index < count; ++index) {
        put_i32(value, refs[index], swapped);
    }
    return value;
}

std::vector<std::uint8_t>
name_array(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& names, bool swapped) {
    std::vector<std::uint8_t> value;
    put_word(value, static_cast<std::uint32_t>(names.size()), swapped);
    for (const std::pair<std::uint32_t, std::uint32_t>& entry : names) {
        put_name(value, entry.first, swapped, entry.second);
    }
    return value;
}

std::vector<std::uint8_t> soft_object_array(bool swapped, bool include_subpath = false) {
    std::vector<std::uint8_t> value;
    put_word(value, 2U, swapped);
    put_name(value, N_DL_PACKAGE, swapped);
    put_name(value, N_DL_ASSET, swapped);
    put_i32(value, 0, swapped);
    put_name(value, N_DL_ASSET, swapped);
    put_name(value, N_DL_ASSET, swapped);
    if (include_subpath) {
        put_i32(value, 4, swapped);
        value.push_back('S');
        value.push_back('u');
        value.push_back('b');
        value.push_back('0');
    } else {
        put_i32(value, 0, swapped);
    }
    return value;
}

struct Fixture {
    PackageOwner package{nullptr, uasset_package_release};
};

Fixture make_fixture(std::uint32_t class_name, std::vector<std::uint8_t> stream, bool swapped) {
    Fixture fixture;
    fixture.package.reset(uasset_package_create(nullptr));
    if (fixture.package == nullptr) {
        return fixture;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = 0U; name < N_COUNT; ++name) {
        if (uasset_package_add_name(fixture.package.get(), GNames[name], &index, nullptr) !=
            UASSET_OK) {
            return Fixture{};
        }
    }
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(N_CORE);
    imported.class_name.index = static_cast<std::int32_t>(N_CLASS);
    imported.object_name.index = static_cast<std::int32_t>(class_name);
    imported.package_name.index = static_cast<std::int32_t>(N_ENGINE);
    imported.has_package_name = 1U;
    imported.outer_index = 0;
    if (uasset_package_add_import(fixture.package.get(), &imported, &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    fixture.package->package.summary.versions.ue4 = 522;
    fixture.package->package.summary.versions.ue5 = 1018;
    fixture.package->package.summary.byte_swapped = swapped;
    fixture.package->package.byte_swapped = swapped;

    const std::size_t stream_length = stream.size();
    stream.insert(stream.end(), 4U, 0U);
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(N_EXPORT);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    if (uasset_package_add_export(fixture.package.get(), &entry, stream.data(), stream.size(),
                                  &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    std::vector<std::uint8_t> target_payload(1U, 0U);
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -1;
    entry.object_name.index = static_cast<std::int32_t>(N_TARGET);
    entry.first_export_dependency = -1;
    if (uasset_package_add_export(fixture.package.get(), &entry, target_payload.data(),
                                  target_payload.size(), &index, nullptr) != UASSET_OK) {
        return Fixture{};
    }
    return fixture;
}

void test_actor_member_arrays(bool swapped) {
    const std::int32_t children[] = {1, 2};
    const std::int32_t instance_components[] = {0, 1, -1};
    const std::int32_t blueprint_components[] = {2};
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_array_property(stream, N_CHILDREN, N_OBJECT_PROPERTY, object_array(children, 2U, swapped),
                       swapped);
    put_array_property(stream, N_INSTANCE_COMPONENTS, N_OBJECT_PROPERTY,
                       object_array(instance_components, 3U, swapped), swapped);
    put_array_property(stream, N_BLUEPRINT_CREATED_COMPONENTS, N_OBJECT_PROPERTY,
                       object_array(blueprint_components, 1U, swapped), swapped);
    put_array_property(stream, N_LAYERS, N_NAME_PROPERTY,
                       name_array({{N_LAYER_A, 0U}, {N_LAYER_B, 1U}}, swapped), swapped);
    put_array_property(stream, N_DATA_LAYER_ASSETS, N_SOFT_OBJECT_PROPERTY,
                       soft_object_array(swapped), swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_ACTOR, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package == nullptr) {
        return;
    }
    uasset_actor_member_arrays* arrays = nullptr;
    CHECK(uasset_package_decode_actor_member_arrays(fixture.package.get(), 0U, &arrays, nullptr) ==
          UASSET_OK);
    CHECK(arrays != nullptr);
    if (arrays != nullptr) {
        uasset_actor_member_arrays_info info;
        std::memset(&info, 0x5A, sizeof(info));
        CHECK(uasset_actor_member_arrays_get_info(arrays, &info, nullptr) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info) && info.has_children == 1U &&
              info.children_count == 2U && info.has_instance_components == 1U &&
              info.instance_components_count == 3U && info.has_blueprint_created_components == 1U &&
              info.blueprint_created_components_count == 1U && info.has_layers == 1U &&
              info.layers_count == 2U && info.has_data_layer_assets == 1U &&
              info.data_layer_assets_count == 2U);
        std::int32_t ref = -99;
        CHECK(uasset_actor_member_arrays_get_child(arrays, 0U, &ref, nullptr) == UASSET_OK &&
              ref == 1);
        CHECK(uasset_actor_member_arrays_get_child(arrays, 1U, &ref, nullptr) == UASSET_OK &&
              ref == 2);
        CHECK(uasset_actor_member_arrays_get_child(arrays, 2U, &ref, nullptr) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              ref == 2);
        CHECK(uasset_actor_member_arrays_get_instance_component(arrays, 0U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == 0);
        CHECK(uasset_actor_member_arrays_get_instance_component(arrays, 2U, &ref, nullptr) ==
                  UASSET_OK &&
              ref == -1);
        CHECK(uasset_actor_member_arrays_get_blueprint_created_component(arrays, 0U, &ref,
                                                                         nullptr) == UASSET_OK &&
              ref == 2);
        uasset_name_ref layer;
        CHECK(uasset_actor_member_arrays_get_layer(arrays, 1U, &layer, nullptr) == UASSET_OK &&
              layer.index == static_cast<std::int32_t>(N_LAYER_B) && layer.number == 1);
        uasset_actor_soft_path_info path_info;
        std::memset(&path_info, 0x5A, sizeof(path_info));
        CHECK(uasset_actor_member_arrays_get_data_layer_asset_info(arrays, 0U, &path_info,
                                                                   nullptr) == UASSET_OK);
        CHECK(path_info.struct_size == sizeof(path_info) && path_info.has_table_index == 0U &&
              path_info.table_index == -1 && path_info.has_soft_path_names == 1U &&
              path_info.soft_package_name.index == static_cast<std::int32_t>(N_DL_PACKAGE) &&
              path_info.soft_asset_name.index == static_cast<std::int32_t>(N_DL_ASSET));
        uasset_string path{nullptr, 0U};
        CHECK(uasset_actor_member_arrays_get_data_layer_asset_path(arrays, 0U, &path, nullptr) ==
              UASSET_OK);
        CHECK(path.data != nullptr && std::strcmp(path.data, "DataLayerPkg.DataLayerAsset") == 0);
        uasset_string_release(&path);
        CHECK(uasset_actor_member_arrays_get_data_layer_asset_path(arrays, 2U, &path, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_actor_member_arrays_get_data_layer_asset_info(arrays, 0U, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_actor_member_arrays_release(arrays);
    }
    uasset_actor_member_arrays_release(nullptr);

    std::vector<std::uint8_t> empty_stream;
    empty_stream.push_back(0U);
    put_none(empty_stream, swapped);
    Fixture empty = make_fixture(N_ACTOR, std::move(empty_stream), swapped);
    CHECK(empty.package != nullptr);
    if (empty.package != nullptr) {
        uasset_actor_member_arrays* missing = nullptr;
        CHECK(uasset_package_decode_actor_member_arrays(empty.package.get(), 0U, &missing,
                                                        nullptr) == UASSET_OK);
        CHECK(missing != nullptr);
        if (missing != nullptr) {
            uasset_actor_member_arrays_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_actor_member_arrays_get_info(missing, &info, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_children == 0U &&
                  info.children_count == 0U && info.has_instance_components == 0U &&
                  info.has_blueprint_created_components == 0U && info.has_layers == 0U &&
                  info.has_data_layer_assets == 0U && info.data_layer_assets_count == 0U);
            std::int32_t ref = 9;
            CHECK(uasset_actor_member_arrays_get_child(missing, 0U, &ref, nullptr) ==
                      UASSET_ERROR_INVALID_ARGUMENT &&
                  ref == 9);
            uasset_actor_member_arrays_release(missing);
        }
    }

    std::vector<std::uint8_t> skipped_stream;
    skipped_stream.push_back(0U);
    put_array_property(skipped_stream, N_CHILDREN, N_OBJECT_PROPERTY, {}, swapped, true);
    put_none(skipped_stream, swapped);
    Fixture skipped = make_fixture(N_ACTOR, std::move(skipped_stream), swapped);
    if (skipped.package != nullptr) {
        uasset_actor_member_arrays* handle = nullptr;
        CHECK(uasset_package_decode_actor_member_arrays(skipped.package.get(), 0U, &handle,
                                                        nullptr) == UASSET_OK);
        CHECK(handle != nullptr);
        if (handle != nullptr) {
            uasset_actor_member_arrays_info info;
            CHECK(uasset_actor_member_arrays_get_info(handle, &info, nullptr) == UASSET_OK);
            CHECK(info.has_children == 0U && info.children_count == 0U);
            uasset_actor_member_arrays_release(handle);
        }
    }
}

void test_actor_member_errors(bool swapped) {
    std::vector<std::uint8_t> wrong_type;
    wrong_type.push_back(0U);
    put_name(wrong_type, N_CHILDREN, swapped);
    put_type_node(wrong_type, N_OBJECT_PROPERTY, 0U, swapped);
    put_word(wrong_type, 4U, swapped);
    wrong_type.push_back(0U);
    put_i32(wrong_type, 1, swapped);
    put_none(wrong_type, swapped);
    Fixture wrong_fixture = make_fixture(N_ACTOR, std::move(wrong_type), swapped);
    CHECK(wrong_fixture.package != nullptr);
    if (wrong_fixture.package != nullptr) {
        uasset_actor_member_arrays* sentinel = reinterpret_cast<uasset_actor_member_arrays*>(0x1);
        CHECK(uasset_package_decode_actor_member_arrays(wrong_fixture.package.get(), 0U, &sentinel,
                                                        nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              sentinel == reinterpret_cast<uasset_actor_member_arrays*>(0x1));
        CHECK(uasset_package_decode_actor_member_arrays(nullptr, 0U, &sentinel, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_actor_member_arrays(wrong_fixture.package.get(), 9U, &sentinel,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_package_decode_actor_member_arrays(wrong_fixture.package.get(), 0U, nullptr,
                                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }

    const std::int32_t bad_refs[] = {1, 99};
    std::vector<std::uint8_t> bad_ref_stream;
    bad_ref_stream.push_back(0U);
    put_array_property(bad_ref_stream, N_CHILDREN, N_OBJECT_PROPERTY,
                       object_array(bad_refs, 2U, swapped), swapped);
    put_none(bad_ref_stream, swapped);
    Fixture bad_ref_fixture = make_fixture(N_ACTOR, std::move(bad_ref_stream), swapped);
    if (bad_ref_fixture.package != nullptr) {
        uasset_actor_member_arrays* handle = nullptr;
        CHECK(uasset_package_decode_actor_member_arrays(bad_ref_fixture.package.get(), 0U, &handle,
                                                        nullptr) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              handle == nullptr);
    }

    std::vector<std::uint8_t> bad_soft_stream;
    bad_soft_stream.push_back(0U);
    std::vector<std::uint8_t> int_array;
    put_word(int_array, 1U, swapped);
    put_i32(int_array, 7, swapped);
    put_array_property(bad_soft_stream, N_DATA_LAYER_ASSETS, N_INT_PROPERTY, int_array, swapped);
    put_none(bad_soft_stream, swapped);
    Fixture bad_soft_fixture = make_fixture(N_ACTOR, std::move(bad_soft_stream), swapped);
    if (bad_soft_fixture.package != nullptr) {
        uasset_actor_member_arrays* handle = nullptr;
        CHECK(uasset_package_decode_actor_member_arrays(bad_soft_fixture.package.get(), 0U, &handle,
                                                        nullptr) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION &&
              handle == nullptr);
    }

    CHECK(uasset_actor_member_arrays_get_info(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_actor_member_arrays_get_layer(nullptr, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

void test_component_member_arrays(bool swapped) {
    const std::int32_t user_data[] = {1, 2, 0};
    std::vector<std::uint8_t> stream;
    stream.push_back(0U);
    put_array_property(stream, N_ASSET_USER_DATA, N_OBJECT_PROPERTY,
                       object_array(user_data, 3U, swapped), swapped);
    put_none(stream, swapped);
    Fixture fixture = make_fixture(N_ACTOR_COMPONENT, std::move(stream), swapped);
    CHECK(fixture.package != nullptr);
    if (fixture.package != nullptr) {
        uasset_actor_component_member_arrays* arrays = nullptr;
        CHECK(uasset_package_decode_actor_component_member_arrays(fixture.package.get(), 0U,
                                                                  &arrays, nullptr) == UASSET_OK);
        CHECK(arrays != nullptr);
        if (arrays != nullptr) {
            uasset_actor_component_member_arrays_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_actor_component_member_arrays_get_info(arrays, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_asset_user_data == 1U &&
                  info.asset_user_data_count == 3U);
            std::int32_t ref = -99;
            CHECK(uasset_actor_component_member_arrays_get_asset_user_data(arrays, 0U, &ref,
                                                                           nullptr) == UASSET_OK &&
                  ref == 1);
            CHECK(uasset_actor_component_member_arrays_get_asset_user_data(arrays, 2U, &ref,
                                                                           nullptr) == UASSET_OK &&
                  ref == 0);
            CHECK(uasset_actor_component_member_arrays_get_asset_user_data(
                      arrays, 3U, &ref, nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
                  ref == 0);
            uasset_actor_component_member_arrays_release(arrays);
        }
        uasset_actor_component_member_arrays_release(nullptr);
    }

    std::vector<std::uint8_t> empty_stream;
    empty_stream.push_back(0U);
    put_none(empty_stream, swapped);
    Fixture empty = make_fixture(N_ACTOR_COMPONENT, std::move(empty_stream), swapped);
    if (empty.package != nullptr) {
        uasset_actor_component_member_arrays* missing = nullptr;
        CHECK(uasset_package_decode_actor_component_member_arrays(empty.package.get(), 0U, &missing,
                                                                  nullptr) == UASSET_OK);
        CHECK(missing != nullptr);
        if (missing != nullptr) {
            uasset_actor_component_member_arrays_info info;
            std::memset(&info, 0x5A, sizeof(info));
            CHECK(uasset_actor_component_member_arrays_get_info(missing, &info, nullptr) ==
                  UASSET_OK);
            CHECK(info.struct_size == sizeof(info) && info.has_asset_user_data == 0U &&
                  info.asset_user_data_count == 0U);
            uasset_actor_component_member_arrays_release(missing);
        }
    }

    std::vector<std::uint8_t> wrong_stream;
    wrong_stream.push_back(0U);
    put_array_property(wrong_stream, N_ASSET_USER_DATA, N_NAME_PROPERTY,
                       name_array({{N_LAYER_A, 0U}}, swapped), swapped);
    put_none(wrong_stream, swapped);
    Fixture wrong = make_fixture(N_ACTOR_COMPONENT, std::move(wrong_stream), swapped);
    if (wrong.package != nullptr) {
        uasset_actor_component_member_arrays* handle = nullptr;
        CHECK(uasset_package_decode_actor_component_member_arrays(
                  wrong.package.get(), 0U, &handle, nullptr) == UASSET_ERROR_MALFORMED_PROPERTY &&
              handle == nullptr);
    }
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_actor_member_arrays(is_swapped);
        test_actor_member_errors(is_swapped);
        test_component_member_arrays(is_swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
