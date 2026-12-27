// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/ai_input_assets.h>
#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/assets/data_table_inspection.h>
#include <libuasset/advanced/blueprint/animation_blueprint.h>
#include <libuasset/advanced/blueprint/blueprint_objects.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "support/blueprint/blueprint_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint8_t kStaleByte = 0xA5U;
constexpr std::size_t kSourceVersionUe4 = 522U;
constexpr std::size_t kSourceVersionUe5 = 1018U;

void set_stale_error(uasset_error& error) {
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale error");
    std::strcpy(error.section, "stale-section");
    std::strcpy(error.path, "stale.path");
    std::strcpy(error.limit, "stale-limit");
    error.no_output = 0U;
}

void check_error_cleared(const uasset_error& error) {
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO &&
          error.category[0] == '\0' && error.message[0] == '\0' && error.section[0] == '\0' &&
          error.path[0] == '\0' && error.limit[0] == '\0' && error.offset == 0U &&
          error.has_offset == 0U && error.no_output == 0U);
}

void check_structured_failure(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
}

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    put_word(out, static_cast<std::uint32_t>(value));
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_word(out, index);
    put_word(out, 0U);
}

void put_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::uint32_t length = static_cast<std::uint32_t>(std::strlen(text));
    put_i32(out, static_cast<std::int32_t>(length + 1U));
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

std::uint32_t add_name(uasset_package* package, const char* text) {
    std::uint32_t index = 0U;
    if (uasset_package_add_name(package, text, &index, nullptr) != UASSET_OK) {
        return UINT32_MAX;
    }
    return index;
}

/** Builds a minimal valid PrimaryDataAsset package fixture. */
PackageOwner make_data_asset_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    const char* names[] = {"None",           "/Script/CoreUObject", "Class",
                           "/Script/Engine", "PrimaryDataAsset",    "Score",
                           "IntProperty"};
    for (const char* name : names) {
        CHECK(add_name(package.get(), name) != UINT32_MAX);
    }
    uasset_import_info imported{};
    imported.class_package.index = 1;
    imported.class_name.index = 2;
    imported.object_name.index = 4;
    imported.package_name.index = 3;
    imported.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &imported, &import_index, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, 5U);
    put_name(payload, 6U);
    put_i32(payload, 0);
    put_i32(payload, 4);
    payload.push_back(0U);
    put_i32(payload, 42);
    put_name(payload, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_i32(payload, 0);
    uasset_export_info entry{};
    entry.class_index = -1;
    entry.object_name.index = 4;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return package;
}

/** Verifies DataAsset public read API output and error invariants. */
void test_data_asset_invariants() {
    PackageOwner package = make_data_asset_package();
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_data_asset* asset = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_decode_data_asset(package.get(), 0U, &asset, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(asset != nullptr);
    if (!asset) {
        return;
    }
    uasset_data_asset_info info{};
    set_stale_error(error);
    CHECK(uasset_data_asset_get_info(asset, &info, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) && info.property_count == 1U);

    uasset_string text{};
    set_stale_error(error);
    CHECK(uasset_data_asset_get_class_path(asset, &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);

    uasset_tagged_property_info property{};
    set_stale_error(error);
    CHECK(uasset_data_asset_get_property_info(asset, 0U, &property, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(property.struct_size == sizeof(property));

    std::memset(&property, kStaleByte, sizeof(property));
    const uasset_tagged_property_info sentinel_property = property;
    set_stale_error(error);
    CHECK(uasset_data_asset_get_property_info(asset, 99U, &property, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&property, &sentinel_property, sizeof(property)) == 0);

    std::uint8_t present = 1U;
    std::uint32_t ordinal = 7U;
    set_stale_error(error);
    CHECK(uasset_data_asset_find_property(asset, "Missing", &present, &ordinal, &property,
                                          &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(present == 0U && ordinal == 7U &&
          std::memcmp(&property, &sentinel_property, sizeof(property)) == 0);

    const std::uint8_t* data = reinterpret_cast<const std::uint8_t*>(0x1234U);
    size_t size = 5U;
    present = 1U;
    ordinal = 7U;
    set_stale_error(error);
    CHECK(uasset_data_asset_get_asset_bundle_data(asset, &present, &ordinal, &property, &data,
                                                  &size, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(present == 0U && ordinal == 7U &&
          data == reinterpret_cast<const std::uint8_t*>(0x1234U) && size == 5U &&
          std::memcmp(&property, &sentinel_property, sizeof(property)) == 0);

    set_stale_error(error);
    CHECK(uasset_data_asset_get_property_value_bytes(asset, 0U, &data, &size, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(data != nullptr && size == 4U);

    uasset_data_asset* sentinel_asset = reinterpret_cast<uasset_data_asset*>(0x1234U);
    uasset_data_asset* rejected = sentinel_asset;
    set_stale_error(error);
    CHECK(uasset_package_decode_data_asset(package.get(), 99U, &rejected, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(rejected == sentinel_asset);
    uasset_data_asset_release(asset);
}

/** Builds a minimal Blueprint package fixture for animation API invariants. */
bool make_blueprint_package(blueprint_fixture_pkg& fixture) {
    CHECK(blueprint_fixture_setup_package(&fixture) != 0);
    if (fixture.package == nullptr) {
        return false;
    }
    blueprint_fixture_buf payload{};
    blueprint_fixture_put_u8(&payload, 0U);
    blueprint_fixture_put_name(&payload, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size);
    blueprint_fixture_put_u32(&payload, 0U);
    const std::uint32_t object_name = blueprint_fixture_tag_name(&fixture, "PlainBlueprint");
    CHECK(blueprint_fixture_add_export(&fixture, fixture.class_blueprint_ref, object_name,
                                       payload.data, payload.size, script_end, 0U) == 0);
    return true;
}

/** Releases a fixture package while allowing the helper owner to hold no ownership. */
void release_blueprint_fixture(blueprint_fixture_pkg& fixture) {
    blueprint_fixture_release_package(&fixture);
}

/** Verifies animation Blueprint read API output and error invariants. */
void test_animation_blueprint_invariants() {
    blueprint_fixture_pkg fixture{};
    if (!make_blueprint_package(fixture)) {
        return;
    }
    uasset_blueprint_format format{};
    format.struct_size = static_cast<std::uint32_t>(sizeof(format));
    format.file_version_ue4 = static_cast<std::int32_t>(kSourceVersionUe4);
    format.blueprints_object_version = 10;
    format.framework_object_version = 40;
    format.release_object_version = 32;
    format.ue5_main_stream_version = 50;
    format.ue5_release_stream_version = 36;
    format.has_editor_only_data = 1U;
    uasset_error error{};
    uasset_blueprint_object* object = nullptr;
    set_stale_error(error);
    CHECK(uasset_blueprint_decode_object(fixture.package, 0U, &format, nullptr, &object, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(object != nullptr);
    if (object == nullptr) {
        release_blueprint_fixture(fixture);
        return;
    }
    uasset_animation_blueprint_info info{};
    set_stale_error(error);
    CHECK(uasset_animation_blueprint_get_info(object, &info, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) &&
          info.variant == UASSET_ANIMATION_BLUEPRINT_VARIANT_NONE);

    std::uint8_t present = 1U;
    std::int32_t reference = 7;
    uasset_string path{};
    set_stale_error(error);
    CHECK(uasset_animation_blueprint_get_target_skeleton(fixture.package, object, &present,
                                                         &reference, &path, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(present == 0U && reference == 0 && path.data == nullptr && path.length == 0U);

    set_stale_error(error);
    CHECK(uasset_animation_blueprint_read(fixture.package, 0U, &format, nullptr, &info, &error) ==
          UASSET_OK);
    check_error_cleared(error);

    std::memset(&info, kStaleByte, sizeof(info));
    const uasset_animation_blueprint_info sentinel_info = info;
    set_stale_error(error);
    CHECK(uasset_animation_blueprint_get_info(nullptr, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel_info, sizeof(info)) == 0);

    uasset_string sentinel_path{reinterpret_cast<char*>(0x1234U), 5U};
    set_stale_error(error);
    CHECK(uasset_animation_blueprint_get_target_skeleton(fixture.package, nullptr, &present,
                                                         &reference, &sentinel_path,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(present == 0U && reference == 0 &&
          sentinel_path.data == reinterpret_cast<char*>(0x1234U) && sentinel_path.length == 5U);
    uasset_blueprint_object_release(object);
    release_blueprint_fixture(fixture);
}

/** Builds a package exporting empty documented AI/input classes. */
PackageOwner make_ai_input_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(kSourceVersionUe4);
    package->package.summary.versions.ue5 = static_cast<std::int32_t>(kSourceVersionUe5);
    const char* names[] = {"None",
                           "/Script/CoreUObject",
                           "Package",
                           "Class",
                           "Object",
                           "/Script/AIModule",
                           "/Script/EnhancedInput",
                           "BehaviorTree",
                           "BlackboardData",
                           "InputAction",
                           "InputMappingContext",
                           "AIExport"};
    for (const char* name : names) {
        CHECK(add_name(package.get(), name) != UINT32_MAX);
    }
    const std::uint32_t name_indices[] = {7U, 8U, 9U, 10U};
    const std::uint32_t module_indices[] = {5U, 5U, 6U, 6U};
    std::int32_t class_refs[4] = {-1, -2, -3, -4};
    for (std::size_t index = 0U; index < 4U; ++index) {
        uasset_import_info imported{};
        imported.class_package.index = 1;
        imported.class_name.index = 3;
        imported.object_name.index = static_cast<std::int32_t>(name_indices[index]);
        imported.package_name.index = static_cast<std::int32_t>(module_indices[index]);
        imported.has_package_name = 1U;
        std::uint32_t import_index = 0U;
        CHECK(uasset_package_add_import(package.get(), &imported, &import_index, nullptr) ==
              UASSET_OK);
        std::vector<std::uint8_t> payload;
        payload.push_back(0U);
        put_name(payload, 0U);
        put_word(payload, 0U);
        uasset_export_info entry{};
        entry.class_index = class_refs[index];
        entry.object_name.index = 11;
        entry.first_export_dependency = -1;
        entry.has_script_offsets = 1U;
        entry.script_serialization_start_offset = 0;
        entry.script_serialization_end_offset = 9;
        std::uint32_t export_index = 0U;
        CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                        &export_index, nullptr) == UASSET_OK);
    }
    return package;
}

/** Verifies AI/input public read API output and error invariants. */
void test_ai_input_invariants() {
    PackageOwner package = make_ai_input_package();
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_behavior_tree_fields_info tree{};
    set_stale_error(error);
    CHECK(uasset_package_decode_behavior_tree_fields(package.get(), 0U, &tree, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(tree.struct_size == sizeof(tree) && tree.has_root_node == 0U);

    uasset_blackboard_data_fields_info board{};
    set_stale_error(error);
    CHECK(uasset_package_decode_blackboard_data_fields(package.get(), 1U, &board, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(board.struct_size == sizeof(board));

    uasset_input_action* action = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_decode_input_action(package.get(), 2U, &action, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(action != nullptr);
    if (action) {
        uasset_input_action_info info{};
        set_stale_error(error);
        CHECK(uasset_input_action_get_info(action, &info, &error) == UASSET_OK);
        check_error_cleared(error);
        CHECK(info.struct_size == sizeof(info));
        std::int32_t reference = 7;
        set_stale_error(error);
        CHECK(uasset_input_action_get_trigger(action, 0U, &reference, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(reference == 7);
        uasset_input_action_release(action);
    }

    uasset_input_mapping_context_info context{};
    set_stale_error(error);
    CHECK(uasset_package_decode_input_mapping_context(package.get(), 3U, &context, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(context.struct_size == sizeof(context));

    std::memset(&tree, kStaleByte, sizeof(tree));
    const uasset_behavior_tree_fields_info sentinel_tree = tree;
    set_stale_error(error);
    CHECK(uasset_package_decode_behavior_tree_fields(package.get(), 99U, &tree, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&tree, &sentinel_tree, sizeof(tree)) == 0);
}

/** Builds a reduced metadata-rich DataTable inspection fixture. */
PackageOwner make_data_table_package(std::vector<std::uint8_t>& data_section) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = static_cast<std::int32_t>(kSourceVersionUe4);
    package->package.summary.versions.ue5 = 1012;
    const char* names[] = {"None",        "/Script/CoreUObject", "Package",
                           "Class",       "/Script/Engine",      "DataTable",
                           "RowStruct",   "RowStructPathName",   "ImportOptions",
                           "Row1",        "FieldUnknown",        "ObjectProperty",
                           "StrProperty", "UnknownProperty"};
    for (const char* name : names) {
        CHECK(add_name(package.get(), name) != UINT32_MAX);
    }
    uasset_import_info imported{};
    imported.class_package.index = 1;
    imported.class_name.index = 3;
    imported.object_name.index = 5;
    imported.package_name.index = 4;
    imported.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &imported, &import_index, nullptr) == UASSET_OK);

    std::vector<std::uint8_t> tags;
    put_name(tags, 6U);
    put_name(tags, 11U);
    put_i32(tags, 0);
    put_i32(tags, 4);
    tags.push_back(0U);
    put_i32(tags, -1);
    put_name(tags, 7U);
    put_name(tags, 12U);
    put_i32(tags, 0);
    std::vector<std::uint8_t> path_value;
    put_fstring(path_value, "row/path");
    put_i32(tags, static_cast<std::int32_t>(path_value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), path_value.begin(), path_value.end());
    put_name(tags, 8U);
    put_name(tags, 12U);
    put_i32(tags, 0);
    std::vector<std::uint8_t> options_value;
    put_fstring(options_value, "opts");
    put_i32(tags, static_cast<std::int32_t>(options_value.size()));
    tags.push_back(0U);
    tags.insert(tags.end(), options_value.begin(), options_value.end());
    put_name(tags, 0U);

    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    payload.insert(payload.end(), tags.begin(), tags.end());
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_i32(payload, 0);

    std::vector<std::uint8_t> row_stream;
    put_name(row_stream, 10U);
    put_name(row_stream, 13U);
    put_i32(row_stream, 0);
    put_i32(row_stream, 4);
    row_stream.push_back(0U);
    row_stream.insert(row_stream.end(), {0x11U, 0x22U, 0x33U, 0x44U});
    put_name(row_stream, 0U);
    put_i32(data_section, 1);
    put_name(data_section, 9U);
    data_section.insert(data_section.end(), row_stream.begin(), row_stream.end());
    payload.insert(payload.end(), data_section.begin(), data_section.end());

    uasset_export_info entry{};
    entry.class_index = -1;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return package;
}

/** Verifies DataTable inspection public read API invariants. */
void test_data_table_invariants() {
    std::vector<std::uint8_t> data_section;
    PackageOwner package = make_data_table_package(data_section);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_data_table_inspection* report = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_inspect_data_table(package.get(), 0U, &report, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(report != nullptr);
    if (!report) {
        return;
    }
    uasset_data_table_inspection_info info{};
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_info(report, &info, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info) && info.property_count > 0U);

    uasset_data_table_property_info property{};
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_property(report, 0U, &property, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(property.struct_size == sizeof(property));

    uasset_string text{};
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_property_name(report, 0U, &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_property_type_name(report, 0U, &text, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);

    const std::uint8_t* bytes = nullptr;
    size_t bytes_size = 0U;
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_property_raw_value(report, 0U, &bytes, &bytes_size,
                                                              &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(bytes != nullptr && bytes_size == 4U);

    uasset_property_value* value = nullptr;
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_property_value(report, 0U, &value, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_property_value_release(value);

    uasset_data_table_row_info row{};
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_row(report, 0U, &row, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(row.struct_size == sizeof(row));
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_row_name(report, 0U, &text, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&text);
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_row_raw_bytes(report, 0U, &bytes, &bytes_size, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_data_section_raw(report, &bytes, &bytes_size, &error) ==
          UASSET_OK);
    check_error_cleared(error);

    std::memset(&info, kStaleByte, sizeof(info));
    const uasset_data_table_inspection_info sentinel_info = info;
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_info(nullptr, &info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&info, &sentinel_info, sizeof(info)) == 0);

    std::memset(&row, kStaleByte, sizeof(row));
    const uasset_data_table_row_info sentinel_row = row;
    set_stale_error(error);
    CHECK(uasset_data_table_inspection_get_row(report, 99U, &row, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&row, &sentinel_row, sizeof(row)) == 0);
    uasset_data_table_inspection_release(report);
}

} // namespace

int main() {
    test_data_asset_invariants();
    test_animation_blueprint_invariants();
    test_ai_input_invariants();
    test_data_table_invariants();
    if (GFailures == 0) {
        std::printf("[PASS] unit.decoded_asset_read_invariants\n");
        return 0;
    }
    std::fprintf(stderr, "%d decoded asset read invariant check(s) failed\n", GFailures);
    return 1;
}
