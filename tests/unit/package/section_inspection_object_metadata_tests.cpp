// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "format/binary_types.h"
#include "package/package_metadata_resolution.h"
#include "package/package_object_view.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageHandle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using InspectionHandle =
    std::unique_ptr<uasset_package_inspection, decltype(&uasset_package_inspection_release)>;

constexpr std::uint32_t kAllSections = static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);
constexpr std::uint32_t kImportsOnly = static_cast<std::uint32_t>(UASSET_INSPECTION_IMPORTS);
constexpr std::uint32_t kExportsOnly = static_cast<std::uint32_t>(UASSET_INSPECTION_EXPORTS);
constexpr std::uint32_t kNamesOnly = static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES);
constexpr std::uint32_t kSectionsAll = static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);

const char* const GNames[] = {
    "None",  "/Script/CoreUObject", "Class", "Object",    "Package", "/Script/Engine", "Actor",
    "Asset", "LocalClass",          "Outer", "SubObject", "Num",
};
constexpr std::int32_t kNone = 0;
constexpr std::int32_t kCore = 1;
constexpr std::int32_t kClass = 2;
constexpr std::int32_t kObject = 3;
constexpr std::int32_t kPackage = 4;
constexpr std::int32_t kEngine = 5;
constexpr std::int32_t kActor = 6;
constexpr std::int32_t kAsset = 7;
constexpr std::int32_t kLocalClass = 8;
constexpr std::int32_t kOuter = 9;
constexpr std::int32_t kSubObject = 10;
constexpr std::int32_t kNum = 11;
constexpr std::size_t kNameCount = sizeof(GNames) / sizeof(GNames[0]);

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

/** Collects semantic outputs for one inspection metadata query. */
struct QueryResult {
    uasset_status status = static_cast<uasset_status>(UASSET_ERROR_INTERNAL);
    uasset_object_metadata metadata{};
    uasset_inspection_object_resolution resolution{};
    uasset_error error{};
    std::string name;
    std::string path;
    std::string class_path;
    std::string class_name;
};

QueryResult query_inspection(const uasset_package_inspection* inspection, uasset_object_kind kind,
                             std::uint32_t index, const char* hint = nullptr) {
    QueryResult result;
    std::memset(&result.error, 0x5A, sizeof(result.error));
    result.status = uasset_package_inspection_get_object_metadata(
        inspection, kind, index, hint, &result.metadata, &result.resolution, &result.error);
    if (result.status == UASSET_OK) {
        result.name = take_string(result.metadata.name);
        result.path = take_string(result.metadata.path);
        result.class_path = take_string(result.metadata.class_path);
        result.class_name = take_string(result.resolution.class_name);
    }
    return result;
}

InspectionHandle open_inspection(const std::vector<std::uint8_t>& bytes, std::uint32_t sections) {
    uasset_error error{};
    uasset_package_inspection* raw = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), sections, nullptr, &error);
    if (raw == nullptr) {
        std::cerr << "inspection open failed: " << error.message << "\n";
    }
    return InspectionHandle(raw, uasset_package_inspection_release);
}

uasset_name_ref ref(std::int32_t index, std::int32_t number = 0) {
    uasset_name_ref value{};
    value.index = index;
    value.number = number;
    return value;
}

/** Builds one programmatic package serialized to uncooked bytes. */
uasset_package* create_package(const char* package_name) {
    uasset_error error{};
    uasset_package* package = uasset_package_create(&error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::cerr << "package create failed: " << error.message << "\n";
        return nullptr;
    }
    for (const char* name : GNames) {
        std::uint32_t index = 0U;
        CHECK(uasset_package_add_name(package, name, &index, nullptr) == UASSET_OK);
    }
    if (package_name != nullptr) {
        const libuasset::ValueResult<libuasset::FString> parsed =
            libuasset::FString::from_utf8(package_name);
        CHECK(parsed.has_value());
        package->package.summary.package_name = *parsed;
    }
    return package;
}

std::int32_t add_import(uasset_package* package, uasset_name_ref class_package,
                        uasset_name_ref class_name, uasset_name_ref object_name,
                        std::int32_t outer_index = 0) {
    uasset_import_info info{};
    info.class_package = class_package;
    info.class_name = class_name;
    info.object_name = object_name;
    info.outer_index = outer_index;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(package, &info, &index, nullptr) == UASSET_OK);
    return -static_cast<std::int32_t>(index) - 1;
}

std::int32_t add_export(uasset_package* package, std::int32_t class_index,
                        uasset_name_ref object_name, std::int32_t outer_index = 0,
                        bool is_asset = false) {
    uasset_export_info info{};
    info.class_index = class_index;
    info.object_name = object_name;
    info.outer_index = outer_index;
    info.is_asset = is_asset ? 1U : 0U;
    info.first_export_dependency = -1;
    const std::uint8_t payload = 0U;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(package, &info, &payload, 1U, &index, nullptr) == UASSET_OK);
    return static_cast<std::int32_t>(index) + 1;
}

std::vector<std::uint8_t> write_package(uasset_package* package) {
    uasset_write_options options{};
    uasset_write_options_init(&options);
    options.verify_after_write = 0U;
    options.verify_saved_hash = 0U;
    uasset_error error{};
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, &options, &bytes, &size, &error);
    CHECK(status == UASSET_OK);
    if (status != UASSET_OK) {
        std::cerr << "write failed: " << error.message << "\n";
        return {};
    }
    std::vector<std::uint8_t> result(bytes, bytes + size);
    uasset_buffer_release(bytes);
    return result;
}

/**
 * Builds the semantic fixture with no serialized summary package name.
 *
 * Programmatic package writes normalize the summary package name to empty, so
 * export paths use the package_path_hint fallback.
 */
std::vector<std::uint8_t> build_semantic_fixture() {
    PackageHandle package(create_package(nullptr), uasset_package_release);
    if (package == nullptr) {
        return {};
    }
    add_import(package.get(), ref(kCore), ref(kPackage), ref(kCore));     // 0 -> -1
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject), -1); // 1 -> -2
    add_import(package.get(), ref(kCore), ref(kClass), ref(kActor), -1);  // 2 -> -3
    add_import(package.get(), ref(kCore), ref(kPackage), ref(kEngine));   // 3 -> -4
    const std::int32_t outer_import =
        add_import(package.get(), ref(kCore), ref(kClass), ref(kOuter), -1); // 4 -> -5
    add_import(package.get(), ref(kCore), ref(kClass), ref(kSubObject),
               outer_import);                                             // 5 -> -6
    add_import(package.get(), ref(kCore), ref(kClass), ref(kNum, 2), -1); // 6 -> -7
    add_import(package.get(), ref(kNone), ref(kNone), ref(kAsset), -1);   // 7 -> -8
    // Use imported class references: ClassIndex 0 requires writing a package
    // whose local package segment makes the export resolve to UClass, which a
    // normalized programmatic package name cannot provide.
    add_export(package.get(), -2, ref(kClass));          // export 0 -> +1
    add_export(package.get(), -2, ref(kObject), 1);      // export 1 -> +2
    add_export(package.get(), -3, ref(kAsset), 0, true); // export 2 -> +3
    const std::int32_t local_class =
        add_export(package.get(), -2, ref(kLocalClass), -1); // export 3 -> +4
    add_export(package.get(), local_class, ref(kOuter));     // export 4 -> +5
    add_export(package.get(), -2, ref(kNum, 1));             // export 5 -> +6
    return write_package(package.get());
}

/** Builds a package whose single import resolves its outer path through the export table. */
std::vector<std::uint8_t> build_import_over_export_fixture() {
    PackageHandle package(create_package("/Game/Test"), uasset_package_release);
    if (package == nullptr) {
        return {};
    }
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject)); // 0 -> -1
    add_export(package.get(), -1, ref(kAsset));                       // 0 -> +1
    // Import 1's outer chain is the export itself; import 1 declares Class identity.
    add_import(package.get(), ref(kCore), ref(kClass), ref(kOuter), 1); // 1 -> -2
    return write_package(package.get());
}

/** Builds a view with package name /Script/CoreUObject and one ClassIndex 0 export. */
void test_class_index_zero_view() {
    libuasset::PackageSummary summary;
    summary.package_name = libuasset::FString::from_utf8("/Script/CoreUObject").value();
    libuasset::ExportEntry entry;
    entry.class_index = 0;
    entry.object_name = {kClass, 0};
    const libuasset::ExportEntry exports[] = {entry};
    libuasset::NameTable names;
    for (std::size_t index = 0U; index < kNameCount; ++index) {
        libuasset::NameEntry name_entry;
        name_entry.name = libuasset::FString::from_utf8(GNames[index]).value();
        names.push_back(std::move(name_entry));
    }
    libuasset::PackageObjectView view;
    view.summary = &summary;
    view.names = &names;
    view.exports = std::span<const libuasset::ExportEntry>(exports, 1U);
    view.export_count = 1U;
    view.exports_available = true;
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> resolved =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U, {});
    CHECK(resolved.has_value());
    if (resolved) {
        CHECK(resolved->name == "Class");
        CHECK(resolved->path == "/Script/CoreUObject.Class");
        CHECK(resolved->class_name == "Class");
        CHECK(resolved->class_path == "/Script/CoreUObject.Class");
        CHECK(resolved->object_path_state == libuasset::MetadataIdentityState::resolved);
        CHECK(resolved->class_path_state == libuasset::MetadataIdentityState::resolved);
    }

    summary.package_name = libuasset::FString::from_utf8("/Game/Test").value();
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> unqualified =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U, {});
    CHECK(unqualified.has_value());
    if (unqualified) {
        CHECK(unqualified->path == "/Game/Test.Class");
        CHECK(unqualified->class_name == "Class");
        CHECK(unqualified->class_path.empty());
        CHECK(unqualified->class_path_state == libuasset::MetadataIdentityState::unresolved);
    }

    summary.package_name = libuasset::FString::empty();
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> hint_only =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U,
                                           "/Script/CoreUObject");
    CHECK(hint_only.has_value());
    if (hint_only) {
        CHECK(hint_only->path == "/Script/CoreUObject.Class");
        CHECK(hint_only->class_name == "Class");
        CHECK(hint_only->class_path.empty());
        CHECK(hint_only->class_path_state == libuasset::MetadataIdentityState::unresolved);
    }
}

std::vector<std::uint8_t> build_semantic_fixture();
void test_root_none_and_empty_classes() {
    libuasset::PackageSummary summary;
    summary.package_name = libuasset::FString::from_utf8("/Game/Test").value();
    constexpr std::size_t kEmptyName = kNameCount;
    constexpr std::size_t kTotalNames = kNameCount + 1U;
    libuasset::NameTable names;
    for (std::size_t index = 0U; index < kTotalNames; ++index) {
        libuasset::NameEntry name_entry;
        name_entry.name = index == kEmptyName
                              ? libuasset::FString::empty()
                              : libuasset::FString::from_utf8(GNames[index]).value();
        names.push_back(std::move(name_entry));
    }
    libuasset::ImportEntry import_entries[6];
    import_entries[0].class_package = {kCore, 0};
    import_entries[0].class_name = {kObject, 0};
    import_entries[0].object_name = {kNone, 0};
    import_entries[0].outer_index = 0;
    import_entries[1].class_package = {kCore, 0};
    import_entries[1].class_name = {kClass, 0};
    import_entries[1].object_name = {kAsset, 0};
    import_entries[1].outer_index = -1;
    import_entries[2].class_package = {static_cast<std::int32_t>(kEmptyName), 0};
    import_entries[2].class_name = {static_cast<std::int32_t>(kEmptyName), 0};
    import_entries[2].object_name = {kOuter, 0};
    import_entries[2].outer_index = -1;
    import_entries[3].class_package = {kCore, 0};
    import_entries[3].class_name = {static_cast<std::int32_t>(kEmptyName), 0};
    import_entries[3].object_name = {kSubObject, 0};
    import_entries[3].outer_index = -1;
    import_entries[4].class_package = {static_cast<std::int32_t>(kEmptyName), 0};
    import_entries[4].class_name = {kClass, 0};
    import_entries[4].object_name = {kNum, 0};
    import_entries[4].outer_index = -1;
    import_entries[5].class_package = {kCore, 0};
    import_entries[5].class_name = {kObject, 0};
    import_entries[5].object_name = {kNone, 0};
    import_entries[5].package_name = {kEngine, 0};
    import_entries[5].has_package_name = true;
    import_entries[5].outer_index = 0;
    libuasset::PackageObjectView view;
    view.summary = &summary;
    view.names = &names;
    view.imports = std::span<const libuasset::ImportEntry>(import_entries, 6U);
    view.import_count = 6U;
    view.imports_available = true;

    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> root =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 0U, {});
    CHECK(root.has_value());
    if (root) {
        CHECK(root->name == "None");
        CHECK(root->path.empty());
        CHECK(root->class_path == "/Script/CoreUObject.Object");
        CHECK(root->object_path_state == libuasset::MetadataIdentityState::unresolved);
        CHECK(root->class_path_state == libuasset::MetadataIdentityState::resolved);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> root_hint =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 0U,
                                           "/Game/Hint");
    CHECK(root_hint.has_value());
    if (root_hint) {
        CHECK(root_hint->path.empty());
        CHECK(root_hint->object_path_state == libuasset::MetadataIdentityState::unresolved);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> child =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 1U, {});
    CHECK(child.has_value());
    if (child) {
        CHECK(child->path == "Asset");
        CHECK(child->object_path_state == libuasset::MetadataIdentityState::unresolved);
    }

    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> both_empty =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 2U, {});
    CHECK(both_empty.has_value());
    if (both_empty) {
        CHECK(both_empty->class_name.empty());
        CHECK(both_empty->class_path.empty());
        CHECK(both_empty->class_path_state == libuasset::MetadataIdentityState::absent);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> empty_name =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 3U, {});
    CHECK(empty_name.has_value());
    if (empty_name) {
        CHECK(empty_name->class_name.empty());
        CHECK(empty_name->class_path.empty());
        CHECK(empty_name->class_path_state == libuasset::MetadataIdentityState::unresolved);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> empty_package =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 4U, {});
    CHECK(empty_package.has_value());
    if (empty_package) {
        CHECK(empty_package->class_name == "Class");
        CHECK(empty_package->class_path.empty());
        CHECK(empty_package->class_path_state == libuasset::MetadataIdentityState::unresolved);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> explicit_package =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 5U, {});
    CHECK(explicit_package.has_value());
    if (explicit_package) {
        CHECK(explicit_package->name == "None");
        CHECK(explicit_package->path.empty());
        CHECK(explicit_package->object_path_state == libuasset::MetadataIdentityState::unresolved);
        CHECK(explicit_package->class_path == "/Script/CoreUObject.Object");
    }
}

/** Builds a package with no serialized package name and only exports. */
std::vector<std::uint8_t> build_nameless_exports_fixture() {
    PackageHandle package(create_package(nullptr), uasset_package_release);
    if (package == nullptr) {
        return {};
    }
    add_import(package.get(), ref(kCore), ref(kPackage), ref(kCore));     // 0 -> -1
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject), -1); // 1 -> -2
    add_export(package.get(), -2, ref(kAsset), 0, true);                  // export 0
    return write_package(package.get());
}

void test_matches_full_package_scope() {
    const std::vector<std::uint8_t> bytes = build_semantic_fixture();
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    uasset_error open_error{};
    PackageHandle package(
        uasset_package_open_memory(bytes.data(), bytes.size(), &open_options, &open_error),
        uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::cerr << "reopen failed: " << open_error.message << "\n";
        return;
    }
    InspectionHandle inspection = open_inspection(bytes, kAllSections);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    const uasset_object_kind kinds[] = {UASSET_OBJECT_IMPORT, UASSET_OBJECT_EXPORT};
    const std::uint32_t counts[] = {8U, 6U};
    for (std::size_t kind_index = 0U; kind_index < 2U; ++kind_index) {
        for (std::uint32_t index = 0U; index < counts[kind_index]; ++index) {
            uasset_object_metadata expected{};
            uasset_error package_error{};
            CHECK(uasset_package_get_object_metadata(package.get(), kinds[kind_index], index,
                                                     &expected, &package_error) == UASSET_OK);
            CHECK(expected.struct_size == sizeof(expected));
            const std::string expected_name = take_string(expected.name);
            const std::string expected_path = take_string(expected.path);
            const std::string expected_class = take_string(expected.class_path);

            QueryResult actual = query_inspection(inspection.get(), kinds[kind_index], index);
            CHECK(actual.status == UASSET_OK);
            CHECK(actual.metadata.struct_size == sizeof(actual.metadata));
            CHECK(actual.resolution.struct_size == sizeof(actual.resolution));
            CHECK(actual.metadata.kind == expected.kind);
            CHECK(actual.metadata.index == expected.index);
            CHECK(actual.metadata.is_asset == expected.is_asset);
            CHECK(actual.name == expected_name);
            CHECK(actual.path == expected_path);
            CHECK(actual.class_path == expected_class);
            if (actual.status == UASSET_OK) {
                CHECK(actual.resolution.class_path_state != UASSET_INSPECTION_IDENTITY_UNAVAILABLE);
                if (actual.class_path.empty()) {
                    CHECK(actual.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_ABSENT);
                } else {
                    CHECK(actual.resolution.class_path_state ==
                          UASSET_INSPECTION_IDENTITY_RESOLVED);
                }
            }
        }
    }
}

void test_expected_values() {
    const std::vector<std::uint8_t> bytes = build_semantic_fixture();
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    InspectionHandle inspection = open_inspection(bytes, kAllSections);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }

    QueryResult imported = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 1U);
    CHECK(imported.status == UASSET_OK);
    CHECK(imported.name == "Object");
    CHECK(imported.path == "/Script/CoreUObject.Object");
    CHECK(imported.class_path == "/Script/CoreUObject.Class");
    CHECK(imported.class_name == "Class");
    CHECK(imported.metadata.is_asset == 0U);
    CHECK(imported.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);
    CHECK(imported.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);

    QueryResult numbered = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 6U);
    CHECK(numbered.status == UASSET_OK);
    CHECK(numbered.name == "Num_2");
    CHECK(numbered.path == "/Script/CoreUObject.Num_2");
    CHECK(numbered.class_name == "Class");

    QueryResult sub_import = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 5U);
    CHECK(sub_import.status == UASSET_OK);
    CHECK(sub_import.name == "SubObject");
    CHECK(sub_import.path == "/Script/CoreUObject.Outer:SubObject");

    QueryResult no_class = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 7U);
    CHECK(no_class.status == UASSET_OK);
    CHECK(no_class.class_path.empty());
    CHECK(no_class.class_name.empty());
    CHECK(no_class.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_ABSENT);

    QueryResult asset = query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 2U, "/Game/Test");
    CHECK(asset.status == UASSET_OK);
    CHECK(asset.name == "Asset");
    CHECK(asset.path == "/Game/Test.Asset");
    CHECK(asset.class_path == "/Script/CoreUObject.Actor");
    CHECK(asset.class_name == "Actor");
    CHECK(asset.metadata.is_asset == 1U);
    CHECK(asset.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);
    CHECK(asset.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);

    QueryResult imported_class_export =
        query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 0U, "/Game/Test");
    CHECK(imported_class_export.status == UASSET_OK);
    CHECK(imported_class_export.name == "Class");
    CHECK(imported_class_export.path == "/Game/Test.Class");
    CHECK(imported_class_export.class_path == "/Script/CoreUObject.Object");
    CHECK(imported_class_export.class_name == "Object");
    CHECK(imported_class_export.metadata.is_asset == 0U);
    CHECK(imported_class_export.resolution.object_path_state ==
          UASSET_INSPECTION_IDENTITY_RESOLVED);
    CHECK(imported_class_export.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);

    QueryResult class_imported =
        query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 1U, "/Game/Test");
    CHECK(class_imported.status == UASSET_OK);
    CHECK(class_imported.path == "/Game/Test.Class:Object");
    CHECK(class_imported.class_path == "/Script/CoreUObject.Object");
    CHECK(class_imported.class_name == "Object");

    QueryResult class_local =
        query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 4U, "/Game/Test");
    CHECK(class_local.status == UASSET_OK);
    CHECK(class_local.name == "Outer");
    CHECK(class_local.path == "/Game/Test.Outer");
    CHECK(class_local.class_path == "/Script/CoreUObject.LocalClass");
    CHECK(class_local.class_name == "LocalClass");
    CHECK(class_local.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);

    QueryResult numbered_export =
        query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 5U, "/Game/Test");
    CHECK(numbered_export.status == UASSET_OK);
    CHECK(numbered_export.name == "Num_1");
    CHECK(numbered_export.path == "/Game/Test.Num_1");

    // Explicit package name in the decoded summary (constructed directly).
    {
        libuasset::PackageSummary summary;
        summary.package_name = libuasset::FString::from_utf8("/Game/Named").value();
        libuasset::ExportEntry entry;
        entry.class_index = -1;
        entry.object_name = {kAsset, 0};
        entry.is_asset = true;
        const libuasset::ExportEntry exports[] = {entry};
        libuasset::ImportEntry import_entry;
        import_entry.class_package = {kCore, 0};
        import_entry.class_name = {kClass, 0};
        import_entry.object_name = {kObject, 0};
        const libuasset::ImportEntry imports[] = {import_entry};
        libuasset::NameTable names;
        for (std::size_t index = 0U; index < kNameCount; ++index) {
            libuasset::NameEntry name_entry;
            name_entry.name = libuasset::FString::from_utf8(GNames[index]).value();
            names.push_back(std::move(name_entry));
        }
        libuasset::PackageObjectView view;
        view.summary = &summary;
        view.names = &names;
        view.imports = std::span<const libuasset::ImportEntry>(imports, 1U);
        view.exports = std::span<const libuasset::ExportEntry>(exports, 1U);
        view.import_count = 1U;
        view.export_count = 1U;
        view.imports_available = true;
        view.exports_available = true;
        const libuasset::ValueResult<libuasset::ObjectMetadataResolution> resolved =
            libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U,
                                               {});
        CHECK(resolved.has_value());
        if (resolved) {
            CHECK(resolved->path == "/Game/Named.Asset");
            CHECK(resolved->object_path_state == libuasset::MetadataIdentityState::resolved);
        }
        const libuasset::ValueResult<libuasset::ObjectMetadataResolution> with_hint =
            libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U,
                                               "/Game/Ignored");
        CHECK(with_hint.has_value());
        if (with_hint) {
            CHECK(with_hint->path == "/Game/Ignored.Asset");
            CHECK(with_hint->object_path_state == libuasset::MetadataIdentityState::resolved);
        }
    }
}

void test_package_name_fallback_and_hint_priority() {
    const std::vector<std::uint8_t> exports = build_nameless_exports_fixture();
    CHECK(!exports.empty());
    if (exports.empty()) {
        return;
    }
    InspectionHandle inspection = open_inspection(exports, kExportsOnly);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    QueryResult unresolved = query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 0U);
    CHECK(unresolved.status == UASSET_OK);
    CHECK(unresolved.name == "Asset");
    CHECK(unresolved.path == "Asset");
    CHECK(unresolved.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
    CHECK(unresolved.class_path == "/Script/CoreUObject.Object");
    CHECK(unresolved.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);

    QueryResult hinted =
        query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 0U, "/Game/Hint/Only");
    CHECK(hinted.status == UASSET_OK);
    CHECK(hinted.path == "/Game/Hint/Only.Asset");
    CHECK(hinted.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);
    CHECK(hinted.class_path == "/Script/CoreUObject.Object");

    QueryResult empty_hint = query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 0U, "");
    CHECK(empty_hint.status == UASSET_OK);
    CHECK(empty_hint.path == "Asset");
    CHECK(empty_hint.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);

    // Serialized import package identity takes priority over any hint.
    const std::vector<std::uint8_t> bytes = build_semantic_fixture();
    InspectionHandle full = open_inspection(bytes, kAllSections);
    CHECK(full != nullptr);
    if (full != nullptr) {
        QueryResult import_hint =
            query_inspection(full.get(), UASSET_OBJECT_IMPORT, 1U, "/Game/Ignored");
        CHECK(import_hint.status == UASSET_OK);
        CHECK(import_hint.path == "/Script/CoreUObject.Object");
        QueryResult export_hint =
            query_inspection(full.get(), UASSET_OBJECT_EXPORT, 2U, "/Game/Ignored");
        CHECK(export_hint.status == UASSET_OK);
        CHECK(export_hint.path == "/Game/Ignored.Asset");
        CHECK(export_hint.class_path == "/Script/CoreUObject.Actor");
    }
}

void test_unloaded_primary_sections() {
    const std::vector<std::uint8_t> bytes = build_semantic_fixture();
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    InspectionHandle imports_only = open_inspection(bytes, kImportsOnly);
    CHECK(imports_only != nullptr);
    if (imports_only != nullptr) {
        QueryResult missing_exports =
            query_inspection(imports_only.get(), UASSET_OBJECT_EXPORT, 0U);
        CHECK(missing_exports.status == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(missing_exports.error.code == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(std::string(missing_exports.error.section) == "inspection-section-unavailable");
        CHECK(std::string(missing_exports.error.message).find("Export table") != std::string::npos);

        QueryResult import_result = query_inspection(imports_only.get(), UASSET_OBJECT_IMPORT, 1U);
        CHECK(import_result.status == UASSET_OK);
        CHECK(import_result.path == "/Script/CoreUObject.Object");
    }
    const std::vector<std::uint8_t> export_chain = build_import_over_export_fixture();
    CHECK(!export_chain.empty());
    if (!export_chain.empty()) {
        InspectionHandle chain_imports = open_inspection(export_chain, kImportsOnly);
        CHECK(chain_imports != nullptr);
        if (chain_imports != nullptr) {
            QueryResult chain_import =
                query_inspection(chain_imports.get(), UASSET_OBJECT_IMPORT, 1U);
            CHECK(chain_import.status == UASSET_OK);
            CHECK(chain_import.name == "Outer");
            CHECK(chain_import.path.empty());
            CHECK(chain_import.class_path == "/Script/CoreUObject.Class");
            CHECK(chain_import.class_name == "Class");
            CHECK(chain_import.resolution.object_path_state ==
                  UASSET_INSPECTION_IDENTITY_UNAVAILABLE);
            CHECK(chain_import.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_RESOLVED);
        }
    }
    InspectionHandle names_only = open_inspection(bytes, kNamesOnly);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        QueryResult missing_imports = query_inspection(names_only.get(), UASSET_OBJECT_IMPORT, 1U);
        CHECK(missing_imports.status == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(std::string(missing_imports.error.section) == "inspection-section-unavailable");
        CHECK(std::string(missing_imports.error.message).find("Import table") != std::string::npos);
        CHECK(missing_imports.metadata.struct_size == 0U);
        CHECK(missing_imports.resolution.struct_size == 0U);
    }
}

void test_invalid_arguments_and_outputs_unchanged() {
    const std::vector<std::uint8_t> bytes = build_semantic_fixture();
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    InspectionHandle inspection = open_inspection(bytes, kAllSections);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    uasset_error error{};
    uasset_object_metadata metadata;
    uasset_inspection_object_resolution resolution;
    std::memset(&metadata, 0x11, sizeof(metadata));
    std::memset(&resolution, 0x22, sizeof(resolution));
    const uasset_object_metadata metadata_before = metadata;
    const uasset_inspection_object_resolution resolution_before = resolution;

    CHECK(uasset_package_inspection_get_object_metadata(inspection.get(), UASSET_OBJECT_IMPORT, 1U,
                                                        nullptr, nullptr, &resolution,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&resolution, &resolution_before, sizeof(resolution)) == 0);
    CHECK(uasset_package_inspection_get_object_metadata(inspection.get(), UASSET_OBJECT_IMPORT, 1U,
                                                        nullptr, &metadata, nullptr,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&metadata, &metadata_before, sizeof(metadata)) == 0);
    CHECK(uasset_package_inspection_get_object_metadata(nullptr, UASSET_OBJECT_IMPORT, 1U, nullptr,
                                                        &metadata, &resolution,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);

    const uasset_object_kind bad_kind = static_cast<uasset_object_kind>(7);
    CHECK(uasset_package_inspection_get_object_metadata(inspection.get(), bad_kind, 1U, nullptr,
                                                        &metadata, &resolution,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_get_object_metadata(inspection.get(), UASSET_OBJECT_IMPORT, 8U,
                                                        nullptr, &metadata, &resolution,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_get_object_metadata(inspection.get(), UASSET_OBJECT_EXPORT, 6U,
                                                        nullptr, &metadata, &resolution,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&metadata, &metadata_before, sizeof(metadata)) == 0);
    CHECK(std::memcmp(&resolution, &resolution_before, sizeof(resolution)) == 0);

    const char invalid_hint[] = {static_cast<char>(0xFF), static_cast<char>(0xFE), '\0'};
    CHECK(uasset_package_inspection_get_object_metadata(inspection.get(), UASSET_OBJECT_EXPORT, 1U,
                                                        invalid_hint, &metadata, &resolution,
                                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&metadata, &metadata_before, sizeof(metadata)) == 0);
    CHECK(std::memcmp(&resolution, &resolution_before, sizeof(resolution)) == 0);
}

void test_api_root_none_and_zero_class_projection() {
    PackageHandle package(create_package(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    add_import(package.get(), ref(kCore), ref(kObject), ref(kNone), 0);  // import 0
    add_import(package.get(), ref(kCore), ref(kClass), ref(kAsset), -1); // import 1
    add_export(package.get(), 0, ref(kClass)); // export 0 class_index 0, path "Class"
    const std::vector<std::uint8_t> bytes = write_package(package.get());
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    InspectionHandle inspection = open_inspection(bytes, kAllSections);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        QueryResult root = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 0U);
        CHECK(root.status == UASSET_OK);
        CHECK(root.name == "None");
        CHECK(root.path.empty());
        CHECK(root.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
        CHECK(root.class_path == "/Script/CoreUObject.Object");
        QueryResult child = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 1U);
        CHECK(child.status == UASSET_OK);
        CHECK(child.path == "Asset");
        CHECK(child.resolution.object_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
        QueryResult zero = query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 0U);
        CHECK(zero.status == UASSET_OK);
        CHECK(zero.path == "Class");
        CHECK(zero.class_name == "Class");
        CHECK(zero.class_path.empty());
        CHECK(zero.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
        QueryResult zero_hint =
            query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 0U, "/Script/CoreUObject");
        CHECK(zero_hint.status == UASSET_OK);
        CHECK(zero_hint.path == "/Script/CoreUObject.Class");
        CHECK(zero_hint.class_path.empty());
        CHECK(zero_hint.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
    }
    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    uasset_error open_error{};
    PackageHandle full(
        uasset_package_open_memory(bytes.data(), bytes.size(), &open_options, &open_error),
        uasset_package_release);
    CHECK(full != nullptr);
    if (full != nullptr) {
        uasset_object_metadata metadata{};
        uasset_error error{};
        CHECK(uasset_package_get_object_metadata(full.get(), UASSET_OBJECT_EXPORT, 0U, &metadata,
                                                 &error) == UASSET_OK);
        CHECK(metadata.class_path.data != nullptr);
        CHECK(metadata.class_path.length == 0U);
        uasset_string_release(&metadata.name);
        uasset_string_release(&metadata.path);
        uasset_string_release(&metadata.class_path);
    }
}

void test_simple_relative_export_class_path() {
    PackageHandle package(create_package(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    add_import(package.get(), ref(kCore), ref(kPackage), ref(kCore));     // 0 -> -1
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject), -1); // 1 -> -2
    const std::int32_t local_class =
        add_export(package.get(), -2, ref(kLocalClass)); // export 0 -> +1, relative path
    add_export(package.get(), local_class, ref(kOuter)); // export 1, instance of local class
    const std::vector<std::uint8_t> bytes = write_package(package.get());
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    uasset_open_options open_options{};
    uasset_open_options_init(&open_options);
    uasset_error open_error{};
    PackageHandle full(
        uasset_package_open_memory(bytes.data(), bytes.size(), &open_options, &open_error),
        uasset_package_release);
    CHECK(full != nullptr);
    if (full != nullptr) {
        uasset_object_metadata metadata{};
        uasset_error error{};
        CHECK(uasset_package_get_object_metadata(full.get(), UASSET_OBJECT_EXPORT, 1U, &metadata,
                                                 &error) == UASSET_OK);
        CHECK(take_string(metadata.name) == "Outer");
        CHECK(take_string(metadata.path) == "Outer");
        CHECK(take_string(metadata.class_path) == "LocalClass");
    }
    InspectionHandle inspection = open_inspection(bytes, kExportsOnly);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        QueryResult instance = query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 1U);
        CHECK(instance.status == UASSET_OK);
        CHECK(instance.name == "Outer");
        CHECK(instance.path == "Outer");
        CHECK(instance.class_name == "LocalClass");
        CHECK(instance.class_path.empty());
        CHECK(instance.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
    }
}

void test_import_class_package_only_is_unresolved() {
    PackageHandle package(create_package("/Game/Test"), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    add_import(package.get(), ref(kCore), ref(kNone), ref(kObject)); // 0 -> -1
    add_import(package.get(), ref(kNone), ref(kClass), ref(kActor)); // 1 -> -2
    const std::vector<std::uint8_t> bytes = write_package(package.get());
    InspectionHandle inspection = open_inspection(bytes, kImportsOnly);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    QueryResult package_only = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 0U);
    CHECK(package_only.status == UASSET_OK);
    CHECK(package_only.class_path.empty());
    CHECK(package_only.class_name.empty());
    CHECK(package_only.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
    QueryResult name_only = query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 1U);
    CHECK(name_only.status == UASSET_OK);
    CHECK(name_only.class_path.empty());
    CHECK(name_only.class_name == "Class");
    CHECK(name_only.resolution.class_path_state == UASSET_INSPECTION_IDENTITY_UNRESOLVED);
}

void test_import_cycle_reports_malformed_structure() {
    PackageHandle package(create_package("/Game/Test"), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    // The writer rejects cyclic outer chains; the semantic resolver reports
    // malformed_structure for the same in-memory package.
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject), -1);
    const libuasset::PackageObjectView cyclic_view = libuasset::make_package_object_view(
        static_cast<const uasset_package*>(package.get())->package);
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> rejected =
        libuasset::resolve_object_metadata(cyclic_view, libuasset::MetadataObjectKind::imports, 0U,
                                           {});
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_missing_name_table_view_reports_malformed_name() {
    libuasset::PackageObjectView view;
    PackageHandle package(create_package("/Game/Test"), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject));
    view.summary = &package->package.summary;
    view.names = &package->package.names;
    view.import_count = 1U;
    view.imports_available = true;
    view.imports = std::span<const libuasset::ImportEntry>();
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> resolution =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 0U, {});
    CHECK(!resolution.has_value());
    if (!resolution) {
        CHECK(resolution.error().category == libuasset::ErrorCategory::malformed_structure);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> out_of_range =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::imports, 1U, {});
    CHECK(!out_of_range.has_value());
    if (!out_of_range) {
        CHECK(out_of_range.error().category == libuasset::ErrorCategory::invalid_argument);
    }
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> exports_unavailable =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U, {});
    CHECK(!exports_unavailable.has_value());
    if (!exports_unavailable) {
        CHECK(exports_unavailable.error().category == libuasset::ErrorCategory::invalid_argument);
    }
    view.export_count = 1U;
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> exports_not_loaded =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U, {});
    CHECK(!exports_not_loaded.has_value());
    if (!exports_not_loaded) {
        CHECK(exports_not_loaded.error().category ==
              libuasset::ErrorCategory::unsupported_operation);
    }
}

void test_bad_outer_chain_rejected_on_load() {
    libuasset::PackageSummary summary;
    libuasset::ExportEntry entry;
    entry.class_index = -1;
    entry.object_name = {kAsset, 0};
    entry.outer_index = 99;
    const libuasset::ExportEntry exports[] = {entry};
    libuasset::ImportEntry import_entry;
    import_entry.class_package = {kCore, 0};
    import_entry.class_name = {kClass, 0};
    import_entry.object_name = {kObject, 0};
    const libuasset::ImportEntry imports[] = {import_entry};
    libuasset::NameTable names;
    for (std::size_t index = 0U; index < kNameCount; ++index) {
        libuasset::NameEntry name_entry;
        name_entry.name = libuasset::FString::from_utf8(GNames[index]).value();
        names.push_back(std::move(name_entry));
    }
    libuasset::PackageObjectView bad_view;
    bad_view.summary = &summary;
    bad_view.names = &names;
    bad_view.imports = std::span<const libuasset::ImportEntry>(imports, 1U);
    bad_view.exports = std::span<const libuasset::ExportEntry>(exports, 1U);
    bad_view.import_count = 1U;
    bad_view.export_count = 1U;
    bad_view.imports_available = true;
    bad_view.exports_available = true;
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> rejected =
        libuasset::resolve_object_metadata(bad_view, libuasset::MetadataObjectKind::exports, 0U,
                                           {});
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_malformed_class_target_view() {
    PackageHandle package(create_package("/Game/Test"), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    add_import(package.get(), ref(kCore), ref(kClass), ref(kObject));
    add_export(package.get(), -1, ref(kAsset), 0, true);
    // Class target import 1 does not exist; validation rejects this only when
    // serializing, so the in-memory resolver must report malformed_structure.
    libuasset::ExportEntry entry = package->package.exports[0];
    entry.class_index = -2;
    const libuasset::ExportEntry exports[] = {entry};
    libuasset::ImportEntry import_entries[1];
    import_entries[0].class_package = {kCore, 0};
    import_entries[0].class_name = {kClass, 0};
    import_entries[0].object_name = {kObject, 0};
    libuasset::NameEntry names[kNameCount];
    for (std::size_t index = 0U; index < kNameCount; ++index) {
        names[index].name = libuasset::FString::from_utf8(GNames[index]).value();
    }
    libuasset::NameTable table;
    for (const libuasset::NameEntry& name : names) {
        table.push_back(name);
    }
    libuasset::PackageSummary summary = package->package.summary;
    libuasset::PackageObjectView view;
    view.summary = &summary;
    view.names = &table;
    view.imports = std::span<const libuasset::ImportEntry>(import_entries, 1U);
    view.exports = std::span<const libuasset::ExportEntry>(exports, 1U);
    view.import_count = 1U;
    view.export_count = 1U;
    view.imports_available = true;
    view.exports_available = true;
    const libuasset::ValueResult<libuasset::ObjectMetadataResolution> rejected =
        libuasset::resolve_object_metadata(view, libuasset::MetadataObjectKind::exports, 0U, {});
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

bool same_query_result(const QueryResult& left, const QueryResult& right) {
    return left.status == right.status && left.metadata.struct_size == right.metadata.struct_size &&
           left.metadata.kind == right.metadata.kind &&
           left.metadata.index == right.metadata.index &&
           left.metadata.is_asset == right.metadata.is_asset &&
           left.resolution.struct_size == right.resolution.struct_size &&
           left.resolution.object_path_state == right.resolution.object_path_state &&
           left.resolution.class_path_state == right.resolution.class_path_state &&
           left.name == right.name && left.path == right.path &&
           left.class_path == right.class_path && left.class_name == right.class_name;
}

void test_file_and_mapped_backing() {
    const std::vector<std::uint8_t> bytes = build_semantic_fixture();
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "libuasset-inspection-metadata";
    std::error_code code;
    std::filesystem::create_directories(directory, code);
    const std::filesystem::path file = directory / "semantic_fixture.uasset";
    {
        std::ofstream output(file, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    InspectionHandle memory = open_inspection(bytes, kSectionsAll);
    CHECK(memory != nullptr);
    if (memory == nullptr) {
        std::filesystem::remove(file, code);
        std::filesystem::remove(directory, code);
        return;
    }
    const uasset_object_kind kinds[] = {UASSET_OBJECT_IMPORT, UASSET_OBJECT_EXPORT};
    const std::uint32_t counts[] = {8U, 6U};
    uasset_error error{};
    for (const bool mapped : {false, true}) {
        uasset_package_inspection* raw =
            mapped ? uasset_package_inspection_open_file_mapped(file.string().c_str(), kSectionsAll,
                                                                nullptr, &error)
                   : uasset_package_inspection_open_file(file.string().c_str(), kSectionsAll,
                                                         nullptr, &error);
        CHECK(raw != nullptr);
        if (raw == nullptr) {
            std::cerr << "file inspection open failed: " << error.message << "\n";
            continue;
        }
        InspectionHandle inspection(raw, uasset_package_inspection_release);
        for (std::size_t kind_index = 0U; kind_index < 2U; ++kind_index) {
            for (std::uint32_t index = 0U; index < counts[kind_index]; ++index) {
                const char* hint =
                    kinds[kind_index] == UASSET_OBJECT_EXPORT ? "/Game/Test" : nullptr;
                const QueryResult expected =
                    query_inspection(memory.get(), kinds[kind_index], index, hint);
                const QueryResult actual =
                    query_inspection(inspection.get(), kinds[kind_index], index, hint);
                CHECK(same_query_result(expected, actual));
            }
        }
        const QueryResult import_result =
            query_inspection(inspection.get(), UASSET_OBJECT_IMPORT, 1U);
        CHECK(import_result.status == UASSET_OK);
        CHECK(import_result.path == "/Script/CoreUObject.Object");
        CHECK(import_result.class_path == "/Script/CoreUObject.Class");
        const QueryResult export_result =
            query_inspection(inspection.get(), UASSET_OBJECT_EXPORT, 2U, "/Game/Test");
        CHECK(export_result.status == UASSET_OK);
        CHECK(export_result.path == "/Game/Test.Asset");
        CHECK(export_result.class_path == "/Script/CoreUObject.Actor");
    }
    std::filesystem::remove(file, code);
    std::filesystem::remove(directory, code);
}

} // namespace

int main() {
    test_matches_full_package_scope();
    test_expected_values();
    test_class_index_zero_view();
    test_root_none_and_empty_classes();
    test_package_name_fallback_and_hint_priority();
    test_unloaded_primary_sections();
    test_invalid_arguments_and_outputs_unchanged();
    test_api_root_none_and_zero_class_projection();
    test_simple_relative_export_class_path();
    test_import_class_package_only_is_unresolved();
    test_import_cycle_reports_malformed_structure();
    test_missing_name_table_view_reports_malformed_name();
    test_bad_outer_chain_rejected_on_load();
    test_malformed_class_target_view();
    test_file_and_mapped_backing();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.section_inspection_object_metadata\n";
        return 0;
    }
    return 1;
}
