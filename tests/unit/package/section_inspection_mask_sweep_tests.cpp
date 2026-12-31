// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"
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

constexpr std::uint32_t kAllSections = 0x0000FFFFU;

std::uint32_t expected_closure(std::uint32_t requested) {
    std::uint32_t loaded = requested & kAllSections;
    if ((loaded & UASSET_INSPECTION_EXPORTS) != 0U) {
        loaded |= UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_PRELOAD_DEPENDENCIES;
    }
    if ((loaded & UASSET_INSPECTION_PACKAGE_METADATA) != 0U) {
        loaded |= UASSET_INSPECTION_SOFT_OBJECT_PATHS;
    }
    if ((loaded & (UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
                   UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_SEARCHABLE_NAMES |
                   UASSET_INSPECTION_IMPORT_TYPE_HIERARCHIES | UASSET_INSPECTION_ASSET_REGISTRY)) !=
        0U) {
        loaded |= UASSET_INSPECTION_NAMES;
    }
    return loaded;
}

std::string take_string(uasset_string& value) {
    const std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

void test_exhaustive_mask_closure() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    bool ok = true;
    std::string first_failure;
    for (std::uint32_t mask = 0U; mask <= kAllSections; ++mask) {
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), mask, nullptr, &error);
        if (inspection == nullptr) {
            ok = false;
            first_failure = "mask " + std::to_string(mask) + " failed: " + error.message;
            break;
        }
        uasset_package_inspection_summary summary{};
        const uasset_status status =
            uasset_package_inspection_get_summary(inspection, &summary, &error);
        const std::uint32_t expected = expected_closure(mask);
        if (status != UASSET_OK || summary.requested_sections != mask ||
            summary.loaded_sections != expected ||
            (summary.loaded_sections & ~kAllSections) != 0U ||
            summary.file_size != static_cast<std::uint64_t>(bytes.size()) ||
            summary.name_count != 6U || summary.import_count != 2U || summary.export_count != 1U ||
            uasset_package_inspection_name_count(inspection) !=
                ((expected & UASSET_INSPECTION_NAMES) != 0U ? 6U : 0U) ||
            uasset_package_inspection_import_count(inspection) !=
                ((expected & UASSET_INSPECTION_IMPORTS) != 0U ? 2U : 0U) ||
            uasset_package_inspection_export_count(inspection) !=
                ((expected & UASSET_INSPECTION_EXPORTS) != 0U ? 1U : 0U)) {
            ok = false;
            first_failure = "mask " + std::to_string(mask) +
                            " mismatch: loaded=" + std::to_string(summary.loaded_sections) +
                            " expected=" + std::to_string(expected);
            uasset_package_inspection_release(inspection);
            break;
        }
        uasset_package_inspection_release(inspection);
    }
    if (!ok) {
        std::cerr << "exhaustive mask failure: " << first_failure << "\n";
    }
    CHECK(ok);
}

struct MaskCase {
    std::uint32_t mask;
};

void test_representative_getters_and_errors() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    const MaskCase cases[] = {
        {0U},
        {UASSET_INSPECTION_NAMES},
        {UASSET_INSPECTION_IMPORTS},
        {UASSET_INSPECTION_EXPORTS},
        {UASSET_INSPECTION_DEPENDS},
        {UASSET_INSPECTION_PRELOAD_DEPENDENCIES},
        {UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES},
        {UASSET_INSPECTION_SOFT_OBJECT_PATHS},
        {UASSET_INSPECTION_PACKAGE_METADATA},
        {UASSET_INSPECTION_ASSET_REGISTRY},
        {UASSET_INSPECTION_ALL},
    };
    for (const MaskCase& item : cases) {
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), item.mask, nullptr, &error);
        CHECK(inspection != nullptr);
        if (inspection == nullptr) {
            continue;
        }
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
        const std::uint32_t expected = expected_closure(item.mask);
        CHECK(summary.requested_sections == item.mask);
        CHECK(summary.loaded_sections == expected);
        const bool names_loaded = (expected & UASSET_INSPECTION_NAMES) != 0U;
        const bool imports_loaded = (expected & UASSET_INSPECTION_IMPORTS) != 0U;
        const bool exports_loaded = (expected & UASSET_INSPECTION_EXPORTS) != 0U;

        char sentinel = 0;
        uasset_string name{&sentinel, 77U};
        const uasset_status name_status =
            uasset_package_inspection_get_name(inspection, 0U, &name, &error);
        if (names_loaded) {
            CHECK(name_status == UASSET_OK);
            CHECK(!take_string(name).empty());
        } else {
            CHECK(name_status == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(name.data == &sentinel && name.length == 77U);
        }

        uasset_import_info import_info{};
        std::memset(&import_info, 0x5A, sizeof(import_info));
        const uasset_import_info import_before = import_info;
        const uasset_status import_status =
            uasset_package_inspection_get_import(inspection, 0U, &import_info, &error);
        if (imports_loaded) {
            CHECK(import_status == UASSET_OK);
        } else {
            CHECK(import_status == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(std::memcmp(&import_info, &import_before, sizeof(import_info)) == 0);
        }

        uasset_export_info export_info{};
        std::memset(&export_info, 0x5A, sizeof(export_info));
        const uasset_export_info export_before = export_info;
        const uasset_status export_status =
            uasset_package_inspection_get_export(inspection, 0U, &export_info, &error);
        if (exports_loaded) {
            CHECK(export_status == UASSET_OK);
        } else {
            CHECK(export_status == UASSET_ERROR_INVALID_ARGUMENT);
            CHECK(std::memcmp(&export_info, &export_before, sizeof(export_info)) == 0);
        }

        uasset_object_metadata metadata{};
        uasset_inspection_object_resolution resolution{};
        std::memset(&metadata, 0x33, sizeof(metadata));
        std::memset(&resolution, 0x44, sizeof(resolution));
        const uasset_object_metadata metadata_before = metadata;
        const uasset_inspection_object_resolution resolution_before = resolution;
        const uasset_status metadata_status = uasset_package_inspection_get_object_metadata(
            inspection, UASSET_OBJECT_IMPORT, 0U, nullptr, &metadata, &resolution, &error);
        if (imports_loaded) {
            CHECK(metadata_status == UASSET_OK);
            uasset_string_release(&metadata.name);
            uasset_string_release(&metadata.path);
            uasset_string_release(&metadata.class_path);
            uasset_string_release(&resolution.class_name);
        } else {
            CHECK(metadata_status == UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::string(error.section) == "inspection-section-unavailable");
            CHECK(std::memcmp(&metadata, &metadata_before, sizeof(metadata)) == 0);
            CHECK(std::memcmp(&resolution, &resolution_before, sizeof(resolution)) == 0);
        }

        uasset_dependency_snapshot* snapshot = nullptr;
        uasset_inspection_dependency_scope scope{};
        std::memset(&scope, 0x77, sizeof(scope));
        const uasset_inspection_dependency_scope scope_before = scope;
        const uasset_status dependency_status = uasset_package_inspection_read_dependencies(
            inspection, UASSET_INSPECTION_IMPORTS, &snapshot, &scope, &error);
        if (imports_loaded) {
            CHECK(dependency_status == UASSET_OK);
            CHECK(snapshot != nullptr);
            CHECK(scope.struct_size == sizeof(scope));
            uasset_dependency_snapshot_release(snapshot);
        } else {
            CHECK(dependency_status == UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::string(error.section) == "inspection-section-unavailable");
            CHECK(snapshot == nullptr);
            CHECK(std::memcmp(&scope, &scope_before, sizeof(scope)) == 0);
        }
        uasset_package_inspection_release(inspection);
    }
}

struct EquivalenceSnapshot {
    uasset_package_inspection_summary summary{};
    std::uint32_t names = 0U;
    std::uint32_t imports = 0U;
    std::uint32_t exports = 0U;
    std::uint32_t preload = 0U;
    std::uint32_t depends_exports = 0U;
    std::vector<std::string> name_text;
};

EquivalenceSnapshot capture_equivalence(const uasset_package_inspection* inspection) {
    EquivalenceSnapshot result{};
    uasset_error error{};
    CHECK(uasset_package_inspection_get_summary(inspection, &result.summary, &error) == UASSET_OK);
    result.names = uasset_package_inspection_name_count(inspection);
    result.imports = uasset_package_inspection_import_count(inspection);
    result.exports = uasset_package_inspection_export_count(inspection);
    result.preload = uasset_package_inspection_preload_dependency_count(inspection);
    result.depends_exports = uasset_package_inspection_depends_export_count(inspection);
    for (std::uint32_t index = 0U; index < result.names; ++index) {
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(inspection, index, &name, &error) == UASSET_OK);
        result.name_text.push_back(take_string(name));
    }
    return result;
}

bool same_equivalence(const EquivalenceSnapshot& left, const EquivalenceSnapshot& right) {
    if (left.summary.requested_sections != right.summary.requested_sections ||
        left.summary.loaded_sections != right.summary.loaded_sections ||
        left.summary.file_size != right.summary.file_size ||
        left.summary.name_count != right.summary.name_count ||
        left.summary.import_count != right.summary.import_count ||
        left.summary.export_count != right.summary.export_count ||
        left.summary.preload_dependency_count != right.summary.preload_dependency_count ||
        left.summary.has_trailer != right.summary.has_trailer ||
        left.summary.has_offset_table != right.summary.has_offset_table ||
        left.names != right.names || left.imports != right.imports ||
        left.exports != right.exports || left.preload != right.preload ||
        left.depends_exports != right.depends_exports) {
        return false;
    }
    return left.name_text == right.name_text;
}

void test_file_and_mapped_mask_equivalence(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    const std::filesystem::path file = base.string() + ".mask_equiv.uasset";
    write_file(file, bytes);
    const std::uint32_t masks[] = {
        0U,
        UASSET_INSPECTION_NAMES,
        UASSET_INSPECTION_IMPORTS,
        UASSET_INSPECTION_EXPORTS,
        UASSET_INSPECTION_DEPENDS,
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES,
        UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES,
        UASSET_INSPECTION_SOFT_OBJECT_PATHS,
        UASSET_INSPECTION_PACKAGE_METADATA,
        UASSET_INSPECTION_ASSET_REGISTRY,
        UASSET_INSPECTION_OFFSET_TABLE,
        UASSET_INSPECTION_TRAILER,
        UASSET_INSPECTION_ALL,
    };
    for (const std::uint32_t mask : masks) {
        uasset_error error{};
        uasset_package_inspection* memory = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), mask, nullptr, &error);
        uasset_package_inspection* positioned =
            uasset_package_inspection_open_file(file.string().c_str(), mask, nullptr, &error);
        uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
            file.string().c_str(), mask, nullptr, &error);
        CHECK(memory != nullptr && positioned != nullptr && mapped != nullptr);
        if (memory != nullptr && positioned != nullptr && mapped != nullptr) {
            const EquivalenceSnapshot memory_snapshot = capture_equivalence(memory);
            const EquivalenceSnapshot positioned_snapshot = capture_equivalence(positioned);
            const EquivalenceSnapshot mapped_snapshot = capture_equivalence(mapped);
            CHECK(same_equivalence(memory_snapshot, positioned_snapshot));
            CHECK(same_equivalence(memory_snapshot, mapped_snapshot));
        }
        uasset_package_inspection_release(memory);
        uasset_package_inspection_release(positioned);
        uasset_package_inspection_release(mapped);
    }
    std::filesystem::remove(file);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path base = argc > 1 ? std::filesystem::path(argv[1])
                                                : std::filesystem::temp_directory_path() /
                                                      "libuasset_section_inspection_mask_sweep";
    test_exhaustive_mask_closure();
    test_representative_getters_and_errors();
    test_file_and_mapped_mask_equivalence(base);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.section_inspection_mask_sweep\n";
        return 0;
    }
    return 1;
}
