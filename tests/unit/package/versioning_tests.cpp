// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_summary.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        out.push_back(0);
    }
}

void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid) {
    append_u32(out, guid.a);
    append_u32(out, guid.b);
    append_u32(out, guid.c);
    append_u32(out, guid.d);
}

void patch_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > data.size()) {
        return;
    }
    data[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    data[offset + 1U] = static_cast<std::uint8_t>((value >> 8U) & 0xFFU);
    data[offset + 2U] = static_cast<std::uint8_t>((value >> 16U) & 0xFFU);
    data[offset + 3U] = static_cast<std::uint8_t>((value >> 24U) & 0xFFU);
}

void check_summary_validation_category(const libuasset::PackageSummary& summary,
                                       std::uint64_t file_size,
                                       const libuasset::ParseLimits& limits,
                                       libuasset::ErrorCategory expected_category) {
    libuasset::Diagnostics diagnostics;
    const libuasset::Status validated =
        libuasset::validate_package_summary(summary, file_size, limits, diagnostics);
    CHECK(!validated.has_value());
    if (!validated) {
        CHECK(validated.error().category == expected_category);
    }
}

// Manually constructed 308-byte F1 header summary matching the documented
// current UE5 1018 layout from Specifications/03-Package-Summary.md sections
// 3, 5, 7 and 10.
std::vector<std::uint8_t> build_f1_summary_bytes() {
    std::vector<std::uint8_t> out;
    out.reserve(308);

    append_u32(out, libuasset::kPackageFileTag);
    append_i32(out, -9);
    append_i32(out, 864);
    append_i32(out, 522);
    append_i32(out, 1018);
    append_i32(out, 0);
    append_zeros(out, 20);
    append_i32(out, 647); // TotalHeaderSize.
    append_i32(out, 2);   // CustomVersions.Count
    append_guid(out, libuasset::kCoreObjectVersionKey);
    append_i32(out, 4);
    append_guid(out, libuasset::kEditorObjectVersionKey);
    append_i32(out, 3);
    append_i32(out, 0); // PackageName (empty FString)
    append_u32(out, 0);
    append_i32(out, 6);   // NameCount
    append_i32(out, 308); // NameOffset
    append_i32(out, 0);   // SoftObjectPathsCount
    append_i32(out, 407); // SoftObjectPathsOffset
    append_i32(out, 0);   // LocalizationId (empty FString)
    append_i32(out, 0);   // GatherableTextDataCount
    append_i32(out, 407); // GatherableTextDataOffset
    append_i32(out, 1);   // ExportCount
    append_i32(out, 495); // ExportOffset
    append_i32(out, 2);   // ImportCount
    append_i32(out, 415); // ImportOffset
    append_i32(out, 0);   // CellExportCount
    append_i32(out, 607); // CellExportOffset
    append_i32(out, 0);   // CellImportCount
    append_i32(out, 607); // CellImportOffset
    append_i32(out, 407); // MetaDataOffset
    append_i32(out, 607); // DependsOffset
    append_i32(out, 0);   // SoftPackageReferencesCount
    append_i32(out, 611); // SoftPackageReferencesOffset
    append_i32(out, 611); // SearchableNamesOffset
    append_i32(out, 0);   // ThumbnailTableOffset
    append_i32(out, 0);   // ImportTypeHierarchiesCount
    append_i32(out, 615); // ImportTypeHierarchiesOffset
    append_zeros(out, 16);
    append_i32(out, 1); // GenerationCount
    append_i32(out, 1); // Generations[0].ExportCount
    append_i32(out, 6); // Generations[0].NameCount
    append_zeros(out, 14);
    append_zeros(out, 14);
    append_u32(out, 0);
    append_i32(out, 0);
    append_u32(out, 0);
    append_i32(out, 0);
    append_i32(out, 619); // AssetRegistryDataOffset
    append_u64(out, 660); // BulkDataStartOffset
    append_i32(out, 0);
    append_i32(out, 0);
    append_i32(out, -1);
    append_i32(out, 647);
    append_i32(out, 1);
    append_u64(out, 0xFFFFFFFFFFFFFFFFULL);
    append_i32(out, -1);
    out.resize(647U, 0U);
    return out;
}

void test_legacy_file_version_pack_unpack() {
    {
        libuasset::ValueResult<libuasset::LegacyFileVersionUnpacked> unpacked =
            libuasset::unpack_legacy_file_version(-9);
        CHECK(unpacked.has_value());
        if (unpacked) {
            CHECK(unpacked->legacy_file_version == -9);
            CHECK(unpacked->offset_table_offset == 0);
            CHECK(!unpacked->had_packed_offset);
        }
    }
    {
        // Historical 0x000000F7 repair maps to -9 with no packed offset.
        libuasset::ValueResult<libuasset::LegacyFileVersionUnpacked> unpacked =
            libuasset::unpack_legacy_file_version(0x000000F7);
        CHECK(unpacked.has_value());
        if (unpacked) {
            CHECK(unpacked->legacy_file_version == -9);
            CHECK(unpacked->offset_table_offset == 0);
            CHECK(!unpacked->had_packed_offset);
        }
    }
    {
        // The reserved all-ones offset bits (0x7FFFFF) mean "no offset".
        libuasset::ValueResult<libuasset::LegacyFileVersionUnpacked> unpacked =
            libuasset::unpack_legacy_file_version(-1);
        CHECK(unpacked.has_value());
        if (unpacked) {
            CHECK(unpacked->legacy_file_version == -1);
            CHECK(unpacked->offset_table_offset == 0);
            CHECK(!unpacked->had_packed_offset);
        }
    }
    {
        // Non-negative raw values are legacy UE3 format generations.
        libuasset::ValueResult<libuasset::LegacyFileVersionUnpacked> unpacked =
            libuasset::unpack_legacy_file_version(5);
        CHECK(unpacked.has_value());
        if (unpacked) {
            CHECK(unpacked->legacy_file_version == 5);
            CHECK(unpacked->offset_table_offset == 0);
            CHECK(!unpacked->had_packed_offset);
        }
    }
    {
        // Packed offset round-trip for supported legacy versions.
        const std::int32_t versions[] = {-9, -8, -6, -3, -1};
        const std::int64_t offsets[] = {1, 0x1234, 0x200, 0x7FFFFE, 0x42};
        for (std::size_t index = 0; index < 5U; ++index) {
            libuasset::ValueResult<std::int32_t> packed =
                libuasset::pack_legacy_file_version(versions[index], offsets[index]);
            CHECK(packed.has_value());
            if (packed) {
                CHECK(*packed < 0);
                libuasset::ValueResult<libuasset::LegacyFileVersionUnpacked> unpacked =
                    libuasset::unpack_legacy_file_version(*packed);
                CHECK(unpacked.has_value());
                if (unpacked) {
                    CHECK(unpacked->legacy_file_version == versions[index]);
                    CHECK(unpacked->offset_table_offset == offsets[index]);
                    CHECK(unpacked->had_packed_offset);
                }
            }
        }
    }
    {
        // Zero offset is emitted as the plain legacy version value.
        libuasset::ValueResult<std::int32_t> plain = libuasset::pack_legacy_file_version(-9, 0);
        CHECK(plain.has_value());
        if (plain) {
            CHECK(*plain == -9);
        }
    }
    {
        // Invalid legacy version or out-of-range offset must be rejected.
        CHECK(!libuasset::pack_legacy_file_version(0, 16).has_value());
        CHECK(!libuasset::pack_legacy_file_version(-257, 16).has_value());
        CHECK(!libuasset::pack_legacy_file_version(-9, -1).has_value());
        CHECK(!libuasset::pack_legacy_file_version(-9, 0x7FFFFF).has_value());
        CHECK(!libuasset::pack_legacy_file_version(-9, 0x800000).has_value());
    }
}

void test_summary_read_write_and_validation() {
    const std::vector<std::uint8_t> manual = build_f1_summary_bytes();
    CHECK(manual.size() == 647U);

    libuasset::BinaryReader reader(manual);
    libuasset::ParseLimits limits;
    libuasset::SummaryReadOptions options;
    options.verify_saved_hash = false;
    options.source_name = "unit-versioning";
    libuasset::ValueResult<libuasset::PackageSummary> parsed =
        libuasset::read_package_summary(reader, limits, options);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::PackageSummary& summary = *parsed;
    CHECK(reader.position() == 308U);
    CHECK(!reader.at_end());
    CHECK(summary.tag == libuasset::kPackageFileTag);
    CHECK(!summary.byte_swapped);
    CHECK(summary.raw_legacy_file_version == -9);
    CHECK(summary.legacy_unpacked.legacy_file_version == -9);
    CHECK(summary.legacy_unpacked.offset_table_offset == 0);
    CHECK(!summary.legacy_unpacked.had_packed_offset);
    CHECK(summary.versions.legacy_file_version == -9);
    CHECK(summary.versions.legacy_ue3_version == 864);
    CHECK(summary.versions.ue4 == 522);
    CHECK(summary.versions.ue5 == 1018);
    CHECK(summary.versions.licensee == 0);
    CHECK(summary.versions.legacy_ue3_field_present);
    CHECK(summary.versions.ue5_field_present);
    CHECK(summary.has_saved_hash);
    CHECK(summary.saved_hash_offset == 24U);
    CHECK(summary.saved_hash[0] == 0U && summary.saved_hash[19] == 0U);
    CHECK(summary.total_header_size == 647);
    CHECK(summary.custom_versions.size() == 2U);
    CHECK(summary.custom_versions.version(libuasset::kCoreObjectVersionKey) == 4);
    CHECK(summary.custom_versions.version(libuasset::kEditorObjectVersionKey) == 3);
    CHECK(summary.package_name.is_semantically_empty());
    CHECK(summary.package_flags == 0U);
    CHECK(summary.name_count == 6);
    CHECK(summary.name_offset == 308);
    CHECK(summary.soft_object_paths_count == 0);
    CHECK(summary.soft_object_paths_offset == 407);
    CHECK(summary.localization_id.is_semantically_empty());
    CHECK(summary.gatherable_text_data_count == 0);
    CHECK(summary.gatherable_text_data_offset == 407);
    CHECK(summary.export_count == 1);
    CHECK(summary.export_offset == 495);
    CHECK(summary.import_count == 2);
    CHECK(summary.import_offset == 415);
    CHECK(summary.cell_export_count == 0 && summary.cell_import_count == 0);
    CHECK(summary.cell_export_offset == 607 && summary.cell_import_offset == 607);
    CHECK(summary.metadata_offset == 407);
    CHECK(summary.depends_offset == 607);
    CHECK(summary.soft_package_references_count == 0);
    CHECK(summary.soft_package_references_offset == 611);
    CHECK(summary.searchable_names_offset == 611);
    CHECK(summary.thumbnail_table_offset == 0);
    CHECK(summary.import_type_hierarchies_count == 0);
    CHECK(summary.import_type_hierarchies_offset == 615);
    CHECK(!summary.has_legacy_guid);
    CHECK(summary.has_persistent_guid);
    CHECK(summary.persistent_guid.is_zero());
    CHECK(summary.generations.size() == 1U);
    if (summary.generations.size() == 1U) {
        CHECK(summary.generations[0].export_count == 1);
        CHECK(summary.generations[0].name_count == 6);
    }
    CHECK(summary.saved_by_engine_version.is_empty());
    CHECK(summary.compatible_with_engine_version.is_empty());
    CHECK(summary.compression_flags == 0U);
    CHECK(summary.compressed_chunks.empty());
    CHECK(summary.package_source == 0U);
    CHECK(summary.additional_packages_to_cook.empty());
    CHECK(!summary.has_num_texture_allocations);
    CHECK(summary.asset_registry_data_offset == 619);
    CHECK(summary.bulk_data_start_offset == 660);
    CHECK(summary.world_tile_info_data_offset == 0);
    CHECK(!summary.has_legacy_chunk_id && summary.chunk_ids.empty());
    CHECK(summary.preload_dependency_count == -1);
    CHECK(summary.preload_dependency_offset == 647);
    CHECK(summary.names_referenced_from_export_data_count == 1);
    CHECK(summary.payload_toc_offset == -1);
    CHECK(summary.data_resource_offset == -1);
    CHECK(summary.summary_end_offset == 308U);

    libuasset::BinaryWriter writer;
    std::uint64_t hash_offset = 0;
    const libuasset::Status written =
        libuasset::write_package_summary(writer, summary, &hash_offset);
    CHECK(written.has_value());
    CHECK(hash_offset == 24U);
    CHECK(writer.size() == 308U);
    CHECK(std::equal(writer.bytes().begin(), writer.bytes().end(), manual.begin()));

    libuasset::Diagnostics diagnostics;
    CHECK(libuasset::validate_package_summary(summary, 664, limits, diagnostics).has_value());
    libuasset::PackageSummary bad_summary = summary;
    bad_summary.name_count = -1;
    libuasset::Diagnostics bad_diagnostics;
    CHECK(!libuasset::validate_package_summary(bad_summary, 664, limits, bad_diagnostics)
               .has_value());

    // Non-zero SavedHash bytes are preserved on read and rewritten exactly.
    std::vector<std::uint8_t> with_hash = manual;
    for (std::size_t index = 0; index < 20U; ++index) {
        with_hash[24U + index] = static_cast<std::uint8_t>(0xA0U + index);
    }
    libuasset::BinaryReader hash_reader(with_hash);
    libuasset::ValueResult<libuasset::PackageSummary> hash_parsed =
        libuasset::read_package_summary(hash_reader, limits, libuasset::SummaryReadOptions{});
    CHECK(hash_parsed.has_value());
    if (hash_parsed) {
        CHECK(hash_parsed->saved_hash[0] == 0xA0U);
        CHECK(hash_parsed->saved_hash[19] == 0xB3U);
        libuasset::BinaryWriter hash_writer;
        CHECK(libuasset::write_package_summary(hash_writer, *hash_parsed).has_value());
        CHECK(hash_writer.size() == 308U);
        CHECK(std::equal(hash_writer.bytes().begin(), hash_writer.bytes().end(),
                         with_hash.begin()));
    }
}

void test_summary_rejections() {
    const std::vector<std::uint8_t> manual = build_f1_summary_bytes();
    libuasset::ParseLimits limits;
    libuasset::SummaryReadOptions options;

    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 0, 0x12345678U);
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_container);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 4, 0U); // LegacyFileVersion >= 0
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 4, static_cast<std::uint32_t>(-10)); // Legacy < -9
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 12, 213U); // UE4 below oldest loadable 214
        libuasset::BinaryReader reader(bytes);
        CHECK(!libuasset::read_package_summary(reader, limits, options).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 12, 523U); // UE4 newer than supported 522
        libuasset::BinaryReader reader(bytes);
        CHECK(!libuasset::read_package_summary(reader, limits, options).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 16, 999U); // Nonzero UE5 below 1000
        libuasset::BinaryReader reader(bytes);
        CHECK(!libuasset::read_package_summary(reader, limits, options).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 16, 1019U); // UE5 newer than supported 1018
        libuasset::BinaryReader reader(bytes);
        CHECK(!libuasset::read_package_summary(reader, limits, options).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 20, 1U); // Licensee newer than supported 0
        libuasset::BinaryReader reader(bytes);
        CHECK(!libuasset::read_package_summary(reader, limits, options).has_value());
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 96, libuasset::package_flags::kCooked);
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->package_flags == libuasset::package_flags::kCooked);
            check_summary_validation_category(*parsed, 664U, limits,
                                              libuasset::ErrorCategory::unsupported_cooked);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 96, libuasset::package_flags::kFilterEditorOnly);
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->package_flags == libuasset::package_flags::kFilterEditorOnly);
            check_summary_validation_category(*parsed, 664U, limits,
                                              libuasset::ErrorCategory::unsupported_cooked);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 96, libuasset::package_flags::kUnversionedProperties);
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->package_flags == libuasset::package_flags::kUnversionedProperties);
            check_summary_validation_category(*parsed, 664U, limits,
                                              libuasset::ErrorCategory::unsupported_unversioned);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 248, 1U); // Nonzero legacy CompressionFlags
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_compression);
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 252, 1U); // Non-empty CompressedChunks count
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_compression);
        }
    }
    {
        // Real UE5 editor packages use 0 as the absent DataResourceOffset
        // sentinel in addition to the documented -1 sentinel; 0 cannot point
        // at a data-resource table because offset 0 is the package summary.
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 304, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->data_resource_offset == 0);
            libuasset::BinaryWriter writer;
            CHECK(libuasset::write_package_summary(writer, *parsed).has_value());
            CHECK(writer.size() == 308U);
            CHECK(std::equal(writer.bytes().begin(), writer.bytes().end(), bytes.begin()));
        }
    }
    {
        std::vector<std::uint8_t> bytes = manual;
        patch_u32(bytes, 304, 4U); // Positive DataResourceOffset -> cooked table
        libuasset::BinaryReader reader(bytes);
        libuasset::ValueResult<libuasset::PackageSummary> parsed =
            libuasset::read_package_summary(reader, limits, options);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->data_resource_offset == 4);
            check_summary_validation_category(*parsed, 664U, limits,
                                              libuasset::ErrorCategory::unsupported_cooked);
        }
    }
}

void test_custom_version_containers() {
    libuasset::ParseLimits limits;

    // Modern optimized container (Legacy <= -6) sorts entries by key GUID.
    {
        const std::int32_t legacy_versions[] = {-9, -8, -7, -6};
        for (std::size_t index = 0; index < 4U; ++index) {
            libuasset::CustomVersionContainer container;
            container.set(libuasset::kEditorObjectVersionKey, 3);
            container.set(libuasset::kCoreObjectVersionKey, 4);
            libuasset::BinaryWriter writer;
            CHECK(container.write(writer, legacy_versions[index]).has_value());

            std::vector<std::uint8_t> expected;
            append_i32(expected, 2);
            append_guid(expected, libuasset::kCoreObjectVersionKey);
            append_i32(expected, 4);
            append_guid(expected, libuasset::kEditorObjectVersionKey);
            append_i32(expected, 3);
            CHECK(writer.bytes() == expected);

            libuasset::BinaryReader reader(writer.bytes());
            libuasset::CustomVersionContainer read_container;
            CHECK(read_container.read(reader, legacy_versions[index], limits).has_value());
            CHECK(reader.at_end());
            CHECK(read_container.size() == 2U);
            if (read_container.size() == 2U) {
                CHECK(read_container.entries()[0].key == libuasset::kCoreObjectVersionKey);
                CHECK(read_container.entries()[0].version == 4);
                CHECK(!read_container.entries()[0].has_friendly_name);
                CHECK(read_container.entries()[1].key == libuasset::kEditorObjectVersionKey);
                CHECK(read_container.entries()[1].version == 3);
            }
        }
    }

    // Legacy -2 enum-tag container maps uint32 tags to GUID(0,0,0,Tag).
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::Guid{0, 0, 0, 0x1234U}, 7);
        container.set(libuasset::Guid{0, 0, 0, 1U}, 3);
        libuasset::BinaryWriter writer;
        CHECK(container.write(writer, -2).has_value());

        std::vector<std::uint8_t> expected;
        append_i32(expected, 2);
        append_u32(expected, 1U);
        append_i32(expected, 3);
        append_u32(expected, 0x1234U);
        append_i32(expected, 7);
        CHECK(writer.bytes() == expected);

        libuasset::BinaryReader reader(writer.bytes());
        libuasset::CustomVersionContainer read_container;
        CHECK(read_container.read(reader, -2, limits).has_value());
        CHECK(reader.at_end());
        CHECK(read_container.size() == 2U);
        if (read_container.size() == 2U) {
            CHECK((read_container.entries()[0].key == libuasset::Guid{0, 0, 0, 1U}));
            CHECK(read_container.entries()[0].version == 3);
            CHECK((read_container.entries()[1].key == libuasset::Guid{0, 0, 0, 0x1234U}));
            CHECK(read_container.entries()[1].version == 7);
        }

        libuasset::CustomVersionContainer invalid;
        invalid.set(libuasset::Guid{1, 0, 0, 0x1234U}, 1);
        libuasset::BinaryWriter invalid_writer;
        CHECK(!invalid.write(invalid_writer, -2).has_value());
    }

    // Legacy -3..-5 GUID + version + friendly-name containers.
    {
        const std::int32_t legacy_versions[] = {-5, -4, -3};
        for (std::size_t index = 0; index < 3U; ++index) {
            libuasset::CustomVersionEntry core_entry;
            core_entry.key = libuasset::kCoreObjectVersionKey;
            core_entry.version = 4;
            core_entry.friendly_name = libuasset::FString::from_ascii("Core");
            core_entry.has_friendly_name = true;

            libuasset::CustomVersionEntry editor_entry;
            editor_entry.key = libuasset::kEditorObjectVersionKey;
            editor_entry.version = 3;
            editor_entry.friendly_name = libuasset::FString::empty();
            editor_entry.has_friendly_name = true;

            libuasset::CustomVersionContainer container;
            container.add(editor_entry);
            container.add(core_entry);
            libuasset::BinaryWriter writer;
            CHECK(container.write(writer, legacy_versions[index]).has_value());

            std::vector<std::uint8_t> expected;
            append_i32(expected, 2);
            append_guid(expected, libuasset::kCoreObjectVersionKey);
            append_i32(expected, 4);
            append_i32(expected, 5); // FString "Core" length includes NUL
            const std::string core_text = "Core";
            for (char character : core_text) {
                expected.push_back(
                    static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
            }
            expected.push_back(0);
            append_guid(expected, libuasset::kEditorObjectVersionKey);
            append_i32(expected, 3);
            append_i32(expected, 0);
            CHECK(writer.bytes() == expected);

            libuasset::BinaryReader reader(writer.bytes());
            libuasset::CustomVersionContainer read_container;
            CHECK(read_container.read(reader, legacy_versions[index], limits).has_value());
            CHECK(reader.at_end());
            CHECK(read_container.size() == 2U);
            if (read_container.size() == 2U) {
                CHECK(read_container.entries()[0].key == libuasset::kCoreObjectVersionKey);
                CHECK(read_container.entries()[0].version == 4);
                CHECK(read_container.entries()[0].has_friendly_name);
                CHECK(read_container.entries()[0].friendly_name.ansi == "Core");
                CHECK(read_container.entries()[1].key == libuasset::kEditorObjectVersionKey);
                CHECK(read_container.entries()[1].version == 3);
                CHECK(read_container.entries()[1].friendly_name.is_semantically_empty());
            }
        }
    }

    // Legacy -1 has no custom-version container at all.
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::kCoreObjectVersionKey, 4);
        libuasset::BinaryWriter writer;
        CHECK(container.write(writer, -1).has_value());
        CHECK(writer.size() == 0U);
        libuasset::BinaryReader reader(writer.bytes());
        libuasset::CustomVersionContainer read_container;
        CHECK(read_container.read(reader, -1, limits).has_value());
        CHECK(read_container.empty());
        CHECK(reader.position() == 0U);
    }

    // Invalid legacy generations for custom-version serialization.
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::kCoreObjectVersionKey, 4);
        libuasset::BinaryWriter writer;
        CHECK(!container.write(writer, 0).has_value());
        libuasset::BinaryReader reader(writer.bytes());
        libuasset::CustomVersionContainer read_container;
        CHECK(!read_container.read(reader, 0, limits).has_value());
    }
    {
        const std::vector<std::uint8_t> empty_bytes;
        libuasset::BinaryReader reader(empty_bytes);
        libuasset::CustomVersionContainer container;
        CHECK(!container.read(reader, -2, limits).has_value()); // truncated count
    }
}

void test_custom_version_validation() {
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::Guid{0xDEADBEEFU, 1, 2, 3}, 0);
        libuasset::Diagnostics diagnostics;
        const libuasset::Status status =
            libuasset::validate_custom_version_container(container, diagnostics);
        CHECK(status.has_value());
        CHECK(diagnostics.has_warnings());
        if (!diagnostics.items().empty()) {
            CHECK(diagnostics.items()[0].severity == libuasset::Severity::warning);
        }
    }
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::kCoreObjectVersionKey, 5);
        libuasset::Diagnostics diagnostics;
        libuasset::Status status =
            libuasset::validate_custom_version_container(container, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::unsupported_version);
        }
    }
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::kCoreObjectVersionKey, -1);
        libuasset::Diagnostics diagnostics;
        libuasset::Status status =
            libuasset::validate_custom_version_container(container, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        libuasset::CustomVersionContainer container;
        container.set(libuasset::kCoreObjectVersionKey, 4);
        container.set(libuasset::kFortniteMainBranchObjectVersionKey,
                      libuasset::custom_version::kFortniteMainLatest);
        libuasset::Diagnostics diagnostics;
        CHECK(libuasset::validate_custom_version_container(container, diagnostics).has_value());
        CHECK(!diagnostics.has_warnings());
    }
}

void test_version_view_predicates() {
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView view(files, custom);

    CHECK(files.ue4_at_least(522));
    CHECK(!files.ue4_at_least(523));
    CHECK(files.ue5_at_least(1018));
    CHECK(!files.ue5_at_least(1019));
    CHECK(view.ue4() == 522);
    CHECK(view.ue5() == 1018);
    CHECK(!view.fortnite_main_at_least(1));
    CHECK(!view.field_path_owner_serialized());
    CHECK(!view.soft_object_path_utf8_subpaths());
    CHECK(!view.soft_object_path_trailing_nuls_maintained());
    CHECK(!view.add_dev_notes_to_ftext());
    CHECK(view.delegate_payload_version() == 0);

    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 32);
    CHECK(!view.field_path_owner_serialized());
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 33);
    CHECK(view.field_path_owner_serialized());
    CHECK(view.fortnite_main_at_least(33));
    CHECK(!view.fortnite_main_at_least(34));

    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 191);
    CHECK(!view.soft_object_path_utf8_subpaths());
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 192);
    CHECK(view.soft_object_path_utf8_subpaths());
    CHECK(!view.soft_object_path_trailing_nuls_maintained());
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 193);
    CHECK(view.soft_object_path_trailing_nuls_maintained());

    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 259);
    CHECK(!view.add_dev_notes_to_ftext());
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 260);
    CHECK(view.add_dev_notes_to_ftext());

    custom.set(libuasset::kFortniteMainBranchObjectVersionKey, 263);
    CHECK(view.delegate_payload_version() == 263);
    CHECK(view.custom_at_least(libuasset::kFortniteMainBranchObjectVersionKey, 263));
    CHECK(!view.custom_at_least(libuasset::kFortniteMainBranchObjectVersionKey, 264));

    // ReleaseObjectVersion provides an independent field-path-owner gate.
    libuasset::CustomVersionContainer release_custom;
    release_custom.set(libuasset::kReleaseObjectVersionKey, 29);
    libuasset::VersionView release_view(files, release_custom);
    CHECK(!release_view.field_path_owner_serialized());
    release_custom.set(libuasset::kReleaseObjectVersionKey, 30);
    CHECK(release_view.field_path_owner_serialized());
    CHECK(release_view.delegate_payload_version() == 0);
}

} // namespace

int main() {
    test_legacy_file_version_pack_unpack();
    test_summary_read_write_and_validation();
    test_summary_rejections();
    test_custom_version_containers();
    test_custom_version_validation();
    test_version_view_predicates();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.versioning\n";
        return 0;
    }
    std::cerr << GFailures << " versioning check(s) failed\n";
    return 1;
}
