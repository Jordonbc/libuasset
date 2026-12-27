// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <vector>

#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/metadata_fixture.h"

namespace {

/** Authored values are not silently discarded before the gate or accepted at the gate. */
bool check_new_package(std::int32_t ue4) {
    libuasset::ValueResult<libuasset::Package> package = libuasset::create_empty_package();
    if (!package) {
        return false;
    }
    package->summary.versions.ue4 = ue4;
    package->summary.versions.ue5 = 0;
    libuasset::ExportEntry entry;
    std::uint32_t name = 0;
    std::uint32_t core = 0;
    std::uint32_t package_name = 0;
    std::uint32_t class_name = 0;
    std::uint32_t object_name = 0;
    std::uint32_t index = 0;
    if (!package->add_name("TestClass", name) || !package->add_name("/Script/CoreUObject", core) ||
        !package->add_name("Package", package_name) || !package->add_name("Class", class_name) ||
        !package->add_name("Object", object_name)) {
        return false;
    }
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core), 0};
    package_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(package_name), 0};
    package_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(core), 0};
    std::uint32_t import_index = 0;
    if (!package->add_import(package_import, import_index)) {
        return false;
    }
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core), 0};
    object_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    object_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    object_import.outer_index = -1;
    if (!package->add_import(object_import, import_index)) {
        return false;
    }
    entry.class_index = -static_cast<std::int32_t>(import_index + 1U);
    entry.object_name.index = static_cast<std::int32_t>(name);
    if (!package->add_export(entry, {}, index)) {
        return false;
    }
    libuasset::WriteOptions options;
    const libuasset::ValueResult<libuasset::WriteResult> good =
        libuasset::serialize_package(*package, options);
    if (!good) {
        std::cerr << good.error().message << '\n';
        return false;
    }
    options.verify_after_write = false;
    package->exports.entries()[index].first_export_dependency = 0;
    const libuasset::ValueResult<libuasset::WriteResult> invalid_entry =
        libuasset::serialize_package(*package, options);
    package->exports.entries()[index].first_export_dependency = -1;
    package->summary.preload_dependency_count = 0;
    const libuasset::ValueResult<libuasset::WriteResult> invalid_count =
        libuasset::serialize_package(*package, options);
    package->summary.preload_dependency_count = -1;
    package->preload_dependencies.push_back(1);
    const libuasset::ValueResult<libuasset::WriteResult> unexpected_list =
        libuasset::serialize_package(*package, options);
    return !invalid_entry && invalid_entry.error().section == "export-table" && !invalid_count &&
           invalid_count.error().section == "preload-dependencies" && !unexpected_list &&
           unexpected_list.error().section == "preload-dependencies";
}

/** A loaded package with real preload fields must remain readable and losslessly writable. */
bool check_source_preservation() {
    const std::vector<std::uint8_t> fixture = test_fixtures::build_metadata_rich_package();
    libuasset::ValueResult<libuasset::Package> source =
        libuasset::load_package_from_memory(fixture, {});
    if (!source || source->exports.entries().empty() ||
        source->preload_dependencies != std::vector<std::int32_t>{2}) {
        return false;
    }
    // Set up a valid one-element range against the fixture's real table; serialize once
    // to produce canonical bytes (the synthetic fixture uses a placeholder SavedHash).
    libuasset::ExportEntry& export_entry = source->exports.entries().front();
    export_entry.first_export_dependency = 0;
    export_entry.create_before_create_dependencies = 1;
    const libuasset::ValueResult<libuasset::WriteResult> supplied =
        libuasset::serialize_package(*source);
    if (!supplied) {
        std::cerr << supplied.error().message << '\n';
        return false;
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(supplied->bytes, {});
    if (!loaded || loaded->exports.entries().empty() ||
        loaded->exports.entries().front().first_export_dependency != 0 ||
        loaded->exports.entries().front().create_before_create_dependencies != 1 ||
        loaded->summary.preload_dependency_count != 1 ||
        loaded->preload_dependencies != source->preload_dependencies) {
        return false;
    }
    const libuasset::ValueResult<libuasset::WriteResult> rewritten =
        libuasset::serialize_package(*loaded);
    return rewritten && rewritten->byte_identical_to_source && rewritten->bytes == supplied->bytes;
}

} // namespace

int main() {
    constexpr std::int32_t kGate = libuasset::ue4_version::kPreloadDependencies;
    if (!check_new_package(kGate - 1) || !check_new_package(kGate)) {
        std::cerr << "Uncooked preload creation checks failed at the version boundary\n";
        return 1;
    }
    if (!check_source_preservation()) {
        std::cerr << "Existing non-default preload round-trip failed\n";
        return 1;
    }
    return 0;
}
