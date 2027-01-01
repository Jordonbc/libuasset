// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/libuasset.h>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_tables.h"
#include "package/package_writer.h"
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

constexpr std::int32_t kBeforePreloadGateUe4 = 506;
constexpr std::int32_t kPreloadGateUe4 = 507;
constexpr std::int32_t kLegacyFileVersion = -9;
constexpr std::int32_t kLegacyVersionWithoutUe5Field = -7;
constexpr std::int32_t kExportClassIndex = -1;
constexpr std::int32_t kExportSuperIndex = 0;
constexpr std::int32_t kExportOuterIndex = 1;
constexpr std::int32_t kExportSerialSize = 64;
constexpr std::int32_t kExportSerialOffset = 128;
constexpr std::uint32_t kExportObjectFlags = 0x1234U;
constexpr std::uint32_t kExportPackageFlags = 0x40U;
constexpr std::uint32_t kExportGuidA = 1U;
constexpr std::uint32_t kExportGuidB = 2U;
constexpr std::uint32_t kExportGuidC = 3U;
constexpr std::uint32_t kExportGuidD = 4U;
constexpr std::int32_t kFirstExportDependency = 5;
constexpr std::int32_t kCategoryCount1 = 1;
constexpr std::int32_t kCategoryCount2 = 2;
constexpr std::int32_t kCategoryCount3 = 3;
constexpr std::int32_t kCategoryCount4 = 4;
constexpr std::uint32_t kBoolTrue = 1U;
constexpr std::uint32_t kBoolFalse = 0U;
constexpr std::size_t kExportTableOffset = 8U;
constexpr std::size_t kExportObjectNameIndex = 0U;
constexpr std::int32_t kIgnoredPreloadOffset = 1234;
constexpr std::size_t kSummaryPreloadFieldsSize = 8U;
constexpr std::size_t kExportPreloadFieldsSize = 20U;
constexpr std::size_t kExpectedGateByteDelta = kSummaryPreloadFieldsSize + kExportPreloadFieldsSize;
constexpr std::uint64_t kFixturePreloadDependency = 2U;
constexpr std::int32_t kFixturePreloadCount = 1;

/** Appends a 32-bit value in the selected package byte order. */
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        return;
    }
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

/** Appends a signed 32-bit integer in the selected package byte order. */
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends a 4-byte boolean in the selected package byte order. */
void append_bool32(std::vector<std::uint8_t>& out, bool value, bool swapped) {
    append_u32(out, value ? kBoolTrue : kBoolFalse, swapped);
}

/** Appends the explicit export-entry fields for the preload gate boundary. */
void append_export_entry(std::vector<std::uint8_t>& out, bool swapped,
                         bool include_preload_fields) {
    append_i32(out, kExportClassIndex, swapped);
    append_i32(out, kExportSuperIndex, swapped);
    append_i32(out, kExportOuterIndex, swapped);
    append_i32(out, static_cast<std::int32_t>(kExportObjectNameIndex), swapped);
    append_i32(out, 0, swapped); // ObjectName number.
    append_u32(out, kExportObjectFlags, swapped);
    append_i32(out, kExportSerialSize, swapped);
    append_i32(out, kExportSerialOffset, swapped);
    append_bool32(out, true, swapped);  // bForcedExport.
    append_bool32(out, false, swapped); // bNotForClient.
    append_bool32(out, true, swapped);  // bNotForServer.
    append_u32(out, kExportGuidA, swapped);
    append_u32(out, kExportGuidB, swapped);
    append_u32(out, kExportGuidC, swapped);
    append_u32(out, kExportGuidD, swapped);
    append_u32(out, kExportPackageFlags, swapped);
    append_bool32(out, true, swapped);  // bNotAlwaysLoadedForEditorGame.
    append_bool32(out, false, swapped); // bIsAsset.
    if (include_preload_fields) {
        append_i32(out, kFirstExportDependency, swapped);
        append_i32(out, kCategoryCount1, swapped);
        append_i32(out, kCategoryCount2, swapped);
        append_i32(out, kCategoryCount3, swapped);
        append_i32(out, kCategoryCount4, swapped);
    }
}

/** Adds the canonical CoreUObject Object class import to an authored package. */
bool add_object_class_import(libuasset::Package& package, std::int32_t& out_class_index) {
    std::uint32_t core_name = 0U;
    std::uint32_t package_name = 0U;
    std::uint32_t class_name = 0U;
    std::uint32_t object_name = 0U;
    if (!package.add_name("/Script/CoreUObject", core_name) ||
        !package.add_name("Package", package_name) || !package.add_name("Class", class_name) ||
        !package.add_name("Object", object_name)) {
        return false;
    }
    libuasset::ImportEntry package_import;
    package_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    package_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(package_name), 0};
    package_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    std::uint32_t import_index = 0U;
    if (!package.add_import(package_import, import_index)) {
        return false;
    }
    libuasset::ImportEntry object_import;
    object_import.class_package = libuasset::NameRef{static_cast<std::int32_t>(core_name), 0};
    object_import.class_name = libuasset::NameRef{static_cast<std::int32_t>(class_name), 0};
    object_import.object_name = libuasset::NameRef{static_cast<std::int32_t>(object_name), 0};
    object_import.outer_index = -1;
    if (!package.add_import(object_import, import_index)) {
        return false;
    }
    out_class_index = -static_cast<std::int32_t>(import_index + 1U);
    return true;
}

/** Creates a one-name table for export entry parsing. */
libuasset::NameTable make_export_names() {
    libuasset::NameTable names;
    libuasset::NameEntry none;
    none.name = libuasset::FString::from_ascii("None");
    names.push_back(none);
    return names;
}

/** Verifies the five export dependency fields at the UE4 507 gate in both byte orders. */
void test_export_dependency_fields_wire_gate() {
    for (const bool swapped : {false, true}) {
        for (const bool include_preload : {false, true}) {
            const std::int32_t ue4 = include_preload ? kPreloadGateUe4 : kBeforePreloadGateUe4;
            std::vector<std::uint8_t> bytes(kExportTableOffset, 0U);
            append_export_entry(bytes, swapped, include_preload);

            libuasset::PackageFileVersion versions;
            versions.legacy_file_version = kLegacyFileVersion;
            versions.ue4 = ue4;
            versions.ue5 = 0;
            versions.licensee = 0;
            libuasset::BinaryReader reader(bytes, swapped);
            libuasset::ExportTable table;
            libuasset::Diagnostics diagnostics;
            std::uint64_t end_offset = 0U;
            const libuasset::Status status =
                table.read(reader, 1, static_cast<std::int32_t>(kExportTableOffset), versions,
                           make_export_names(), bytes.size(), libuasset::ParseLimits{}, diagnostics,
                           end_offset, 1);
            CHECK(status.has_value());
            if (!status) {
                continue;
            }
            CHECK(end_offset == bytes.size());
            CHECK(table.size() == 1U);
            if (table.size() == 1U) {
                const libuasset::ExportEntry& entry = table[0];
                CHECK(entry.class_index == kExportClassIndex);
                CHECK(entry.super_index == kExportSuperIndex);
                CHECK(entry.template_index == 0);
                CHECK(entry.outer_index == kExportOuterIndex);
                CHECK(entry.object_name.index == static_cast<std::int32_t>(kExportObjectNameIndex));
                CHECK(entry.object_flags == kExportObjectFlags);
                CHECK(entry.serial_size == kExportSerialSize);
                CHECK(entry.serial_offset == kExportSerialOffset);
                CHECK(entry.forced_export);
                CHECK(!entry.not_for_client);
                CHECK(entry.not_for_server);
                CHECK(entry.has_package_guid);
                const libuasset::Guid expected_guid{kExportGuidA, kExportGuidB, kExportGuidC,
                                                    kExportGuidD};
                CHECK(entry.package_guid == expected_guid);
                CHECK(entry.package_flags == kExportPackageFlags);
                CHECK(entry.not_always_loaded_for_editor_game);
                CHECK(!entry.is_asset);
                CHECK(entry.first_export_dependency ==
                      (include_preload ? kFirstExportDependency : -1));
                CHECK(entry.serialization_before_serialization_dependencies ==
                      (include_preload ? kCategoryCount1 : 0));
                CHECK(entry.create_before_serialization_dependencies ==
                      (include_preload ? kCategoryCount2 : 0));
                CHECK(entry.serialization_before_create_dependencies ==
                      (include_preload ? kCategoryCount3 : 0));
                CHECK(entry.create_before_create_dependencies ==
                      (include_preload ? kCategoryCount4 : 0));
            }

            libuasset::BinaryWriter writer(swapped);
            CHECK(table.write(writer, versions).has_value());
            const std::vector<std::uint8_t> expected(bytes.begin() + kExportTableOffset,
                                                     bytes.end());
            CHECK(writer.bytes() == expected);
        }
    }
}

/** Serializes a summary with preload fields under the selected UE4 gate. */
std::vector<std::uint8_t> encode_summary_preload(std::int32_t ue4, bool swapped) {
    libuasset::PackageSummary summary = libuasset::make_default_summary();
    summary.versions.legacy_file_version = kLegacyFileVersion;
    summary.versions.ue4 = ue4;
    summary.versions.ue5 = 0;
    summary.versions.licensee = 0;
    summary.total_header_size = 0;
    summary.preload_dependency_count = -1;
    summary.preload_dependency_offset = kIgnoredPreloadOffset;
    libuasset::BinaryWriter probe(swapped);
    libuasset::Status status = libuasset::write_package_summary(probe, summary);
    CHECK(status.has_value());
    if (!status) {
        return {};
    }
    summary.total_header_size = static_cast<std::int32_t>(probe.size());
    libuasset::BinaryWriter writer(swapped);
    status = libuasset::write_package_summary(writer, summary);
    CHECK(status.has_value());
    if (!status) {
        return {};
    }
    return writer.bytes();
}

/** Verifies summary preload field gate, normalization and exact byte preservation. */
void test_summary_preload_fields_gate() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> before_bytes =
            encode_summary_preload(kBeforePreloadGateUe4, swapped);
        const std::vector<std::uint8_t> after_bytes =
            encode_summary_preload(kPreloadGateUe4, swapped);
        CHECK(!before_bytes.empty() && !after_bytes.empty());
        CHECK(after_bytes.size() == before_bytes.size() + kSummaryPreloadFieldsSize);

        for (const bool after_gate : {false, true}) {
            const std::vector<std::uint8_t>& bytes = after_gate ? after_bytes : before_bytes;
            libuasset::BinaryReader reader(bytes, swapped);
            libuasset::ValueResult<libuasset::PackageSummary> parsed =
                libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                                libuasset::SummaryReadOptions{});
            CHECK(parsed.has_value());
            if (!parsed) {
                continue;
            }
            CHECK(parsed->versions.ue4 == (after_gate ? kPreloadGateUe4 : kBeforePreloadGateUe4));
            CHECK(parsed->preload_dependency_count == -1);
            CHECK(parsed->preload_dependency_offset == (after_gate ? kIgnoredPreloadOffset : 0));
            libuasset::BinaryWriter writer(swapped);
            CHECK(libuasset::write_package_summary(writer, *parsed).has_value());
            CHECK(writer.bytes() == bytes);
        }
    }
}

/** Builds a full one-export package at the selected UE4 gate and byte order. */
std::vector<std::uint8_t> build_gate_package(bool swapped, std::int32_t ue4) {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return {};
    }
    created->byte_swapped = swapped;
    created->summary.byte_swapped = swapped;
    created->summary.versions.legacy_file_version = kLegacyVersionWithoutUe5Field;
    created->summary.versions.ue4 = ue4;
    created->summary.versions.ue5 = 0;
    created->summary.versions.licensee = 0;
    std::uint32_t name_index = 0U;
    CHECK(created->add_name("DependencyAsset", name_index).has_value());
    std::int32_t class_index = 0;
    CHECK(add_object_class_import(*created, class_index));
    libuasset::ExportEntry entry;
    entry.class_index = class_index;
    entry.object_name.index = static_cast<std::int32_t>(name_index);
    entry.first_export_dependency = -1;
    std::uint32_t export_index = 0U;
    CHECK(created->add_export(entry, {}, export_index).has_value());
    libuasset::ValueResult<libuasset::WriteResult> written = libuasset::serialize_package(*created);
    CHECK(written.has_value());
    if (!written) {
        return {};
    }
    return written->bytes;
}

/** Verifies full-package read normalization and byte preservation at the UE4 507 gate. */
void test_full_package_preload_fields_gate() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> before_bytes =
            build_gate_package(swapped, kBeforePreloadGateUe4);
        const std::vector<std::uint8_t> after_bytes = build_gate_package(swapped, kPreloadGateUe4);
        CHECK(!before_bytes.empty() && !after_bytes.empty());
        CHECK(after_bytes.size() == before_bytes.size() + kExpectedGateByteDelta);

        for (const bool after_gate : {false, true}) {
            const std::vector<std::uint8_t>& bytes = after_gate ? after_bytes : before_bytes;
            libuasset::ValueResult<libuasset::Package> loaded =
                libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
            CHECK(loaded.has_value());
            if (!loaded) {
                continue;
            }
            CHECK(loaded->byte_swapped == swapped);
            CHECK(loaded->summary.preload_dependency_count == -1);
            CHECK(loaded->summary.preload_dependency_offset ==
                  (after_gate ? loaded->summary.total_header_size : 0));
            CHECK(loaded->preload_dependencies.empty());
            CHECK(loaded->exports.size() == 1U);
            if (loaded->exports.size() == 1U) {
                const libuasset::ExportEntry& entry = loaded->exports[0];
                CHECK(entry.first_export_dependency == -1);
                CHECK(entry.serialization_before_serialization_dependencies == 0);
                CHECK(entry.create_before_serialization_dependencies == 0);
                CHECK(entry.serialization_before_create_dependencies == 0);
                CHECK(entry.create_before_create_dependencies == 0);
            }
            libuasset::ValueResult<libuasset::WriteResult> rewritten =
                libuasset::serialize_package(*loaded);
            CHECK(rewritten.has_value());
            if (rewritten) {
                CHECK(rewritten->bytes == bytes);
            }
        }
    }
}

/** Verifies the positive preload array in independently encoded fixtures for both byte orders. */
void test_metadata_fixture_preload_array_both_endian() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> fixture =
            swapped ? test_fixtures::build_metadata_rich_package_swapped()
                    : test_fixtures::build_metadata_rich_package();
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(fixture, libuasset::OpenOptions{});
        CHECK(loaded.has_value());
        if (!loaded) {
            continue;
        }
        CHECK(loaded->byte_swapped == swapped);
        CHECK(loaded->summary.preload_dependency_count == kFixturePreloadCount);
        CHECK(loaded->summary.preload_dependency_offset > 0);
        CHECK(loaded->preload_dependencies.size() == 1U);
        if (loaded->preload_dependencies.size() == 1U) {
            CHECK(loaded->preload_dependencies[0] ==
                  static_cast<std::int32_t>(kFixturePreloadDependency));
        }
        for (const libuasset::ExportEntry& entry : loaded->exports) {
            CHECK(entry.first_export_dependency == -1);
            CHECK(entry.serialization_before_serialization_dependencies == 0);
            CHECK(entry.create_before_serialization_dependencies == 0);
            CHECK(entry.serialization_before_create_dependencies == 0);
            CHECK(entry.create_before_create_dependencies == 0);
        }
    }
}

void test_metadata_fixture_preload_large_section_limit() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> fixture =
            swapped ? test_fixtures::build_metadata_rich_package_swapped()
                    : test_fixtures::build_metadata_rich_package();
        libuasset::OpenOptions options;
        options.limits.max_section_entries =
            static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) + 1U;
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(fixture, options);
        CHECK(loaded.has_value());
        if (!loaded) {
            continue;
        }
        CHECK(loaded->summary.preload_dependency_count == kFixturePreloadCount);
        CHECK(loaded->preload_dependencies.size() == 1U);
        if (loaded->preload_dependencies.size() == 1U) {
            CHECK(loaded->preload_dependencies[0] ==
                  static_cast<std::int32_t>(kFixturePreloadDependency));
        }
    }
}

/** Verifies the C ABI exposes parsed legacy PackageGuid fields for both endians. */
void test_public_export_package_guid() {
    constexpr std::int32_t kPresentUe4 = kPreloadGateUe4;
    for (const bool swapped : {false, true}) {
        libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
        CHECK(created.has_value());
        if (!created) {
            continue;
        }
        created->byte_swapped = swapped;
        created->summary.byte_swapped = swapped;
        created->summary.versions.legacy_file_version = kLegacyVersionWithoutUe5Field;
        created->summary.versions.ue4 = kPresentUe4;
        created->summary.versions.ue5 = 0;
        created->summary.versions.licensee = 0;
        std::uint32_t name_index = 0U;
        CHECK(created->add_name("GuidAsset", name_index).has_value());
        std::int32_t class_index = 0;
        CHECK(add_object_class_import(*created, class_index));
        libuasset::ExportEntry entry;
        entry.class_index = class_index;
        entry.object_name.index = static_cast<std::int32_t>(name_index);
        entry.package_guid =
            libuasset::Guid{kExportGuidA, kExportGuidB, kExportGuidC, kExportGuidD};
        entry.has_package_guid = true;
        entry.first_export_dependency = -1;
        std::uint32_t export_index = 0U;
        CHECK(created->add_export(entry, {}, export_index).has_value());
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*created);
        CHECK(written.has_value());
        if (!written) {
            continue;
        }
        uasset_error error{};
        uasset_package* package = uasset_package_open_memory(
            written->bytes.data(), written->bytes.size(), nullptr, &error);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_export_info info{};
            std::memset(&info, 0xA5, sizeof(info));
            CHECK(uasset_package_get_export(package, export_index, &info, &error) == UASSET_OK);
            CHECK(info.has_package_guid == 1U);
            CHECK(info.package_guid_words[0] == kExportGuidA);
            CHECK(info.package_guid_words[1] == kExportGuidB);
            CHECK(info.package_guid_words[2] == kExportGuidC);
            CHECK(info.package_guid_words[3] == kExportGuidD);
            CHECK(info.reserved[0] == 0U && info.reserved[1] == 0U && info.reserved[2] == 0U);
            uasset_package_release(package);
        }
    }
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> fixture =
            swapped ? test_fixtures::build_metadata_rich_package_swapped()
                    : test_fixtures::build_metadata_rich_package();
        uasset_error error{};
        uasset_package* package =
            uasset_package_open_memory(fixture.data(), fixture.size(), nullptr, &error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        uasset_export_info info{};
        std::memset(&info, 0xA5, sizeof(info));
        CHECK(uasset_package_get_export(package, 0U, &info, &error) == UASSET_OK);
        CHECK(info.has_package_guid == 0U);
        CHECK(info.package_guid_words[0] == 0U && info.package_guid_words[1] == 0U &&
              info.package_guid_words[2] == 0U && info.package_guid_words[3] == 0U);
        uasset_package_release(package);
    }
}

} // namespace

int main() {
    test_export_dependency_fields_wire_gate();
    test_summary_preload_fields_gate();
    test_full_package_preload_fields_gate();
    test_metadata_fixture_preload_array_both_endian();
    test_metadata_fixture_preload_large_section_limit();
    test_public_export_package_guid();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.export_dependency_fields\n";
        return 0;
    }
    std::cerr << GFailures << " export dependency field check(s) failed\n";
    return 1;
}
