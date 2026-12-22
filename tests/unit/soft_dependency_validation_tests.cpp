#include <libuasset/libuasset_dependency_validation.h>
#include <libuasset/libuasset_metadata.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "package.h"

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

libuasset::NameRef ref(std::int32_t index) { return libuasset::NameRef{index, 0}; }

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
        "None",
        "/Script/CoreUObject",
        "Package",
        "/Game/Self",
        "Asset",
        "/Game/SoftDecl",
        "/Game/Shared",
        "/Game/SoftPath",
        "/Game/Legacy",
        "/Game/Legacy2",
        "/Game/HardOther",
        "/game/softdecl",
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
        ref(kNameSoftDecl), ref(kNameShared), ref(kNameNone), ref(kNameSoftDecl),
        ref(kNameDuplicateLower), ref(kNameSelf),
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

std::string string_text(const lu_string& value) {
    if (value.data == nullptr || value.length == 0U) {
        return {};
    }
    return std::string(value.data, value.length);
}

bool dependency_contains(const lu_package* package, lu_dependency_class kind, const char* name) {
    const uint32_t count = lu_package_dependency_count(package, kind);
    for (uint32_t index = 0U; index < count; ++index) {
        lu_string value;
        std::memset(&value, 0, sizeof(value));
        if (lu_package_get_dependency(package, kind, index, &value, nullptr) == LU_OK &&
            string_text(value) == name) {
            lu_string_release(&value);
            return true;
        }
        lu_string_release(&value);
    }
    return false;
}

bool has_finding(const lu_soft_dependency_report* report, uint32_t kind, const char* package_name,
                 uint32_t flags, uint32_t entry_index) {
    const uint32_t count = lu_soft_dependency_report_count(report);
    for (uint32_t index = 0U; index < count; ++index) {
        lu_soft_dependency_finding_info info;
        std::memset(&info, 0, sizeof(info));
        lu_string name;
        lu_string detail;
        std::memset(&name, 0, sizeof(name));
        std::memset(&detail, 0, sizeof(detail));
        if (lu_soft_dependency_report_get(report, index, &info, &name, &detail, nullptr) != LU_OK) {
            continue;
        }
        const bool matches = info.struct_size == sizeof(info) && info.kind == kind &&
                             info.source_flags == flags && info.entry_index == entry_index &&
                             string_text(name) == package_name && string_text(detail).size() > 0U;
        lu_string_release(&name);
        lu_string_release(&detail);
        if (matches) {
            return true;
        }
    }
    return false;
}

void test_existing_dependency_normalization_and_classes() {
    lu_package handle;
    handle.package = build_package();
    const uint32_t hard_count = lu_package_dependency_count(&handle, LU_DEPENDENCY_HARD);
    CHECK(hard_count >= 2U);
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_HARD, "/Game/Shared"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_HARD, "/Game/HardOther"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_HARD, "/Script/CoreUObject"));

    CHECK(lu_package_dependency_count(&handle, LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION) == 2U);
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION,
                              "/Game/SoftDecl"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/Shared"));
    CHECK(!dependency_contains(&handle, LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/Self"));

    CHECK(lu_package_dependency_count(&handle, LU_DEPENDENCY_SOFT_OBJECT_PATH) == 3U);
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/SoftPath"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/Legacy"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/Legacy2"));
    CHECK(!dependency_contains(&handle, LU_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/Self"));

    // Overlap between hard imports and soft declarations remains visible in both classes.
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_HARD, "/Game/Shared"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION, "/Game/Shared"));
    // Missing external targets remain reported without error; no external package is loaded.
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_PACKAGE_DECLARATION,
                              "/Game/SoftDecl"));
    CHECK(dependency_contains(&handle, LU_DEPENDENCY_SOFT_OBJECT_PATH, "/Game/SoftPath"));
}

void test_soft_dependency_findings() {
    lu_package handle;
    handle.package = build_package();
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    lu_soft_dependency_report* report = nullptr;
    CHECK(lu_package_validate_soft_dependencies(&handle, &report, &error) == LU_OK);
    CHECK(report != nullptr);
    if (report == nullptr) {
        return;
    }
    CHECK(lu_soft_dependency_report_count(report) == 14U);
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_EMPTY_DECLARATION, "", 0x1U, 2U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_DUPLICATE_DECLARATION, "/Game/SoftDecl", 0x1U,
                      3U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_DUPLICATE_DECLARATION, "/game/softdecl", 0x1U,
                      4U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_SELF_REFERENCE, "/Game/Self", 0x1U, 5U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_SELF_REFERENCE, "/Game/Self", 0x2U, 6U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_PATH_WITHOUT_PACKAGE, "", 0x2U, 3U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE, "/Game/SoftPath", 0x2U,
                      0U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE, "/Game/Legacy", 0x2U,
                      4U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNDECLARED_PATH_PACKAGE, "/Game/Legacy2", 0x2U,
                      5U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/SoftDecl", 0x1U, 0U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/Shared", 0x5U, 1U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/SoftPath", 0x2U, 2U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/Legacy", 0x2U, 3U));
    CHECK(has_finding(report, LU_SOFT_DEPENDENCY_UNRESOLVED_TARGET, "/Game/Legacy2", 0x2U, 4U));

    lu_soft_dependency_finding_info sentinel_info;
    std::memset(&sentinel_info, 0x5A, sizeof(sentinel_info));
    lu_string name;
    lu_string detail;
    std::memset(&name, 0, sizeof(name));
    std::memset(&detail, 0, sizeof(detail));
    lu_error access_error;
    std::memset(&access_error, 0, sizeof(access_error));
    CHECK(lu_soft_dependency_report_get(report, 99U, &sentinel_info, &name, &detail,
                                        &access_error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_info.kind == 0x5A5A5A5AU);
    CHECK(lu_soft_dependency_report_get(nullptr, 0U, &sentinel_info, &name, &detail,
                                        &access_error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(lu_soft_dependency_report_count(nullptr) == 0U);
    lu_soft_dependency_report_release(nullptr);
    lu_soft_dependency_report_release(report);
}

void test_clean_and_error_invariants() {
    lu_package empty_handle;
    empty_handle.package.programmatic = true;
    empty_handle.package.summary.package_name = libuasset::FString::from_ascii("/Game/Self");
    lu_soft_dependency_report* report = nullptr;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(lu_package_validate_soft_dependencies(&empty_handle, &report, &error) == LU_OK);
    CHECK(report != nullptr && lu_soft_dependency_report_count(report) == 0U);
    lu_soft_dependency_report_release(report);

    report = reinterpret_cast<lu_soft_dependency_report*>(static_cast<std::uintptr_t>(1U));
    CHECK(lu_package_validate_soft_dependencies(nullptr, &report, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(report ==
          reinterpret_cast<lu_soft_dependency_report*>(static_cast<std::uintptr_t>(1U)));
    CHECK(lu_package_validate_soft_dependencies(&empty_handle, nullptr, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_existing_dependency_normalization_and_classes();
    test_soft_dependency_findings();
    test_clean_and_error_invariants();
    return GFailures == 0 ? 0 : 1;
}
