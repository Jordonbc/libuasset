// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/validation/dependency_validation.h>
#include <libuasset/advanced/validation/validation_report.h>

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

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum {
    kNameNone = 0,
    kNameCore = 1,
    kNamePackage = 2,
    kNameSelf = 3,
    kNameAsset = 4,
    kNameSoftDecl = 5,
    kNameShared = 6,
    kNameSoftPath = 7,
    kNameLegacy = 8,
    kNameLegacy2 = 9,
    kNameHardOther = 10,
    kNameDuplicateLower = 11,
    kNameOtherAsset = 12
};

libuasset::NameRef ref(std::int32_t index) {
    return libuasset::NameRef{index, 0};
}

void add_name(libuasset::Package& package, const char* text) {
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(text);
    package.names.entries().push_back(std::move(entry));
}

libuasset::Package build_package() {
    libuasset::Package package;
    package.programmatic = true;
    package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    const char* names[] = {
        "None",         "/Script/CoreUObject", "Package",         "/Game/Self",
        "Asset",        "/Game/SoftDecl",      "/Game/Shared",    "/Game/SoftPath",
        "/Game/Legacy", "/Game/Legacy2",       "/Game/HardOther", "/game/softdecl",
        "OtherAsset",
    };
    for (const char* text : names) {
        add_name(package, text);
    }

    libuasset::ImportEntry hard_shared;
    hard_shared.class_package = ref(kNameCore);
    hard_shared.class_name = ref(kNamePackage);
    hard_shared.outer_index = 0;
    hard_shared.object_name = ref(kNameAsset);
    hard_shared.has_package_name = true;
    hard_shared.package_name = ref(kNameShared);
    package.imports.entries().push_back(hard_shared);

    libuasset::ImportEntry hard_other;
    hard_other.class_package = ref(kNameCore);
    hard_other.class_name = ref(kNamePackage);
    hard_other.outer_index = 0;
    hard_other.object_name = ref(kNameAsset);
    hard_other.has_package_name = true;
    hard_other.package_name = ref(kNameHardOther);
    package.imports.entries().push_back(hard_other);

    package.soft_package_references.present = true;
    package.soft_package_references.references = {
        ref(kNameSoftDecl), ref(kNameShared),         ref(kNameNone),
        ref(kNameSoftDecl), ref(kNameDuplicateLower), ref(kNameSelf),
    };

    libuasset::SoftObjectPath soft_path;
    soft_path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    soft_path.package_name = ref(kNameSoftPath);
    soft_path.asset_name = ref(kNameAsset);
    soft_path.sub_path.bytes = "Sub";
    package.soft_object_paths.entries.push_back(soft_path);

    libuasset::SoftObjectPath soft_path_second = soft_path;
    soft_path_second.asset_name = ref(kNameOtherAsset);
    soft_path_second.sub_path.bytes = "Other";
    package.soft_object_paths.entries.push_back(soft_path_second);

    libuasset::SoftObjectPath null_path;
    null_path.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    package.soft_object_paths.entries.push_back(null_path);

    libuasset::SoftObjectPath package_without_name;
    package_without_name.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    package_without_name.asset_name = ref(kNameAsset);
    package.soft_object_paths.entries.push_back(package_without_name);

    libuasset::SoftObjectPath legacy_name;
    legacy_name.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
    legacy_name.legacy_asset_path = ref(kNameLegacy);
    legacy_name.legacy_sub_path = libuasset::FString::from_ascii("Sub");
    package.soft_object_paths.entries.push_back(legacy_name);

    libuasset::SoftObjectPath legacy_full;
    legacy_full.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    legacy_full.legacy_full_path = libuasset::FString::from_ascii("/Game/Legacy2.Asset:Sub");
    package.soft_object_paths.entries.push_back(legacy_full);

    libuasset::SoftObjectPath self_path;
    self_path.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    self_path.legacy_full_path = libuasset::FString::from_ascii("/Game/Self.Asset");
    package.soft_object_paths.entries.push_back(self_path);
    return package;
}

std::string string_text(const uasset_string& value) {
    if (value.data == nullptr || value.length == 0U) {
        return {};
    }
    return std::string(value.data, value.length);
}

bool dependency_contains(const uasset_package* package, uasset_dependency_class kind,
                         const char* name) {
    const uint32_t count = uasset_package_dependency_count(package, kind);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_string value;
        std::memset(&value, 0, sizeof(value));
        if (uasset_package_get_dependency(package, kind, index, &value, nullptr) == UASSET_OK &&
            string_text(value) == name) {
            uasset_string_release(&value);
            return true;
        }
        uasset_string_release(&value);
    }
    return false;
}

bool has_finding(const uasset_soft_dependency_report* report, uint32_t kind,
                 const char* package_name, uint32_t flags, uint32_t entry_index) {
    const uint32_t count = uasset_soft_dependency_report_count(report);
    for (uint32_t index = 0U; index < count; ++index) {
        uasset_soft_dependency_finding_info info;
        std::memset(&info, 0, sizeof(info));
        uasset_string name;
        uasset_string detail;
        std::memset(&name, 0, sizeof(name));
        std::memset(&detail, 0, sizeof(detail));
        if (uasset_soft_dependency_report_get(report, index, &info, &name, &detail, nullptr) !=
            UASSET_OK) {
            continue;
        }
        const bool matches = info.struct_size == sizeof(info) && info.kind == kind &&
                             info.source_flags == flags && info.entry_index == entry_index &&
                             string_text(name) == package_name && string_text(detail).size() > 0U;
        uasset_string_release(&name);
        uasset_string_release(&detail);
        if (matches) {
            return true;
        }
    }
    return false;
}

void test_existing_dependency_normalization_and_classes() {
    uasset_package handle;
    handle.package = build_package();
    const uint32_t hard_count = uasset_package_dependency_count(&handle, UASSET_DEPENDENCY_HARD);
    CHECK(hard_count >= 2U);
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_HARD, "/Game/Shared"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_HARD, "/Game/HardOther"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_HARD, "/Script/CoreUObject"));

    CHECK(uasset_package_dependency_count(&handle, UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION) ==
          2U);
    CHECK(
        dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/SoftDecl"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/Shared"));
    CHECK(!dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/Self"));

    CHECK(uasset_package_dependency_count(&handle, UASSET_DEPENDENCY_SOFT_OBJECT_PATH) == 3U);
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/SoftPath"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/Legacy"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/Legacy2"));
    CHECK(!dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/Self"));

    // Overlap between hard imports and soft declarations remains visible in both classes.
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_HARD, "/Game/Shared"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/Shared"));
    // Missing external targets remain reported without error; no external package is loaded.
    CHECK(
        dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/SoftDecl"));
    CHECK(dependency_contains(&handle, UASSET_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/SoftPath"));
}

void test_soft_dependency_findings() {
    uasset_package handle;
    handle.package = build_package();
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_soft_dependency_report* report = nullptr;
    CHECK(uasset_package_validate_soft_dependencies(&handle, &report, &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    CHECK(uasset_soft_dependency_report_count(report) == 14U);
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_EMPTY_DECLARATION, "", 0x1U, 2U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_DUPLICATE_DECLARATION, "/Game/SoftDecl", 0x1U,
                      3U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_DUPLICATE_DECLARATION, "/game/softdecl", 0x1U,
                      4U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_SELF_REFERENCE, "/Game/Self", 0x1U, 5U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_SELF_REFERENCE, "/Game/Self", 0x2U, 6U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_PATH_WITHOUT_PACKAGE, "", 0x2U, 3U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE, "/Game/SoftPath",
                      0x2U, 0U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE, "/Game/Legacy", 0x2U,
                      4U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE, "/Game/Legacy2", 0x2U,
                      5U));
    CHECK(
        has_finding(report, UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/SoftDecl", 0x1U, 0U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/Shared", 0x5U, 1U));
    CHECK(
        has_finding(report, UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/SoftPath", 0x2U, 2U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/Legacy", 0x2U, 3U));
    CHECK(has_finding(report, UASSET_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/Legacy2", 0x2U, 4U));

    uasset_soft_dependency_finding_info sentinel_info;
    std::memset(&sentinel_info, 0x5A, sizeof(sentinel_info));
    uasset_string name;
    uasset_string detail;
    std::memset(&name, 0, sizeof(name));
    std::memset(&detail, 0, sizeof(detail));
    uasset_error access_error;
    std::memset(&access_error, 0, sizeof(access_error));
    CHECK(uasset_soft_dependency_report_get(report, 99U, &sentinel_info, &name, &detail,
                                            &access_error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_info.kind == 0x5A5A5A5AU);
    CHECK(uasset_soft_dependency_report_get(nullptr, 0U, &sentinel_info, &name, &detail,
                                            &access_error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_soft_dependency_report_count(nullptr) == 0U);
    uasset_soft_dependency_report_release(nullptr);
    uasset_soft_dependency_report_release(report);
}

static void test_strict_validation_does_not_fail_on_external_soft_targets() {
    libuasset::Package package;
    package.programmatic = true;
    package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    package.summary.name_count = 6;
    package.summary.import_count = 2;
    package.summary.export_count = 0;
    package.summary.preload_dependency_count = -1;
    package.summary.payload_toc_offset = -1;
    package.summary.data_resource_offset = -1;
    package.summary.soft_package_references_count = 1;
    add_name(package, "None");
    add_name(package, "/Script/CoreUObject");
    add_name(package, "Package");
    add_name(package, "Class");
    add_name(package, "Object");
    add_name(package, "/Game/ExternalTarget");
    libuasset::ImportEntry package_import;
    package_import.class_package = ref(1);
    package_import.class_name = ref(2);
    package_import.object_name = ref(0);
    package.imports.entries().push_back(package_import);
    libuasset::ImportEntry object_import;
    object_import.class_package = ref(1);
    object_import.class_name = ref(3);
    object_import.object_name = ref(4);
    object_import.outer_index = -1;
    package.imports.entries().push_back(object_import);
    package.soft_package_references.present = true;
    package.soft_package_references.references = {ref(5)};
    package.summary.soft_package_references_count = 1;
    package.summary.names_referenced_from_export_data_count = 5;
    package.summary.soft_package_references_offset = 0;
    uasset_package handle;
    handle.package = std::move(package);
    handle.package.validation_mode = libuasset::ValidationMode::strict;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate(&handle, 0U, &error) == UASSET_OK);

    uasset_validation_report_options options;
    uasset_validation_report_options_init(&options);
    options.validation_mode = static_cast<std::uint8_t>(UASSET_VALIDATION_MODE_STRICT);
    uasset_validation_report* report = nullptr;
    CHECK(uasset_package_validate_layers_with_options(&handle, nullptr, &options, &report,
                                                      &error) == UASSET_OK);
    CHECK(report != nullptr);
    if (report != nullptr) {
        bool has_soft_error = false;
        for (std::uint32_t index = 0U; index < uasset_validation_report_count(report); ++index) {
            uasset_validation_finding_info info{};
            uasset_string message{};
            if (uasset_validation_report_get(report, index, &info, &message, nullptr) ==
                    UASSET_OK &&
                info.severity == UASSET_SEVERITY_ERROR &&
                std::string(info.section) == "soft-dependencies") {
                has_soft_error = true;
            }
            uasset_string_release(&message);
        }
        CHECK(has_soft_error);
        uasset_validation_report_release(report);
    }
}

void test_clean_and_error_invariants() {
    uasset_package empty_handle;
    empty_handle.package.programmatic = true;
    empty_handle.package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    uasset_soft_dependency_report* report = nullptr;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_validate_soft_dependencies(&empty_handle, &report, &error) == UASSET_OK);
    CHECK(report != nullptr && uasset_soft_dependency_report_count(report) == 0U);
    uasset_soft_dependency_report_release(report);

    report = reinterpret_cast<uasset_soft_dependency_report*>(static_cast<std::uintptr_t>(1U));
    CHECK(uasset_package_validate_soft_dependencies(nullptr, &report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(report ==
          reinterpret_cast<uasset_soft_dependency_report*>(static_cast<std::uintptr_t>(1U)));
    CHECK(uasset_package_validate_soft_dependencies(&empty_handle, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_existing_dependency_normalization_and_classes();
    test_soft_dependency_findings();
    test_strict_validation_does_not_fail_on_external_soft_targets();
    test_clean_and_error_invariants();
    return GFailures == 0 ? 0 : 1;
}
