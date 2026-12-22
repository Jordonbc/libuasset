#include <libuasset/libuasset_semantic_validation.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "semantic_consistency_validation.h"
#include "support/metadata_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

bool load_fixture(libuasset::Package& out) {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, {});
    if (!loaded) {
        return false;
    }
    out = std::move(*loaded);
    return true;
}

bool has_warning(const libuasset::Diagnostics& diagnostics, const char* section,
                 const char* text) {
    for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
        if (diagnostic.severity == libuasset::Severity::warning &&
            diagnostic.section == section && diagnostic.message.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

template <typename Mutator>
void expect_warning(const libuasset::Package& base, const char* section, const char* text,
                    Mutator mutate) {
    libuasset::Package package = base;
    mutate(package);
    libuasset::Diagnostics diagnostics;
    libuasset::validate_editor_metadata_consistency(package, diagnostics);
    CHECK(has_warning(diagnostics, section, text));
}

void test_clean_fixture(void) {
    libuasset::Package package;
    CHECK(load_fixture(package));
    libuasset::Diagnostics diagnostics;
    libuasset::validate_editor_metadata_consistency(package, diagnostics);
    CHECK(diagnostics.items().empty());
}

void test_present_empty_and_stale_counts(void) {
    libuasset::Package base;
    CHECK(load_fixture(base));
    expect_warning(base, "package-metadata", "contains no object or root entries",
                   [](libuasset::Package& package) {
                       package.metadata.object_entries.clear();
                       package.metadata.root_entries.clear();
                   });
    expect_warning(base, "package-metadata", "presence disagrees",
                   [](libuasset::Package& package) { package.summary.metadata_offset = 0; });
    expect_warning(base, "gatherable-text", "present but contains no entries",
                   [](libuasset::Package& package) {
                       package.gatherable_text.entries.clear();
                       package.summary.gatherable_text_data_count = 0;
                   });
    expect_warning(base, "semantic-consistency", "GatherableTextDataCount",
                   [](libuasset::Package& package) {
                       package.summary.gatherable_text_data_count = 99;
                   });
    expect_warning(base, "searchable-names", "contains no map entries",
                   [](libuasset::Package& package) { package.searchable_names.entries.clear(); });
    expect_warning(base, "thumbnails", "table has no entries",
                   [](libuasset::Package& package) {
                       package.thumbnails.entries.clear();
                       package.thumbnail_payload_ranges.clear();
                   });
    expect_warning(base, "semantic-consistency", "SoftObjectPathsCount",
                   [](libuasset::Package& package) {
                       package.summary.soft_object_paths_count += 1;
                   });
    expect_warning(base, "semantic-consistency", "SoftPackageReferencesCount",
                   [](libuasset::Package& package) {
                       package.summary.soft_package_references_count += 1;
                   });
    expect_warning(base, "semantic-consistency", "ImportTypeHierarchiesCount",
                   [](libuasset::Package& package) {
                       package.summary.import_type_hierarchies_count += 1;
                   });
}

void test_removed_editor_objects(void) {
    libuasset::Package base;
    CHECK(load_fixture(base));
    expect_warning(base, "package-metadata", "does not match any current import or export",
                   [](libuasset::Package& package) {
                       libuasset::MetadataObjectEntry entry =
                           package.metadata.object_entries.front();
                       entry.soft_object_path_index = -1;
                       entry.object_path = libuasset::SoftObjectPath{};
                       entry.object_path.variant =
                           libuasset::SoftObjectPath::Variant::legacy_fstring_only;
                       entry.object_path.legacy_full_path =
                           libuasset::FString::from_ascii("/Game/Test/RemovedAsset");
                       package.metadata.object_entries.push_back(std::move(entry));
                   });
    expect_warning(base, "thumbnails", "does not match any current import or export",
                   [](libuasset::Package& package) {
                       package.thumbnails.entries[0].object_path_without_package_name =
                           libuasset::FString::from_ascii("RemovedAsset");
                   });
    expect_warning(base, "asset-registry", "does not match any current import or export",
                   [](libuasset::Package& package) {
                       package.asset_registry.objects[0].object_path =
                           libuasset::FString::from_ascii("/Game/Test/RemovedAsset");
                   });
}

void test_duplicate_entries(void) {
    libuasset::Package base;
    CHECK(load_fixture(base));
    expect_warning(base, "package-metadata", "Duplicate package metadata object",
                   [](libuasset::Package& package) {
                       package.metadata.object_entries.push_back(
                           package.metadata.object_entries.front());
                   });
    expect_warning(base, "package-metadata", "Duplicate package metadata tag key",
                   [](libuasset::Package& package) {
                       package.metadata.object_entries[0].tags.push_back(
                           package.metadata.object_entries[0].tags.front());
                   });
    expect_warning(base, "package-metadata", "Duplicate package metadata root key",
                   [](libuasset::Package& package) {
                       package.metadata.root_entries.push_back(
                           package.metadata.root_entries.front());
                   });
    expect_warning(base, "searchable-names", "Duplicate searchable names entry",
                   [](libuasset::Package& package) {
                       package.searchable_names.entries.push_back(
                           package.searchable_names.entries.front());
                   });
    expect_warning(base, "searchable-names", "Duplicate searchable name reference",
                   [](libuasset::Package& package) {
                       package.searchable_names.entries[0].names.push_back(
                           package.searchable_names.entries[0].names.front());
                   });
    expect_warning(base, "thumbnails", "Duplicate thumbnail entry",
                   [](libuasset::Package& package) {
                       package.thumbnails.entries.push_back(package.thumbnails.entries.front());
                       package.thumbnail_payload_ranges.push_back(
                           package.thumbnail_payload_ranges.front());
                   });
    expect_warning(base, "asset-registry", "Duplicate asset registry object path",
                   [](libuasset::Package& package) {
                       package.asset_registry.objects.push_back(
                           package.asset_registry.objects.front());
                   });
    expect_warning(base, "asset-registry", "Duplicate asset registry tag key",
                   [](libuasset::Package& package) {
                       package.asset_registry.objects[0].tags.push_back(
                           package.asset_registry.objects[0].tags.front());
                   });
    expect_warning(base, "asset-registry", "Duplicate asset registry extra package dependency",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.extra_package_dependencies.push_back(
                           package.asset_registry.dependency.extra_package_dependencies.front());
                   });
}

void test_registry_dependency_consistency(void) {
    libuasset::Package base;
    CHECK(load_fixture(base));
    expect_warning(base, "asset-registry", "stale registry count",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.import_used_in_game.num_bits += 1;
                   });
    expect_warning(base, "asset-registry", "stale registry count",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.soft_package_used_in_game.num_bits += 1;
                   });
    expect_warning(base, "asset-registry", "word count does not match",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.import_used_in_game.words.clear();
                   });
    expect_warning(base, "asset-registry", "offset does not match",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.offset += 1U;
                   });
    expect_warning(base, "asset-registry", "DependencyDataOffset is present but",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.present = false;
                       package.asset_registry.dependency.extra_package_dependencies.clear();
                   });
    expect_warning(base, "asset-registry", "unknown flag bits",
                   [](libuasset::Package& package) {
                       package.asset_registry.dependency.extra_package_dependencies[0].flags = 4U;
                   });
    expect_warning(base, "package-metadata", "outside the soft object path table",
                   [](libuasset::Package& package) {
                       package.metadata.object_entries[0].soft_object_path_index = 99;
                   });
    expect_warning(base, "package-metadata", "differs from its indexed soft object path",
                   [](libuasset::Package& package) {
                       package.metadata.object_entries[0].object_path.variant =
                           libuasset::SoftObjectPath::Variant::legacy_fstring_only;
                       package.metadata.object_entries[0].object_path.legacy_full_path =
                           libuasset::FString::from_ascii("/Game/Test/Other");
                   });
}

void test_public_report_api(void) {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    lu_package* package =
        lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_semantic_validation_report* report = nullptr;
    CHECK(lu_package_validate_semantic_consistency(package, &report, &error) == LU_OK);
    CHECK(report != nullptr);
    CHECK(lu_semantic_validation_report_count(report) == 0U);
    lu_severity severity = LU_SEVERITY_INFO;
    lu_string section;
    lu_string message;
    std::memset(&section, 0, sizeof(section));
    std::memset(&message, 0, sizeof(message));
    CHECK(lu_semantic_validation_report_get(report, 0U, &severity, &section, &message, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_semantic_validation_report_count(nullptr) == 0U);
    lu_semantic_validation_report_release(nullptr);
    lu_semantic_validation_report_release(report);
    lu_package_release(package);

    libuasset::Package mutated;
    CHECK(load_fixture(mutated));
    mutated.metadata.object_entries.clear();
    mutated.metadata.root_entries.clear();
    lu_package handle;
    handle.package = std::move(mutated);
    lu_semantic_validation_report* warning_report = nullptr;
    CHECK(lu_package_validate_semantic_consistency(&handle, &warning_report, &error) == LU_OK);
    CHECK(warning_report != nullptr &&
          lu_semantic_validation_report_count(warning_report) >= 1U);
    if (warning_report != nullptr && lu_semantic_validation_report_count(warning_report) >= 1U) {
        CHECK(lu_semantic_validation_report_get(warning_report, 0U, &severity, &section,
                                                &message, &error) == LU_OK);
        CHECK(severity == LU_SEVERITY_WARNING && section.length != 0U && message.length != 0U);
        lu_string_release(&section);
        lu_string_release(&message);
    }
    lu_semantic_validation_report_release(warning_report);

    lu_semantic_validation_report* sentinel =
        reinterpret_cast<lu_semantic_validation_report*>(static_cast<std::uintptr_t>(1U));
    CHECK(lu_package_validate_semantic_consistency(nullptr, &sentinel, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel ==
          reinterpret_cast<lu_semantic_validation_report*>(static_cast<std::uintptr_t>(1U)));
    CHECK(lu_package_validate_semantic_consistency(&handle, nullptr, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_clean_fixture();
    test_present_empty_and_stale_counts();
    test_removed_editor_objects();
    test_duplicate_entries();
    test_registry_dependency_consistency();
    test_public_report_api();
    return GFailures == 0 ? 0 : 1;
}
