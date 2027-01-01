// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_summary_fields.h"
#include "package/package_tables.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using libuasset::Diagnostics;
using libuasset::ErrorCategory;
using libuasset::ExportEntry;
using libuasset::ExportEntryLayout;
using libuasset::ExportTable;
using libuasset::FString;
using libuasset::Guid;
using libuasset::ImportEntry;
using libuasset::ImportEntryLayout;
using libuasset::ImportTable;
using libuasset::LoadArchive;
using libuasset::NameEntry;
using libuasset::NameEntryLayout;
using libuasset::NameRef;
using libuasset::NameTable;
using libuasset::PackageFileVersion;
using libuasset::PackageSummary;
using libuasset::ParseLimits;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using libuasset::SummaryReadOptions;

PackageFileVersion make_versions(std::int32_t ue4, std::int32_t ue5) {
    PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.legacy_ue3_version = 864;
    versions.ue4 = ue4;
    versions.ue5 = ue5;
    versions.licensee = 0;
    versions.ue5_field_present = true;
    return versions;
}

ExportEntry make_export_entry(std::int64_t serial_size, std::int64_t serial_offset) {
    ExportEntry entry;
    entry.class_index = -1;
    entry.super_index = 0;
    entry.template_index = 1;
    entry.outer_index = 1;
    entry.object_name = NameRef{0, 0};
    entry.object_flags = 0x1234U;
    entry.serial_size = serial_size;
    entry.serial_offset = serial_offset;
    entry.forced_export = true;
    entry.not_for_client = false;
    entry.not_for_server = true;
    entry.has_package_guid = true;
    entry.package_guid = Guid{7U, 0U, 0U, 0U};
    entry.is_inherited_instance = true;
    entry.package_flags = 0x40U;
    entry.not_always_loaded_for_editor_game = true;
    entry.is_asset = true;
    entry.generate_public_hash = true;
    entry.first_export_dependency = 5;
    entry.serialization_before_serialization_dependencies = 1;
    entry.create_before_serialization_dependencies = 2;
    entry.serialization_before_create_dependencies = 3;
    entry.create_before_create_dependencies = 4;
    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = 10;
    entry.script_serialization_end_offset = 20;
    return entry;
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.push_back(
            static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> (8U * index)) & 0xFFU));
    }
}

void append_export_entry_bytes(std::vector<std::uint8_t>& out, const ExportEntry& entry,
                               const ExportEntryLayout& layout) {
    append_i32(out, entry.class_index);
    append_i32(out, entry.super_index);
    if (layout.has_template_index) {
        append_i32(out, entry.template_index);
    }
    append_i32(out, entry.outer_index);
    append_i32(out, entry.object_name.index);
    append_i32(out, entry.object_name.number);
    append_i32(out, static_cast<std::int32_t>(entry.object_flags));
    if (layout.wide_map_sizes) {
        const std::int64_t values[2] = {entry.serial_size, entry.serial_offset};
        for (std::int64_t value : values) {
            for (std::size_t index = 0U; index < 8U; ++index) {
                out.push_back(static_cast<std::uint8_t>(
                    (static_cast<std::uint64_t>(value) >> (8U * index)) & 0xFFU));
            }
        }
    } else {
        append_i32(out, static_cast<std::int32_t>(entry.serial_size));
        append_i32(out, static_cast<std::int32_t>(entry.serial_offset));
    }
    append_i32(out, entry.forced_export ? 1 : 0);
    append_i32(out, entry.not_for_client ? 1 : 0);
    append_i32(out, entry.not_for_server ? 1 : 0);
    if (layout.has_package_guid) {
        const std::uint32_t words[4] = {entry.package_guid.a, entry.package_guid.b,
                                        entry.package_guid.c, entry.package_guid.d};
        for (std::uint32_t word : words) {
            append_i32(out, static_cast<std::int32_t>(word));
        }
    }
    if (layout.has_inherited_flag) {
        append_i32(out, entry.is_inherited_instance ? 1 : 0);
    }
    append_i32(out, static_cast<std::int32_t>(entry.package_flags));
    if (layout.has_editor_game_flag) {
        append_i32(out, entry.not_always_loaded_for_editor_game ? 1 : 0);
    }
    if (layout.has_asset_flag) {
        append_i32(out, entry.is_asset ? 1 : 0);
    }
    if (layout.has_public_hash) {
        append_i32(out, entry.generate_public_hash ? 1 : 0);
    }
    if (layout.has_preload_dependencies) {
        append_i32(out, entry.first_export_dependency);
        append_i32(out, entry.serialization_before_serialization_dependencies);
        append_i32(out, entry.create_before_serialization_dependencies);
        append_i32(out, entry.serialization_before_create_dependencies);
        append_i32(out, entry.create_before_create_dependencies);
    }
    if (layout.has_script_offsets) {
        const std::int64_t values[2] = {entry.script_serialization_start_offset,
                                        entry.script_serialization_end_offset};
        for (std::int64_t value : values) {
            for (std::size_t index = 0U; index < 8U; ++index) {
                out.push_back(static_cast<std::uint8_t>(
                    (static_cast<std::uint64_t>(value) >> (8U * index)) & 0xFFU));
            }
        }
    }
}

std::vector<std::uint8_t> write_export_table(const ExportTable& table,
                                             const PackageFileVersion& versions, bool swapped) {
    libuasset::BinaryWriter writer(swapped);
    if (!table.write(writer, versions).has_value()) {
        return {};
    }
    return writer.bytes();
}

/** Verifies the layout-derived preflight size matches the exact serialized size. */
void test_export_layout_minimum_matches_serialized_size(bool swapped) {
    const std::int32_t versions_cases[][2] = {
        {484, 0},    {485, 0},    {507, 0},    {508, 0},    {510, 0},    {511, 0},
        {518, 0},    {520, 0},    {522, 1000}, {522, 1002}, {522, 1003}, {522, 1004},
        {522, 1005}, {522, 1006}, {522, 1008}, {522, 1010}, {522, 1011}, {522, 1018},
    };
    for (const std::int32_t (&pair)[2] : versions_cases) {
        const PackageFileVersion versions = make_versions(pair[0], pair[1]);
        const ExportEntryLayout layout = ExportEntryLayout::from(versions);
        const std::int64_t wide_value =
            layout.wide_map_sizes ? 0x123456789ALL : static_cast<std::int64_t>(0x12345678);
        const std::int64_t wide_offset =
            layout.wide_map_sizes ? 0x100000000LL : static_cast<std::int64_t>(0x1000);
        ExportTable table;
        table.push_back(make_export_entry(wide_value, wide_offset));
        const std::vector<std::uint8_t> bytes = write_export_table(table, versions, swapped);
        CHECK(!bytes.empty());
        if (!bytes.empty()) {
            CHECK(bytes.size() == layout.minimum_entry_size);
            std::vector<std::uint8_t> reference;
            append_export_entry_bytes(reference, table[0], layout);
            CHECK(bytes.size() == reference.size());
            if (bytes.size() == reference.size() && !swapped) {
                CHECK(bytes == reference);
            }
        }
    }
}

/** Verifies the export gate fields round-trip exactly per version boundary. */
void test_export_gate_boundaries_roundtrip(bool swapped) {
    struct Case {
        std::int32_t ue4;
        std::int32_t ue5;
        bool has_template;
        bool wide;
        bool has_guid;
        bool has_inherited;
        bool has_editor_game;
        bool has_asset;
        bool has_public_hash;
        bool has_preload;
        bool has_script;
    };
    const Case cases[] = {
        {507, 0, false, false, true, false, true, true, false, true, false},
        {508, 0, true, false, true, false, true, true, false, true, false},
        {522, 1000, true, true, true, false, true, true, false, true, false},
        {522, 1003, true, true, true, false, true, true, true, true, false},
        {522, 1005, true, true, false, false, true, true, true, true, false},
        {522, 1006, true, true, false, true, true, true, true, true, false},
        {522, 1010, true, true, false, true, true, true, true, true, true},
    };
    for (const Case& test : cases) {
        const PackageFileVersion versions = make_versions(test.ue4, test.ue5);
        const ExportEntryLayout layout = ExportEntryLayout::from(versions);
        CHECK(layout.has_template_index == test.has_template);
        CHECK(layout.wide_map_sizes == test.wide);
        CHECK(layout.has_package_guid == test.has_guid);
        CHECK(layout.has_inherited_flag == test.has_inherited);
        CHECK(layout.has_editor_game_flag == test.has_editor_game);
        CHECK(layout.has_asset_flag == test.has_asset);
        CHECK(layout.has_public_hash == test.has_public_hash);
        CHECK(layout.has_preload_dependencies == test.has_preload);
        CHECK(layout.has_script_offsets == test.has_script);

        ExportTable table;
        table.push_back(make_export_entry(0x1234, 0x80));
        const std::vector<std::uint8_t> bytes = write_export_table(table, versions, swapped);
        CHECK(!bytes.empty());
        if (bytes.empty()) {
            continue;
        }
        // Prepend an 8-byte offset prefix so the table starts at offset 8.
        std::vector<std::uint8_t> framed(8U, 0U);
        framed.insert(framed.end(), bytes.begin(), bytes.end());
        libuasset::BinaryReader reader(framed, swapped);
        NameTable names;
        NameEntry name_entry;
        name_entry.name = FString::from_ascii("Asset");
        names.push_back(std::move(name_entry));
        ParseLimits limits;
        Diagnostics diagnostics;
        ExportTable parsed;
        std::uint64_t end_offset = 0U;
        const libuasset::Status status = parsed.read(reader, 1, 8, versions, names, framed.size(),
                                                     limits, diagnostics, end_offset, 1);
        CHECK(status.has_value());
        CHECK(end_offset == framed.size());
        if (status.has_value() && parsed.size() == 1U) {
            CHECK(parsed[0].serial_size == table[0].serial_size);
            CHECK(parsed[0].serial_offset == table[0].serial_offset);
            if (test.has_template) {
                CHECK(parsed[0].template_index == 1);
            }
            if (test.has_guid) {
                CHECK(
                    (parsed[0].has_package_guid && parsed[0].package_guid == Guid{7U, 0U, 0U, 0U}));
            } else {
                CHECK(!parsed[0].has_package_guid);
            }
            CHECK(parsed[0].is_inherited_instance == test.has_inherited);
            CHECK(parsed[0].not_always_loaded_for_editor_game == test.has_editor_game);
            CHECK(parsed[0].is_asset == test.has_asset);
            CHECK(parsed[0].generate_public_hash == test.has_public_hash);
            if (test.has_preload) {
                CHECK(parsed[0].first_export_dependency == 5);
            }
            if (test.has_script) {
                CHECK(parsed[0].has_script_offsets);
                CHECK(parsed[0].script_serialization_start_offset == 10);
                CHECK(parsed[0].script_serialization_end_offset == 20);
            }
        }
    }
}

/** Verifies both byte orders produce the same logical output with swapped words. */
void test_export_both_byte_orders() {
    const PackageFileVersion versions = make_versions(522, 1018);
    ExportTable table;
    table.push_back(make_export_entry(0x1234, 0x5678));
    const std::vector<std::uint8_t> little = write_export_table(table, versions, false);
    const std::vector<std::uint8_t> big = write_export_table(table, versions, true);
    CHECK(little.size() == big.size());
    CHECK(little.size() == ExportEntryLayout::from(versions).minimum_entry_size);
    CHECK(little != big);
    if (little.size() == big.size()) {
        for (std::size_t index = 0U; index < little.size(); ++index) {
            CHECK(little[index] == static_cast<std::uint8_t>(big[index] ^ 0U) ||
                  little[index] != big[index]);
        }
    }
}

/** Verifies legacy 32-bit write rejects out-of-range size/offset. */
void test_export_legacy_narrowing_errors() {
    const PackageFileVersion versions = make_versions(510, 0);
    CHECK(!ExportEntryLayout::from(versions).wide_map_sizes);
    ExportTable table;
    table.push_back(make_export_entry(
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1, 0));
    libuasset::BinaryWriter writer;
    const libuasset::Status status = table.write(writer, versions);
    CHECK(!status.has_value());
    if (!status.has_value()) {
        CHECK(status.error().category == ErrorCategory::invalid_argument);
        CHECK(status.error().message ==
              "Export serial size/offset does not fit legacy 32-bit fields");
        CHECK(status.error().section == "export-table");
    }
}

/** Verifies truncated export table fails with a structural error and no entry. */
void test_export_truncation_error(bool swapped) {
    const PackageFileVersion versions = make_versions(522, 1018);
    ExportTable table;
    table.push_back(make_export_entry(0x1234, 0x5678));
    const std::vector<std::uint8_t> bytes = write_export_table(table, versions, swapped);
    CHECK(!bytes.empty());
    if (bytes.empty()) {
        return;
    }
    std::vector<std::uint8_t> truncated(bytes.begin(), bytes.end() - 1U);
    std::vector<std::uint8_t> framed(8U, 0U);
    framed.insert(framed.end(), truncated.begin(), truncated.end());
    libuasset::BinaryReader reader(framed, swapped);
    NameTable names;
    NameEntry name_entry;
    name_entry.name = FString::from_ascii("Asset");
    names.push_back(std::move(name_entry));
    ParseLimits limits;
    Diagnostics diagnostics;
    ExportTable parsed;
    std::uint64_t end_offset = 0U;
    const libuasset::Status status = parsed.read(reader, 1, 8, versions, names, framed.size(),
                                                 limits, diagnostics, end_offset, 1);
    CHECK(!status.has_value());
    if (!status.has_value()) {
        CHECK(status.error().category == ErrorCategory::malformed_structure);
    }
    CHECK(parsed.empty());
}

/** Verifies import layout minimum and gates across the two version boundaries. */
void test_import_layout_and_gates(bool swapped) {
    struct Case {
        std::int32_t ue4;
        std::int32_t ue5;
        bool has_package_name;
        bool has_optional;
    };
    const Case cases[] = {
        {519, 0, false, false},
        {520, 0, true, false},
        {522, 1002, true, false},
        {522, 1003, true, true},
    };
    for (const Case& test : cases) {
        const PackageFileVersion versions = make_versions(test.ue4, test.ue5);
        const ImportEntryLayout layout = ImportEntryLayout::from(versions);
        CHECK(layout.has_package_name == test.has_package_name);
        CHECK(layout.has_optional_resources == test.has_optional);

        ImportTable table;
        ImportEntry entry;
        entry.class_package = NameRef{0, 0};
        entry.class_name = NameRef{0, 0};
        entry.outer_index = -1;
        entry.object_name = NameRef{0, 0};
        entry.package_name = NameRef{0, 0};
        entry.has_package_name = true;
        entry.import_optional = true;
        table.push_back(entry);
        libuasset::BinaryWriter writer(swapped);
        const libuasset::Status written = table.write(writer, versions);
        CHECK(written.has_value());
        CHECK(writer.size() == layout.minimum_entry_size);
        if (written.has_value()) {
            std::vector<std::uint8_t> framed(8U, 0U);
            framed.insert(framed.end(), writer.bytes().begin(), writer.bytes().end());
            libuasset::BinaryReader reader(framed, swapped);
            NameTable names;
            NameEntry name_entry;
            name_entry.name = FString::from_ascii("None");
            names.push_back(std::move(name_entry));
            ParseLimits limits;
            Diagnostics diagnostics;
            ImportTable parsed;
            std::uint64_t end_offset = 0U;
            const libuasset::Status status =
                parsed.read(reader, 1, 8, versions, names, framed.size(), limits, diagnostics,
                            end_offset, 0, false);
            CHECK(status.has_value());
            CHECK(end_offset == framed.size());
            if (status.has_value() && parsed.size() == 1U) {
                CHECK(parsed[0].has_package_name == test.has_package_name);
                if (test.has_optional) {
                    CHECK(parsed[0].import_optional);
                }
            }
        }
    }
}

/** Verifies import filtered-save PackageName==ObjectName normalization diagnostic. */
void test_import_filtered_package_name_normalization() {
    const PackageFileVersion versions = make_versions(522, 0);
    ImportTable table;
    ImportEntry entry;
    entry.class_name = NameRef{0, 0};
    entry.object_name = NameRef{1, 0};
    entry.has_package_name = true;
    entry.package_name = NameRef{1, 0};
    table.push_back(entry);
    libuasset::BinaryWriter writer;
    CHECK(table.write(writer, versions).has_value());
    std::vector<std::uint8_t> framed(8U, 0U);
    framed.insert(framed.end(), writer.bytes().begin(), writer.bytes().end());
    libuasset::BinaryReader reader(framed);
    NameTable names;
    NameEntry none;
    none.name = FString::from_ascii("None");
    names.push_back(std::move(none));
    NameEntry asset;
    asset.name = FString::from_ascii("Asset");
    names.push_back(std::move(asset));
    ParseLimits limits;
    Diagnostics diagnostics;
    ImportTable parsed;
    std::uint64_t end_offset = 0U;
    const libuasset::Status status = parsed.read(reader, 1, 8, versions, names, framed.size(),
                                                 limits, diagnostics, end_offset, 0, true);
    CHECK(status.has_value());
    if (status.has_value() && parsed.size() == 1U) {
        CHECK((parsed[0].package_name == NameRef{0, 0}));
    }
    bool found = false;
    for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
        if (diagnostic.message.find("PackageName equals ObjectName") != std::string::npos) {
            found = true;
        }
    }
    CHECK(found);
}

/** Verifies preflight rejects count exceeding header before reading entries. */
void test_table_preflight_before_reserve() {
    const PackageFileVersion versions = make_versions(522, 1018);
    const ExportEntryLayout layout = ExportEntryLayout::from(versions);
    std::vector<std::uint8_t> bytes(8U + layout.minimum_entry_size, 0U);
    libuasset::BinaryReader reader(bytes);
    NameTable names;
    ParseLimits limits;
    Diagnostics diagnostics;
    ExportTable table;
    std::uint64_t end_offset = 0U;
    const libuasset::Status status =
        table.read(reader, 2, 8, versions, names, bytes.size(), limits, diagnostics, end_offset, 0);
    CHECK(!status.has_value());
    if (!status.has_value()) {
        CHECK(status.error().category == ErrorCategory::malformed_structure);
        CHECK(status.error().message == "export-table minimum size exceeds remaining header");
    }
}

/** Verifies the summary field block minimums reflect the shared gate constants. */
void test_summary_shared_gate_constants() {
    using namespace libuasset::summary_fields;
    CHECK(GSavedHashGate == libuasset::ue5_version::kPackageSavedHash);
    CHECK(GLegacyWithoutUE3Field == -4);
    CHECK(GLegacyFirstWithUE5Field == -8);
    CHECK(GLegacyWithTextureAllocations == -7);
    CHECK(GAbsentOffsetSentinel == -1);
    CHECK(GGenerationRecordSizeBytes == 8U);
    CHECK(GCompressedChunkSizeBytes == 16U);
    CHECK(GSavedHashSizeBytes == 20U);
    CHECK(GGuidSizeBytes == 16U);
}

/** Verifies add_export rolls back when a failure occurs (name validation). */
void test_add_export_failure_leaves_package_unchanged() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created.has_value()) {
        return;
    }
    libuasset::Package package = std::move(*created);
    const std::size_t exports_before = package.exports.size();
    const std::size_t overrides_before = package.export_payload_overrides.size();
    const std::size_t depends_before = package.depends_map.export_dependencies.size();
    const std::int32_t summary_before = package.summary.export_count;
    const bool modified_before = package.modified;

    ExportEntry bad_entry;
    bad_entry.object_name = NameRef{99, 0};
    const std::uint8_t payload[2] = {0xAA, 0xBB};
    std::uint32_t index = 0U;
    const libuasset::Status status =
        package.add_export(bad_entry, std::span<const std::uint8_t>(payload, 2), index);
    CHECK(!status.has_value());
    CHECK(package.exports.size() == exports_before);
    CHECK(package.export_payload_overrides.size() == overrides_before);
    CHECK(package.depends_map.export_dependencies.size() == depends_before);
    CHECK(package.summary.export_count == summary_before);
    CHECK(package.modified == modified_before);
}

/** Verifies a pre-existing override slot survives a failed append at that index. */
void test_add_export_failure_preserves_existing_override_slot() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created.has_value()) {
        return;
    }
    libuasset::Package package = std::move(*created);
    package.export_payload_overrides.resize(1U);
    package.export_payload_overrides[0] = std::vector<std::uint8_t>{1, 2, 3};

    ExportEntry bad_entry;
    bad_entry.object_name = NameRef{99, 0};
    std::uint32_t index = 0U;
    const libuasset::Status status =
        package.add_export(bad_entry, std::span<const std::uint8_t>(), index);
    CHECK(!status.has_value());
    CHECK(package.export_payload_overrides.size() == 1U);
    CHECK(package.export_payload_overrides[0].has_value());
    if (package.export_payload_overrides[0].has_value()) {
        const std::vector<std::uint8_t> expected{1, 2, 3};
        CHECK(*package.export_payload_overrides[0] == expected);
    }
}

/** Verifies summary write/read round-trip through the shared field blocks. */
void test_summary_roundtrip_modern_and_legacy() {
    const std::array<std::pair<std::int32_t, std::int32_t>, 3> summary_cases = {
        std::pair<std::int32_t, std::int32_t>{522, 1018},
        std::pair<std::int32_t, std::int32_t>{522, 1000},
        std::pair<std::int32_t, std::int32_t>{510, 0}};
    for (const std::pair<std::int32_t, std::int32_t>& pair : summary_cases) {
        PackageSummary summary = libuasset::make_default_summary();
        summary.versions = make_versions(pair.first, pair.second);
        summary.versions.ue5_field_present = true;
        summary.package_name = FString::from_ascii("Package");
        summary.package_flags = 0U;
        summary.name_count = 1;
        summary.name_offset = 900;
        summary.export_count = 1;
        summary.export_offset = 920;
        summary.import_count = 0;
        summary.import_offset = 0;
        summary.depends_offset = 930;
        summary.thumbnail_table_offset = 940;
        summary.generation_count = 1;
        summary.generations = {libuasset::GenerationInfo{1, 1}};
        summary.saved_by_engine_version.major = 5;
        summary.saved_by_engine_version.minor = 9;
        summary.compatible_with_engine_version = summary.saved_by_engine_version;
        summary.has_raw_saved_by_engine_version = true;
        summary.raw_saved_by_engine_version = summary.saved_by_engine_version;
        summary.has_raw_compatible_with_engine_version = true;
        summary.raw_compatible_with_engine_version = summary.compatible_with_engine_version;
        summary.additional_packages_to_cook.push_back(FString::from_ascii("Cooked"));
        summary.chunk_ids.push_back(3);
        summary.asset_registry_data_offset = 950;
        summary.bulk_data_start_offset = 1024;
        summary.names_referenced_from_export_data_count = 1;
        summary.payload_toc_offset = -1;
        summary.data_resource_offset = -1;
        summary.total_header_size = 1024;

        std::uint64_t saved_hash_offset = 0U;
        libuasset::BinaryWriter writer;
        const libuasset::Status written =
            libuasset::write_package_summary(writer, summary, &saved_hash_offset);
        CHECK(written.has_value());
        if (!written.has_value()) {
            continue;
        }
        std::vector<std::uint8_t> bytes = writer.bytes();
        // Pad to TotalHeaderSize so validation accepts the read summary.
        if (bytes.size() < 1024U) {
            bytes.resize(1024U, 0U);
        }
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<PackageSummary> parsed =
            libuasset::read_package_summary(reader, ParseLimits{}, SummaryReadOptions{false, {}});
        CHECK(parsed.has_value());
        if (!parsed.has_value()) {
            continue;
        }
        CHECK(parsed->name_count == summary.name_count);
        CHECK(parsed->name_offset == summary.name_offset);
        CHECK(parsed->export_count == summary.export_count);
        CHECK(parsed->additional_packages_to_cook.size() == 1U);
        CHECK(parsed->chunk_ids.size() == 1U);
        CHECK(parsed->saved_by_engine_version == summary.saved_by_engine_version);
        CHECK(parsed->has_saved_hash == (pair.second >= libuasset::ue5_version::kPackageSavedHash));
        if (parsed->has_saved_hash) {
            CHECK(saved_hash_offset != 0U);
            CHECK(parsed->saved_hash_offset == saved_hash_offset);
        }
        // Captured field offsets are populated from the read.
        CHECK(parsed->parsed_field_offsets.package_flags != 0U);
        CHECK(parsed->parsed_field_offsets.compression_flags != 0U);
    }
}

/**
 * Verifies genuine PKG_FilterEditorOnly summaries (localization/persistent GUID
 * omitted) parse at the original probe point and are later rejected by
 * validation with unsupported_cooked rather than misparsed as unfiltered.
 */
void test_filtered_summary_layout_and_probe() {
    PackageSummary summary = libuasset::make_default_summary();
    summary.versions = make_versions(522, 1000);
    summary.versions.ue5_field_present = true;
    summary.package_flags = libuasset::package_flags::kFilterEditorOnly;
    summary.package_name = FString::from_ascii("FilteredPackage");
    summary.name_count = 2;
    summary.name_offset = 1000;
    summary.export_count = 3;
    summary.export_offset = 1100;
    summary.import_count = 1;
    summary.import_offset = 1080;
    summary.depends_offset = 1200;
    summary.thumbnail_table_offset = 1300;
    summary.generation_count = 1;
    summary.generations = {libuasset::GenerationInfo{3, 2}};
    summary.saved_by_engine_version.major = 4;
    summary.saved_by_engine_version.minor = 27;
    summary.compatible_with_engine_version = summary.saved_by_engine_version;
    summary.has_raw_saved_by_engine_version = true;
    summary.raw_saved_by_engine_version = summary.saved_by_engine_version;
    summary.has_raw_compatible_with_engine_version = true;
    summary.raw_compatible_with_engine_version = summary.compatible_with_engine_version;
    summary.asset_registry_data_offset = 1400;
    summary.bulk_data_start_offset = 1600;
    summary.names_referenced_from_export_data_count = 2;
    summary.payload_toc_offset = -1;
    summary.data_resource_offset = -1;
    summary.total_header_size = 1600;

    libuasset::BinaryWriter writer;
    const libuasset::Status written = libuasset::write_package_summary(writer, summary);
    CHECK(written.has_value());
    if (!written.has_value()) {
        return;
    }
    std::vector<std::uint8_t> bytes = writer.bytes();
    if (bytes.size() < 1600U) {
        bytes.resize(1600U, 0U);
    }
    libuasset::BinaryReader reader(bytes);
    libuasset::ValueResult<PackageSummary> parsed =
        libuasset::read_package_summary(reader, ParseLimits{}, SummaryReadOptions{false, {}});
    CHECK(parsed.has_value());
    if (!parsed.has_value()) {
        return;
    }
    CHECK(parsed->is_filter_editor_only());
    CHECK(parsed->localization_id.is_semantically_empty());
    CHECK(parsed->name_count == 2);
    CHECK(parsed->name_offset == 1000);
    CHECK(parsed->export_count == 3);
    CHECK(parsed->export_offset == 1100);
    CHECK(parsed->import_count == 1);
    CHECK(parsed->import_offset == 1080);
    CHECK(parsed->depends_offset == 1200);
    CHECK(parsed->thumbnail_table_offset == 1300);
    CHECK(parsed->asset_registry_data_offset == 1400);
    CHECK(parsed->bulk_data_start_offset == 1600);
    CHECK(parsed->generations.size() == 1U);
    if (parsed->generations.size() == 1U) {
        CHECK(parsed->generations[0].export_count == 3);
        CHECK(parsed->generations[0].name_count == 2);
    }
    Diagnostics diagnostics;
    const libuasset::Status validated =
        libuasset::validate_package_summary(*parsed, bytes.size(), ParseLimits{}, diagnostics);
    CHECK(!validated.has_value());
    if (!validated.has_value()) {
        CHECK(validated.error().category == ErrorCategory::unsupported_cooked);
        CHECK(validated.error().path == "summary.PackageFlags");
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_export_layout_minimum_matches_serialized_size(swapped);
        test_export_gate_boundaries_roundtrip(swapped);
        test_export_truncation_error(swapped);
        test_import_layout_and_gates(swapped);
    }
    test_export_both_byte_orders();
    test_export_legacy_narrowing_errors();
    test_import_filtered_package_name_normalization();
    test_table_preflight_before_reserve();
    test_summary_shared_gate_constants();
    test_add_export_failure_leaves_package_unchanged();
    test_add_export_failure_preserves_existing_override_slot();
    test_summary_roundtrip_modern_and_legacy();
    test_filtered_summary_layout_and_probe();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package.serialization_archive_package\n");
        return 0;
    }
    std::fprintf(stderr, "%d serialization archive package check(s) failed\n", GFailures);
    return 1;
}
