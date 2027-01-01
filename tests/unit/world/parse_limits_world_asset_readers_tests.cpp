// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/ai_input_assets.h>
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/umg.h>
#include <libuasset/advanced/world/world_actor_members.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_levels.h>
#include <libuasset/advanced/world/world_partition.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/world/world_asset_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using world_asset_fixture::build_payload;
using world_asset_fixture::make_class_package;
using world_asset_fixture::put32;
using world_asset_fixture::put_fstring;

constexpr std::uint32_t kUe4Version = 522U;
constexpr std::uint32_t kUe5Version = 1018U;
constexpr std::int32_t kValidImportRef = -1;
constexpr std::uint32_t kElementCount = 2U;
constexpr std::uint32_t kSentinelCount = 0x1234U;
constexpr std::size_t kWorldLevelCount = 2U;

std::vector<std::uint8_t> reference_array(std::uint32_t count) {
    std::vector<std::uint8_t> value;
    put32(value, count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        put32(value, static_cast<std::uint32_t>(kValidImportRef));
    }
    return value;
}

void test_umg_widget_tree_limits() {
    const std::uint32_t root_widget = 5U;
    const std::uint32_t all_widgets = 6U;
    const std::uint32_t object_property = 7U;
    const std::uint32_t array_property = 8U;
    std::vector<std::uint8_t> tags;
    world_asset_fixture::tag_object(tags, root_widget, object_property, kValidImportRef);
    world_asset_fixture::tag_array(tags, all_widgets, array_property, object_property,
                                   reference_array(kElementCount));
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, {}, &script_end);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/UMG", "WidgetTree", payload, static_cast<std::int64_t>(script_end),
        {"RootWidget", "AllWidgets", "ObjectProperty", "ArrayProperty"});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.limits.max_section_entries = 1U;
    uasset_umg_widget_tree* tree = reinterpret_cast<uasset_umg_widget_tree*>(0x1);
    uasset_umg_widget_tree* const sentinel = tree;
    uasset_error error{};
    CHECK(uasset_package_decode_umg_widget_tree(package.get(), 0U, &tree, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(tree == sentinel);
    package->package.limits.max_section_entries = kElementCount;
    CHECK(uasset_package_decode_umg_widget_tree(package.get(), 0U, &tree, &error) == UASSET_OK);
    CHECK(tree != nullptr && tree != sentinel);
    if (tree != nullptr && tree != sentinel) {
        uasset_umg_widget_tree_info info{};
        CHECK(uasset_umg_widget_tree_get_info(tree, &info, nullptr) == UASSET_OK);
        CHECK(info.has_root_widget == 1U && info.has_all_widgets == 1U &&
              info.all_widgets_count == kElementCount);
        uasset_umg_widget_tree_release(tree);
    }
}

void test_ai_input_action_limits() {
    const std::uint32_t triggers = 5U;
    const std::uint32_t modifiers = 6U;
    const std::uint32_t object_property = 7U;
    const std::uint32_t array_property = 8U;
    std::vector<std::uint8_t> tags;
    world_asset_fixture::tag_array(tags, triggers, array_property, object_property,
                                   reference_array(kElementCount));
    world_asset_fixture::tag_array(tags, modifiers, array_property, object_property,
                                   reference_array(0U));
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, {}, &script_end);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/EnhancedInput", "InputAction", payload, static_cast<std::int64_t>(script_end),
        {"Triggers", "Modifiers", "ObjectProperty", "ArrayProperty"});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.limits.max_section_entries = 1U;
    uasset_input_action* action = reinterpret_cast<uasset_input_action*>(0x1);
    uasset_input_action* const sentinel = action;
    uasset_error error{};
    CHECK(uasset_package_decode_input_action(package.get(), 0U, &action, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(action == sentinel);
    package->package.limits.max_section_entries = kElementCount;
    CHECK(uasset_package_decode_input_action(package.get(), 0U, &action, &error) == UASSET_OK);
    CHECK(action != nullptr && action != sentinel);
    if (action != nullptr && action != sentinel) {
        uasset_input_action_info info{};
        CHECK(uasset_input_action_get_info(action, &info, nullptr) == UASSET_OK);
        CHECK(info.trigger_count == kElementCount && info.modifier_count == 0U);
        uasset_input_action_release(action);
    }
}

void test_world_actor_member_limits() {
    const std::uint32_t children = 5U;
    const std::uint32_t object_property = 6U;
    const std::uint32_t array_property = 7U;
    std::vector<std::uint8_t> tags;
    world_asset_fixture::tag_array(tags, children, array_property, object_property,
                                   reference_array(kElementCount));
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, {}, &script_end);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/Engine", "Actor", payload, static_cast<std::int64_t>(script_end),
        {"Children", "ObjectProperty", "ArrayProperty"});
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.limits.max_section_entries = 1U;
    uasset_actor_member_arrays* arrays = reinterpret_cast<uasset_actor_member_arrays*>(0x1);
    uasset_actor_member_arrays* const sentinel = arrays;
    uasset_error error{};
    CHECK(uasset_package_decode_actor_member_arrays(package.get(), 0U, &arrays, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(arrays == sentinel);
    package->package.limits.max_section_entries = kElementCount;
    CHECK(uasset_package_decode_actor_member_arrays(package.get(), 0U, &arrays, &error) ==
          UASSET_OK);
    CHECK(arrays != nullptr && arrays != sentinel);
    if (arrays != nullptr && arrays != sentinel) {
        uasset_actor_member_arrays_info info{};
        CHECK(uasset_actor_member_arrays_get_info(arrays, &info, nullptr) == UASSET_OK);
        CHECK(info.has_children == 1U && info.children_count == kElementCount);
        uasset_actor_member_arrays_release(arrays);
    }
}

void test_world_native_limits() {
    std::vector<std::uint8_t> payload;
    put32(payload, 0U); // Super script placeholder.
    put32(payload, 0U); // Absent lazy-GUID marker.
    put32(payload, static_cast<std::uint32_t>(kValidImportRef));
    put32(payload, static_cast<std::uint32_t>(kWorldLevelCount));
    for (std::size_t index = 0U; index < kWorldLevelCount; ++index) {
        put32(payload, static_cast<std::uint32_t>(kValidImportRef));
    }
    put32(payload, static_cast<std::uint32_t>(kValidImportRef));
    put_fstring(payload, "hello");
    for (unsigned index = 0U; index < 8U; ++index) {
        put32(payload, 0U); // NetDriver, LineBatchers and transient refs.
    }
    put32(payload, 0U); // ExtraReferencedObjects count.
    put32(payload, 0U); // StreamingLevels count.
    world_asset_fixture::PackageOwner package =
        make_class_package("/Script/Engine", "World", payload, 4);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    uasset_world_native* world = reinterpret_cast<uasset_world_native*>(0x1);
    uasset_world_native* const sentinel = world;
    uasset_error error{};
    package->package.limits.max_section_entries = 1U;
    CHECK(uasset_package_decode_world_native(package.get(), 0U, UASSET_WORLD_ARCHIVE_NON_LOADING,
                                             &world, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(world == sentinel);
    package->package.limits.max_section_entries = static_cast<std::size_t>(kWorldLevelCount);
    package->package.limits.max_string_characters = 1U;
    CHECK(uasset_package_decode_world_native(package.get(), 0U, UASSET_WORLD_ARCHIVE_NON_LOADING,
                                             &world, &error) == UASSET_OK);
    CHECK(world != nullptr && world != sentinel);
    if (world != nullptr && world != sentinel) {
        CHECK(uasset_world_native_level_count(world) == kWorldLevelCount);
        uasset_world_native_release(world);
    }
}

void test_world_partition_native_limits() {
    std::vector<std::uint8_t> base;
    put32(base, 0U);
    world_asset_fixture::PackageOwner package =
        make_class_package("/Script/Engine", "Actor", base, 0);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    std::vector<std::uint8_t> data;
    put32(data, static_cast<std::uint32_t>(kValidImportRef));
    put32(data, static_cast<std::uint32_t>(kValidImportRef));
    put32(data, kElementCount);
    for (std::uint32_t index = 0U; index < kElementCount; ++index) {
        put32(data, 0U);
    }
    put32(data, 0U);
    constexpr std::uint32_t kPieDuplicateMode = 1U;
    package->package.limits.max_section_entries = 1U;
    uasset_wp_native_state* state = reinterpret_cast<uasset_wp_native_state*>(0x1);
    uasset_wp_native_state* const sentinel = state;
    std::size_t consumed = kSentinelCount;
    uasset_error error{};
    CHECK(uasset_package_decode_world_partition_native(package.get(), data.data(), data.size(),
                                                       kPieDuplicateMode, 0U, &state, &consumed,
                                                       &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(state == sentinel && consumed == kSentinelCount);
    package->package.limits.max_section_entries = kElementCount;
    CHECK(uasset_package_decode_world_partition_native(package.get(), data.data(), data.size(),
                                                       kPieDuplicateMode, 0U, &state, &consumed,
                                                       &error) == UASSET_OK);
    CHECK(state != nullptr && state != sentinel && consumed == data.size());
    if (state != nullptr && state != sentinel) {
        uasset_wp_native_state_release(state);
    }
}

void test_world_composition_limits() {
    const std::uint32_t tiles = 5U;
    const std::uint32_t array_property = 6U;
    const std::uint32_t struct_property = 7U;
    std::vector<std::uint8_t> valid_value;
    put32(valid_value, 0U);
    std::vector<std::uint8_t> valid_tags;
    world_asset_fixture::tag_array(valid_tags, tiles, array_property, struct_property, valid_value);
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> valid_payload = build_payload(valid_tags, {}, &script_end);
    world_asset_fixture::PackageOwner valid_package = make_class_package(
        "/Script/Engine", "WorldComposition", valid_payload, static_cast<std::int64_t>(script_end),
        {"Tiles", "ArrayProperty", "StructProperty"});
    CHECK(valid_package != nullptr);
    if (valid_package == nullptr) {
        return;
    }
    valid_package->package.summary.versions.ue4 = kUe4Version;
    valid_package->package.summary.versions.ue5 = kUe5Version;
    uasset_world_composition_tiles* tiles_out = nullptr;
    uasset_error error{};
    CHECK(uasset_package_decode_world_composition_tiles(valid_package.get(), &tiles_out, &error) ==
          UASSET_OK);
    CHECK(tiles_out != nullptr && uasset_world_composition_tiles_count(tiles_out) == 0U);
    if (tiles_out != nullptr) {
        uasset_world_composition_tiles_release(tiles_out);
    }

    std::vector<std::uint8_t> bounded_value;
    put32(bounded_value, kElementCount);
    std::vector<std::uint8_t> bounded_tags;
    world_asset_fixture::tag_array(bounded_tags, tiles, array_property, struct_property,
                                   bounded_value);
    const std::vector<std::uint8_t> bounded_payload = build_payload(bounded_tags, {}, &script_end);
    world_asset_fixture::PackageOwner bounded_package = make_class_package(
        "/Script/Engine", "WorldComposition", bounded_payload,
        static_cast<std::int64_t>(script_end), {"Tiles", "ArrayProperty", "StructProperty"});
    CHECK(bounded_package != nullptr);
    if (bounded_package == nullptr) {
        return;
    }
    bounded_package->package.summary.versions.ue4 = kUe4Version;
    bounded_package->package.summary.versions.ue5 = kUe5Version;
    bounded_package->package.limits.max_section_entries = 1U;
    tiles_out = reinterpret_cast<uasset_world_composition_tiles*>(0x1);
    uasset_world_composition_tiles* const sentinel = tiles_out;
    CHECK(uasset_package_decode_world_composition_tiles(
              bounded_package.get(), &tiles_out, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(tiles_out == sentinel);
}

void test_data_table_header_limits() {
    std::vector<std::uint8_t> tail;
    put32(tail, kElementCount);
    std::vector<std::uint8_t> tags;
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = build_payload(tags, tail, &script_end);
    world_asset_fixture::PackageOwner package = make_class_package(
        "/Script/Engine", "DataTable", payload, static_cast<std::int64_t>(script_end));
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    constexpr std::int32_t kSentinelRows = 0x1234;
    package->package.limits.max_section_entries = 1U;
    std::int32_t rows = kSentinelRows;
    std::uint64_t offset = 1U;
    std::uint64_t size = 2U;
    std::uint8_t opaque = 3U;
    uasset_error error{};
    CHECK(uasset_package_decode_data_table_header(package.get(), 0U, &rows, &offset, &size, &opaque,
                                                  &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(rows == kSentinelRows);
    package->package.limits.max_section_entries = kElementCount;
    CHECK(uasset_package_decode_data_table_header(package.get(), 0U, &rows, &offset, &size, &opaque,
                                                  &error) == UASSET_OK);
    CHECK(rows == static_cast<std::int32_t>(kElementCount) && opaque == 1U && size != 0U);
}

} // namespace

int main() {
    test_umg_widget_tree_limits();
    test_ai_input_action_limits();
    test_world_actor_member_limits();
    test_world_native_limits();
    test_world_partition_native_limits();
    test_world_composition_limits();
    test_data_table_header_limits();
    return GFailures ? 1 : 0;
}
