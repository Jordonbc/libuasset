// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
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

constexpr std::uint32_t kInvalidNameIndex = 0x7FFFFFFFU;
constexpr std::int32_t kOutOfRangePreloadDependency = 999;
constexpr std::int32_t kExpectedPreloadDependency = 2;
constexpr std::uint32_t kExpectedSoftReferenceNameIndex = 16U;
constexpr std::uint32_t kExpectedSoftReferenceNumber = 0U;
constexpr const char* kExpectedSoftReferenceName = "DepPkg";
constexpr std::uint32_t kExpectedSoftReferenceCount = 1U;
constexpr std::uint32_t kExpectedPreloadDependencyCount = 1U;
constexpr std::uint32_t kExpectedNameCount = 24U;
constexpr std::uint32_t kExpectedImportCount = 6U;
constexpr std::uint32_t kExpectedExportCount = 2U;
constexpr std::uint32_t kExpectedSoftPathCount = 1U;
constexpr std::uint32_t kExpectedSearchableEntryCount = 1U;
constexpr std::uint32_t kExpectedImportTypeHierarchyCount = 1U;
constexpr std::uint32_t kExpectedHierarchyResourceCount = 1U;
constexpr std::int32_t kExpectedHierarchyPackageIndex = 2;
constexpr std::int32_t kExpectedSoftPathPackageNameIndex = 5;
constexpr std::int32_t kExpectedSoftPathAssetNameIndex = 6;
constexpr std::int32_t kExpectedSearchableNameIndex = 17;
constexpr std::int32_t kExpectedHierarchyTypeNameIndex = 7;
constexpr std::int32_t kExpectedHierarchyClassPackageIndex = 8;
constexpr std::int32_t kExpectedHierarchyClassNameIndex = 9;
constexpr const char* kExpectedSoftPathSubPath = "Sub/Path";
constexpr const char* kExpectedSearchableNameText = "SearchableName";
constexpr const char* kExpectedHierarchyTypeText = "TestAsset_C";
constexpr const char* kExpectedHierarchyPackageText = "/Game/Test";
constexpr const char* kExpectedHierarchyClassText = "Blueprint";
constexpr const char* kExpectedHierarchyClassPackageText = "/Script/Engine";
constexpr std::uint32_t kExpectedGatherableCount = 1U;
constexpr std::uint32_t kExpectedGatherableContextCount = 1U;
constexpr std::uint32_t kExpectedGatherableSourceMetadataEntries = 4U;
constexpr std::uint32_t kExpectedMetadataObjectCount = 1U;
constexpr std::uint32_t kExpectedMetadataRootCount = 1U;
constexpr std::uint32_t kExpectedMetadataTagCount = 1U;
constexpr const char* kExpectedGatherableNamespace = "TestNS";
constexpr const char* kExpectedGatherableSource = "Hello %s";
constexpr const char* kExpectedGatherableKey = "KeyA";
constexpr const char* kExpectedGatherableSite = "SiteA";
constexpr const char* kExpectedMetadataPath = "/Game/Test.TestAsset:Sub/Path";
constexpr const char* kExpectedMetadataTagKey = "MetaTagKey";
constexpr const char* kExpectedMetadataTagValue = "MetaVal";
constexpr const char* kExpectedMetadataRootKey = "RootKey";
constexpr const char* kExpectedMetadataRootValue = "RootVal";
constexpr std::uint32_t kGatherableMetadataEntryLimit = 3U;
constexpr std::uint32_t kSectionEntryLimit = 24U;
constexpr std::int32_t kMetadataOverLimitObjectCount = 25;

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        bytes[offset + shift / 8U] = static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    }
}

void patch_i32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int32_t value) {
    patch_u32(bytes, offset, static_cast<std::uint32_t>(value));
}

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

void check_selected_gatherable(uasset_package_inspection* inspection, uasset_error& error) {
    CHECK(uasset_package_inspection_gatherable_text_count(inspection) == kExpectedGatherableCount);
    uasset_gatherable_text_info text_info{};
    uasset_string namespace_name{};
    uasset_string source_string{};
    CHECK(uasset_package_inspection_get_gatherable_text(inspection, 0U, &text_info, &namespace_name,
                                                        &source_string, &error) == UASSET_OK);
    CHECK(text_info.struct_size == static_cast<std::uint32_t>(sizeof(text_info)));
    CHECK(text_info.context_count == kExpectedGatherableContextCount);
    CHECK(text_info.source_metadata_entry_count == kExpectedGatherableSourceMetadataEntries);
    CHECK(take_string(namespace_name) == kExpectedGatherableNamespace);
    CHECK(take_string(source_string) == kExpectedGatherableSource);

    uasset_gatherable_text_context_info context_info{};
    uasset_string key_name{};
    uasset_string site_description{};
    uasset_string dev_notes{};
    CHECK(uasset_package_inspection_get_gatherable_text_context(inspection, 0U, 0U, &context_info,
                                                                &key_name, &site_description,
                                                                &dev_notes, &error) == UASSET_OK);
    CHECK(context_info.struct_size == static_cast<std::uint32_t>(sizeof(context_info)));
    CHECK(context_info.is_editor_only == 0U && context_info.is_optional != 0U &&
          context_info.has_dev_notes == 0U);
    CHECK(context_info.info_metadata_entry_count == 1U &&
          context_info.key_metadata_entry_count == 1U);
    CHECK(take_string(key_name) == kExpectedGatherableKey);
    CHECK(take_string(site_description) == kExpectedGatherableSite);
    CHECK(take_string(dev_notes).empty());
}

void check_selected_metadata(uasset_package_inspection* inspection, uasset_error& error) {
    CHECK(uasset_package_inspection_metadata_object_count(inspection) ==
          kExpectedMetadataObjectCount);
    uasset_string object_path{};
    std::uint32_t tag_count = 0U;
    CHECK(uasset_package_inspection_get_metadata_object(inspection, 0U, &object_path, &tag_count,
                                                        &error) == UASSET_OK);
    CHECK(take_string(object_path) == kExpectedMetadataPath);
    CHECK(tag_count == kExpectedMetadataTagCount);
    uasset_string tag_key{};
    uasset_string tag_value{};
    CHECK(uasset_package_inspection_get_metadata_object_tag(inspection, 0U, 0U, &tag_key,
                                                            &tag_value, &error) == UASSET_OK);
    CHECK(take_string(tag_key) == kExpectedMetadataTagKey);
    CHECK(take_string(tag_value) == kExpectedMetadataTagValue);
    CHECK(uasset_package_inspection_metadata_root_count(inspection) == kExpectedMetadataRootCount);
    uasset_string root_key{};
    uasset_string root_value{};
    CHECK(uasset_package_inspection_get_metadata_root(inspection, 0U, &root_key, &root_value,
                                                      &error) == UASSET_OK);
    CHECK(take_string(root_key) == kExpectedMetadataRootKey);
    CHECK(take_string(root_value) == kExpectedMetadataRootValue);
}

bool find_section(uasset_package* package, const char* wanted, uasset_section_info& out) {
    const std::uint32_t count = uasset_package_section_count(package);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_string name{};
        uasset_section_info info{};
        uasset_error error{};
        if (uasset_package_get_section(package, index, &name, &info, &error) != UASSET_OK) {
            return false;
        }
        const bool match = name.data != nullptr && std::string(name.data) == wanted;
        uasset_string_release(&name);
        if (match) {
            out = info;
            return true;
        }
    }
    return false;
}

void test_selected_values() {
    const std::vector<std::uint8_t> package = test_fixtures::build_metadata_rich_package();
    uasset_error error{};

    uasset_package_inspection* soft = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES), nullptr, &error);
    CHECK(soft != nullptr);
    if (soft != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(soft, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES));
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES |
                                         UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES));
        CHECK(summary.soft_package_reference_count == kExpectedSoftReferenceCount);
        CHECK(summary.preload_dependency_count ==
              static_cast<std::int32_t>(kExpectedPreloadDependencyCount));
        CHECK(uasset_package_inspection_name_count(soft) == kExpectedNameCount);
        CHECK(uasset_package_inspection_soft_package_reference_count(soft) ==
              kExpectedSoftReferenceCount);
        CHECK(uasset_package_inspection_preload_dependency_count(soft) == 0U);
        uasset_name_ref reference{};
        CHECK(uasset_package_inspection_get_soft_package_reference(soft, 0U, &reference, &error) ==
              UASSET_OK);
        CHECK(reference.index == static_cast<std::int32_t>(kExpectedSoftReferenceNameIndex));
        CHECK(reference.number == static_cast<std::int32_t>(kExpectedSoftReferenceNumber));
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(soft, kExpectedSoftReferenceNameIndex, &name,
                                                 &error) == UASSET_OK);
        CHECK(name.data != nullptr && std::string(name.data) == kExpectedSoftReferenceName);
        uasset_string_release(&name);
        std::int32_t dependency = 99;
        CHECK(uasset_package_inspection_get_preload_dependency(soft, 0U, &dependency, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(dependency == 99);
        uasset_package_inspection_release(soft);
    }

    uasset_package_inspection* preload = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES), nullptr, &error);
    CHECK(preload != nullptr);
    if (preload != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(preload, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES));
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES));
        CHECK(summary.preload_dependency_count ==
              static_cast<std::int32_t>(kExpectedPreloadDependencyCount));
        CHECK(uasset_package_inspection_name_count(preload) == 0U);
        CHECK(uasset_package_inspection_soft_package_reference_count(preload) == 0U);
        CHECK(uasset_package_inspection_preload_dependency_count(preload) ==
              kExpectedPreloadDependencyCount);
        std::int32_t dependency = 0;
        CHECK(uasset_package_inspection_get_preload_dependency(preload, 0U, &dependency, &error) ==
              UASSET_OK);
        CHECK(dependency == kExpectedPreloadDependency);
        uasset_name_ref reference{};
        CHECK(uasset_package_inspection_get_soft_package_reference(
                  preload, 0U, &reference, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_inspection_release(preload);
    }

    uasset_package_inspection* soft_paths = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS), nullptr, &error);
    CHECK(soft_paths != nullptr);
    if (soft_paths != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(soft_paths, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS));
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES |
                                         UASSET_INSPECTION_SOFT_OBJECT_PATHS));
        CHECK(summary.soft_object_path_count == kExpectedSoftPathCount);
        CHECK(uasset_package_inspection_name_count(soft_paths) == kExpectedNameCount);
        CHECK(uasset_package_inspection_soft_object_path_count(soft_paths) ==
              kExpectedSoftPathCount);
        uasset_inspection_soft_object_path_info info{};
        uasset_string sub_path{};
        uasset_string legacy_sub_path{};
        uasset_string legacy_full_path{};
        CHECK(uasset_package_inspection_get_soft_object_path(soft_paths, 0U, &info, &sub_path,
                                                             &legacy_sub_path, &legacy_full_path,
                                                             &error) == UASSET_OK);
        CHECK(info.struct_size == sizeof(info));
        CHECK(info.variant ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PATH_MODERN_DIRECT));
        CHECK(info.package_name.index == kExpectedSoftPathPackageNameIndex);
        CHECK(info.asset_name.index == kExpectedSoftPathAssetNameIndex);
        CHECK(info.has_legacy_raw_sub_path_wire == 0U);
        CHECK(sub_path.data != nullptr && std::string(sub_path.data) == kExpectedSoftPathSubPath);
        CHECK(legacy_sub_path.data == nullptr || legacy_sub_path.length == 0U);
        CHECK(legacy_full_path.data == nullptr || legacy_full_path.length == 0U);
        uasset_string_release(&sub_path);
        uasset_string_release(&legacy_sub_path);
        uasset_string_release(&legacy_full_path);
        CHECK(uasset_package_inspection_searchable_name_entry_count(soft_paths) == 0U);
        CHECK(uasset_package_inspection_import_type_hierarchy_count(soft_paths) == 0U);
        uasset_package_inspection_release(soft_paths);
    }

    uasset_package_inspection* searchable = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_SEARCHABLE_NAMES), nullptr, &error);
    CHECK(searchable != nullptr);
    if (searchable != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(searchable, &summary, &error) == UASSET_OK);
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES |
                                         UASSET_INSPECTION_SEARCHABLE_NAMES));
        CHECK(uasset_package_inspection_searchable_name_entry_count(searchable) ==
              kExpectedSearchableEntryCount);
        int32_t entry_package_index = 0;
        uint32_t entry_name_count = 0U;
        CHECK(uasset_package_inspection_get_searchable_name_entry(
                  searchable, 0U, &entry_package_index, &entry_name_count, &error) == UASSET_OK);
        CHECK(entry_package_index == kExpectedHierarchyPackageIndex);
        CHECK(entry_name_count == 1U);
        uasset_string name{};
        CHECK(uasset_package_inspection_get_searchable_name(searchable, 0U, 0U, &name, &error) ==
              UASSET_OK);
        CHECK(name.data != nullptr && std::string(name.data) == kExpectedSearchableNameText);
        uasset_string_release(&name);
        CHECK(uasset_package_inspection_get_name(
                  searchable, static_cast<std::uint32_t>(kExpectedSearchableNameIndex), &name,
                  &error) == UASSET_OK);
        CHECK(name.data != nullptr && std::string(name.data) == kExpectedSearchableNameText);
        uasset_string_release(&name);
        uasset_package_inspection_release(searchable);
    }

    uasset_package_inspection* hierarchies = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES), nullptr, &error);
    CHECK(hierarchies != nullptr);
    if (hierarchies != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(hierarchies, &summary, &error) == UASSET_OK);
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES |
                                         UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES));
        CHECK(summary.import_type_hierarchy_count == kExpectedImportTypeHierarchyCount);
        CHECK(uasset_package_inspection_import_type_hierarchy_count(hierarchies) ==
              kExpectedImportTypeHierarchyCount);
        int32_t hierarchy_package_index = 0;
        uint32_t super_type_count = 0U;
        CHECK(uasset_package_inspection_get_import_type_hierarchy_entry(
                  hierarchies, 0U, &hierarchy_package_index, &super_type_count, &error) ==
              UASSET_OK);
        CHECK(hierarchy_package_index == kExpectedHierarchyPackageIndex);
        CHECK(super_type_count == kExpectedHierarchyResourceCount);
        uasset_inspection_import_type_resource_info resource_info{};
        uasset_string type_name{};
        uasset_string package_name{};
        uasset_string class_name{};
        uasset_string class_package_name{};
        CHECK(uasset_package_inspection_get_import_type_resource(
                  hierarchies, 0U, 0U, &resource_info, &type_name, &package_name, &class_name,
                  &class_package_name, &error) == UASSET_OK);
        CHECK(resource_info.struct_size == sizeof(resource_info));
        CHECK(resource_info.type_name.index == kExpectedHierarchyTypeNameIndex);
        CHECK(resource_info.package_name.index == kExpectedSoftPathPackageNameIndex);
        CHECK(resource_info.class_name.index == kExpectedHierarchyClassNameIndex);
        CHECK(resource_info.class_package_name.index == kExpectedHierarchyClassPackageIndex);
        CHECK(type_name.data != nullptr &&
              std::string(type_name.data) == kExpectedHierarchyTypeText);
        CHECK(package_name.data != nullptr &&
              std::string(package_name.data) == kExpectedHierarchyPackageText);
        CHECK(class_name.data != nullptr &&
              std::string(class_name.data) == kExpectedHierarchyClassText);
        CHECK(class_package_name.data != nullptr &&
              std::string(class_package_name.data) == kExpectedHierarchyClassPackageText);
        uasset_string_release(&type_name);
        uasset_string_release(&package_name);
        uasset_string_release(&class_name);
        uasset_string_release(&class_package_name);
        uasset_package_inspection_release(hierarchies);
    }

    uasset_package_inspection* gatherable = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT), nullptr, &error);
    CHECK(gatherable != nullptr);
    if (gatherable != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(gatherable, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT));
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT));
        CHECK(summary.gatherable_text_count == kExpectedGatherableCount);
        CHECK(uasset_package_inspection_name_count(gatherable) == 0U);
        check_selected_gatherable(gatherable, error);
        uasset_package_inspection_release(gatherable);
    }

    uasset_package_inspection* metadata = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA), nullptr, &error);
    CHECK(metadata != nullptr);
    if (metadata != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(metadata, &summary, &error) == UASSET_OK);
        CHECK(summary.requested_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA));
        CHECK(summary.loaded_sections ==
              static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES |
                                         UASSET_INSPECTION_SOFT_OBJECT_PATHS |
                                         UASSET_INSPECTION_PACKAGE_METADATA));
        CHECK(summary.has_package_metadata == 1U);
        CHECK(uasset_package_inspection_name_count(metadata) == kExpectedNameCount);
        CHECK(uasset_package_inspection_soft_object_path_count(metadata) == kExpectedSoftPathCount);
        check_selected_metadata(metadata, error);
        uasset_package_inspection_release(metadata);
    }

    uasset_package_inspection* all = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &error);
    CHECK(all != nullptr);
    if (all != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(all, &summary, &error) == UASSET_OK);
        CHECK(summary.loaded_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_ALL));
        CHECK(summary.name_count == kExpectedNameCount);
        CHECK(summary.import_count == kExpectedImportCount);
        CHECK(summary.export_count == kExpectedExportCount);
        CHECK(summary.soft_object_path_count == kExpectedSoftPathCount);
        CHECK(summary.import_type_hierarchy_count == kExpectedImportTypeHierarchyCount);
        CHECK(uasset_package_inspection_preload_dependency_count(all) ==
              kExpectedPreloadDependencyCount);
        CHECK(uasset_package_inspection_soft_package_reference_count(all) ==
              kExpectedSoftReferenceCount);
        CHECK(uasset_package_inspection_soft_object_path_count(all) == kExpectedSoftPathCount);
        CHECK(uasset_package_inspection_searchable_name_entry_count(all) ==
              kExpectedSearchableEntryCount);
        CHECK(uasset_package_inspection_import_type_hierarchy_count(all) ==
              kExpectedImportTypeHierarchyCount);
        check_selected_gatherable(all, error);
        check_selected_metadata(all, error);
        uasset_package_inspection_release(all);
    }
}

void test_selected_unselected_failures() {
    const std::vector<std::uint8_t> base = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    uasset_package* full = uasset_package_open_memory(base.data(), base.size(), nullptr, &error);
    CHECK(full != nullptr);
    if (full == nullptr) {
        return;
    }
    uasset_section_info soft_section{};
    uasset_section_info preload_section{};
    uasset_section_info soft_path_section{};
    uasset_section_info searchable_section{};
    uasset_section_info hierarchy_section{};
    uasset_section_info gatherable_section{};
    uasset_section_info metadata_section{};
    CHECK(find_section(full, "soft package references", soft_section));
    CHECK(find_section(full, "preload dependencies", preload_section));
    CHECK(find_section(full, "soft object paths", soft_path_section));
    CHECK(find_section(full, "searchable names", searchable_section));
    CHECK(find_section(full, "import type hierarchies", hierarchy_section));
    CHECK(find_section(full, "gatherable text", gatherable_section));
    CHECK(find_section(full, "package metadata", metadata_section));
    CHECK(soft_section.present && soft_section.size >= 8U);
    CHECK(preload_section.present && preload_section.size >= 4U);
    CHECK(soft_path_section.present && soft_path_section.size >= 12U);
    CHECK(searchable_section.present && searchable_section.size >= 12U);
    CHECK(hierarchy_section.present && hierarchy_section.size >= 40U);
    CHECK(gatherable_section.present && gatherable_section.size >= 30U);
    CHECK(metadata_section.present && metadata_section.size >= 16U);
    uasset_package_release(full);

    std::vector<std::uint8_t> bad_soft = base;
    patch_u32(bad_soft, soft_section.offset, kInvalidNameIndex);
    uasset_package_inspection* skipped_soft = uasset_package_inspection_open_memory(
        bad_soft.data(), bad_soft.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES), nullptr, &error);
    CHECK(skipped_soft != nullptr);
    if (skipped_soft != nullptr) {
        std::int32_t dependency = 0;
        CHECK(uasset_package_inspection_get_preload_dependency(skipped_soft, 0U, &dependency,
                                                               &error) == UASSET_OK);
        CHECK(dependency == kExpectedPreloadDependency);
        CHECK(uasset_package_inspection_soft_package_reference_count(skipped_soft) == 0U);
        uasset_package_inspection_release(skipped_soft);
    }
    uasset_package_inspection* exports_with_bad_soft = uasset_package_inspection_open_memory(
        bad_soft.data(), bad_soft.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_EXPORTS),
        nullptr, &error);
    CHECK(exports_with_bad_soft != nullptr);
    if (exports_with_bad_soft != nullptr) {
        CHECK(uasset_package_inspection_soft_package_reference_count(exports_with_bad_soft) == 0U);
        uasset_package_inspection_release(exports_with_bad_soft);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_soft.data(), bad_soft.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_preload = base;
    patch_i32(bad_preload, preload_section.offset, kOutOfRangePreloadDependency);
    uasset_package_inspection* soft_with_bad_preload = uasset_package_inspection_open_memory(
        bad_preload.data(), bad_preload.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES), nullptr, &error);
    CHECK(soft_with_bad_preload != nullptr);
    if (soft_with_bad_preload != nullptr) {
        uasset_name_ref reference{};
        CHECK(uasset_package_inspection_get_soft_package_reference(
                  soft_with_bad_preload, 0U, &reference, &error) == UASSET_OK);
        CHECK(reference.index == static_cast<std::int32_t>(kExpectedSoftReferenceNameIndex));
        CHECK(uasset_package_inspection_preload_dependency_count(soft_with_bad_preload) == 0U);
        uasset_package_inspection_release(soft_with_bad_preload);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_preload.data(), bad_preload.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_preload.data(), bad_preload.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_EXPORTS), nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);

    std::vector<std::uint8_t> bad_soft_path = base;
    patch_u32(bad_soft_path, soft_path_section.offset, kInvalidNameIndex);
    uasset_package_inspection* searchable_with_bad_soft_path =
        uasset_package_inspection_open_memory(
            bad_soft_path.data(), bad_soft_path.size(),
            static_cast<std::uint32_t>(UASSET_INSPECTION_SEARCHABLE_NAMES), nullptr, &error);
    CHECK(searchable_with_bad_soft_path != nullptr);
    if (searchable_with_bad_soft_path != nullptr) {
        CHECK(uasset_package_inspection_searchable_name_entry_count(
                  searchable_with_bad_soft_path) == kExpectedSearchableEntryCount);
        CHECK(uasset_package_inspection_soft_object_path_count(searchable_with_bad_soft_path) ==
              0U);
        uasset_package_inspection_release(searchable_with_bad_soft_path);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_soft_path.data(), bad_soft_path.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_soft_path.data(), bad_soft_path.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_searchable = base;
    patch_u32(bad_searchable, searchable_section.offset + 4U,
              static_cast<std::uint32_t>(kOutOfRangePreloadDependency));
    uasset_package_inspection* soft_paths_with_bad_searchable =
        uasset_package_inspection_open_memory(
            bad_searchable.data(), bad_searchable.size(),
            static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_OBJECT_PATHS), nullptr, &error);
    CHECK(soft_paths_with_bad_searchable != nullptr);
    if (soft_paths_with_bad_searchable != nullptr) {
        CHECK(uasset_package_inspection_soft_object_path_count(soft_paths_with_bad_searchable) ==
              kExpectedSoftPathCount);
        CHECK(uasset_package_inspection_searchable_name_entry_count(
                  soft_paths_with_bad_searchable) == 0U);
        uasset_package_inspection_release(soft_paths_with_bad_searchable);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_searchable.data(), bad_searchable.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_SEARCHABLE_NAMES), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_hierarchy = base;
    patch_u32(bad_hierarchy, hierarchy_section.offset + 4U,
              static_cast<std::uint32_t>(kOutOfRangePreloadDependency));
    uasset_package_inspection* searchable_with_bad_hierarchy =
        uasset_package_inspection_open_memory(
            bad_hierarchy.data(), bad_hierarchy.size(),
            static_cast<std::uint32_t>(UASSET_INSPECTION_SEARCHABLE_NAMES), nullptr, &error);
    CHECK(searchable_with_bad_hierarchy != nullptr);
    if (searchable_with_bad_hierarchy != nullptr) {
        CHECK(uasset_package_inspection_searchable_name_entry_count(
                  searchable_with_bad_hierarchy) == kExpectedSearchableEntryCount);
        CHECK(uasset_package_inspection_import_type_hierarchy_count(
                  searchable_with_bad_hierarchy) == 0U);
        uasset_package_inspection_release(searchable_with_bad_hierarchy);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_hierarchy.data(), bad_hierarchy.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_gatherable = base;
    patch_u32(bad_gatherable, gatherable_section.offset, 0x7FFFFFFFU);
    uasset_package_inspection* metadata_with_bad_gatherable = uasset_package_inspection_open_memory(
        bad_gatherable.data(), bad_gatherable.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA), nullptr, &error);
    CHECK(metadata_with_bad_gatherable != nullptr);
    if (metadata_with_bad_gatherable != nullptr) {
        CHECK(uasset_package_inspection_gatherable_text_count(metadata_with_bad_gatherable) == 0U);
        check_selected_metadata(metadata_with_bad_gatherable, error);
        uasset_package_inspection_release(metadata_with_bad_gatherable);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_gatherable.data(), bad_gatherable.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_metadata = base;
    patch_i32(bad_metadata, metadata_section.offset, -1);
    uasset_package_inspection* gatherable_with_bad_metadata = uasset_package_inspection_open_memory(
        bad_metadata.data(), bad_metadata.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT), nullptr, &error);
    CHECK(gatherable_with_bad_metadata != nullptr);
    if (gatherable_with_bad_metadata != nullptr) {
        CHECK(uasset_package_inspection_metadata_object_count(gatherable_with_bad_metadata) == 0U);
        check_selected_gatherable(gatherable_with_bad_metadata, error);
        uasset_package_inspection_release(gatherable_with_bad_metadata);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              bad_metadata.data(), bad_metadata.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA), nullptr,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_metadata_entries = kGatherableMetadataEntryLimit;
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              base.data(), base.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_GATHERABLE_TEXT), &limits,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> over_limit_metadata = base;
    patch_i32(over_limit_metadata, metadata_section.offset, kMetadataOverLimitObjectCount);
    uasset_parse_limits_init(&limits);
    limits.max_section_entries = kSectionEntryLimit;
    uasset_package_inspection* names_with_over_limit_metadata =
        uasset_package_inspection_open_memory(
            over_limit_metadata.data(), over_limit_metadata.size(),
            static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES), &limits, &error);
    CHECK(names_with_over_limit_metadata != nullptr);
    if (names_with_over_limit_metadata != nullptr) {
        CHECK(uasset_package_inspection_metadata_object_count(names_with_over_limit_metadata) ==
              0U);
        uasset_package_inspection_release(names_with_over_limit_metadata);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(
              over_limit_metadata.data(), over_limit_metadata.size(),
              static_cast<std::uint32_t>(UASSET_INSPECTION_PACKAGE_METADATA), &limits,
              &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);
}

void test_invalid_arguments() {
    const std::vector<std::uint8_t> package = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        package.data(), package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_PRELOAD_DEPENDENCIES), nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    CHECK(uasset_package_inspection_preload_dependency_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_soft_package_reference_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_soft_object_path_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_searchable_name_entry_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_import_type_hierarchy_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_get_preload_dependency(nullptr, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_get_preload_dependency(inspection, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_get_soft_package_reference(nullptr, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_get_soft_package_reference(inspection, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_inspection_soft_object_path_info path_info{};
    uasset_string sub_path{};
    uasset_string legacy_sub_path{};
    uasset_string legacy_full_path{};
    CHECK(uasset_package_inspection_get_soft_object_path(inspection, 0U, &path_info, &sub_path,
                                                         &legacy_sub_path, &legacy_full_path,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::string(error.message).find("was not loaded") != std::string::npos);
    int32_t package_index = 0;
    uint32_t name_count = 0U;
    CHECK(uasset_package_inspection_get_searchable_name_entry(inspection, 0U, &package_index,
                                                              &name_count, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string name{};
    CHECK(uasset_package_inspection_get_searchable_name(inspection, 0U, 0U, &name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uint32_t super_count = 0U;
    CHECK(uasset_package_inspection_get_import_type_hierarchy_entry(inspection, 0U, &package_index,
                                                                    &super_count, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_inspection_import_type_resource_info resource_info{};
    uasset_string type_name{};
    uasset_string package_name{};
    uasset_string class_name{};
    uasset_string class_package_name{};
    CHECK(uasset_package_inspection_get_import_type_resource(
              inspection, 0U, 0U, &resource_info, &type_name, &package_name, &class_name,
              &class_package_name, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_gatherable_text_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_metadata_object_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_metadata_root_count(nullptr) == 0U);
    uasset_gatherable_text_info text_info{};
    uasset_string text_a{};
    uasset_string text_b{};
    CHECK(uasset_package_inspection_get_gatherable_text(inspection, 0U, &text_info, &text_a,
                                                        &text_b,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string object_path{};
    uint32_t tag_count = 0U;
    CHECK(uasset_package_inspection_get_metadata_object(inspection, 0U, &object_path, &tag_count,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_inspection_release(inspection);
}

void test_swapped_selection() {
    const std::vector<std::uint8_t> swapped = test_fixtures::build_metadata_rich_package_swapped();
    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        swapped.data(), swapped.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_ALL), nullptr,
        &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        std::cerr << "swapped inspection failed: " << error.message << "\n";
        return;
    }
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    CHECK(summary.byte_swapped == 1U);
    CHECK(summary.soft_object_path_count == kExpectedSoftPathCount);
    CHECK(summary.import_type_hierarchy_count == kExpectedImportTypeHierarchyCount);
    uasset_inspection_soft_object_path_info path_info{};
    uasset_string sub_path{};
    uasset_string legacy_sub_path{};
    uasset_string legacy_full_path{};
    CHECK(uasset_package_inspection_get_soft_object_path(inspection, 0U, &path_info, &sub_path,
                                                         &legacy_sub_path, &legacy_full_path,
                                                         &error) == UASSET_OK);
    CHECK(path_info.variant ==
          static_cast<std::uint32_t>(UASSET_INSPECTION_SOFT_PATH_MODERN_DIRECT));
    CHECK(sub_path.data != nullptr && std::string(sub_path.data) == kExpectedSoftPathSubPath);
    uasset_string_release(&sub_path);
    uasset_string_release(&legacy_sub_path);
    uasset_string_release(&legacy_full_path);
    uasset_string searchable{};
    CHECK(uasset_package_inspection_get_searchable_name(inspection, 0U, 0U, &searchable, &error) ==
          UASSET_OK);
    CHECK(searchable.data != nullptr &&
          std::string(searchable.data) == kExpectedSearchableNameText);
    uasset_string_release(&searchable);
    int32_t package_index = 0;
    uint32_t resource_count = 0U;
    CHECK(uasset_package_inspection_get_import_type_hierarchy_entry(
              inspection, 0U, &package_index, &resource_count, &error) == UASSET_OK);
    CHECK(package_index == kExpectedHierarchyPackageIndex &&
          resource_count == kExpectedHierarchyResourceCount);
    check_selected_gatherable(inspection, error);
    check_selected_metadata(inspection, error);
    uasset_package_inspection_release(inspection);
}

} // namespace

int main() {
    test_selected_values();
    test_selected_unselected_failures();
    test_invalid_arguments();
    test_swapped_selection();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.section_inspection_tables\n";
        return 0;
    }
    std::cerr << GFailures << " section inspection table check(s) failed\n";
    return 1;
}
