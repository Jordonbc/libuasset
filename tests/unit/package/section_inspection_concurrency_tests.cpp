// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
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

constexpr std::uint32_t kAllSections = static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);
constexpr std::uint32_t kDependencySources =
    UASSET_INSPECTION_IMPORTS | UASSET_INSPECTION_DEPENDS | UASSET_INSPECTION_PRELOAD_DEPENDENCIES |
    UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES | UASSET_INSPECTION_SOFT_OBJECT_PATHS |
    UASSET_INSPECTION_ASSET_REGISTRY;
constexpr std::size_t kDependencyClassCount = 6U;

struct ImportKey {
    std::int32_t class_package_index = 0;
    std::int32_t class_package_number = 0;
    std::int32_t class_name_index = 0;
    std::int32_t class_name_number = 0;
    std::int32_t outer_index = 0;
    std::int32_t object_name_index = 0;
    std::int32_t object_name_number = 0;
    std::int32_t package_name_index = 0;
    std::int32_t package_name_number = 0;
    std::uint8_t has_package_name = 0;
    std::uint8_t import_optional = 0;
};

struct ExportKey {
    std::int32_t class_index = 0;
    std::int32_t super_index = 0;
    std::int32_t template_index = 0;
    std::int32_t outer_index = 0;
    std::int32_t object_name_index = 0;
    std::int32_t object_name_number = 0;
    std::int64_t serial_size = 0;
    std::int64_t serial_offset = 0;
    std::uint8_t is_asset = 0;
    std::int32_t first_export_dependency = 0;
};

struct ObjectKey {
    std::uint32_t kind = 0U;
    std::uint32_t index = 0U;
    std::uint8_t is_asset = 0U;
    std::uint32_t object_state = 0U;
    std::uint32_t class_state = 0U;
    std::string name;
    std::string path;
    std::string class_path;
    std::string class_name;
};

struct RecordKey {
    std::uint32_t source = 0U;
    std::uint32_t source_index = 0U;
    std::int32_t target_index = 0;
    std::uint32_t preload_category = 0U;
    std::uint32_t registry_extra_flags = 0U;
    std::string target_package;
    std::string object_path;
};

struct Reference {
    bool valid = false;
    std::uint32_t requested = 0U;
    std::uint32_t loaded = 0U;
    std::uint64_t file_size = 0U;
    std::uint32_t name_count = 0U;
    std::uint32_t import_count = 0U;
    std::uint32_t export_count = 0U;
    std::int32_t preload_count = 0;
    std::vector<std::string> names;
    std::vector<ImportKey> imports;
    std::vector<ExportKey> exports;
    std::vector<ObjectKey> objects;
    std::uint32_t scope_requested = 0U;
    std::uint32_t scope_present = 0U;
    std::uint32_t scope_not_in_layout = 0U;
    std::array<std::vector<std::string>, kDependencyClassCount> classes;
    std::vector<std::string> simple_hard;
    std::vector<std::string> simple_soft;
    std::vector<RecordKey> records;
};

std::string copy_string(uasset_string& value) {
    std::string text = value.data != nullptr ? value.data : "";
    uasset_string_release(&value);
    return text;
}

ImportKey import_key(const uasset_import_info& info) {
    return ImportKey{info.class_package.index, info.class_package.number, info.class_name.index,
                     info.class_name.number,   info.outer_index,          info.object_name.index,
                     info.object_name.number,  info.package_name.index,   info.package_name.number,
                     info.has_package_name,    info.import_optional};
}

ExportKey export_key(const uasset_export_info& info) {
    return ExportKey{info.class_index,       info.super_index,
                     info.template_index,    info.outer_index,
                     info.object_name.index, info.object_name.number,
                     info.serial_size,       info.serial_offset,
                     info.is_asset,          info.first_export_dependency};
}

bool read_object(const uasset_package_inspection* inspection, uasset_object_kind kind,
                 std::uint32_t index, ObjectKey& out, uasset_error& error) {
    uasset_object_metadata metadata{};
    uasset_inspection_object_resolution resolution{};
    if (uasset_package_inspection_get_object_metadata(inspection, kind, index, nullptr, &metadata,
                                                      &resolution, &error) != UASSET_OK) {
        return false;
    }
    out.kind = metadata.kind;
    out.index = metadata.index;
    out.is_asset = metadata.is_asset;
    out.object_state = resolution.object_path_state;
    out.class_state = resolution.class_path_state;
    out.name = copy_string(metadata.name);
    out.path = copy_string(metadata.path);
    out.class_path = copy_string(metadata.class_path);
    out.class_name = copy_string(resolution.class_name);
    return true;
}

void read_simple(const uasset_dependency_snapshot* snapshot, uasset_dependency_category category,
                 std::vector<std::string>& out, uasset_error& error) {
    const std::uint32_t count = uasset_dependency_snapshot_count(snapshot, category);
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_string name{};
        CHECK(uasset_dependency_snapshot_get(snapshot, category, index, &name, &error) ==
              UASSET_OK);
        out.push_back(copy_string(name));
    }
}

Reference capture_reference(const uasset_package_inspection* inspection) {
    Reference reference{};
    uasset_error error{};
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    reference.requested = summary.requested_sections;
    reference.loaded = summary.loaded_sections;
    reference.file_size = summary.file_size;
    reference.name_count = summary.name_count;
    reference.import_count = summary.import_count;
    reference.export_count = summary.export_count;
    reference.preload_count = summary.preload_dependency_count;
    for (std::uint32_t index = 0U; index < summary.name_count; ++index) {
        uasset_string name{};
        CHECK(uasset_package_inspection_get_name(inspection, index, &name, &error) == UASSET_OK);
        reference.names.push_back(copy_string(name));
    }
    for (std::uint32_t index = 0U; index < summary.import_count; ++index) {
        uasset_import_info info{};
        CHECK(uasset_package_inspection_get_import(inspection, index, &info, &error) == UASSET_OK);
        reference.imports.push_back(import_key(info));
        ObjectKey object{};
        CHECK(read_object(inspection, UASSET_OBJECT_IMPORT, index, object, error));
        reference.objects.push_back(object);
    }
    for (std::uint32_t index = 0U; index < summary.export_count; ++index) {
        uasset_export_info info{};
        CHECK(uasset_package_inspection_get_export(inspection, index, &info, &error) == UASSET_OK);
        reference.exports.push_back(export_key(info));
        ObjectKey object{};
        CHECK(read_object(inspection, UASSET_OBJECT_EXPORT, index, object, error));
        reference.objects.push_back(object);
    }
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    CHECK(uasset_package_inspection_read_dependencies(inspection, kDependencySources, &snapshot,
                                                      &scope, &error) == UASSET_OK);
    if (snapshot != nullptr) {
        reference.scope_requested = scope.requested_sources;
        reference.scope_present = scope.present_sources;
        reference.scope_not_in_layout = scope.not_in_layout_sources;
        for (std::uint32_t cls = 0U; cls < kDependencyClassCount; ++cls) {
            const uasset_dependency_class kind = static_cast<uasset_dependency_class>(cls);
            const std::uint32_t count = uasset_dependency_snapshot_class_count(snapshot, kind);
            for (std::uint32_t index = 0U; index < count; ++index) {
                uasset_string name{};
                CHECK(uasset_dependency_snapshot_get_class(snapshot, kind, index, &name, &error) ==
                      UASSET_OK);
                reference.classes[cls].push_back(copy_string(name));
            }
        }
        read_simple(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, reference.simple_hard, error);
        read_simple(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT, reference.simple_soft, error);
        const std::uint32_t record_count = uasset_dependency_snapshot_record_count(snapshot);
        for (std::uint32_t index = 0U; index < record_count; ++index) {
            uasset_dependency_record_info info{};
            uasset_string target_package{};
            uasset_string target_path{};
            CHECK(uasset_dependency_snapshot_get_record(snapshot, index, &info, &target_package,
                                                        &target_path, &error) == UASSET_OK);
            reference.records.push_back(RecordKey{
                info.source, info.source_index, info.target_package_index, info.preload_category,
                info.registry_extra_flags, copy_string(target_package), copy_string(target_path)});
        }
        uasset_dependency_snapshot_release(snapshot);
    }
    reference.valid = true;
    return reference;
}

bool matches_reference(const uasset_package_inspection* inspection, const Reference& reference) {
    uasset_error error{};
    uasset_package_inspection_summary summary{};
    if (uasset_package_inspection_get_summary(inspection, &summary, &error) != UASSET_OK) {
        return false;
    }
    if (summary.requested_sections != reference.requested ||
        summary.loaded_sections != reference.loaded || summary.file_size != reference.file_size ||
        summary.name_count != reference.name_count ||
        summary.import_count != reference.import_count ||
        summary.export_count != reference.export_count ||
        summary.preload_dependency_count != reference.preload_count) {
        return false;
    }
    if (uasset_package_inspection_name_count(inspection) != reference.names.size() ||
        uasset_package_inspection_import_count(inspection) != reference.imports.size() ||
        uasset_package_inspection_export_count(inspection) != reference.exports.size()) {
        return false;
    }
    for (std::uint32_t index = 0U; index < reference.names.size(); ++index) {
        uasset_string name{};
        if (uasset_package_inspection_get_name(inspection, index, &name, &error) != UASSET_OK ||
            copy_string(name) != reference.names[index]) {
            return false;
        }
    }
    for (std::uint32_t index = 0U; index < reference.imports.size(); ++index) {
        uasset_import_info info{};
        if (uasset_package_inspection_get_import(inspection, index, &info, &error) != UASSET_OK) {
            return false;
        }
        const ImportKey key = import_key(info);
        const ImportKey& expected = reference.imports[index];
        if (key.class_package_index != expected.class_package_index ||
            key.class_package_number != expected.class_package_number ||
            key.class_name_index != expected.class_name_index ||
            key.class_name_number != expected.class_name_number ||
            key.outer_index != expected.outer_index ||
            key.object_name_index != expected.object_name_index ||
            key.object_name_number != expected.object_name_number ||
            key.package_name_index != expected.package_name_index ||
            key.package_name_number != expected.package_name_number ||
            key.has_package_name != expected.has_package_name ||
            key.import_optional != expected.import_optional) {
            return false;
        }
    }
    for (std::uint32_t index = 0U; index < reference.exports.size(); ++index) {
        uasset_export_info info{};
        if (uasset_package_inspection_get_export(inspection, index, &info, &error) != UASSET_OK) {
            return false;
        }
        const ExportKey key = export_key(info);
        const ExportKey& expected = reference.exports[index];
        if (key.class_index != expected.class_index || key.super_index != expected.super_index ||
            key.template_index != expected.template_index ||
            key.outer_index != expected.outer_index ||
            key.object_name_index != expected.object_name_index ||
            key.object_name_number != expected.object_name_number ||
            key.serial_size != expected.serial_size ||
            key.serial_offset != expected.serial_offset || key.is_asset != expected.is_asset ||
            key.first_export_dependency != expected.first_export_dependency) {
            return false;
        }
    }
    std::size_t object_offset = 0U;
    for (std::uint32_t index = 0U; index < reference.imports.size(); ++index) {
        ObjectKey object{};
        if (!read_object(inspection, UASSET_OBJECT_IMPORT, index, object, error) ||
            object_offset >= reference.objects.size()) {
            return false;
        }
        const ObjectKey& expected = reference.objects[object_offset++];
        if (object.kind != expected.kind || object.index != expected.index ||
            object.is_asset != expected.is_asset || object.object_state != expected.object_state ||
            object.class_state != expected.class_state || object.name != expected.name ||
            object.path != expected.path || object.class_path != expected.class_path ||
            object.class_name != expected.class_name) {
            return false;
        }
    }
    for (std::uint32_t index = 0U; index < reference.exports.size(); ++index) {
        ObjectKey object{};
        if (!read_object(inspection, UASSET_OBJECT_EXPORT, index, object, error) ||
            object_offset >= reference.objects.size()) {
            return false;
        }
        const ObjectKey& expected = reference.objects[object_offset++];
        if (object.kind != expected.kind || object.index != expected.index ||
            object.is_asset != expected.is_asset || object.object_state != expected.object_state ||
            object.class_state != expected.class_state || object.name != expected.name ||
            object.path != expected.path || object.class_path != expected.class_path ||
            object.class_name != expected.class_name) {
            return false;
        }
    }
    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    if (uasset_package_inspection_read_dependencies(inspection, kDependencySources, &snapshot,
                                                    &scope, &error) != UASSET_OK ||
        snapshot == nullptr) {
        return false;
    }
    bool ok = scope.requested_sources == reference.scope_requested &&
              scope.present_sources == reference.scope_present &&
              scope.not_in_layout_sources == reference.scope_not_in_layout;
    for (std::uint32_t cls = 0U; ok && cls < kDependencyClassCount; ++cls) {
        const uasset_dependency_class kind = static_cast<uasset_dependency_class>(cls);
        const std::uint32_t count = uasset_dependency_snapshot_class_count(snapshot, kind);
        ok = count == reference.classes[cls].size();
        for (std::uint32_t index = 0U; ok && index < count; ++index) {
            uasset_string name{};
            ok = uasset_dependency_snapshot_get_class(snapshot, kind, index, &name, &error) ==
                     UASSET_OK &&
                 copy_string(name) == reference.classes[cls][index];
        }
    }
    std::vector<std::string> hard;
    std::vector<std::string> soft;
    if (ok) {
        const std::uint32_t hard_count =
            uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD);
        for (std::uint32_t index = 0U; ok && index < hard_count; ++index) {
            uasset_string name{};
            ok = uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_HARD, index,
                                                &name, &error) == UASSET_OK;
            hard.push_back(copy_string(name));
        }
        const std::uint32_t soft_count =
            uasset_dependency_snapshot_count(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT);
        for (std::uint32_t index = 0U; ok && index < soft_count; ++index) {
            uasset_string name{};
            ok = uasset_dependency_snapshot_get(snapshot, UASSET_DEPENDENCY_CATEGORY_SOFT, index,
                                                &name, &error) == UASSET_OK;
            soft.push_back(copy_string(name));
        }
        ok = hard == reference.simple_hard && soft == reference.simple_soft;
    }
    if (ok) {
        const std::uint32_t record_count = uasset_dependency_snapshot_record_count(snapshot);
        ok = record_count == reference.records.size();
        for (std::uint32_t index = 0U; ok && index < record_count; ++index) {
            uasset_dependency_record_info info{};
            uasset_string target_package{};
            uasset_string target_path{};
            ok = uasset_dependency_snapshot_get_record(snapshot, index, &info, &target_package,
                                                       &target_path, &error) == UASSET_OK;
            if (ok) {
                const RecordKey& expected = reference.records[index];
                const std::string package_text = copy_string(target_package);
                const std::string path_text = copy_string(target_path);
                ok = info.source == expected.source && info.source_index == expected.source_index &&
                     info.target_package_index == expected.target_index &&
                     info.preload_category == expected.preload_category &&
                     info.registry_extra_flags == expected.registry_extra_flags &&
                     package_text == expected.target_package && path_text == expected.object_path;
            } else {
                uasset_string_release(&target_package);
                uasset_string_release(&target_path);
            }
        }
    }
    uasset_dependency_snapshot_release(snapshot);
    return ok;
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

void test_concurrent_independent_handles(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> bytes_a = test_fixtures::build_metadata_rich_package();
    const std::vector<std::uint8_t> bytes_b = test_fixtures::build_f1_package();
    const std::filesystem::path path_a = base.string() + ".concurrent_a.uasset";
    const std::filesystem::path path_b = base.string() + ".concurrent_b.uasset";
    write_file(path_a, bytes_a);
    write_file(path_b, bytes_b);
    Reference references[2];
    for (std::size_t index = 0U; index < 2U; ++index) {
        const std::vector<std::uint8_t>& bytes = index == 0U ? bytes_a : bytes_b;
        uasset_error error{};
        uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
            bytes.data(), bytes.size(), kAllSections, nullptr, &error);
        CHECK(inspection != nullptr);
        if (inspection != nullptr) {
            references[index] = capture_reference(inspection);
            uasset_package_inspection_release(inspection);
        }
    }
    const std::string path_texts[2] = {path_a.string(), path_b.string()};
    constexpr int kThreadCount = 4;
    constexpr int kIterations = 4;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    threads.reserve(kThreadCount);
    for (int thread_index = 0; thread_index < kThreadCount; ++thread_index) {
        threads.emplace_back([&, thread_index]() {
            for (int iteration = 0; iteration < kIterations; ++iteration) {
                const std::size_t fixture =
                    static_cast<std::size_t>((thread_index + iteration) % 2);
                const std::vector<std::uint8_t>& bytes = fixture == 0U ? bytes_a : bytes_b;
                const std::string& path = path_texts[fixture];
                const Reference& expected = references[fixture];
                uasset_error error{};
                uasset_package_inspection* memory = uasset_package_inspection_open_memory(
                    bytes.data(), bytes.size(), kAllSections, nullptr, &error);
                uasset_package_inspection* positioned = uasset_package_inspection_open_file(
                    path.c_str(), kAllSections, nullptr, &error);
                uasset_package_inspection* mapped = uasset_package_inspection_open_file_mapped(
                    path.c_str(), kAllSections, nullptr, &error);
                if (memory == nullptr || positioned == nullptr || mapped == nullptr ||
                    !matches_reference(memory, expected) ||
                    !matches_reference(positioned, expected) ||
                    !matches_reference(mapped, expected)) {
                    failures.fetch_add(1);
                }
                uasset_package_inspection_release(memory);
                uasset_package_inspection_release(positioned);
                uasset_package_inspection_release(mapped);
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(failures.load() == 0);
    std::filesystem::remove(path_a);
    std::filesystem::remove(path_b);
}

void test_concurrent_shared_handle_queries() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), kAllSections, nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    const Reference reference = capture_reference(inspection);
    constexpr int kThreadCount = 4;
    constexpr int kIterations = 8;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    threads.reserve(kThreadCount);
    for (int thread_index = 0; thread_index < kThreadCount; ++thread_index) {
        threads.emplace_back([&]() {
            for (int iteration = 0; iteration < kIterations; ++iteration) {
                if (!matches_reference(inspection, reference)) {
                    failures.fetch_add(1);
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(failures.load() == 0);
    uasset_package_inspection_release(inspection);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path base = argc > 1 ? std::filesystem::path(argv[1])
                                                : std::filesystem::temp_directory_path() /
                                                      "libuasset_section_inspection_concurrency";
    test_concurrent_independent_handles(base);
    test_concurrent_shared_handle_queries();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.section_inspection_concurrency\n";
        return 0;
    }
    return 1;
}
