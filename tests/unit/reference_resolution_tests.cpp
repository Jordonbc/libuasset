#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

#include "package.h"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++g_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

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
    entry.first_export_dependency = -1;
    const std::uint8_t payload[1] = {0};
    std::uint32_t index = 0;
    const libuasset::Status status =
        package.add_export(entry, std::span<const std::uint8_t>(payload, 1), index);
    CHECK(status.has_value());
    return index;
}

void expect_path(const libuasset::Package& package, std::int32_t package_index,
                 std::string_view hint, std::string_view expected) {
    const libuasset::ValueResult<std::string> path =
        libuasset::resolve_object_path(package, package_index, hint);
    if (!path) {
        std::cerr << "unexpected resolve error: " << path.error().message << "\n";
        ++g_failures;
        return;
    }
    if (*path != expected) {
        std::cerr << "path mismatch: expected '" << expected << "', got '" << *path << "'\n";
        ++g_failures;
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
        add_import(package, class_package, package_class, 0, ignored_package, 0, false);
    const std::int32_t chained_outer = -static_cast<std::int32_t>(outer_import) - 1;
    add_import(package, class_package, object_class, chained_outer, asset_name,
               external_package, true);

    expect_path(package, -2, "/Game/Hint", "/Game/External.Asset");
    expect_path(package, -2, "", "/Game/External.Asset");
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

    add_import(package, core_package, package_class, 0, core_package, 0, false);
    add_import(package, core_package, object_class, -1, object_name, 0, false);

    expect_path(package, -1, "", "/Script/CoreUObject");
    expect_path(package, -1, "/Game/Hint", "/Script/CoreUObject");
    expect_path(package, -2, "", "/Script/CoreUObject.Object");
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

    add_import(package, core_package, package_class, 0, package_name, 0, false);
    add_import(package, core_package, class_name, -1, class_name, 0, false);
    add_import(package, core_package, class_name, -2, sub_name, 0, false);

    expect_path(package, -3, "", "/Game/Pkg.Class:Sub");
    expect_path(package, -3, "/Game/Hint", "/Game/Pkg.Class:Sub");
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
    add_export(package, asset_name, 0);
    add_export(package, property_name, 1);

    expect_path(package, 1, "", "TestAsset");
    expect_path(package, 2, "", "TestAsset:TestProp");
    expect_path(package, 1, "/Game/Hint", "/Game/Hint.TestAsset");
    expect_path(package, 2, "/Game/Hint", "/Game/Hint.TestAsset:TestProp");

    package.summary.package_name = libuasset::FString::from_ascii("/Game/Example/Asset");
    expect_path(package, 1, "", "/Game/Example/Asset.TestAsset");
    expect_path(package, 2, "", "/Game/Example/Asset.TestAsset:TestProp");
    expect_path(package, 2, "/Game/Hint", "/Game/Hint.TestAsset:TestProp");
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

    const std::uint32_t export_index = add_export(package, asset_name, 0);
    const std::int32_t export_reference = static_cast<std::int32_t>(export_index) + 1;
    add_import(package, core_package, object_class, export_reference, instance_name, 0, false);

    expect_path(package, -1, "", "/Game/Example/Asset.TestAsset:Instance");
    expect_path(package, -1, "/Game/Hint", "/Game/Hint.TestAsset:Instance");

    package.summary.package_name = libuasset::FString::empty();
    expect_path(package, -1, "", "TestAsset:Instance");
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

    add_import(package, core_package, package_class, 0, core_package, 0, false);
    add_export(package, asset_name, -1);

    expect_path(package, 1, "", "/Script/CoreUObject.Asset");
    expect_path(package, 1, "/Game/Hint", "/Script/CoreUObject.Asset");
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

    add_import(package, core_package, object_class, -2, asset_name, 0, false);
    add_import(package, core_package, object_class, -1, asset_name, 0, false);
    const libuasset::ValueResult<std::string> import_cycle =
        libuasset::resolve_object_path(package, -1);
    CHECK(!import_cycle.has_value());
    if (!import_cycle) {
        CHECK(import_cycle.error().category == libuasset::ErrorCategory::malformed_structure);
    }

    add_export(package, asset_name, 1);
    const libuasset::ValueResult<std::string> export_cycle =
        libuasset::resolve_object_path(package, 1);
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
    test_export_under_package_import();
    test_cycle_rejection();
    return g_failures == 0 ? 0 : 1;
}
