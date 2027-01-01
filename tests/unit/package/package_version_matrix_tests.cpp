// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_summary.h"
#include "package/package_tables.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    put_u32(out, static_cast<std::uint32_t>(value));
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFU));
    put_u32(out, static_cast<std::uint32_t>((value >> 32U) & 0xFFFFFFFFU));
}

void put_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    put_u64(out, static_cast<std::uint64_t>(value));
}

libuasset::NameTable make_names() {
    libuasset::NameTable names;
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii("Asset");
    names.push_back(std::move(entry));
    return names;
}

void test_name_table_hash_gate() {
    const std::vector<std::uint8_t> no_hash_entry = {0x06, 0x00, 0x00, 0x00, 0x41,
                                                     0x6C, 0x70, 0x68, 0x61, 0x00};
    const std::vector<std::uint8_t> hashed_entry = {0x06, 0x00, 0x00, 0x00, 0x41, 0x6C, 0x70,
                                                    0x68, 0x61, 0x00, 0x34, 0x12, 0x78, 0x56};
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> bytes(8U, 0U);
        bytes.insert(bytes.end(), no_hash_entry.begin(), no_hash_entry.end());
        libuasset::PackageFileVersion versions;
        versions.ue4 = 400;
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable table;
        std::uint64_t end = 0U;
        CHECK(
            table.read(reader, 1, 8, versions, bytes.size(), limits, diagnostics, end).has_value());
        CHECK(table.size() == 1U);
        if (table.size() == 1U) {
            CHECK(!table[0].has_hashes);
            CHECK(table[0].name.to_utf8() == "Alpha");
        }
        libuasset::BinaryWriter writer;
        CHECK(table.write(writer, versions).has_value());
        CHECK(writer.bytes() == no_hash_entry);
    }
    {
        std::vector<std::uint8_t> bytes(8U, 0U);
        bytes.insert(bytes.end(), hashed_entry.begin(), hashed_entry.end());
        libuasset::PackageFileVersion versions;
        versions.ue4 = 504;
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable table;
        std::uint64_t end = 0U;
        CHECK(
            table.read(reader, 1, 8, versions, bytes.size(), limits, diagnostics, end).has_value());
        CHECK(table.size() == 1U);
        if (table.size() == 1U) {
            CHECK(table[0].has_hashes);
            CHECK(table[0].non_case_preserving_hash == 0x1234U);
            CHECK(table[0].case_preserving_hash == 0x5678U);
        }
        libuasset::BinaryWriter writer;
        CHECK(table.write(writer, versions).has_value());
        CHECK(writer.bytes() == hashed_entry);
        // Byte-swapped codec round-trip yields the same logical fields.
        libuasset::BinaryWriter swapped_writer(true);
        for (int index = 0; index < 8; ++index) {
            swapped_writer.write_u8(0U);
        }
        CHECK(table.write(swapped_writer, versions).has_value());
        libuasset::BinaryReader swapped_reader(swapped_writer.bytes(), true);
        libuasset::NameTable swapped_table;
        CHECK(swapped_table
                  .read(swapped_reader, 1, 8, versions, swapped_writer.bytes().size(), limits,
                        diagnostics, end)
                  .has_value());
        CHECK(swapped_table.size() == 1U);
        if (swapped_table.size() == 1U) {
            CHECK(swapped_table[0].name.to_utf8() == "Alpha");
            CHECK(swapped_table[0].non_case_preserving_hash == 0x1234U);
            CHECK(swapped_table[0].case_preserving_hash == 0x5678U);
        }
    }
}

libuasset::ImportEntry make_import() {
    libuasset::ImportEntry entry;
    entry.class_package = libuasset::NameRef{0, 0};
    entry.class_name = libuasset::NameRef{0, 0};
    entry.outer_index = 0;
    entry.object_name = libuasset::NameRef{0, 0};
    entry.package_name = libuasset::NameRef{0, 0};
    entry.has_package_name = true;
    entry.import_optional = true;
    return entry;
}

libuasset::ImportEntry roundtrip_import_entry(const libuasset::PackageFileVersion& versions,
                                              bool swapped, bool& ok) {
    libuasset::ImportTable table;
    libuasset::ImportEntry input = make_import();
    input.outer_index = -1;
    table.push_back(input);
    libuasset::BinaryWriter writer(swapped);
    // Add an 8-byte prefix so table offset is nonzero.
    for (int index = 0; index < 8; ++index) {
        writer.write_u8(0U);
    }
    ok = table.write(writer, versions).has_value();
    libuasset::ImportTable parsed;
    libuasset::BinaryReader reader(writer.bytes(), swapped);
    libuasset::NameTable names = make_names();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    std::uint64_t end = 0U;
    ok = ok && parsed
                   .read(reader, 1, 8, versions, names, writer.bytes().size(), limits, diagnostics,
                         end, 0)
                   .has_value();
    return parsed.size() == 1U ? parsed[0] : libuasset::ImportEntry{};
}

void test_import_table_version_gates() {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 519;
    versions.ue5 = 1002;
    bool ok = false;
    libuasset::ImportEntry entry = roundtrip_import_entry(versions, false, ok);
    CHECK(ok);
    CHECK(!entry.has_package_name && !entry.import_optional);
    CHECK(entry.outer_index == -1);

    versions.ue4 = 520;
    entry = roundtrip_import_entry(versions, false, ok);
    CHECK(ok);
    CHECK(entry.has_package_name && !entry.import_optional);

    versions.ue5 = 1003;
    entry = roundtrip_import_entry(versions, false, ok);
    CHECK(ok);
    CHECK(entry.has_package_name && entry.import_optional);

    // Swapped import table at the same gate combination.
    entry = roundtrip_import_entry(versions, true, ok);
    CHECK(ok);
    CHECK(entry.has_package_name && entry.import_optional && entry.outer_index == -1);
}

libuasset::ExportEntry make_export(bool wide_fields) {
    libuasset::ExportEntry entry;
    entry.class_index = -1;
    entry.super_index = 0;
    entry.template_index = 1;
    entry.outer_index = 1;
    entry.object_name = libuasset::NameRef{0, 0};
    entry.object_flags = 0x1234U;
    entry.serial_size = wide_fields ? 0x100000000LL : 0x1234;
    entry.serial_offset = wide_fields ? 0x100000010LL : 0x80;
    entry.forced_export = true;
    entry.not_for_client = true;
    entry.not_for_server = false;
    entry.package_guid = libuasset::Guid{1, 2, 3, 4};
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

libuasset::ExportEntry roundtrip_export_entry(const libuasset::PackageFileVersion& versions,
                                              bool swapped, libuasset::ExportEntry input,
                                              bool& ok) {
    libuasset::ExportTable table;
    table.push_back(input);
    libuasset::BinaryWriter writer(swapped);
    for (int index = 0; index < 8; ++index) {
        writer.write_u8(0U);
    }
    ok = table.write(writer, versions).has_value();
    libuasset::ExportTable parsed;
    libuasset::BinaryReader reader(writer.bytes(), swapped);
    libuasset::NameTable names = make_names();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    std::uint64_t end = 0U;
    ok = ok && parsed
                   .read(reader, 1, 8, versions, names, writer.bytes().size(), limits, diagnostics,
                         end, 1)
                   .has_value();
    return parsed.size() == 1U ? parsed[0] : libuasset::ExportEntry{};
}

void expect_export_common(const libuasset::ExportEntry& entry) {
    CHECK(entry.class_index == -1 && entry.outer_index == 1);
    CHECK(entry.object_flags == 0x1234U);
    CHECK(entry.forced_export && entry.not_for_client && !entry.not_for_server);
    CHECK(entry.package_flags == 0x40U);
}

void test_export_table_version_matrix() {
    bool ok = false;
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 214;
    versions.ue5 = 0;
    libuasset::ExportEntry entry = roundtrip_export_entry(versions, false, make_export(false), ok);
    CHECK(ok);
    expect_export_common(entry);
    CHECK(entry.template_index == 0); // UE4 < 508.
    CHECK(entry.serial_size == 0x1234 && entry.serial_offset == 0x80);
    CHECK(entry.has_package_guid);                                      // UE5 < 1005.
    CHECK(!entry.not_always_loaded_for_editor_game && !entry.is_asset); // UE4 < 365/485.
    CHECK(entry.first_export_dependency == -1);                         // UE4 < 507.
    CHECK(!entry.has_script_offsets);

    versions.ue4 = 507;
    entry = roundtrip_export_entry(versions, false, make_export(false), ok);
    CHECK(ok);
    expect_export_common(entry);
    CHECK(entry.template_index == 0); // 507 < 508.
    CHECK(entry.not_always_loaded_for_editor_game && entry.is_asset);
    CHECK(entry.first_export_dependency == 5);
    CHECK(entry.serialization_before_serialization_dependencies == 1);
    CHECK(entry.create_before_serialization_dependencies == 2);
    CHECK(entry.serialization_before_create_dependencies == 3);
    CHECK(entry.create_before_create_dependencies == 4);

    versions.ue4 = 511;
    entry = roundtrip_export_entry(versions, false, make_export(true), ok);
    CHECK(ok);
    expect_export_common(entry);
    CHECK(entry.template_index == 1); // UE4 >= 508.
    CHECK(entry.serial_size == 0x100000000LL && entry.serial_offset == 0x100000010LL);
    CHECK(entry.has_package_guid);
    CHECK(!entry.generate_public_hash && !entry.is_inherited_instance);

    versions.ue4 = 522;
    versions.ue5 = 1003;
    entry = roundtrip_export_entry(versions, false, make_export(true), ok);
    CHECK(ok);
    CHECK(entry.has_package_guid && entry.generate_public_hash);
    CHECK(!entry.is_inherited_instance && !entry.has_script_offsets);

    versions.ue5 = 1005;
    entry = roundtrip_export_entry(versions, false, make_export(true), ok);
    CHECK(ok);
    CHECK(!entry.has_package_guid && entry.generate_public_hash);
    CHECK(!entry.is_inherited_instance);

    versions.ue5 = 1006;
    entry = roundtrip_export_entry(versions, false, make_export(true), ok);
    CHECK(ok);
    CHECK(!entry.has_package_guid && entry.is_inherited_instance && entry.generate_public_hash);
    CHECK(!entry.has_script_offsets);

    versions.ue5 = 1010;
    entry = roundtrip_export_entry(versions, false, make_export(true), ok);
    CHECK(ok);
    CHECK(entry.has_script_offsets);
    CHECK(entry.script_serialization_start_offset == 10);
    CHECK(entry.script_serialization_end_offset == 20);
    CHECK(!entry.has_package_guid && entry.is_inherited_instance);

    // Byte-swapped export table at the full current layout.
    entry = roundtrip_export_entry(versions, true, make_export(true), ok);
    CHECK(ok);
    CHECK(entry.template_index == 1 && entry.is_inherited_instance && entry.has_script_offsets);
    CHECK(entry.serial_size == 0x100000000LL && entry.serial_offset == 0x100000010LL);
}

std::vector<std::uint8_t> build_legacy_summary(std::int32_t legacy_version) {
    std::vector<std::uint8_t> out;
    put_u32(out, libuasset::kPackageFileTag);
    put_i32(out, legacy_version);
    if (legacy_version != -4) {
        put_i32(out, 864); // LegacyUE3Version
    }
    put_i32(out, 214); // UE4
    // Legacy > -8 => no UE5 field on read.
    put_i32(out, 0); // Licensee
    if (legacy_version <= -2) {
        put_i32(out, 0); // CustomVersions.Count (encoded per legacy format)
    }
    const std::size_t total_header_field = out.size();
    put_i32(out, 128); // TotalHeaderSize (UE5<1016 placement) patched below.
    put_i32(out, 0);   // PackageName empty FString
    put_u32(out, 0);   // PackageFlags
    put_i32(out, 0);   // NameCount
    put_i32(out, 0);   // NameOffset
    // UE5 >= 1008 soft object path fields absent.
    // LocalizationId absent (UE4 < 516).
    // Gatherable absent (UE4 < 459).
    put_i32(out, 0); // ExportCount
    put_i32(out, 0); // ExportOffset
    put_i32(out, 0); // ImportCount
    put_i32(out, 0); // ImportOffset
    // Cell tables absent (UE5 < 1015).
    // MetaDataOffset absent (UE5 < 1014).
    put_i32(out, 0); // DependsOffset
    // SoftPackageReferences absent (UE4 < 384).
    // SearchableNames absent (UE4 < 510).
    put_i32(out, 0); // ThumbnailTableOffset
    // ImportTypeHierarchies absent (UE5 < 1018).
    for (int index = 0; index < 16; ++index) {
        out.push_back(0U); // Legacy package Guid
    }
    // PersistentGuid absent (UE4 < 518); derived from SavedHash.
    put_i32(out, 0); // GenerationCount
    put_i32(out, 0); // Legacy EngineChangelist (UE4 < 336)
    put_u32(out, 0); // CompressionFlags
    put_i32(out, 0); // CompressedChunks count
    put_u32(out, 0); // PackageSource
    put_i32(out, 0); // AdditionalPackagesToCook count
    put_i32(out, 0); // NumTextureAllocations (legacy > -7)
    put_i32(out, 0); // AssetRegistryDataOffset
    put_i64(out, 0); // BulkDataStartOffset
    // WorldTileInfo absent (UE4 < 224).
    // ChunkIDs absent (UE4 < 278/326).
    // Preload fields absent (UE4 < 507) normalized to -1.
    // NamesReferencedFromExportDataCount normalized to NameCount=0.
    // PayloadTocOffset/DataResourceOffset normalized to -1.
    const std::uint32_t summary_size = static_cast<std::uint32_t>(out.size());
    for (std::size_t index = 0U; index < 4U; ++index) {
        out[total_header_field + index] =
            static_cast<std::uint8_t>((summary_size >> (index * 8U)) & 0xFFU);
    }
    return out;
}

void test_legacy_summary_variants() {
    libuasset::ParseLimits limits;
    for (const std::int32_t legacy : {-1, -4}) {
        const std::vector<std::uint8_t> bytes = build_legacy_summary(legacy);
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, libuasset::SummaryReadOptions{});
        CHECK(parsed.has_value());
        if (!parsed) {
            continue;
        }
        CHECK(parsed->versions.legacy_file_version == legacy);
        CHECK(parsed->versions.ue4 == 214);
        CHECK(parsed->versions.ue5 == 0);
        CHECK(parsed->versions.legacy_ue3_field_present == (legacy != -4));
        CHECK(parsed->versions.legacy_ue3_version == (legacy != -4 ? 864 : 0));
        CHECK(!parsed->has_saved_hash);
        CHECK(parsed->has_legacy_guid);
        CHECK(parsed->has_legacy_engine_changelist);
        CHECK(parsed->preload_dependency_count == -1);
        CHECK(parsed->payload_toc_offset == -1);
        CHECK(parsed->data_resource_offset == -1);
        CHECK(reader.at_end());
    }
}

} // namespace

int main() {
    test_name_table_hash_gate();
    test_import_table_version_gates();
    test_export_table_version_matrix();
    test_legacy_summary_variants();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_version_matrix\n");
        return 0;
    }
    std::fprintf(stderr, "%d package version matrix check(s) failed\n", GFailures);
    return 1;
}
