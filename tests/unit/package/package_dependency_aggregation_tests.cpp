// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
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

void add_name(libuasset::Package& package, const char* text) {
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(text);
    package.names.entries().push_back(std::move(entry));
}

libuasset::NameRef ref(std::int32_t index) {
    return libuasset::NameRef{index, 0};
}

bool contains(const std::vector<std::string>& values, const std::string& expected) {
    for (const std::string& value : values) {
        if (value == expected) {
            return true;
        }
    }
    return false;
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
        "Asset",               // 4
        "/Game/SoftDecl",      // 5
        "/Game/SoftPath",      // 6
        "/Game/UsedImport",    // 7
        "/Game/UsedSoft",      // 8
        "/Game/Extra",         // 9
        "/Game/Legacy",        // 10
        "/Game/Self",          // 11
    };
    for (const char* text : names) {
        add_name(package, text);
    }

    libuasset::ImportEntry import0;
    import0.class_package = ref(1);
    import0.class_name = ref(2);
    import0.outer_index = 0;
    import0.object_name = ref(3);
    package.imports.entries().push_back(import0);

    libuasset::ImportEntry import1;
    import1.class_package = ref(1);
    import1.class_name = ref(4);
    import1.outer_index = -1; // Import 0.
    import1.object_name = ref(4);
    package.imports.entries().push_back(import1);

    libuasset::ImportEntry import2;
    import2.class_package = ref(1);
    import2.class_name = ref(4);
    import2.outer_index = 0;
    import2.object_name = ref(4);
    import2.has_package_name = true;
    import2.package_name = ref(7);
    package.imports.entries().push_back(import2);

    libuasset::ImportEntry import3;
    import3.class_package = ref(1);
    import3.class_name = ref(4);
    import3.outer_index = 0;
    import3.object_name = ref(4);
    import3.has_package_name = true;
    import3.package_name = ref(11); // Self reference, must be excluded.
    package.imports.entries().push_back(import3);

    libuasset::ExportEntry export0;
    export0.class_index = -1;
    export0.first_export_dependency = 0;
    export0.serialization_before_serialization_dependencies = 1;
    export0.create_before_serialization_dependencies = 1;
    libuasset::ExportEntry export1;
    export1.class_index = -1;
    export1.first_export_dependency = -1;
    package.exports.entries().push_back(export0);
    package.exports.entries().push_back(export1);
    package.depends_map.present = true;
    package.depends_map.export_dependencies = {
        {1, -2}, // Local export 0 plus import 1.
        {},
    };
    package.preload_dependencies = {-2, -3};

    package.soft_package_references.present = true;
    package.soft_package_references.references = {ref(5), ref(8)};

    libuasset::SoftObjectPath direct;
    direct.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    direct.package_name = ref(6);
    direct.asset_name = ref(4);
    package.soft_object_paths.entries.push_back(direct);
    libuasset::SoftObjectPath null_path;
    null_path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    package.soft_object_paths.entries.push_back(null_path);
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

void test_dependency_aggregation() {
    libuasset::Package package = build_package();
    libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package);
    CHECK(set.has_value());
    if (!set) {
        return;
    }
    CHECK(contains(set->hard_packages, "/Game/External"));
    CHECK(contains(set->hard_packages, "/Script/CoreUObject"));
    CHECK(contains(set->hard_packages, "/Game/UsedImport"));
    CHECK(!contains(set->hard_packages, "/Game/Self"));
    CHECK(contains(set->soft_package_declarations, "/Game/SoftDecl"));
    CHECK(contains(set->soft_package_declarations, "/Game/UsedSoft"));
    CHECK(contains(set->soft_object_path_packages, "/Game/SoftPath"));
    CHECK(contains(set->soft_object_path_packages, "/Game/Legacy"));
    CHECK(!contains(set->soft_object_path_packages, "/Game/Self"));
    CHECK(contains(set->registry_used_import_packages, "/Game/UsedImport"));
    CHECK(contains(set->registry_used_soft_packages, "/Game/UsedSoft"));
    CHECK(contains(set->registry_extra_packages, "/Game/Extra"));
    CHECK(set->preload_edges.size() == 2U);
    if (set->preload_edges.size() == 2U) {
        CHECK(set->preload_edges[0].source_export_index == 0);
        CHECK(set->preload_edges[0].category == 1);
        CHECK(set->preload_edges[0].target_package_index == -2);
        CHECK(set->preload_edges[0].target_package_name == "/Game/External");
        CHECK(set->preload_edges[1].category == 2);
        CHECK(set->preload_edges[1].target_package_index == -3);
        CHECK(set->preload_edges[1].target_package_name == "/Game/UsedImport");
    }

    uasset_package handle{};
    handle.package = std::move(package);
    uasset_error error{};
    CHECK(uasset_package_dependency_count(&handle, UASSET_DEPENDENCY_HARD) ==
          static_cast<uint32_t>(set->hard_packages.size()));
    uasset_string name{};
    CHECK(uasset_package_get_dependency(&handle, UASSET_DEPENDENCY_HARD, 0, &name, &error) ==
          UASSET_OK);
    CHECK(name.data != nullptr && std::string(name.data, name.length) == "/Game/External");
    uasset_string_release(&name);
    CHECK(uasset_package_dependency_count(&handle, static_cast<uasset_dependency_class>(99)) == 0U);
    CHECK(uasset_package_get_dependency(&handle, static_cast<uasset_dependency_class>(99), 0, &name,
                                        &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_dependency_edge_count(&handle) == 2U);
    uasset_dependency_edge_info edge{};
    uasset_string target{};
    CHECK(uasset_package_get_dependency_edge(&handle, 1, &edge, &target, &error) == UASSET_OK);
    CHECK(edge.struct_size == sizeof(uasset_dependency_edge_info));
    CHECK(edge.source_export_index == 0);
    CHECK(edge.category == 2);
    CHECK(edge.target_package_index == -3);
    CHECK(target.data != nullptr && std::string(target.data, target.length) == "/Game/UsedImport");
    uasset_string_release(&target);
    CHECK(uasset_package_get_dependency_edge(&handle, 2, &edge, &target, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

/** Verifies ordered category blocks, repeated targets and local export targets. */
void test_preload_category_blocks() {
    constexpr std::int32_t kSourceExportIndex = 0;
    constexpr std::int32_t kFirstExportDependency = 1;
    constexpr std::int32_t kCategoryCounts[4] = {2, 1, 2, 1};
    constexpr std::int32_t kImportTarget = -1;
    constexpr std::int32_t kLocalExport1Target = 2;
    constexpr std::int32_t kLocalExport2Target = 3;
    constexpr std::int32_t kExpectedTargets[6] = {
        kImportTarget, kLocalExport1Target, kLocalExport2Target,
        kImportTarget, kLocalExport1Target, kImportTarget,
    };
    constexpr std::int32_t kExpectedCategories[6] = {1, 1, 2, 3, 3, 4};
    constexpr std::size_t kExpectedEdgeCount = 6U;

    libuasset::Package package;
    package.programmatic = true;
    package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    add_name(package, "None");
    add_name(package, "/Script/CoreUObject");
    add_name(package, "Package");
    add_name(package, "/Game/External");

    libuasset::ImportEntry import;
    import.class_package = ref(1);
    import.class_name = ref(2);
    import.outer_index = 0;
    import.object_name = ref(3);
    package.imports.entries().push_back(import);

    libuasset::ExportEntry source;
    source.class_index = -1;
    source.first_export_dependency = kFirstExportDependency;
    source.serialization_before_serialization_dependencies = kCategoryCounts[0];
    source.create_before_serialization_dependencies = kCategoryCounts[1];
    source.serialization_before_create_dependencies = kCategoryCounts[2];
    source.create_before_create_dependencies = kCategoryCounts[3];
    package.exports.entries().push_back(source);
    libuasset::ExportEntry export1;
    export1.class_index = -1;
    package.exports.entries().push_back(export1);
    libuasset::ExportEntry export2;
    export2.class_index = -1;
    package.exports.entries().push_back(export2);

    package.preload_dependencies = {0,
                                    kImportTarget,
                                    kLocalExport1Target,
                                    kLocalExport2Target,
                                    kImportTarget,
                                    kLocalExport1Target,
                                    kImportTarget};

    libuasset::ValueResult<libuasset::PackageDependencySet> set =
        libuasset::collect_package_dependencies(package);
    CHECK(set.has_value());
    if (!set) {
        return;
    }
    CHECK(set->preload_edges.size() == kExpectedEdgeCount);
    if (set->preload_edges.size() != kExpectedEdgeCount) {
        return;
    }
    for (std::size_t index = 0U; index < kExpectedEdgeCount; ++index) {
        const libuasset::PackagePreloadDependencyEdge& edge = set->preload_edges[index];
        CHECK(edge.source_export_index == kSourceExportIndex);
        CHECK(edge.category == kExpectedCategories[index]);
        CHECK(edge.target_package_index == kExpectedTargets[index]);
        const char* expected_name = edge.target_package_index < 0 ? "/Game/External" : "";
        CHECK(edge.target_package_name == expected_name);
    }
}

} // namespace

int main() {
    test_dependency_aggregation();
    test_preload_category_blocks();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_dependency_aggregation\n";
        return 0;
    }
    std::cerr << GFailures << " package dependency aggregation check(s) failed\n";
    return 1;
}
