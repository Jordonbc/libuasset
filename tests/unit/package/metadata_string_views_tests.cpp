// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/metadata_views.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t kImportHierarchyEntryIndex = 0U;
constexpr std::uint32_t kImportHierarchyResourceIndex = 0U;
constexpr std::uint32_t kNameTestAssetCIndex = 7U;
constexpr std::uint32_t kNameGameTestIndex = 5U;
constexpr std::uint32_t kNameBlueprintIndex = 9U;
constexpr std::uint32_t kNameEnginePackageIndex = 8U;
constexpr std::uint32_t kNameDepPkgIndex = 16U;
constexpr const char* kTypeNameText = "TestAsset_C";
constexpr const char* kPackageNameText = "/Game/Test";
constexpr const char* kClassNameText = "Blueprint";
constexpr const char* kClassPackageNameText = "/Script/Engine";
constexpr std::uint32_t kExtraDependencyIndex = 0U;
constexpr const char* kExtraDependencyNameText = "DepPkg";
constexpr std::uint32_t kExpectedExtraDependencyFlags = 3U;
constexpr std::uint32_t kGatherableTextIndex = 0U;
constexpr const char* kMetadataValueText = "Value";
constexpr const char* kMetadataListText = "List";
constexpr const char* kMetadataAlphaText = "Alpha";
constexpr const char* kMetadataNestedText = "Nested";
constexpr const char* kMetadataNumberText = "Number";
constexpr const char* kMetadataNumberValueText = "42";
constexpr const char* kContextInfoKey = "Info";
constexpr const char* kContextInfoValue = "InfoVal";
constexpr const char* kContextKeyKey = "KeyMeta";
constexpr std::uint32_t kCustomVersionIndex = 2U;
constexpr std::int32_t kExpectedCustomVersionValue = 192;
constexpr const char* kRegisteredCustomVersionName = "FFortniteMainBranchObjectVersion";
constexpr const char* kSavedBranchName = "+++UE5+Release-5.9";
constexpr const char* kCompatibleBranchName = "+++UE5+Release-5.8";
constexpr std::uint32_t kRootMetadataEntryCount = 4U;
constexpr std::uint32_t kRootMetadataListElementCount = 2U;
constexpr std::size_t kMetadataPathMaxLength = 3U;
constexpr std::uint32_t kSavedViewKindCount = 4U;

bool view_is_ansi(const uasset_fstring_view& view, std::string_view text) {
    return view.form == UASSET_FSTRING_ANSI && view.units == text.size() && view.ansi != nullptr &&
           view.utf16 == nullptr && std::memcmp(view.ansi, text.data(), text.size()) == 0;
}

bool view_is_empty(const uasset_fstring_view& view) {
    return view.form == UASSET_FSTRING_EMPTY && view.units == 0U && view.ansi == nullptr &&
           view.utf16 == nullptr;
}

void check_import_type_resource_views(uasset_package* package, uasset_error& error) {
    uasset_fstring_view type_view{};
    uasset_fstring_view package_view{};
    uasset_fstring_view class_view{};
    uasset_fstring_view class_package_view{};
    CHECK(uasset_package_get_import_type_resource_views(
              package, kImportHierarchyEntryIndex, kImportHierarchyResourceIndex, &type_view,
              &package_view, &class_view, &class_package_view, &error) == UASSET_OK);
    CHECK(view_is_ansi(type_view, kTypeNameText));
    CHECK(view_is_ansi(package_view, kPackageNameText));
    CHECK(view_is_ansi(class_view, kClassNameText));
    CHECK(view_is_ansi(class_package_view, kClassPackageNameText));

    uasset_fstring_view type_name_view{};
    CHECK(uasset_package_get_name_view(package, kNameTestAssetCIndex, &type_name_view, &error) ==
          UASSET_OK);
    CHECK(type_view.ansi == type_name_view.ansi);
    uasset_fstring_view package_name_view{};
    CHECK(uasset_package_get_name_view(package, kNameGameTestIndex, &package_name_view, &error) ==
          UASSET_OK);
    CHECK(package_view.ansi == package_name_view.ansi);
    uasset_fstring_view class_name_view{};
    CHECK(uasset_package_get_name_view(package, kNameBlueprintIndex, &class_name_view, &error) ==
          UASSET_OK);
    CHECK(class_view.ansi == class_name_view.ansi);
    uasset_fstring_view class_package_name_view{};
    CHECK(uasset_package_get_name_view(package, kNameEnginePackageIndex, &class_package_name_view,
                                       &error) == UASSET_OK);
    CHECK(class_package_view.ansi == class_package_name_view.ansi);
}

void check_extra_dependency_views(uasset_package* package, uasset_error& error) {
    uasset_fstring_view name_view{};
    std::uint32_t flags = 0U;
    CHECK(uasset_package_get_asset_registry_extra_dependency_views(
              package, kExtraDependencyIndex, &name_view, &flags, &error) == UASSET_OK);
    CHECK(view_is_ansi(name_view, kExtraDependencyNameText));
    CHECK(flags == kExpectedExtraDependencyFlags);
    uasset_fstring_view name_table_view{};
    CHECK(uasset_package_get_name_view(package, kNameDepPkgIndex, &name_table_view, &error) ==
          UASSET_OK);
    CHECK(name_view.ansi == name_table_view.ansi);
}

void check_loc_metadata_views(uasset_package* package, uasset_error& error) {
    uasset_loc_metadata_value_info info{};
    uasset_fstring_view key_view{};
    uasset_fstring_view string_view{};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, nullptr, 0U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_OBJECT));
    CHECK(info.entry_count == kRootMetadataEntryCount);
    CHECK(view_is_empty(key_view));
    CHECK(view_is_empty(string_view));

    const std::uint32_t flag_path[1] = {0U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, flag_path, 1U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_BOOL));
    CHECK(info.bool_value != 0U);
    CHECK(view_is_ansi(key_view, "Flag"));
    CHECK(view_is_empty(string_view));

    const std::uint32_t name_path[1] = {1U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, name_path, 1U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_STRING));
    CHECK(view_is_ansi(key_view, "Name"));
    CHECK(view_is_ansi(string_view, kMetadataValueText));
    const uasset_fstring_view first_key_pointer = key_view;
    const uasset_fstring_view first_string_pointer = string_view;
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, name_path, 1U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(key_view.ansi == first_key_pointer.ansi);
    CHECK(string_view.ansi == first_string_pointer.ansi);

    const std::uint32_t list_path[1] = {2U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, list_path, 1U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_ARRAY));
    CHECK(info.element_count == kRootMetadataListElementCount);
    CHECK(view_is_ansi(key_view, kMetadataListText));
    CHECK(view_is_empty(string_view));

    const std::uint32_t alpha_path[2] = {2U, 0U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, alpha_path, 2U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_STRING));
    CHECK(view_is_empty(key_view));
    CHECK(view_is_ansi(string_view, kMetadataAlphaText));

    const std::uint32_t nested_path[kMetadataPathMaxLength] = {2U, 1U, 0U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, nested_path,
              static_cast<std::uint32_t>(kMetadataPathMaxLength), &info, &key_view, &string_view,
              &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_BOOL));
    CHECK(info.bool_value == 0U);
    CHECK(view_is_ansi(key_view, kMetadataNestedText));
    CHECK(view_is_empty(string_view));

    const std::uint32_t number_path[2] = {3U, 0U};
    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_SOURCE, number_path, 2U, &info,
              &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_STRING));
    CHECK(view_is_ansi(key_view, kMetadataNumberText));
    CHECK(view_is_ansi(string_view, kMetadataNumberValueText));

    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_CONTEXT_INFO, flag_path, 1U,
              &info, &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_STRING));
    CHECK(view_is_ansi(key_view, kContextInfoKey));
    CHECK(view_is_ansi(string_view, kContextInfoValue));

    CHECK(uasset_package_get_gatherable_text_metadata_views(
              package, kGatherableTextIndex, 0U, UASSET_LOC_METADATA_CONTEXT_KEY, flag_path, 1U,
              &info, &key_view, &string_view, &error) == UASSET_OK);
    CHECK(info.type == static_cast<std::int32_t>(UASSET_LOC_METADATA_KIND_BOOL));
    CHECK(info.bool_value != 0U);
    CHECK(view_is_ansi(key_view, kContextKeyKey));
    CHECK(view_is_empty(string_view));
}

void check_custom_version_views(uasset_package* package, uasset_error& error) {
    uasset_custom_version_info info{};
    uasset_fstring_view friendly_view{};
    uasset_fstring_view registered_view{};
    CHECK(uasset_package_get_custom_version_views(package, kCustomVersionIndex, &info,
                                                  &friendly_view, &registered_view,
                                                  &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.version == kExpectedCustomVersionValue);
    CHECK(info.has_friendly_name == 0U);
    CHECK(info.is_registered != 0U);
    CHECK(view_is_empty(friendly_view));
    CHECK(view_is_ansi(registered_view, kRegisteredCustomVersionName));

    uasset_custom_version_info second_info{};
    uasset_fstring_view second_friendly{};
    uasset_fstring_view second_registered{};
    CHECK(uasset_package_get_custom_version_views(package, kCustomVersionIndex, &second_info,
                                                  &second_friendly, &second_registered,
                                                  &error) == UASSET_OK);
    CHECK(second_registered.ansi == registered_view.ansi);
}

void check_engine_version_views(uasset_package* package, uasset_error& error) {
    const uasset_engine_version_kind kinds[kSavedViewKindCount] = {
        UASSET_ENGINE_VERSION_SAVED, UASSET_ENGINE_VERSION_COMPATIBLE,
        UASSET_ENGINE_VERSION_RAW_SAVED, UASSET_ENGINE_VERSION_RAW_COMPATIBLE};
    for (std::size_t index = 0U; index < kSavedViewKindCount; ++index) {
        uasset_engine_version_info info{};
        uasset_string branch{};
        CHECK(uasset_package_get_engine_version(package, kinds[index], &info, &branch, &error) ==
              UASSET_OK);
        const std::string expected = branch.data != nullptr ? branch.data : "";
        uasset_string_release(&branch);
        uasset_fstring_view view{};
        CHECK(uasset_package_get_engine_version_branch_view(package, kinds[index], &view, &error) ==
              UASSET_OK);
        if (expected.empty()) {
            CHECK(view_is_empty(view));
        } else {
            CHECK(view_is_ansi(view, expected));
        }
    }

    uasset_fstring_view saved_view{};
    CHECK(uasset_package_get_engine_version_branch_view(package, UASSET_ENGINE_VERSION_SAVED,
                                                        &saved_view, &error) == UASSET_OK);
    CHECK(view_is_ansi(saved_view, kSavedBranchName));
    uasset_fstring_view saved_again{};
    CHECK(uasset_package_get_engine_version_branch_view(package, UASSET_ENGINE_VERSION_SAVED,
                                                        &saved_again, &error) == UASSET_OK);
    CHECK(saved_view.ansi == saved_again.ansi);

    uasset_fstring_view compatible_view{};
    CHECK(uasset_package_get_engine_version_branch_view(package, UASSET_ENGINE_VERSION_COMPATIBLE,
                                                        &compatible_view, &error) == UASSET_OK);
    CHECK(view_is_ansi(compatible_view, kCompatibleBranchName));
}

void check_package(const std::vector<std::uint8_t>& bytes) {
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::cerr << "package open failed: " << error.message << "\n";
        return;
    }
    check_import_type_resource_views(package, error);
    check_extra_dependency_views(package, error);
    check_loc_metadata_views(package, error);
    check_custom_version_views(package, error);
    check_engine_version_views(package, error);
    uasset_package_release(package);
}

} // namespace

int main() {
    check_package(test_fixtures::build_metadata_rich_package());
    check_package(test_fixtures::build_metadata_rich_package_swapped());
    if (GFailures == 0) {
        std::cout << "[PASS] unit.metadata_string_views\n";
        return 0;
    }
    std::cerr << GFailures << " metadata string view check(s) failed\n";
    return 1;
}
