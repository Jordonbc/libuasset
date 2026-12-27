// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void add_name(libuasset::Package& package, const char* text) {
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(text);
    package.names.entries().push_back(std::move(entry));
}

libuasset::NameRef ref(std::int32_t index) {
    return libuasset::NameRef{index, 0};
}

libuasset::Package build_package() {
    libuasset::Package package;
    package.programmatic = true;
    package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    const char* names[] = {
        "None",                // 0
        "/Script/CoreUObject", // 1
        "Package",             // 2
        "/Game/External",      // 3
        "/Game/Asset",         // 4
        "/Game/SoftDecl",      // 5
        "/Game/SoftPath",      // 6
        "/Game/UsedImport",    // 7
        "/Game/UsedSoft",      // 8
        "/Game/Extra",         // 9
        "/Game/Legacy",        // 10
        "/Game/Self",          // 11
        "/game/softdecl",      // 12
    };
    for (const char* text : names) {
        add_name(package, text);
    }

    auto add_import = [&](bool has_package, std::int32_t package_name, std::int32_t outer) {
        libuasset::ImportEntry entry;
        entry.class_package = ref(1);
        entry.class_name = ref(2);
        entry.outer_index = outer;
        entry.object_name = ref(4);
        entry.has_package_name = has_package;
        entry.package_name = has_package ? ref(package_name) : ref(0);
        package.imports.entries().push_back(entry);
    };
    add_import(false, 0, 0);  // Package import with object_name External.
    add_import(false, 0, -1); // Nested under import 0; outer walk stops at top-level package.
    add_import(true, 7, 0);   // UsedImport.
    add_import(true, 11, 0);  // Self reference, must be excluded.
    add_import(true, 3, 0);   // Case-insensitive duplicate of External.

    libuasset::ExportEntry source;
    source.class_index = -1;
    source.first_export_dependency = 0;
    source.serialization_before_serialization_dependencies = 1;
    libuasset::ExportEntry export1;
    export1.class_index = -1;
    package.exports.entries().push_back(source);
    package.exports.entries().push_back(export1);
    package.depends_map.present = true;
    package.depends_map.export_dependencies = {{1, -2}, {}};

    package.soft_package_references.present = true;
    package.soft_package_references.references = {ref(5), ref(8), ref(12)};

    libuasset::SoftObjectPath direct;
    direct.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    direct.package_name = ref(12); // Cross-category duplicate of SoftDecl.
    direct.asset_name = ref(4);
    package.soft_object_paths.entries.push_back(direct);
    libuasset::SoftObjectPath path;
    path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    path.package_name = ref(6);
    path.asset_name = ref(4);
    package.soft_object_paths.entries.push_back(path);
    libuasset::SoftObjectPath legacy;
    legacy.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    legacy.legacy_full_path = libuasset::FString::from_ascii("/Game/Legacy.Asset:Sub");
    package.soft_object_paths.entries.push_back(legacy);
    libuasset::SoftObjectPath self_path;
    self_path.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    self_path.legacy_full_path = libuasset::FString::from_ascii("/Game/Self.Asset");
    package.soft_object_paths.entries.push_back(self_path);

    package.asset_registry.dependency.present = true;
    package.asset_registry.dependency.import_used_in_game.num_bits = 4;
    package.asset_registry.dependency.import_used_in_game.words = {1U << 2U};
    package.asset_registry.dependency.soft_package_used_in_game.num_bits = 2;
    package.asset_registry.dependency.soft_package_used_in_game.words = {1U << 1U};
    libuasset::ExtraPackageDependency extra;
    extra.name = ref(9);
    extra.flags = 3U;
    package.asset_registry.dependency.extra_package_dependencies.push_back(extra);
    return package;
}

bool string_equals(const uasset_string& value, const char* expected) {
    const std::size_t length = std::strlen(expected);
    return value.data != nullptr && value.length == length &&
           (length == 0U || std::memcmp(value.data, expected, length) == 0);
}

void test_aggregated_categories() {
    uasset_package handle{};
    handle.package = build_package();
    uasset_error error{};
    uasset_dependency_snapshot* snapshot = nullptr;
    CHECK(uasset_package_read_dependencies(&handle, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != nullptr);
    if (snapshot == nullptr) {
        return;
    }
    CHECK(error.code == UASSET_OK);
    CHECK(uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD) == 4U);
    CHECK(uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT) == 5U);
    const char* const hard[] = {"/Game/Asset", "/Script/CoreUObject", "/Game/UsedImport",
                                "/Game/External"};
    const char* const soft[] = {"/Game/SoftDecl", "/Game/UsedSoft", "/Game/SoftPath",
                                "/Game/Legacy", "/Game/Extra"};
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        uasset_string name{};
        CHECK(uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, index,
                                             &name, &error) == UASSET_OK);
        CHECK(string_equals(name, hard[index]));
        uasset_string_release(&name);
    }
    for (std::uint32_t index = 0U; index < 5U; ++index) {
        uasset_string name{};
        CHECK(uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT, index,
                                             &name, &error) == UASSET_OK);
        CHECK(string_equals(name, soft[index]));
        uasset_string_release(&name);
    }

    handle.package.imports.entries().clear();
    handle.package.soft_package_references.references.clear();
    handle.package.soft_object_paths.entries.clear();
    handle.package.asset_registry.dependency.extra_package_dependencies.clear();
    CHECK(uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD) == 4U);
    CHECK(uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT) == 5U);
    uasset_dependency_snapshot_release(snapshot);
}

void test_invalid_arguments() {
    uasset_error error{};
    uasset_dependency_snapshot* snapshot = nullptr;
    CHECK(uasset_package_read_dependencies(nullptr, &snapshot, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(snapshot == nullptr);
    uasset_package handle{};
    handle.package = build_package();
    CHECK(uasset_package_read_dependencies(&handle, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_read_dependencies(&handle, &snapshot, &error) == UASSET_OK);
    CHECK(snapshot != nullptr);
    if (snapshot == nullptr) {
        return;
    }
    const auto invalid = static_cast<uasset_dependency_category>(99);
    CHECK(uasset_dependency_snapshot_count(snapshot, invalid) == 0U);
    CHECK(uasset_dependency_snapshot_count(nullptr, UASSET_DEPENDENCY_CATEGORY_HARD) == 0U);
    char sentinel = 0;
    uasset_string name{&sentinel, 77U};
    CHECK(uasset_dependency_snapshot_get(snapshot, invalid, 0U, &name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(name.data == &sentinel && name.length == 77U);
    CHECK(uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, 4U, &name,
                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(name.data == &sentinel && name.length == 77U);
    CHECK(uasset_dependency_snapshot_get(nullptr, UASSET_DEPENDENCY_CATEGORY_HARD, 0U, &name,
                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, 0U, nullptr,
                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(name.data == &sentinel && name.length == 77U);
    uasset_dependency_snapshot* unchanged = snapshot;
    CHECK(uasset_package_read_dependencies(nullptr, &unchanged, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == snapshot);
    CHECK(uasset_package_read_dependencies(nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_read_dependencies(&handle, &unchanged, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged == snapshot);
    uasset_dependency_snapshot* fresh = nullptr;
    CHECK(uasset_package_read_dependencies(&handle, &fresh, &error) == UASSET_OK);
    CHECK(fresh != nullptr && fresh != snapshot);
    uasset_dependency_snapshot_release(fresh);
    uasset_dependency_snapshot_release(snapshot);
    uasset_dependency_snapshot_release(nullptr);
}

void test_malformed_dependency_error() {
    uasset_package handle{};
    handle.package.programmatic = true;
    handle.package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    add_name(handle.package, "None");
    libuasset::ImportEntry cyclic;
    cyclic.outer_index = -3; // Points at out-of-range import 2.
    handle.package.imports.entries().push_back(cyclic);
    uasset_error error{};
    uasset_dependency_snapshot* snapshot = nullptr;
    CHECK(uasset_package_read_dependencies(&handle, &snapshot, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(snapshot == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
}

} // namespace

int main() {
    test_aggregated_categories();
    test_invalid_arguments();
    test_malformed_dependency_error();
    if (GFailures == 0) {
        std::printf("[PASS] unit.simple_package_dependency\n");
        return 0;
    }
    std::fprintf(stderr, "%d simple package dependency check(s) failed\n", GFailures);
    return 1;
}
