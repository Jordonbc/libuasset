// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

#include "package/package.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kMinimalExportPayloadSize = 1U;
constexpr std::int32_t kNullOuterIndex = 0;
constexpr std::int32_t kImport0OuterIndex = -1;
constexpr std::int32_t kImport1OuterIndex = -2;
constexpr std::int32_t kNoExportDependency = -1;
constexpr std::int32_t kImport0Reference = -1;
constexpr std::int32_t kImport1Reference = -2;
constexpr std::int32_t kImport2Reference = -3;
constexpr std::int32_t kExport0Reference = 1;
constexpr std::int32_t kExport1Reference = 2;

std::uint32_t add_name(libuasset::Package& package, std::string_view text) {
    std::uint32_t index = 0;
    const libuasset::Status status = package.add_name(text, index);
    CHECK(status.has_value());
    return index;
}

std::uint32_t add_import(libuasset::Package& package, std::uint32_t class_package,
                         std::uint32_t class_name, std::int32_t outer_index,
                         std::uint32_t object_name, std::uint32_t package_name,
                         bool has_package_name) {
    libuasset::ImportEntry entry;
    entry.class_package = libuasset::NameRef{static_cast<std::int32_t>(class_package), 0};
    entry.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    entry.outer_index = outer_index;
    entry.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    entry.package_name = libuasset::NameRef{static_cast<std::int32_t>(package_name), 0};
    entry.has_package_name = has_package_name;
    std::uint32_t index = 0;
    const libuasset::Status status = package.add_import(entry, index);
    CHECK(status.has_value());
    return index;
}

std::uint32_t add_export(libuasset::Package& package, std::uint32_t object_name,
                         std::int32_t outer_index) {
    libuasset::ExportEntry entry;
    entry.class_index = 0;
    entry.outer_index = outer_index;
    entry.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    entry.first_export_dependency = kNoExportDependency;
    const std::uint8_t payload[kMinimalExportPayloadSize] = {0};
    std::uint32_t index = 0;
    const libuasset::Status status = package.add_export(
        entry, std::span<const std::uint8_t>(payload, kMinimalExportPayloadSize), index);
    CHECK(status.has_value());
    return index;
}

void expect_path(const libuasset::Package& package, std::int32_t package_index,
                 std::string_view hint, std::string_view expected) {
    const libuasset::ValueResult<std::string> path =
        libuasset::resolve_object_path(package, package_index, hint);
    if (!path) {
        std::cerr << "unexpected resolve error: " << path.error().message << "\n";
        ++GFailures;
        return;
    }
    if (*path != expected) {
        std::cerr << "path mismatch: expected '" << expected << "', got '" << *path << "'\n";
        ++GFailures;
    }
}

void test_explicit_package_name_precedence() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t class_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t package_class = add_name(package, "Package");
    const std::uint32_t object_class = add_name(package, "Object");
    const std::uint32_t ignored_package = add_name(package, "/Game/Ignored");
    const std::uint32_t external_package = add_name(package, "/Game/External");
    const std::uint32_t asset_name = add_name(package, "Asset");

    const std::uint32_t outer_import =
        add_import(package, class_package, package_class, kNullOuterIndex, ignored_package,
                   kNullOuterIndex, false);
    const std::int32_t chained_outer = -static_cast<std::int32_t>(outer_import) - 1;
    add_import(package, class_package, object_class, chained_outer, asset_name, external_package,
               true);

    expect_path(package, kImport1Reference, "/Game/Hint", "/Game/External.Asset");
    expect_path(package, kImport1Reference, "", "/Game/External.Asset");
}

void test_top_level_package_import() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t core_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t package_class = add_name(package, "Package");
    const std::uint32_t object_class = add_name(package, "Object");
    const std::uint32_t object_name = add_name(package, "Object");

    add_import(package, core_package, package_class, kNullOuterIndex, core_package, kNullOuterIndex,
               false);
    add_import(package, core_package, object_class, kImport0OuterIndex, object_name,
               kNullOuterIndex, false);

    expect_path(package, kImport0Reference, "", "/Script/CoreUObject");
    expect_path(package, kImport0Reference, "/Game/Hint", "/Script/CoreUObject");
    expect_path(package, kImport1Reference, "", "/Script/CoreUObject.Object");
}

void test_nested_import_path() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t core_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t package_class = add_name(package, "Package");
    const std::uint32_t class_name = add_name(package, "Class");
    const std::uint32_t package_name = add_name(package, "/Game/Pkg");
    const std::uint32_t sub_name = add_name(package, "Sub");

    add_import(package, core_package, package_class, kNullOuterIndex, package_name, kNullOuterIndex,
               false);
    add_import(package, core_package, class_name, kImport0OuterIndex, class_name, kNullOuterIndex,
               false);
    add_import(package, core_package, class_name, kImport1OuterIndex, sub_name, kNullOuterIndex,
               false);

    expect_path(package, kImport2Reference, "", "/Game/Pkg.Class:Sub");
    expect_path(package, kImport2Reference, "/Game/Hint", "/Game/Pkg.Class:Sub");
}

void test_local_export_paths() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t asset_name = add_name(package, "TestAsset");
    const std::uint32_t property_name = add_name(package, "TestProp");
    add_export(package, asset_name, kNullOuterIndex);
    add_export(package, property_name, kExport0Reference);

    expect_path(package, kExport0Reference, "", "TestAsset");
    expect_path(package, kExport1Reference, "", "TestAsset:TestProp");
    expect_path(package, kExport0Reference, "/Game/Hint", "/Game/Hint.TestAsset");
    expect_path(package, kExport1Reference, "/Game/Hint", "/Game/Hint.TestAsset:TestProp");

    package.summary.package_name = libuasset::FString::from_ascii("/Game/Example/Asset");
    expect_path(package, kExport0Reference, "", "/Game/Example/Asset.TestAsset");
    expect_path(package, kExport1Reference, "", "/Game/Example/Asset.TestAsset:TestProp");
    expect_path(package, kExport1Reference, "/Game/Hint", "/Game/Hint.TestAsset:TestProp");
}

void test_import_nested_under_local_export() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    package.summary.package_name = libuasset::FString::from_ascii("/Game/Example/Asset");
    const std::uint32_t core_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t object_class = add_name(package, "Object");
    const std::uint32_t asset_name = add_name(package, "TestAsset");
    const std::uint32_t instance_name = add_name(package, "Instance");

    const std::uint32_t export_index = add_export(package, asset_name, kNullOuterIndex);
    const std::int32_t export_reference = static_cast<std::int32_t>(export_index) + 1;
    add_import(package, core_package, object_class, export_reference, instance_name,
               kNullOuterIndex, false);

    expect_path(package, kImport0Reference, "", "/Game/Example/Asset.TestAsset:Instance");
    expect_path(package, kImport0Reference, "/Game/Hint", "/Game/Hint.TestAsset:Instance");

    package.summary.package_name = libuasset::FString::empty();
    expect_path(package, kImport0Reference, "", "TestAsset:Instance");
}

void test_explicit_package_name_validates_outer_chain() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t core_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t package_class = add_name(package, "Package");
    const std::uint32_t object_class = add_name(package, "Object");
    const std::uint32_t external_package = add_name(package, "/Game/External");
    const std::uint32_t asset_name = add_name(package, "Asset");

    add_import(package, core_package, package_class, 0, core_package, 0, false);
    // Import 1: explicit package name with a self-referential outer chain.
    add_import(package, core_package, object_class, -2, asset_name, external_package, true);
    // Import 2: explicit package name with an out-of-range outer index.
    add_import(package, core_package, object_class, 99, asset_name, external_package, true);

    const libuasset::ValueResult<std::string> cyclic = libuasset::resolve_object_path(package, -2);
    CHECK(!cyclic.has_value());
    if (!cyclic) {
        CHECK(cyclic.error().category == libuasset::ErrorCategory::malformed_structure);
    }
    const libuasset::ValueResult<std::string> out_of_range =
        libuasset::resolve_object_path(package, -3);
    CHECK(!out_of_range.has_value());
    if (!out_of_range) {
        CHECK(out_of_range.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_export_under_package_import() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t core_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t package_class = add_name(package, "Package");
    const std::uint32_t asset_name = add_name(package, "Asset");

    add_import(package, core_package, package_class, kNullOuterIndex, core_package, kNullOuterIndex,
               false);
    add_export(package, asset_name, kImport0OuterIndex);

    expect_path(package, kExport0Reference, "", "/Script/CoreUObject.Asset");
    expect_path(package, kExport0Reference, "/Game/Hint", "/Script/CoreUObject.Asset");
}

void test_cycle_rejection() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    libuasset::Package& package = *created;
    const std::uint32_t core_package = add_name(package, "/Script/CoreUObject");
    const std::uint32_t object_class = add_name(package, "Object");
    const std::uint32_t asset_name = add_name(package, "Asset");

    add_import(package, core_package, object_class, kImport1OuterIndex, asset_name, kNullOuterIndex,
               false);
    add_import(package, core_package, object_class, kImport0OuterIndex, asset_name, kNullOuterIndex,
               false);
    const libuasset::ValueResult<std::string> import_cycle =
        libuasset::resolve_object_path(package, kImport0Reference);
    CHECK(!import_cycle.has_value());
    if (!import_cycle) {
        CHECK(import_cycle.error().category == libuasset::ErrorCategory::malformed_structure);
    }

    add_export(package, asset_name, kExport0Reference);
    const libuasset::ValueResult<std::string> export_cycle =
        libuasset::resolve_object_path(package, kExport0Reference);
    CHECK(!export_cycle.has_value());
    if (!export_cycle) {
        CHECK(export_cycle.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

} // namespace

int main() {
    test_explicit_package_name_precedence();
    test_top_level_package_import();
    test_nested_import_path();
    test_local_export_paths();
    test_import_nested_under_local_export();
    test_explicit_package_name_validates_outer_chain();
    test_export_under_package_import();
    test_cycle_rejection();
    return GFailures == 0 ? 0 : 1;
}
