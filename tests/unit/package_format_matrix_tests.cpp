#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "binary_types.h"
#include "error.h"
#include "package.h"
#include "package_summary.h"
#include "package_writer.h"
#include "support/golden_packages.h"
#include "versioning.h"

namespace {

int G_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++G_failures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)
#define CHECK_FAIL(result, category)                                                                 \
    do {                                                                                             \
        CHECK(!(result).has_value());                                                                \
        if (!(result)) {                                                                             \
            CHECK((result).error().category == (category));                                          \
        }                                                                                            \
    } while (false)

// Current-layout F1 package summary field offsets (Specifications/03).
constexpr std::size_t kTagOffset = 0;
constexpr std::size_t kLegacyVersionOffset = 4, kUe3VersionOffset = 8;
constexpr std::size_t kUe4VersionOffset = 12, kUe5VersionOffset = 16;
constexpr std::size_t kLicenseeVersionOffset = 20, kSavedHashOffset = 24;
constexpr std::size_t kSavedHashSize = 20, kTotalHeaderSizeOffset = 44;
constexpr std::size_t kCustomVersionCountOffset = 48, kCustomVersionEntryOffset = 52;
constexpr std::size_t kCustomVersionEntrySize = 20, kCustomVersionEntryWords = 5;
constexpr std::size_t kPackageNameLengthOffset = 92, kPackageFlagsOffset = 96;
constexpr std::size_t kSummaryScalarWordsEnd = 220;
constexpr std::size_t kSavedEngineVersionOffset = 220, kCompatibleEngineVersionOffset = 234;
constexpr std::size_t kEngineVersionSize = 14;
constexpr std::size_t kCompressionFlagsOffset = 248, kCompressedChunksCountOffset = 252;
constexpr std::size_t kPackageSourceOffset = 256, kAdditionalCookCountOffset = 260;
constexpr std::size_t kAssetRegistryFieldOffset = 264, kBulkDataStartFieldOffset = 268;
constexpr std::size_t kWorldTileFieldOffset = 276, kChunkIdsCountFieldOffset = 280;
constexpr std::size_t kPreloadCountFieldOffset = 284, kPreloadOffsetFieldOffset = 288;
constexpr std::size_t kNamesRefCountFieldOffset = 292, kPayloadTocFieldOffset = 296;
constexpr std::size_t kDataResourceFieldOffset = 304;

// Package table layout constants used by the F1-like fixtures.
constexpr std::size_t kU16Size = 2, kU32Size = 4, kU64Size = 8;
constexpr std::size_t kF1NameCount = 6, kF1ImportCount = 2, kF1ExportCount = 1;
constexpr std::size_t kCustomVersionCount = 2;
constexpr std::size_t kImportEntrySize = 40, kExportEntrySize = 112;
constexpr std::size_t kNameTableMetadataSize = 8, kRegistryEntrySize = 28;
constexpr std::size_t kRegistryWordCount = 5;
constexpr std::size_t kExportScalarWordsBeforeSizes = 7;
constexpr std::size_t kExportSerialSizeOffset = 28, kExportSerialOffsetOffset = 36;
constexpr std::size_t kExportFlagsAndDepsOffset = 44, kExportFlagsAndDepsWords = 13;
constexpr std::size_t kExportScriptStartOffset = 96, kExportScriptEndOffset = 104;
constexpr std::size_t kFnameSize = 8, kFnameNumberOffset = 4, kPayloadRootSize = 1;

// Synthetic summary/version test values.
constexpr std::int32_t kLegacyMinus4 = -4, kLegacyTexture = -6;
constexpr std::int32_t kLegacyNoTexture = -7, kLegacyWithUe5 = -8;
constexpr std::int32_t kLegacyTestUe4 = 400;
constexpr std::int32_t kLegacyAssetRegistryOffset = 0x1234;
constexpr std::int32_t kLoopAssetRegistryOffset = 0x2345;
constexpr std::uint32_t kLegacyPackageSource = 0xDEADBEEFU;
constexpr std::int64_t kLegacyBulkStart = 0x0102030405060708LL;
constexpr std::int64_t kLegacyAltBulkStart = 0x1122334455667788LL;
constexpr std::int32_t kTextureAllocationsValue = 0x55;
constexpr std::int64_t kPackedOffsetTableLocation = 0x40;
constexpr std::uint32_t kHistoricalChangelistThreshold = 12740027U;
constexpr std::uint32_t kHistoricalChangelistBelow = 12740026U;
constexpr std::uint32_t kLicenseeFlag = 0x80000000U;
constexpr std::size_t kF2HeaderSize = 867, kF2NameCount = 9;
constexpr std::size_t kF2SoftPathOffset = 471, kF2ImportOffset = 479;
constexpr std::size_t kF2ExportOffset = 599, kF2MapSectionOffset = 823;
constexpr std::size_t kF2SoftRefOffset = 831, kF2IthOffset = 835;
constexpr std::size_t kF2RegistryOffset = 839, kF2ImportCount = 3, kF2ExportCount = 2;
constexpr std::size_t kF2GenerationExportCount = 2, kF2GenerationNameCount = 9;
constexpr std::size_t kAdvisoryMinimumPackageSize = 32;
constexpr std::size_t kTruncatedSummaryBytes = 100;

libuasset::ValueResult<libuasset::PackageSummary> parse_summary(
    const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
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
    out.insert(out.end(), count, 0);
}

void append_fstring_ascii(std::vector<std::uint8_t>& out, const std::string& text) {
    if (text.empty()) {
        append_i32(out, 0);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(text.size() + 1U));
    for (char value : text) {
        out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }
    out.push_back(0);
}

void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid) {
    append_u32(out, guid.a);
    append_u32(out, guid.b);
    append_u32(out, guid.c);
    append_u32(out, guid.d);
}

void append_engine_version(std::vector<std::uint8_t>& out,
                           const libuasset::EngineVersion& version) {
    append_u16(out, version.major);
    append_u16(out, version.minor);
    append_u16(out, version.patch);
    append_u32(out, version.changelist);
    append_fstring_ascii(out, version.branch.to_utf8());
}

std::uint32_t read_u32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 4U > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << 24U);
}

std::int32_t read_i32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::int32_t>(read_u32_le(bytes, offset));
}

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > bytes.size()) {
        return;
    }
    for (std::size_t index = 0; index < 4U; ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void swap_u16_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 2U <= bytes.size()) {
        std::swap(bytes[offset], bytes[offset + 1U]);
    }
}

void swap_u32_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 4U <= bytes.size()) {
        for (std::size_t index = 0; index < 2U; ++index) {
            std::swap(bytes[offset + index], bytes[offset + 3U - index]);
        }
    }
}

void swap_u64_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + 8U <= bytes.size()) {
        for (std::size_t index = 0; index < 4U; ++index) {
            std::swap(bytes[offset + index], bytes[offset + 7U - index]);
        }
    }
}

void swap_engine_version_fields(std::vector<std::uint8_t>& bytes, std::size_t base) {
    for (std::size_t word = 0; word < 3U; ++word) {
        swap_u16_at(bytes, base + word * 2U);
    }
    swap_u32_at(bytes, base + 6U);
    swap_u32_at(bytes, base + 10U);
}

std::vector<std::uint8_t> write_summary_bytes(const libuasset::PackageSummary& summary) {
    libuasset::BinaryWriter writer;
    const libuasset::Status status = libuasset::write_package_summary(writer, summary);
    CHECK(status.has_value());
    return writer.bytes();
}

std::vector<std::uint8_t> build_legacy_minus4_summary() {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag);
    append_i32(out, kLegacyMinus4); // No LegacyUE3Version field.
    append_i32(out, kLegacyTestUe4); // FileVersionUE4.
    append_i32(out, 0);   // FileVersionLicenseeUE; no UE5 field.
    append_i32(out, 1);   // CustomVersions.Count.
    append_guid(out, libuasset::kCoreObjectVersionKey);
    append_i32(out, 4);
    append_fstring_ascii(out, "Core");
    append_i32(out, 0); // TotalHeaderSize.
    append_fstring_ascii(out, "Legacy4");
    append_u32(out, 0);   // PackageFlags.
    append_zeros(out, 8); // NameCount, NameOffset.
    append_zeros(out, 16); // ExportCount/Offset, ImportCount/Offset.
    append_i32(out, 0);   // DependsOffset.
    append_zeros(out, 8); // SoftPackageReferencesCount/Offset.
    append_zeros(out, 4); // ThumbnailTableOffset.
    append_zeros(out, 16); // Legacy Guid.
    append_i32(out, 0);   // GenerationCount.
    append_zeros(out, kEngineVersionSize); // SavedByEngineVersion (empty).
    append_zeros(out, 8);  // CompressionFlags, CompressedChunks count.
    append_u32(out, kLegacyPackageSource); // PackageSource.
    append_i32(out, 0);    // AdditionalPackagesToCook count.
    append_i32(out, 0);    // NumTextureAllocations (Legacy > -7).
    append_i32(out, kLegacyAssetRegistryOffset); // AssetRegistryDataOffset.
    append_u64(out, static_cast<std::uint64_t>(kLegacyAltBulkStart)); // BulkDataStartOffset.
    append_zeros(out, 8); // WorldTileInfoDataOffset, ChunkIDs count.
    return out;
}

void swap_export_entry_fields(std::vector<std::uint8_t>& out, std::size_t base) {
    for (std::size_t word = 0; word < kExportScalarWordsBeforeSizes; ++word) {
        swap_u32_at(out, base + word * kU32Size);
    }
    swap_u64_at(out, base + kExportSerialSizeOffset);
    swap_u64_at(out, base + kExportSerialOffsetOffset);
    for (std::size_t word = 0; word < kExportFlagsAndDepsWords; ++word) {
        swap_u32_at(out, base + kExportFlagsAndDepsOffset + word * kU32Size);
    }
    swap_u64_at(out, base + kExportScriptStartOffset);
    swap_u64_at(out, base + kExportScriptEndOffset);
}

std::vector<std::uint8_t> convert_f1_to_swapped(const std::vector<std::uint8_t>& input) {
    CHECK(input.size() == test_fixtures::kF1Size);
    std::vector<std::uint8_t> out = input;
    const std::size_t u32_offsets[] = {
        kTagOffset, kLegacyVersionOffset, kUe3VersionOffset, kUe4VersionOffset,
        kUe5VersionOffset, kLicenseeVersionOffset, kTotalHeaderSizeOffset,
        kCustomVersionCountOffset, kPackageNameLengthOffset, kCompressionFlagsOffset,
        kCompressedChunksCountOffset, kPackageSourceOffset, kAdditionalCookCountOffset,
        kAssetRegistryFieldOffset, kWorldTileFieldOffset, kChunkIdsCountFieldOffset,
        kPreloadCountFieldOffset, kPreloadOffsetFieldOffset, kNamesRefCountFieldOffset,
        kDataResourceFieldOffset,
    };
    for (std::size_t offset : u32_offsets) {
        swap_u32_at(out, offset);
    }
    for (std::size_t entry = 0; entry < kCustomVersionCount; ++entry) {
        const std::size_t base = kCustomVersionEntryOffset + entry * kCustomVersionEntrySize;
        for (std::size_t word = 0; word < kCustomVersionEntryWords; ++word) {
            swap_u32_at(out, base + word * kU32Size);
        }
    }
    for (std::size_t offset = kPackageFlagsOffset; offset < kSummaryScalarWordsEnd;
         offset += kU32Size) {
        swap_u32_at(out, offset);
    }
    swap_engine_version_fields(out, kSavedEngineVersionOffset);
    swap_engine_version_fields(out, kCompatibleEngineVersionOffset);
    swap_u64_at(out, kBulkDataStartFieldOffset);
    swap_u64_at(out, kPayloadTocFieldOffset);
    std::size_t position = test_fixtures::kF1NameTableOffset;
    for (std::size_t entry = 0; entry < kF1NameCount; ++entry) {
        const std::int32_t length = read_i32_le(input, position);
        swap_u32_at(out, position);
        const std::size_t hashes = position + kU32Size + static_cast<std::size_t>(length);
        swap_u16_at(out, hashes);
        swap_u16_at(out, hashes + kU16Size);
        position = hashes + kU32Size;
    }
    CHECK(position == test_fixtures::kF1ImportOffset - kNameTableMetadataSize);
    for (std::size_t offset = position; offset < test_fixtures::kF1ImportOffset;
         offset += kU32Size) {
        swap_u32_at(out, offset);
    }
    position = test_fixtures::kF1ImportOffset;
    for (std::size_t entry = 0; entry < kF1ImportCount; ++entry) {
        for (std::size_t offset = 0; offset < kImportEntrySize; offset += kU32Size) {
            swap_u32_at(out, position + offset);
        }
        position += kImportEntrySize;
    }
    CHECK(position == test_fixtures::kF1ExportOffset);
    for (std::size_t entry = 0; entry < kF1ExportCount; ++entry) {
        swap_export_entry_fields(out, position);
        position += kExportEntrySize;
    }
    swap_u32_at(out, position); // Depends map count.
    position += kU32Size;
    swap_u32_at(out, position); // Searchable names count.
    position += kU32Size;
    swap_u32_at(out, position); // Import type hierarchies count.
    position += kU32Size;
    swap_u64_at(out, position); // Registry dependency offset.
    position += kU64Size;
    for (std::size_t word = 0; word < kRegistryWordCount; ++word) {
        swap_u32_at(out, position + word * kU32Size);
    }
    position += kRegistryEntrySize;
    CHECK(position == test_fixtures::kF1PayloadOffset);
    swap_u32_at(out, position + kPayloadRootSize);
    swap_u32_at(out, position + kPayloadRootSize + kFnameNumberOffset);
    swap_u32_at(out, position + kPayloadRootSize + kFnameSize);
    position += test_fixtures::kF1PayloadSize;
    CHECK(position == test_fixtures::kF1EndTagOffset);
    swap_u32_at(out, position);
    return out;
}

void test_swapped_package() {
    const std::vector<std::uint8_t> little = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> swapped = convert_f1_to_swapped(little);
    CHECK(swapped.size() == little.size());
    CHECK(read_u32_le(swapped, 0U) == libuasset::kPackageFileTagSwapped);
    CHECK(read_u32_le(swapped, test_fixtures::kF1EndTagOffset) == libuasset::kPackageFileTagSwapped);
    libuasset::ValueResult<libuasset::PackageSummary> left = parse_summary(little);
    libuasset::ValueResult<libuasset::PackageSummary> right = parse_summary(swapped);
    CHECK(left.has_value() && right.has_value());
    if (left && right) {
        CHECK(!left->byte_swapped && right->byte_swapped && right->tag == libuasset::kPackageFileTag);
        CHECK(right->raw_legacy_file_version == left->raw_legacy_file_version &&
              right->versions.legacy_file_version == left->versions.legacy_file_version &&
              right->versions.ue4 == left->versions.ue4 && right->versions.ue5 == left->versions.ue5 &&
              right->saved_hash == left->saved_hash && right->package_flags == left->package_flags &&
              right->total_header_size == left->total_header_size &&
              right->custom_versions.size() == left->custom_versions.size());
        CHECK(right->name_count == left->name_count && right->name_offset == left->name_offset &&
              right->export_count == left->export_count && right->export_offset == left->export_offset &&
              right->import_count == left->import_count && right->import_offset == left->import_offset &&
              right->summary_end_offset == left->summary_end_offset);
        libuasset::BinaryWriter summary_writer(true);
        CHECK(libuasset::write_package_summary(summary_writer, *right).has_value());
        CHECK(summary_writer.size() == test_fixtures::kF1SummarySize);
        if (summary_writer.size() == test_fixtures::kF1SummarySize) {
            CHECK(std::equal(summary_writer.bytes().begin(), summary_writer.bytes().end(),
                             swapped.begin()));
        }
    }
    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> little_package =
        libuasset::load_package_from_memory(little, open_options);
    libuasset::ValueResult<libuasset::Package> swapped_package =
        libuasset::load_package_from_memory(swapped, open_options);
    CHECK(little_package.has_value() && swapped_package.has_value());
    if (little_package && swapped_package) {
        CHECK(!little_package->byte_swapped && swapped_package->byte_swapped);
        CHECK(swapped_package->summary.byte_swapped);
        CHECK(swapped_package->names.entries().size() == little_package->names.entries().size());
        for (std::size_t index = 0; index < swapped_package->names.entries().size(); ++index) {
            CHECK(swapped_package->names.entries()[index].name.to_utf8() ==
                  little_package->names.entries()[index].name.to_utf8());
        }
        CHECK(swapped_package->imports.entries().size() == little_package->imports.entries().size());
        CHECK(swapped_package->exports.entries().size() == little_package->exports.entries().size());
        if (swapped_package->exports.entries().size() == 1U) {
            CHECK(swapped_package->exports.entries()[0].serial_size ==
                      little_package->exports.entries()[0].serial_size &&
                  swapped_package->exports.entries()[0].serial_offset ==
                      little_package->exports.entries()[0].serial_offset &&
                  swapped_package->exports.entries()[0].script_serialization_end_offset ==
                      little_package->exports.entries()[0].script_serialization_end_offset);
        }
        std::span<const std::uint8_t> little_payload, swapped_payload;
        CHECK(little_package->get_export_payload(0, little_payload));
        CHECK(swapped_package->get_export_payload(0, swapped_payload));
        CHECK(std::equal(little_payload.begin(), little_payload.end(), swapped_payload.begin(),
                         swapped_payload.end()));
        CHECK(swapped_package->end_tag_offset == little_package->end_tag_offset);
        libuasset::WriteOptions write_options;
        write_options.verify_after_write = true;
        write_options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*swapped_package, write_options);
        CHECK(written.has_value());
        if (written) {
            CHECK(written->bytes.size() == swapped.size());
            CHECK(read_u32_le(written->bytes, 0U) == libuasset::kPackageFileTagSwapped);
            CHECK(read_u32_le(written->bytes, test_fixtures::kF1EndTagOffset) ==
                  libuasset::kPackageFileTagSwapped);
            std::vector<std::uint8_t> zeroed = written->bytes;
            for (std::size_t index = 24U; index < 44U; ++index) { zeroed[index] = 0; }
            CHECK(zeroed == swapped);
            bool nonzero_hash = false;
            for (std::size_t index = 24U; index < 44U; ++index) {
                nonzero_hash = nonzero_hash || written->bytes[index] != 0U;
            }
            CHECK(nonzero_hash);
            libuasset::OpenOptions verify_options;
            verify_options.verify_saved_hash = true;
            libuasset::ValueResult<libuasset::Package> reloaded =
                libuasset::load_package_from_memory(written->bytes, verify_options);
            CHECK(reloaded.has_value());
            if (reloaded) { CHECK(reloaded->byte_swapped && reloaded->saved_hash_verified); }
        }
    }
}

void test_legacy_summary_variants() {
    {
        const std::vector<std::uint8_t> bytes = build_legacy_minus4_summary();
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(!parsed->versions.legacy_ue3_field_present && parsed->versions.legacy_ue3_version == 0);
            CHECK(!parsed->versions.ue5_field_present && parsed->versions.ue5 == 0);
            CHECK(parsed->versions.ue4 == 400 && parsed->package_name.to_utf8() == "Legacy4");
            CHECK(parsed->custom_versions.size() == 1U);
            if (parsed->custom_versions.size() == 1U) {
                CHECK(parsed->custom_versions.entries()[0].key == libuasset::kCoreObjectVersionKey);
                CHECK(parsed->custom_versions.entries()[0].friendly_name.to_utf8() == "Core");
            }
            CHECK(parsed->has_num_texture_allocations);
            CHECK(parsed->asset_registry_data_offset == 0x1234);
            CHECK(parsed->bulk_data_start_offset == 0x1122334455667788LL);
            CHECK(parsed->package_source == 0xDEADBEEFU && parsed->summary_end_offset == bytes.size());
        }
    }
    for (const std::int32_t legacy : {-6, -7, -8}) {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = legacy;
        summary.versions.ue4 = 400;
        summary.versions.ue5 = legacy == -8 ? 1000 : 0;
        summary.versions.licensee = 0;
        summary.asset_registry_data_offset = 0x2345;
        summary.bulk_data_start_offset = 0x0102030405060708LL;
        summary.num_texture_allocations = 0x55;
        summary.custom_versions.set(libuasset::kEditorObjectVersionKey, 3);
        const std::vector<std::uint8_t> bytes = write_summary_bytes(summary);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->versions.legacy_file_version == legacy);
            CHECK(parsed->versions.ue5_field_present == (legacy == -8));
            CHECK(parsed->versions.ue5 == (legacy == -8 ? 1000 : 0));
            CHECK(parsed->has_num_texture_allocations == (legacy > -7));
            CHECK(parsed->num_texture_allocations == (legacy > -7 ? 0x55 : 0));
            CHECK(parsed->asset_registry_data_offset == 0x2345);
            CHECK(parsed->bulk_data_start_offset == 0x0102030405060708LL);
            CHECK(parsed->custom_versions.size() == 1U);
            if (parsed->custom_versions.size() == 1U) {
                CHECK(parsed->custom_versions.entries()[0].key == libuasset::kEditorObjectVersionKey);
                CHECK(parsed->custom_versions.entries()[0].version == 3);
                CHECK(!parsed->custom_versions.entries()[0].has_friendly_name);
            }
            CHECK(parsed->summary_end_offset == bytes.size());
        }
    }
    {
        libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(-9, 0x40);
        CHECK(packed.has_value());
        if (packed) {
            libuasset::PackageSummary summary = libuasset::make_default_summary();
            summary.legacy_unpacked.offset_table_offset = 0x40;
            const std::vector<std::uint8_t> bytes = write_summary_bytes(summary);
            libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
            CHECK(parsed.has_value());
            if (parsed) {
                CHECK(parsed->raw_legacy_file_version == *packed);
                CHECK(parsed->legacy_unpacked.legacy_file_version == -9);
                CHECK(parsed->legacy_unpacked.offset_table_offset == 0x40 &&
                      parsed->legacy_unpacked.had_packed_offset);
                CHECK(parsed->versions.legacy_file_version == -9 &&
                      parsed->summary_end_offset == bytes.size());
            }
        }
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_u32_le(bytes, 4U, 0x000000F7U);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->raw_legacy_file_version == 0x000000F7);
            CHECK(parsed->legacy_unpacked.legacy_file_version == -9);
            CHECK(!parsed->legacy_unpacked.had_packed_offset &&
                  parsed->versions.legacy_file_version == -9);
        }
    }
}

void test_version_and_flag_rejections() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    struct VersionPatch {
        std::size_t offset;
        std::uint32_t value;
    };
    const VersionPatch bad_versions[] = {
        {12U, 213U}, {12U, 523U}, {16U, 999U}, {16U, 1019U},
        {4U, 0U}, {4U, static_cast<std::uint32_t>(-10)}, {20U, 1U},
    };
    for (const VersionPatch& test_case : bad_versions) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, test_case.offset, test_case.value);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_version);
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, 12U, 0U); patch_u32_le(bytes, 16U, 0U); patch_u32_le(bytes, 20U, 0U);
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
        CHECK_FAIL(loaded, libuasset::ErrorCategory::unsupported_unversioned);
        patch_u32_le(bytes, 16U, 1018U);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_version);
    }
    {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.ue4 = 214;
        summary.versions.ue5 = 0;
        summary.package_source = 0xABCDU;
        const std::vector<std::uint8_t> bytes = write_summary_bytes(summary);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->versions.ue4 == 214 && !parsed->has_legacy_engine_changelist);
            CHECK(parsed->summary_end_offset == bytes.size());
        }
    }
    const std::uint32_t cooked_flags[] = {
        libuasset::package_flags::kLoadUncooked,
        libuasset::package_flags::kCookGenerated,
        libuasset::package_flags::kLoadUncooked | libuasset::package_flags::kCookGenerated,
        libuasset::package_flags::kCooked | libuasset::package_flags::kFilterEditorOnly |
            libuasset::package_flags::kLoadUncooked | libuasset::package_flags::kCookGenerated,
    };
    for (const std::uint32_t flags : cooked_flags) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, 96U, flags);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_cooked);
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(golden, libuasset::OpenOptions{});
    CHECK(loaded.has_value());
    if (loaded) {
        for (const std::uint32_t flags : cooked_flags) {
            const libuasset::Status status = loaded->set_package_flags(flags);
            CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_cooked);
        }
        const libuasset::Status unversioned =
            loaded->set_package_flags(libuasset::package_flags::kUnversionedProperties);
        CHECK_FAIL(unversioned, libuasset::ErrorCategory::unsupported_unversioned);
        CHECK(loaded->set_package_flags(libuasset::package_flags::kContainsMap).has_value());
        CHECK(loaded->summary.package_flags == libuasset::package_flags::kContainsMap);
    }
}

void test_historical_engine_version_correction() {
    struct CorrectionCase {
        std::int32_t ue4;
        std::uint32_t changelist;
        bool expect_licensee;
    };
    const CorrectionCase cases[] = {
        {521, 0x80000000U | 12740027U, false},
        {521, 0x80000000U | 12740026U, true},
        {522, 0x80000000U | 12740027U, true},
    };
    for (const CorrectionCase& test_case : cases) {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.ue4 = test_case.ue4;
        summary.versions.ue5 = 0;
        summary.saved_by_engine_version.major = 4;
        summary.saved_by_engine_version.minor = 26;
        summary.saved_by_engine_version.patch = 0;
        summary.saved_by_engine_version.changelist = test_case.changelist;
        summary.compatible_with_engine_version = summary.saved_by_engine_version;
        const std::vector<std::uint8_t> bytes = write_summary_bytes(summary);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->saved_by_engine_version.is_licensee_build() == test_case.expect_licensee);
            CHECK(parsed->compatible_with_engine_version.is_licensee_build() ==
                  test_case.expect_licensee);
            CHECK(parsed->saved_by_engine_version.changelist_number() ==
                  (test_case.changelist & 0x7FFFFFFFU));
            CHECK(parsed->summary_end_offset == bytes.size());
        }
    }
}

std::vector<std::uint8_t> build_f2_header_skeleton() {
    libuasset::PackageSummary summary = libuasset::make_default_summary();
    summary.package_flags = libuasset::package_flags::kContainsMap;
    summary.total_header_size = 867;
    summary.name_count = 9;
    summary.name_offset = 308;
    summary.soft_object_paths_offset = 471;
    summary.gatherable_text_data_offset = 471;
    summary.export_count = 2;
    summary.export_offset = 599;
    summary.import_count = 3;
    summary.import_offset = 479;
    summary.cell_export_offset = 823;
    summary.cell_import_offset = 823;
    summary.metadata_offset = 471;
    summary.depends_offset = 823;
    summary.soft_package_references_offset = 831;
    summary.searchable_names_offset = 831;
    summary.import_type_hierarchies_offset = 835;
    summary.asset_registry_data_offset = 839;
    summary.preload_dependency_count = -1;
    summary.preload_dependency_offset = 867;
    summary.names_referenced_from_export_data_count = 1;
    summary.custom_versions.set(libuasset::kCoreObjectVersionKey, 4);
    summary.custom_versions.set(libuasset::kEditorObjectVersionKey, 3);
    summary.generations.push_back(libuasset::GenerationInfo{2, 9});
    std::vector<std::uint8_t> out = write_summary_bytes(summary);
    CHECK(out.size() == 308U);
    const char* names[] = {"None", "/Script/CoreUObject", "/Script/Engine", "Class",
                           "Level", "MapWorld", "Package", "PersistentLevel", "World"};
    for (const char* name : names) {
        append_fstring_ascii(out, name);
        append_zeros(out, 4U);
    }
    append_zeros(out, 8U);
    for (std::size_t entry = 0; entry < 3U; ++entry) {
        append_u32(out, 1U); append_u32(out, 0U);
        append_u32(out, entry == 0U ? 6U : 3U); append_u32(out, 0U);
        append_i32(out, entry == 0U ? 0 : -1);
        append_u32(out, entry == 0U ? 2U : (entry == 1U ? 8U : 4U));
        append_zeros(out, 16U);
    }
    for (std::size_t entry = 0; entry < 2U; ++entry) {
        append_i32(out, entry == 0U ? -2 : -3); append_i32(out, 0); append_i32(out, 0);
        append_i32(out, entry == 0U ? 0 : 1);
        append_u32(out, entry == 0U ? 5U : 7U); append_u32(out, 0U);
        append_u64(out, 0U); append_u64(out, 867U);
        append_zeros(out, 32U);
        append_i32(out, -1);
        append_zeros(out, 16U);
        append_u64(out, 0U); append_u64(out, 0U);
    }
    append_zeros(out, 8U); append_zeros(out, 4U); append_zeros(out, 4U);
    append_u64(out, 867U);
    append_u32(out, 0U); append_u32(out, 2U); append_u32(out, 3U);
    append_u32(out, 0U); append_u32(out, 0U);
    CHECK(out.size() == 867U);
    return out;
}

void test_f2_map_header_skeleton() {
    const std::vector<std::uint8_t> f2 = build_f2_header_skeleton();
    CHECK(f2.size() == 867U);
    CHECK(read_u32_le(f2, 0U) == libuasset::kPackageFileTag);
    CHECK(read_u32_le(f2, 96U) == 0x00020000U);
    libuasset::BinaryReader reader(f2);
    libuasset::ValueResult<libuasset::PackageSummary> parsed =
        libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                        libuasset::SummaryReadOptions{});
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->package_flags == 0x00020000U);
        CHECK(parsed->name_count == 9 && parsed->name_offset == 308 &&
              parsed->soft_object_paths_offset == 471 &&
              parsed->gatherable_text_data_offset == 471 &&
              parsed->metadata_offset == 471 && parsed->total_header_size == 867);
        CHECK(parsed->export_count == 2 && parsed->export_offset == 599 &&
              parsed->import_count == 3 && parsed->import_offset == 479 &&
              parsed->cell_export_offset == 823 && parsed->cell_import_offset == 823 &&
              parsed->depends_offset == 823 && parsed->soft_package_references_offset == 831 &&
              parsed->searchable_names_offset == 831 &&
              parsed->import_type_hierarchies_offset == 835 &&
              parsed->asset_registry_data_offset == 839);
        CHECK(parsed->preload_dependency_count == -1 && parsed->preload_dependency_offset == 867 &&
              parsed->names_referenced_from_export_data_count == 1 &&
              parsed->payload_toc_offset == -1 && parsed->data_resource_offset == -1);
        CHECK(parsed->generations.size() == 1U);
        if (parsed->generations.size() == 1U) {
            CHECK(parsed->generations[0] == libuasset::GenerationInfo{2, 9});
        }
        CHECK(reader.position() == 308U);
    }
    libuasset::ValueResult<libuasset::Package> loaded = libuasset::load_package_from_memory(
        f2, libuasset::OpenOptions{});
    CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
}

void test_path_classification_and_split_segments(const std::filesystem::path& work_dir) {
    struct PathCase {
        const char* path;
        libuasset::ErrorCategory expected;
    };
    const PathCase cases[] = {
        {"asset.uasset", libuasset::ErrorCategory::none},
        {"asset.umap", libuasset::ErrorCategory::none},
        {"asset.uexp", libuasset::ErrorCategory::unsupported_segment},
        {"asset.ubulk", libuasset::ErrorCategory::unsupported_segment},
        {"asset.uptnl", libuasset::ErrorCategory::unsupported_segment},
        {"asset.m.ubulk", libuasset::ErrorCategory::unsupported_segment},
        {"ASSET.UEXP", libuasset::ErrorCategory::unsupported_segment},
        {"asset.pak", libuasset::ErrorCategory::unsupported_container},
        {"asset.utoc", libuasset::ErrorCategory::unsupported_container},
        {"asset.ucas", libuasset::ErrorCategory::unsupported_container},
        {"asset.upayload", libuasset::ErrorCategory::unsupported_container},
        {"asset.utxt", libuasset::ErrorCategory::unsupported_text_format},
        {"asset.utxtmap", libuasset::ErrorCategory::unsupported_text_format},
        {"ASSET.UTXTMAP", libuasset::ErrorCategory::unsupported_text_format},
    };    for (const PathCase& path_case : cases) {
        const libuasset::Status status =
            libuasset::classify_package_path(std::filesystem::path(path_case.path));
        CHECK(status.has_value() == (path_case.expected == libuasset::ErrorCategory::none));
        if (!status) { CHECK(status.error().category == path_case.expected); }
    }
    std::error_code error;
    std::filesystem::remove_all(work_dir, error);
    std::filesystem::create_directories(work_dir, error);
    CHECK(!error);
    const std::filesystem::path base = work_dir / "sample.uasset";
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    {
        std::ofstream stream(base, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(golden.data()),
                     static_cast<std::streamsize>(golden.size()));
        CHECK(static_cast<bool>(stream));
    }
    CHECK(libuasset::check_split_segments(base).has_value());
    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> base_loaded =
        libuasset::load_package_from_file(base, open_options);
    CHECK(base_loaded.has_value());
    if (base_loaded) { CHECK(base_loaded->summary.name_count == 6); }
    const char* suffixes[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk"};
    for (const char* suffix : suffixes) {
        std::filesystem::path sibling = work_dir / "sample";
        sibling += suffix;
        {
            std::ofstream stream(sibling, std::ios::binary | std::ios::trunc);
            stream.put('x');
            CHECK(static_cast<bool>(stream));
        }
        const libuasset::Status sibling_status = libuasset::check_split_segments(base);
        CHECK_FAIL(sibling_status, libuasset::ErrorCategory::unsupported_segment);
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_file(base, open_options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::unsupported_segment);
        std::filesystem::remove(sibling, error);
    }
    libuasset::ValueResult<libuasset::Package> missing_loaded =
        libuasset::load_package_from_file(work_dir / "missing.uasset", open_options);
    CHECK_FAIL(missing_loaded, libuasset::ErrorCategory::io_error);
    libuasset::ValueResult<libuasset::Package> missing_pak =
        libuasset::load_package_from_file(work_dir / "missing.pak", open_options);
    CHECK_FAIL(missing_pak, libuasset::ErrorCategory::unsupported_container);
    std::filesystem::remove_all(work_dir, error);
}

void test_truncated_summaries() {
    libuasset::OpenOptions options;
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    const std::vector<std::vector<std::uint8_t>> inputs = {
        {},
        std::vector<std::uint8_t>(31U, 0),
        std::vector<std::uint8_t>(golden.begin(), golden.begin() + 100),
        std::vector<std::uint8_t>(
            golden.begin(),
            golden.begin() + static_cast<std::ptrdiff_t>(test_fixtures::kF1EndTagOffset)),
    };
    for (const std::vector<std::uint8_t>& input : inputs) {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(input, options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path work_dir;
    if (argc > 1) {
        work_dir = std::filesystem::path(argv[1]);
        work_dir += ".d";
    } else {
        work_dir = std::filesystem::temp_directory_path() / "libuasset_package_format_matrix";
    }
    test_swapped_package();
    test_legacy_summary_variants();
    test_version_and_flag_rejections();
    test_historical_engine_version_correction();
    test_f2_map_header_skeleton();
    test_path_classification_and_split_segments(work_dir);
    test_truncated_summaries();
    if (G_failures == 0) {
        std::cout << "[PASS] unit.package_format_matrix\n";
        return 0;
    }
    std::cerr << G_failures << " package format matrix check(s) failed\n";
    return 1;
}
