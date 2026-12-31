// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "format/byte_source.h"
#include "package/package.h"
#include "package/package_dependencies.h"
#include "package/package_section_inspection.h"
#include "package/package_soft_path.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

libuasset::NameRef ref(std::int32_t index) {
    return libuasset::NameRef{index, 0};
}

struct RecordView {
    uasset_dependency_record_info info{};
    std::string target_package;
    std::string object_path;
};

struct SnapshotView {
    std::vector<std::string> classes[6];
    std::vector<std::string> simple_hard;
    std::vector<std::string> simple_soft;
    std::vector<RecordView> records;
};

void read_simple_category(const uasset_dependency_snapshot* snapshot,
                          uasset_dependency_category category, std::vector<std::string>& out,
                          uasset_error& error) {
    const std::uint32_t count = uasset_dependency_snapshot_count(snapshot, category);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_string name{};
        CHECK(uasset_dependency_snapshot_get(snapshot, category, index, &name, &error) ==
              UASSET_OK);
        out.emplace_back(name.data != nullptr ? name.data : "");
        uasset_string_release(&name);
    }
}

bool read_snapshot(const uasset_package_inspection* inspection, std::uint32_t source_flags,
                   SnapshotView& out, uasset_inspection_dependency_scope& scope,
                   uasset_status& status, uasset_error& error) {
    out = SnapshotView{};
    scope = uasset_inspection_dependency_scope{};
    uasset_dependency_snapshot* snapshot = nullptr;
    status = uasset_package_inspection_read_dependencies(inspection, source_flags, &snapshot,
                                                         &scope, &error);
    if (status != UASSET_OK) {
        CHECK(snapshot == nullptr);
        return false;
    }
    CHECK(snapshot != nullptr);
    for (std::uint32_t cls = 0U; cls < 6U; ++cls) {
        const uasset_dependency_class kind = static_cast<uasset_dependency_class>(cls);
        const std::uint32_t count = uasset_dependency_snapshot_class_count(snapshot, kind);
        for (std::uint32_t index = 0U; index < count; ++index) {
            uasset_string name{};
            CHECK(uasset_dependency_snapshot_get_class(snapshot, kind, index, &name, &error) ==
                  UASSET_OK);
            out.classes[cls].emplace_back(name.data != nullptr ? name.data : "");
            uasset_string_release(&name);
        }
    }
    read_simple_category(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, out.simple_hard, error);
    read_simple_category(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT, out.simple_soft, error);
    const std::uint32_t record_count = uasset_dependency_snapshot_record_count(snapshot);
    for (std::uint32_t index = 0U; index < record_count; ++index) {
        RecordView record;
        uasset_string package_name{};
        uasset_string object_path{};
        CHECK(uasset_dependency_snapshot_get_record(snapshot, index, &record.info, &package_name,
                                                    &object_path, &error) == UASSET_OK);
        CHECK(record.info.struct_size == sizeof(uasset_dependency_record_info));
        record.target_package = package_name.data != nullptr ? package_name.data : "";
        record.object_path = object_path.data != nullptr ? object_path.data : "";
        uasset_string_release(&package_name);
        uasset_string_release(&object_path);
        out.records.push_back(std::move(record));
    }
    uasset_dependency_snapshot_release(snapshot);
    return true;
}

const RecordView* find_record(const SnapshotView& view, std::uint32_t source,
                              std::uint32_t source_index) {
    for (const RecordView& record : view.records) {
        if (record.info.source == source && record.info.source_index == source_index) {
            return &record;
        }
    }
    return nullptr;
}

void test_legacy_fname_fstring_package_extraction() {
    libuasset::NameTable names;
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii("/Game/Legacy.Path");
    names.push_back(entry);
    libuasset::SoftObjectPath path;
    path.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
    path.legacy_asset_path = ref(0);
    path.legacy_sub_path = libuasset::FString::from_ascii("Sub");
    std::string package_part;
    CHECK(
        libuasset::package_extract_soft_path_package(names, path, false, package_part).has_value());
    CHECK(package_part == "/Game/Legacy");
    CHECK(
        libuasset::package_extract_soft_path_package(names, path, true, package_part).has_value());
    CHECK(package_part == "/Game/Legacy");

    names.push_back(libuasset::NameEntry{libuasset::FString::from_ascii("None")});
    path.legacy_asset_path = ref(1);
    CHECK(
        libuasset::package_extract_soft_path_package(names, path, true, package_part).has_value());
    CHECK(package_part.empty());
    // None is a name-table None reference; literal "None" text only occurs
    // for legacy FString paths that parse without a separator.
    path.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    path.legacy_full_path = libuasset::FString::from_ascii("None");
    CHECK(
        libuasset::package_extract_soft_path_package(names, path, false, package_part).has_value());
    CHECK(package_part == "None");
}

void patch_first_preload_category(const std::vector<std::uint8_t>& input,
                                  std::vector<std::uint8_t>& output) {
    output = input;
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::SectionInspectionSnapshot> layout =
        libuasset::inspect_package_sections(output, 0U, limits);
    CHECK(layout.has_value());
    if (!layout) {
        return;
    }
    const std::size_t export0 = static_cast<std::size_t>(layout->summary.export_offset);
    auto patch_i32 = [&](std::size_t offset, std::int32_t value) {
        const std::uint32_t bits = static_cast<std::uint32_t>(value);
        for (std::uint32_t shift = 0U; shift < 32U; shift += 8U) {
            output[offset + shift / 8U] = static_cast<std::uint8_t>((bits >> shift) & 0xFFU);
        }
    };
    patch_i32(export0 + 76U, 0);
    patch_i32(export0 + 80U, 1);
}

void test_aggregated_equivalence_on_fixture() {
    std::vector<std::uint8_t> bytes;
    patch_first_preload_category(test_fixtures::build_metadata_rich_package(), bytes);
    const std::uint32_t all_sources =
        UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS |
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
        UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_ASSET_REGISTRY;
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), all_sources | UASSET_INSPECTION_EXPORTS, nullptr, nullptr);
    CHECK(inspection != nullptr);
    if (package == nullptr || inspection == nullptr) {
        return;
    }
    const uasset_dependency_class classes[6] = {
        UASSET_DEPENDENCY_HARD,
        UASSET_DEPENDENCY_SOFT_PACKAGE_DECLARATION,
        UASSET_DEPENDENCY_SOFT_OBJECT_PATH,
        UASSET_DEPENDENCY_REGISTRY_USED_IMPORT,
        UASSET_DEPENDENCY_REGISTRY_USED_SOFT_PACKAGE,
        UASSET_DEPENDENCY_REGISTRY_EXTRA,
    };
    SnapshotView view;
    uasset_inspection_dependency_scope scope{};
    uasset_status status = UASSET_ERROR_INTERNAL;
    uasset_error error{};
    CHECK(read_snapshot(inspection, all_sources, view, scope, status, error));
    CHECK(scope.requested_sources == all_sources && scope.present_sources == all_sources &&
          scope.not_in_layout_sources == 0U);
    CHECK(!view.simple_hard.empty());
    CHECK(!view.simple_soft.empty());
    for (std::uint32_t cls = 0U; cls < 6U; ++cls) {
        const std::uint32_t count = uasset_package_dependency_count(package, classes[cls]);
        CHECK(view.classes[cls].size() == count);
        for (std::uint32_t index = 0U; index < count && index < view.classes[cls].size(); ++index) {
            uasset_string name{};
            CHECK(uasset_package_get_dependency(package, classes[cls], index, &name, &error) ==
                  UASSET_OK);
            CHECK((name.data != nullptr ? name.data : "") == view.classes[cls][index]);
            uasset_string_release(&name);
        }
    }
    uasset_dependency_snapshot* simple = nullptr;
    CHECK(uasset_package_read_dependencies(package, &simple, &error) == UASSET_OK);
    CHECK(simple != nullptr);
    if (simple != nullptr) {
        std::vector<std::string> simple_hard;
        std::vector<std::string> simple_soft;
        read_simple_category(simple, UASSET_DEPENDENCY_CATEGORY_HARD, simple_hard, error);
        read_simple_category(simple, UASSET_DEPENDENCY_CATEGORY_SOFT, simple_soft, error);
        CHECK(simple_hard == view.simple_hard);
        CHECK(simple_soft == view.simple_soft);
        CHECK(!simple_hard.empty() && !simple_soft.empty());
        CHECK(uasset_dependency_snapshot_record_count(simple) == 0U);
        uasset_dependency_snapshot_release(simple);
    }
    const std::uint32_t edge_count = uasset_package_dependency_edge_count(package);
    CHECK(edge_count == 1U);
    for (std::uint32_t index = 0U; index < edge_count; ++index) {
        uasset_dependency_edge_info edge{};
        uasset_string target{};
        CHECK(uasset_package_get_dependency_edge(package, index, &edge, &target, &error) ==
              UASSET_OK);
        const RecordView* preload =
            find_record(view, UASSET_DEPENDENCY_RECORD_PRELOAD,
                        static_cast<std::uint32_t>(edge.source_export_index));
        CHECK(preload != nullptr);
        if (preload != nullptr) {
            CHECK(preload->info.preload_category == static_cast<std::uint32_t>(edge.category));
            CHECK(preload->info.target_package_index == edge.target_package_index);
            CHECK(preload->target_package == (target.data != nullptr ? target.data : ""));
        }
        uasset_string_release(&target);
    }
    uasset_package_inspection_release(inspection);
    uasset_package_release(package);
}

void test_source_selection_and_records() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    {
        libuasset::ParseLimits limits;
        libuasset::ValueResult<libuasset::SectionInspectionSnapshot> layout =
            libuasset::inspect_package_sections(bytes, 0U, limits);
        CHECK(layout.has_value());
        if (!layout) {
            return;
        }
        // Export 0 starts the dependency range at preload entry 0, category 1.
        const std::size_t export0 = static_cast<std::size_t>(layout->summary.export_offset);
        auto patch_i32 = [&](std::size_t offset, std::int32_t value) {
            const std::uint32_t bits = static_cast<std::uint32_t>(value);
            for (std::uint32_t shift = 0U; shift < 32U; shift += 8U) {
                bytes[offset + shift / 8U] = static_cast<std::uint8_t>((bits >> shift) & 0xFFU);
            }
        };
        patch_i32(export0 + 76U, 0);
        patch_i32(export0 + 80U, 1);
    }
    const std::uint32_t all_sources =
        UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS |
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
        UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_ASSET_REGISTRY;
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), all_sources | UASSET_INSPECTION_EXPORTS, nullptr, nullptr);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    SnapshotView view;
    uasset_inspection_dependency_scope scope{};
    uasset_status status = UASSET_ERROR_INTERNAL;
    uasset_error error{};
    CHECK(read_snapshot(inspection, all_sources, view, scope, status, error));
    CHECK(scope.requested_sources == all_sources && scope.present_sources == all_sources &&
          scope.not_in_layout_sources == 0U);
    const RecordView* import_object = find_record(view, UASSET_DEPENDENCY_RECORD_IMPORT_OBJECT, 0U);
    CHECK(import_object != nullptr);
    if (import_object != nullptr) {
        CHECK(import_object->info.target_package_index == -1);
        CHECK(import_object->target_package == "/Script/CoreUObject");
        CHECK(import_object->object_path == "/Script/CoreUObject");
    }
    const RecordView* import_class = find_record(view, UASSET_DEPENDENCY_RECORD_IMPORT_CLASS, 0U);
    CHECK(import_class != nullptr);
    if (import_class != nullptr) {
        CHECK(import_class->info.target_package_index == 0);
        CHECK(import_class->target_package == "/Script/CoreUObject");
        CHECK(import_class->object_path == "/Script/CoreUObject.Package");
    }
    const RecordView* depends = find_record(view, UASSET_DEPENDENCY_RECORD_DEPENDS, 0U);
    CHECK(depends != nullptr);
    if (depends != nullptr) {
        CHECK(depends->info.target_package_index == 2);
        CHECK(depends->target_package.empty());
        CHECK(depends->object_path == "/Game/Test.TestAsset_C");
    }
    const RecordView* preload = find_record(view, UASSET_DEPENDENCY_RECORD_PRELOAD, 0U);
    CHECK(preload != nullptr);
    if (preload != nullptr) {
        CHECK(preload->info.preload_category == 1U);
        CHECK(preload->info.target_package_index == 2);
        CHECK(preload->target_package.empty());
        CHECK(preload->object_path == "/Game/Test.TestAsset_C");
    }
    const RecordView* soft_package = find_record(view, UASSET_DEPENDENCY_RECORD_SOFT_PACKAGE, 0U);
    CHECK(soft_package != nullptr && soft_package->target_package == "DepPkg");
    const RecordView* soft_path = find_record(view, UASSET_DEPENDENCY_RECORD_SOFT_OBJECT_PATH, 0U);
    CHECK(soft_path != nullptr);
    if (soft_path != nullptr) {
        CHECK(soft_path->info.target_package_index == 0);
        CHECK(soft_path->info.preload_category == 0U);
        CHECK(soft_path->target_package == "/Game/Test");
        CHECK(soft_path->object_path == "/Game/Test.TestAsset:Sub/Path");
    }
    const RecordView* registry_import =
        find_record(view, UASSET_DEPENDENCY_RECORD_REGISTRY_IMPORT, 1U);
    CHECK(registry_import != nullptr);
    if (registry_import != nullptr) {
        CHECK(registry_import->info.target_package_index == -2);
        CHECK(registry_import->target_package == "/Script/CoreUObject");
    }
    const RecordView* registry_soft =
        find_record(view, UASSET_DEPENDENCY_RECORD_REGISTRY_SOFT_PACKAGE, 0U);
    CHECK(registry_soft != nullptr && registry_soft->target_package == "DepPkg");
    const RecordView* registry_extra =
        find_record(view, UASSET_DEPENDENCY_RECORD_REGISTRY_EXTRA, 0U);
    CHECK(registry_extra != nullptr);
    if (registry_extra != nullptr) {
        CHECK(registry_extra->info.registry_extra_flags == 3U);
        CHECK(registry_extra->target_package == "DepPkg");
    }
    // Record order follows source-kind enum order.
    std::uint32_t previous_source = 0U;
    for (const RecordView& record : view.records) {
        CHECK(record.info.source >= previous_source);
        previous_source = record.info.source;
    }
    // Requesting imports only selects both import kinds and nothing else.
    CHECK(read_snapshot(inspection, UASSET_INSPECTION_IMPORTS, view, scope, status, error));
    CHECK(view.records.size() == 12U);
    for (const RecordView& record : view.records) {
        CHECK(record.info.source == UASSET_DEPENDENCY_RECORD_IMPORT_OBJECT ||
              record.info.source == UASSET_DEPENDENCY_RECORD_IMPORT_CLASS);
    }

    // Snapshot independence: it must survive release of the inspection handle.
    uasset_dependency_snapshot* survivor = nullptr;
    CHECK(uasset_package_inspection_read_dependencies(inspection, UASSET_INSPECTION_IMPORTS,
                                                      &survivor, &scope, &error) == UASSET_OK);
    CHECK(survivor != nullptr);
    uasset_package_inspection_release(inspection);
    if (survivor != nullptr) {
        CHECK(uasset_dependency_snapshot_class_count(survivor, UASSET_DEPENDENCY_HARD) > 0U);
        CHECK(uasset_dependency_snapshot_record_count(survivor) == 12U);
        uasset_string name{};
        CHECK(uasset_dependency_snapshot_get_class(survivor, UASSET_DEPENDENCY_HARD, 0U, &name,
                                                   &error) == UASSET_OK);
        uasset_string_release(&name);
        // Invalid getter arguments leave outputs unchanged.
        char sentinel = 0;
        uasset_string unchanged{&sentinel, 77U};
        CHECK(uasset_dependency_snapshot_get_class(
                  survivor, static_cast<uasset_dependency_class>(99), 0U, &unchanged, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(unchanged.data == &sentinel && unchanged.length == 77U);
        CHECK(uasset_dependency_snapshot_get_class(survivor, UASSET_DEPENDENCY_HARD, 99U,
                                                   &unchanged,
                                                   &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(unchanged.data == &sentinel && unchanged.length == 77U);
        uasset_dependency_record_info info{};
        std::memset(&info, 0x33, sizeof(info));
        uasset_string target{&sentinel, 77U};
        uasset_string object{&sentinel, 77U};
        CHECK(uasset_dependency_snapshot_get_record(survivor, 99U, &info, &target, &object,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(info.struct_size == 0x33333333U);
        CHECK(target.data == &sentinel && target.length == 77U);
        CHECK(object.data == &sentinel && object.length == 77U);
        CHECK(uasset_dependency_snapshot_class_count(nullptr, UASSET_DEPENDENCY_HARD) == 0U);
        CHECK(uasset_dependency_snapshot_record_count(nullptr) == 0U);
        uasset_dependency_snapshot_release(survivor);
        uasset_dependency_snapshot_release(nullptr);
    }
}

void test_raw_argument_validation() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), UASSET_INSPECTION_ALL, nullptr, nullptr);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    uasset_error error{};
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    scope.struct_size = 123U;
    CHECK(uasset_package_inspection_read_dependencies(nullptr, UASSET_INSPECTION_IMPORTS, &snapshot,
                                                      &scope,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(snapshot == nullptr && scope.struct_size == 123U);
    CHECK(uasset_package_inspection_read_dependencies(inspection, 0U, &snapshot, &scope, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_inspection_read_dependencies(inspection, 0x40000000U, &snapshot, &scope,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(snapshot == nullptr && scope.struct_size == 123U);
    uasset_dependency_snapshot* existing = reinterpret_cast<uasset_dependency_snapshot*>(1);
    CHECK(uasset_package_inspection_read_dependencies(inspection, UASSET_INSPECTION_IMPORTS,
                                                      &existing, &scope,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(existing == reinterpret_cast<uasset_dependency_snapshot*>(1));
    uasset_package_inspection_release(inspection);
}

void test_source_unloaded_and_prerequisite_errors() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    const std::uint32_t all_sources =
        UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS |
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
        UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_ASSET_REGISTRY;
    uasset_package_inspection* imports_only = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), UASSET_INSPECTION_IMPORTS, nullptr, nullptr);
    CHECK(imports_only != nullptr);
    if (imports_only != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(!read_snapshot(imports_only, UASSET_INSPECTION_PRELOAD_DEPENDENCIES, view, scope,
                             status, error));
        CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(std::string(error.section) == "inspection-section-unavailable");
        CHECK(scope.struct_size == 0U);
        uasset_package_inspection_release(imports_only);
    }
    uasset_package_inspection* summary =
        uasset_package_inspection_open_memory(bytes.data(), bytes.size(), 0U, nullptr, nullptr);
    CHECK(summary != nullptr);
    if (summary != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(!read_snapshot(summary, all_sources, view, scope, status, error));
        CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(scope.struct_size == 0U);
        uasset_package_inspection_release(summary);
    }
}

void test_scope_masks_version_gate_and_registry_dependency_absence() {
    const std::uint32_t all_sources =
        UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS |
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
        UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_ASSET_REGISTRY;
    // F1 carries summary preload count -1 (universal absent sentinel); the
    // version-aware model excludes the historical preload bit while empty soft
    // sections with nonzero offsets remain present.
    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    uasset_package_inspection* inspection =
        uasset_package_inspection_open_memory(f1.data(), f1.size(), all_sources, nullptr, nullptr);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(read_snapshot(inspection, all_sources, view, scope, status, error));
        // F1 supports preload version fields (UE4 522 >= 507) but stores the
        // absent sentinel -1: proven absent, not version-excluded.
        const std::uint32_t expected_present =
            all_sources & ~UASSET_INSPECTION_PRELOAD_DEPENDENCIES;
        CHECK(scope.requested_sources == all_sources);
        CHECK(scope.present_sources == expected_present);
        CHECK(scope.not_in_layout_sources == 0U);
        CHECK((scope.present_sources & scope.not_in_layout_sources) == 0U);
        uasset_package_inspection_release(inspection);
    }

    // Version-gated sources derive not_in_layout from parser gates, not
    // subtraction: preload (507), soft refs (384), soft paths (1008).
    libuasset::ValueResult<libuasset::Package> old_package = libuasset::create_empty_package();
    CHECK(old_package.has_value());
    if (old_package) {
        old_package->summary.versions.ue4 = 383;
        old_package->summary.versions.ue5 = 0;
        libuasset::WriteOptions write_options;
        write_options.verify_after_write = false;
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*old_package, write_options);
        CHECK(written.has_value());
        if (written) {
            const std::uint32_t gated = UASSET_INSPECTION_PRELOAD_DEPENDENCIES |
                                        UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
                                        UASSET_INSPECTION_SOFT_OBJECT_PATHS;
            uasset_package_inspection* old_inspection = uasset_package_inspection_open_memory(
                written->bytes.data(), written->bytes.size(), gated, nullptr, nullptr);
            CHECK(old_inspection != nullptr);
            if (old_inspection != nullptr) {
                SnapshotView view;
                uasset_inspection_dependency_scope old_scope{};
                uasset_status old_status = UASSET_ERROR_INTERNAL;
                uasset_error old_error{};
                CHECK(read_snapshot(old_inspection, gated, view, old_scope, old_status, old_error));
                CHECK(old_scope.requested_sources == gated);
                CHECK(old_scope.present_sources == 0U);
                CHECK(old_scope.not_in_layout_sources == gated);
                uasset_package_inspection_release(old_inspection);
            }
        }
    }

    // F1 registry dependency subrecord offset is the first int64 in the
    // registry main section; marking it -1 makes the subrecord supported but
    // proven absent rather than version-excluded.
    std::vector<std::uint8_t> no_registry_dependency = f1;
    const std::size_t registry_offset = 619U;
    for (std::size_t byte = 0U; byte < 8U; ++byte) {
        no_registry_dependency[registry_offset + byte] = 0xFFU;
    }
    uasset_package_inspection* registry = uasset_package_inspection_open_memory(
        no_registry_dependency.data(), no_registry_dependency.size(),
        UASSET_INSPECTION_ASSET_REGISTRY, nullptr, nullptr);
    CHECK(registry != nullptr);
    if (registry != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(
            read_snapshot(registry, UASSET_INSPECTION_ASSET_REGISTRY, view, scope, status, error));
        CHECK(scope.requested_sources == UASSET_INSPECTION_ASSET_REGISTRY);
        CHECK(scope.present_sources == 0U);
        CHECK(scope.not_in_layout_sources == 0U);
        CHECK(view.records.empty());
        CHECK(view.simple_hard.empty() && view.simple_soft.empty());
        uasset_package_inspection_release(registry);
    }
}

void test_import_class_identity_variants_and_qualified_paths() {
    libuasset::Package package;
    package.programmatic = true;
    auto add_name = [&](const char* text) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(text);
        package.names.push_back(std::move(entry));
    };
    add_name("None");
    add_name("Class");
    add_name("/Game/Ext");
    add_name("");
    add_name("WidgetClass");
    add_name("ObjectPkg");
    constexpr std::int32_t GWidgetClass = 4;
    constexpr std::int32_t GObjectPkg = 5;
    auto add_import = [&](bool has_class_package, std::int32_t class_package, bool has_class_name,
                          std::int32_t class_name, std::int32_t outer, std::int32_t object_name) {
        libuasset::ImportEntry entry;
        entry.class_package = has_class_package ? ref(class_package) : ref(0);
        entry.class_name = has_class_name ? ref(class_name) : ref(0);
        entry.outer_index = outer;
        entry.object_name = ref(object_name);
        package.imports.push_back(entry);
    };
    add_import(false, 0, true, GWidgetClass, 0, GObjectPkg); // ClassName-only.
    add_import(true, 2, false, 0, 0, GObjectPkg);            // ClassPackage-only.
    add_import(false, 0, false, 0, 0, GObjectPkg);           // None/None.
    add_import(true, 3, true, GWidgetClass, 0, GObjectPkg);  // Empty package text.
    add_import(false, 0, true, GWidgetClass, 1, GObjectPkg); // Nested under export.
    libuasset::ExportEntry export0;
    export0.class_index = -1;
    export0.object_name = ref(GObjectPkg);
    export0.first_export_dependency = 0;
    export0.serialization_before_serialization_dependencies = 1;
    package.exports.push_back(export0);
    libuasset::ExportEntry export1;
    export1.class_index = -1;
    export1.object_name = ref(GObjectPkg);
    package.exports.push_back(export1);
    package.depends_map.present = true;
    package.depends_map.export_dependencies = {{1}};
    package.preload_dependencies = {1};

    std::vector<libuasset::DependencyRecord> records;
    libuasset::ValueResult<libuasset::DependencyCollection> collection =
        libuasset::collect_dependencies(libuasset::make_package_dependency_table_view(package),
                                        libuasset::GDependencyAllSources, &records);
    CHECK(collection.has_value());
    if (!collection) {
        return;
    }
    auto find = [&](std::uint32_t source,
                    std::uint32_t source_index) -> const libuasset::DependencyRecord* {
        for (const libuasset::DependencyRecord& record : records) {
            if (record.source == source && record.source_index == source_index) {
                return &record;
            }
        }
        return nullptr;
    };
    const std::uint32_t import_class =
        static_cast<std::uint32_t>(libuasset::DependencyRecordSource::import_class);
    const libuasset::DependencyRecord* name_only = find(import_class, 0U);
    CHECK(name_only != nullptr);
    if (name_only != nullptr) {
        CHECK(name_only->target_package.empty());
        CHECK(name_only->target_object_path.empty());
    }
    const libuasset::DependencyRecord* package_only = find(import_class, 1U);
    CHECK(package_only != nullptr);
    if (package_only != nullptr) {
        CHECK(package_only->target_package == "/Game/Ext");
        CHECK(package_only->target_object_path.empty());
    }
    CHECK(find(import_class, 2U) == nullptr);
    const libuasset::DependencyRecord* empty_package = find(import_class, 3U);
    CHECK(empty_package != nullptr);
    if (empty_package != nullptr) {
        CHECK(empty_package->target_package.empty());
        CHECK(empty_package->target_object_path.empty());
    }
    // Hard aggregate only gains the real ClassPackage, never fabricated names.
    const std::vector<std::string>& hard = collection->classes[0];
    CHECK(std::find(hard.begin(), hard.end(), "/Game/Ext") != hard.end());
    CHECK(std::find(hard.begin(), hard.end(), "WidgetClass") == hard.end());
    CHECK(std::find(hard.begin(), hard.end(), "") == hard.end());
    // Unqualified local target paths stay empty while raw indices survive.
    const std::uint32_t depends =
        static_cast<std::uint32_t>(libuasset::DependencyRecordSource::depends);
    const libuasset::DependencyRecord* local_depends = find(depends, 0U);
    CHECK(local_depends != nullptr);
    if (local_depends != nullptr) {
        CHECK(local_depends->target_package_index == 1);
        CHECK(local_depends->target_object_path.empty());
    }
    const std::uint32_t preload =
        static_cast<std::uint32_t>(libuasset::DependencyRecordSource::preload);
    const libuasset::DependencyRecord* local_preload = find(preload, 0U);
    CHECK(local_preload != nullptr);
    if (local_preload != nullptr) {
        CHECK(local_preload->target_package_index == 1);
        CHECK(local_preload->target_object_path.empty());
    }
    const std::uint32_t import_object =
        static_cast<std::uint32_t>(libuasset::DependencyRecordSource::import_object);
    const libuasset::DependencyRecord* nested = find(import_object, 4U);
    CHECK(nested != nullptr);
    if (nested != nullptr) {
        CHECK(nested->target_package.empty());
        CHECK(nested->target_object_path.empty());
    }

    // Public inspection provenance exposes ClassName-only identity as an empty
    // target package/path rather than omitting the row.
    std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::SectionInspectionSnapshot> layout =
        libuasset::inspect_package_sections(bytes, 0U, limits);
    CHECK(layout.has_value());
    if (!layout) {
        return;
    }
    const std::size_t import_offset = static_cast<std::size_t>(layout->summary.import_offset);
    const std::size_t import_size =
        (static_cast<std::size_t>(layout->summary.export_offset) - import_offset) /
        static_cast<std::size_t>(layout->summary.import_count);
    const std::size_t class_package_offset = import_offset + 5U * import_size;
    for (std::size_t byte = 0U; byte < 8U; ++byte) {
        bytes[class_package_offset + byte] = 0U;
    }
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), UASSET_INSPECTION_IMPORTS, nullptr, nullptr);
    CHECK(inspection != nullptr);
    if (inspection != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(read_snapshot(inspection, UASSET_INSPECTION_IMPORTS, view, scope, status, error));
        const RecordView* row = find_record(view, UASSET_DEPENDENCY_RECORD_IMPORT_CLASS, 5U);
        CHECK(row != nullptr);
        if (row != nullptr) {
            CHECK(row->target_package.empty());
            CHECK(row->object_path.empty());
        }
        for (const std::string& name : view.classes[0]) {
            CHECK(name != "BlueprintGeneratedClass");
        }
        uasset_package_inspection_release(inspection);
    }
}

void test_preload_prerequisite_and_malformed_chain() {
    const std::vector<std::uint8_t> metadata = test_fixtures::build_metadata_rich_package();
    uasset_package_inspection* preload_only = uasset_package_inspection_open_memory(
        metadata.data(), metadata.size(), UASSET_INSPECTION_PRELOAD_DEPENDENCIES, nullptr, nullptr);
    CHECK(preload_only != nullptr);
    if (preload_only != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(!read_snapshot(preload_only, UASSET_INSPECTION_PRELOAD_DEPENDENCIES, view, scope,
                             status, error));
        CHECK(status == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(std::string(error.section) == "inspection-section-unavailable");
        uasset_package_inspection_release(preload_only);
    }

    std::vector<std::uint8_t> cyclic = test_fixtures::build_f1_package();
    auto patch_i32 = [&](std::size_t offset, std::int32_t value) {
        const std::uint32_t bits = static_cast<std::uint32_t>(value);
        for (std::uint32_t shift = 0U; shift < 32U; shift += 8U) {
            cyclic[offset + shift / 8U] = static_cast<std::uint8_t>((bits >> shift) & 0xFFU);
        }
    };
    // F1 import 0 outer -> import 1, and import 1 already points at import 0.
    patch_i32(test_fixtures::kF1ImportOffset + 16U, -2);
    uasset_package_inspection* malformed = uasset_package_inspection_open_memory(
        cyclic.data(), cyclic.size(), UASSET_INSPECTION_IMPORTS, nullptr, nullptr);
    CHECK(malformed != nullptr);
    if (malformed != nullptr) {
        SnapshotView view;
        uasset_inspection_dependency_scope scope{};
        uasset_status status = UASSET_ERROR_INTERNAL;
        uasset_error error{};
        CHECK(!read_snapshot(malformed, UASSET_INSPECTION_IMPORTS, view, scope, status, error));
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(scope.struct_size == 0U);
        uasset_package_inspection_release(malformed);
    }
}

class RecordingSource final : public libuasset::ByteSource {
  public:
    explicit RecordingSource(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}
    std::uint64_t size() const noexcept override {
        return static_cast<std::uint64_t>(bytes_.size());
    }
    libuasset::Status read_exact(std::uint64_t offset, std::span<std::uint8_t> dst) const override {
        if (offset > bytes_.size() || dst.size() > bytes_.size() - offset) {
            return std::unexpected(libuasset::make_error(
                libuasset::ErrorCategory::malformed_structure, "bounds", "byte-source", offset));
        }
        if (!dst.empty()) {
            std::memcpy(dst.data(), bytes_.data() + offset, dst.size());
            reads_.emplace_back(offset, static_cast<std::uint64_t>(dst.size()));
        }
        return {};
    }
    mutable std::vector<std::pair<std::uint64_t, std::uint64_t>> reads_;

  private:
    std::vector<std::uint8_t> bytes_;
};

void test_dependency_selection_io_scope() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    const std::shared_ptr<RecordingSource> source = std::make_shared<RecordingSource>(bytes);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::SectionInspectionSnapshot> snapshot =
        libuasset::inspect_package_sections_source(source, libuasset::kInspectionImports, limits);
    CHECK(snapshot.has_value());
    if (!snapshot) {
        return;
    }
    CHECK(snapshot->loaded_sections ==
          (libuasset::kInspectionImports | libuasset::kInspectionNames));
    const std::uint64_t header_limit =
        static_cast<std::uint64_t>(snapshot->summary.total_header_size);
    const std::uint64_t export_offset = static_cast<std::uint64_t>(snapshot->summary.export_offset);
    for (const std::pair<std::uint64_t, std::uint64_t>& read : source->reads_) {
        CHECK(read.first + read.second <= header_limit);
        CHECK(!(read.first < export_offset + 112U && export_offset < read.first + read.second));
    }
}

void write_dependency_file(const std::filesystem::path& path,
                           const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

bool same_snapshot_view(const SnapshotView& left, const SnapshotView& right,
                        const uasset_inspection_dependency_scope& left_scope,
                        const uasset_inspection_dependency_scope& right_scope) {
    if (left_scope.struct_size != right_scope.struct_size ||
        left_scope.requested_sources != right_scope.requested_sources ||
        left_scope.present_sources != right_scope.present_sources ||
        left_scope.not_in_layout_sources != right_scope.not_in_layout_sources ||
        left.simple_hard != right.simple_hard || left.simple_soft != right.simple_soft ||
        left.records.size() != right.records.size()) {
        return false;
    }
    for (std::size_t cls = 0U; cls < 6U; ++cls) {
        if (left.classes[cls] != right.classes[cls]) {
            return false;
        }
    }
    for (std::size_t index = 0U; index < left.records.size(); ++index) {
        const RecordView& a = left.records[index];
        const RecordView& b = right.records[index];
        if (a.info.struct_size != b.info.struct_size || a.info.source != b.info.source ||
            a.info.source_index != b.info.source_index ||
            a.info.target_package_index != b.info.target_package_index ||
            a.info.preload_category != b.info.preload_category ||
            a.info.registry_extra_flags != b.info.registry_extra_flags ||
            a.target_package != b.target_package || a.object_path != b.object_path) {
            return false;
        }
    }
    return true;
}

void test_file_and_mapped_dependency_equivalence(int argc, char** argv) {
    std::vector<std::uint8_t> bytes;
    patch_first_preload_category(test_fixtures::build_metadata_rich_package(), bytes);
    const std::filesystem::path base = argc > 1 ? std::filesystem::path(argv[1])
                                                : std::filesystem::temp_directory_path() /
                                                      "libuasset_dependency_inspection_equivalence";
    const std::filesystem::path path = base.string() + ".deg_equiv.uasset";
    write_dependency_file(path, bytes);
    const std::uint32_t all_sources =
        UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS |
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES | UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES |
        UASSET_INSPECTION_SOFT_OBJECT_PATHS | UASSET_INSPECTION_ASSET_REGISTRY;
    const std::uint32_t masks[] = {
        all_sources,
        UASSET_INSPECTION_IMPORTS,
        UASSET_INSPECTION_DEPENDS,
        UASSET_INSPECTION_PRELOAD_DEPENDENCIES,
        UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES,
        UASSET_INSPECTION_SOFT_OBJECT_PATHS,
        UASSET_INSPECTION_ASSET_REGISTRY,
    };
    uasset_error error{};
    uasset_package_inspection* memory = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), UASSET_INSPECTION_ALL, nullptr, &error);
    uasset_package_inspection* positioned = uasset_package_inspection_open_file(
        path.string().c_str(), UASSET_INSPECTION_ALL, nullptr, &error);
    uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
        path.string().c_str(), UASSET_INSPECTION_ALL, nullptr, &error);
    CHECK(memory != nullptr && positioned != nullptr && mapped != nullptr);
    if (memory != nullptr && positioned != nullptr && mapped != nullptr) {
        for (const std::uint32_t mask : masks) {
            SnapshotView memory_view;
            SnapshotView positioned_view;
            SnapshotView mapped_view;
            uasset_inspection_dependency_scope memory_scope{};
            uasset_inspection_dependency_scope positioned_scope{};
            uasset_inspection_dependency_scope mapped_scope{};
            uasset_status memory_status = UASSET_ERROR_INTERNAL;
            uasset_status positioned_status = UASSET_ERROR_INTERNAL;
            uasset_status mapped_status = UASSET_ERROR_INTERNAL;
            CHECK(read_snapshot(memory, mask, memory_view, memory_scope, memory_status, error));
            CHECK(read_snapshot(positioned, mask, positioned_view, positioned_scope,
                                positioned_status, error));
            CHECK(read_snapshot(mapped, mask, mapped_view, mapped_scope, mapped_status, error));
            CHECK(same_snapshot_view(memory_view, positioned_view, memory_scope, positioned_scope));
            CHECK(same_snapshot_view(memory_view, mapped_view, memory_scope, mapped_scope));
        }
    }
    uasset_package_inspection_release(memory);
    uasset_package_inspection_release(positioned);
    uasset_package_inspection_release(mapped);
    std::filesystem::remove(path);
}

} // namespace

int main(int argc, char** argv) {
    test_legacy_fname_fstring_package_extraction();
    test_aggregated_equivalence_on_fixture();
    test_source_selection_and_records();
    test_raw_argument_validation();
    test_source_unloaded_and_prerequisite_errors();
    test_scope_masks_version_gate_and_registry_dependency_absence();
    test_import_class_identity_variants_and_qualified_paths();
    test_preload_prerequisite_and_malformed_chain();
    test_dependency_selection_io_scope();
    test_file_and_mapped_dependency_equivalence(argc, argv);
    if (GFailures == 0) {
        std::printf("[PASS] unit.dependency_inspection\n");
        return 0;
    }
    std::fprintf(stderr, "%d dependency inspection check(s) failed\n", GFailures);
    return 1;
}
