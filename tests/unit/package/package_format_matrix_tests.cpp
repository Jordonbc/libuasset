// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"
#include "support/package/package_matrix_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)
#define CHECK_FAIL(result, expected_category)                                                      \
    do {                                                                                           \
        CHECK(!(result).has_value());                                                              \
        if (!(result)) {                                                                           \
            CHECK((result).error().category == (expected_category));                               \
        }                                                                                          \
    } while (false)

using namespace test_fixtures::package_matrix;

libuasset::ValueResult<libuasset::PackageSummary>
parse_summary(const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset + kU32Size > bytes.size()) {
        return;
    }
    for (std::size_t index = 0; index < kU32Size; ++index) {
        bytes[offset + index] =
            static_cast<std::uint8_t>((value >> (index * kBitsPerByte)) & kByteMask);
    }
}

void swap_u16_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + kU16Size <= bytes.size()) {
        std::swap(bytes[offset], bytes[offset + 1U]);
    }
}

void swap_u32_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + kU32Size <= bytes.size()) {
        for (std::size_t index = 0; index < kU32Size / kU16Size; ++index) {
            std::swap(bytes[offset + index], bytes[offset + kU32Size - 1U - index]);
        }
    }
}

void swap_u64_at(std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + kU64Size <= bytes.size()) {
        for (std::size_t index = 0; index < kU64Size / kU16Size; ++index) {
            std::swap(bytes[offset + index], bytes[offset + kU64Size - 1U - index]);
        }
    }
}

void swap_engine_version_fields(std::vector<std::uint8_t>& bytes, std::size_t base) {
    for (std::size_t word = 0; word < 3U; ++word) {
        swap_u16_at(bytes, base + word * kU16Size);
    }
    swap_u32_at(bytes, base + 3U * kU16Size);
    swap_u32_at(bytes, base + 3U * kU16Size + kU32Size);
}

std::vector<std::uint8_t> write_summary_bytes(const libuasset::PackageSummary& summary) {
    libuasset::PackageSummary effective = summary;
    libuasset::BinaryWriter writer;
    libuasset::Status status = libuasset::write_package_summary(writer, effective);
    CHECK(status.has_value());
    if (effective.total_header_size == 0) {
        const std::size_t summary_size = writer.size();
        effective.total_header_size = static_cast<std::int32_t>(summary_size);
        libuasset::BinaryWriter sized_writer;
        status = libuasset::write_package_summary(sized_writer, effective);
        CHECK(status.has_value());
        return sized_writer.bytes();
    }
    return writer.bytes();
}

std::vector<std::uint8_t> build_legacy_minus4_summary() {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag);
    append_i32(out, kLegacyMinus4);  // No LegacyUE3Version field.
    append_i32(out, kLegacyTestUe4); // FileVersionUE4.
    append_i32(out, 0);              // FileVersionLicenseeUE; no UE5 field.
    append_i32(out, 1);              // CustomVersions.Count.
    append_guid(out, libuasset::kCoreObjectVersionKey);
    append_i32(out, kCoreCustomVersion);
    append_fstring_ascii(out, "Core");
    const std::size_t total_header_field = out.size();
    append_i32(out, 0); // TotalHeaderSize patched to final summary length below.
    append_fstring_ascii(out, "Legacy4");
    append_u32(out, 0);                          // PackageFlags.
    append_zeros(out, 2U * kU32Size);            // NameCount, NameOffset.
    append_zeros(out, 2U * kFnameSize);          // ExportCount/Offset, ImportCount/Offset.
    append_i32(out, 0);                          // DependsOffset.
    append_zeros(out, 2U * kU32Size);            // SoftPackageReferencesCount/Offset.
    append_zeros(out, kU32Size);                 // ThumbnailTableOffset.
    append_zeros(out, kGuidSize);                // Legacy Guid.
    append_i32(out, 0);                          // GenerationCount.
    append_zeros(out, kEngineVersionSize);       // SavedByEngineVersion (empty).
    append_zeros(out, 2U * kU32Size);            // CompressionFlags, CompressedChunks count.
    append_u32(out, kLegacyPackageSource);       // PackageSource.
    append_i32(out, 0);                          // AdditionalPackagesToCook count.
    append_i32(out, 0);                          // NumTextureAllocations (Legacy > -7).
    append_i32(out, kLegacyAssetRegistryOffset); // AssetRegistryDataOffset.
    append_u64(out, static_cast<std::uint64_t>(kLegacyAltBulkStart)); // BulkDataStartOffset.
    append_zeros(out, 2U * kU32Size); // WorldTileInfoDataOffset, ChunkIDs count.
    const std::uint32_t summary_size = static_cast<std::uint32_t>(out.size());
    for (std::size_t index = 0U; index < kU32Size; ++index) {
        out[total_header_field + index] =
            static_cast<std::uint8_t>((summary_size >> (index * 8U)) & 0xFFU);
    }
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
        kTagOffset,
        kLegacyVersionOffset,
        kUe3VersionOffset,
        kUe4VersionOffset,
        kUe5VersionOffset,
        kLicenseeVersionOffset,
        kTotalHeaderSizeOffset,
        kCustomVersionCountOffset,
        kPackageNameLengthOffset,
        kCompressionFlagsOffset,
        kCompressedChunksCountOffset,
        kPackageSourceOffset,
        kAdditionalCookCountOffset,
        kAssetRegistryFieldOffset,
        kWorldTileFieldOffset,
        kChunkIdsCountFieldOffset,
        kPreloadCountFieldOffset,
        kPreloadOffsetFieldOffset,
        kNamesRefCountFieldOffset,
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
    position += kRegistryWordCount * kU32Size;
    CHECK(position == test_fixtures::kF1PayloadOffset);
    swap_u32_at(out, position + kPayloadRootSize);
    swap_u32_at(out, position + kPayloadRootSize + kFnameNumberOffset);
    swap_u32_at(out, position + kPayloadRootSize + kFnameSize);
    position += test_fixtures::kF1PayloadSize;
    CHECK(position == test_fixtures::kF1EndTagOffset);
    swap_u32_at(out, position);
    return out;
}
// Validate the public reader against independently encoded little- and big-endian
// current-version packages, not only bytes emitted by the builder.
void test_world_setting_custom_version() {
    constexpr uasset_custom_version_key world{0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU};
    for (const bool swapped : {false, true}) {
        for (const std::int32_t version : {-1, 0, 1, 2}) {
            std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
            const std::array<std::uint32_t, 5> entry{world.a, world.b, world.c, world.d,
                                                     static_cast<std::uint32_t>(version)};
            for (std::size_t i = 0; i < entry.size(); ++i) {
                patch_u32_le(bytes, kCustomVersionEntryOffset + i * kU32Size, entry[i]);
            }
            if (swapped) {
                bytes = convert_f1_to_swapped(bytes);
            }
            uasset_error error{};
            uasset_package* package =
                uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
            if (version > 1) {
                CHECK(package == nullptr);
                CHECK(error.code == UASSET_ERROR_UNSUPPORTED_VERSION);
            } else {
                CHECK(package != nullptr);
                std::uint8_t found = 0;
                std::int32_t stored = -99;
                CHECK(uasset_package_find_custom_version(package, world, &found, &stored, &error) ==
                      UASSET_OK);
                CHECK(found == 1 && stored == version);
                std::uint8_t* written = nullptr;
                std::size_t size = 0;
                CHECK(uasset_package_write_memory(package, nullptr, &written, &size, &error) ==
                      UASSET_OK);
                CHECK(size == bytes.size());
                if (size == bytes.size() && written != nullptr) {
                    // Synthetic fixture's hash placeholder is replaced by a real SavedHash.
                    CHECK(std::equal(bytes.begin(), bytes.begin() + kSavedHashOffset, written));
                    const std::size_t first = kSavedHashOffset + kSavedHashSize;
                    CHECK(std::equal(bytes.begin() + first, bytes.end(), written + first));
                }
                uasset_buffer_release(written);
            }
            uasset_package_release(package);
        }
    }
}

void test_swapped_package() {
    const std::vector<std::uint8_t> little = test_fixtures::build_f1_package();
    const std::vector<std::uint8_t> swapped = convert_f1_to_swapped(little);
    CHECK(swapped.size() == little.size());
    CHECK(read_u32_le(swapped, 0U) == libuasset::kPackageFileTagSwapped);
    CHECK(read_u32_le(swapped, test_fixtures::kF1EndTagOffset) ==
          libuasset::kPackageFileTagSwapped);
    libuasset::ValueResult<libuasset::PackageSummary> left = parse_summary(little);
    libuasset::ValueResult<libuasset::PackageSummary> right = parse_summary(swapped);
    CHECK(left.has_value() && right.has_value());
    if (left && right) {
        CHECK(!left->byte_swapped && right->byte_swapped &&
              right->tag == libuasset::kPackageFileTag);
        CHECK(right->versions.legacy_file_version == left->versions.legacy_file_version &&
              right->versions.ue4 == left->versions.ue4 &&
              right->versions.ue5 == left->versions.ue5 && right->saved_hash == left->saved_hash &&
              right->package_flags == left->package_flags &&
              right->total_header_size == left->total_header_size);
        CHECK(right->name_count == left->name_count && right->name_offset == left->name_offset &&
              right->export_count == left->export_count &&
              right->export_offset == left->export_offset &&
              right->import_count == left->import_count &&
              right->import_offset == left->import_offset);
        libuasset::BinaryWriter summary_writer(true);
        CHECK(libuasset::write_package_summary(summary_writer, *right).has_value());
        CHECK(summary_writer.size() == test_fixtures::kF1SummarySize);
        if (summary_writer.size() == test_fixtures::kF1SummarySize) {
            CHECK(std::equal(summary_writer.bytes().begin(), summary_writer.bytes().end(),
                             swapped.begin()));
        }
    }
    libuasset::ValueResult<libuasset::Package> little_package =
        libuasset::load_package_from_memory(little, libuasset::OpenOptions{});
    libuasset::ValueResult<libuasset::Package> swapped_package =
        libuasset::load_package_from_memory(swapped, libuasset::OpenOptions{});
    CHECK(little_package.has_value() && swapped_package.has_value());
    if (little_package && swapped_package) {
        CHECK(!little_package->byte_swapped && swapped_package->byte_swapped);
        CHECK(swapped_package->names.size() == little_package->names.size());
        CHECK(swapped_package->names[0].name.to_utf8() == "None");
        CHECK(swapped_package->imports.size() == little_package->imports.size());
        CHECK(swapped_package->exports.size() == little_package->exports.size());
        if (swapped_package->exports.size() == 1U) {
            CHECK(swapped_package->exports[0].serial_size ==
                      little_package->exports[0].serial_size &&
                  swapped_package->exports[0].serial_offset ==
                      little_package->exports[0].serial_offset);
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
            CHECK(read_u32_le(written->bytes, kTagOffset) == libuasset::kPackageFileTagSwapped);
            CHECK(read_u32_le(written->bytes, test_fixtures::kF1EndTagOffset) ==
                  libuasset::kPackageFileTagSwapped);
            std::vector<std::uint8_t> zeroed = written->bytes;
            if (zeroed.size() >= kSavedHashOffset + kSavedHashSize) {
                for (std::size_t index = 0U; index < kSavedHashSize; ++index) {
                    zeroed[kSavedHashOffset + index] = 0U;
                }
            }
            CHECK(zeroed == swapped);
            bool has_nonzero_hash = false;
            if (written->bytes.size() >= kSavedHashOffset + kSavedHashSize) {
                for (std::size_t index = 0U; index < kSavedHashSize; ++index) {
                    if (written->bytes[kSavedHashOffset + index] != 0U) {
                        has_nonzero_hash = true;
                    }
                }
            }
            CHECK(has_nonzero_hash);
        }
    }
}
void test_legacy_summary_variants() {
    {
        const std::vector<std::uint8_t> bytes = build_legacy_minus4_summary();
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(!parsed->versions.legacy_ue3_field_present &&
                  parsed->versions.legacy_ue3_version == 0);
            CHECK(!parsed->versions.ue5_field_present && parsed->versions.ue5 == 0);
            CHECK(parsed->versions.ue4 == kLegacyTestUe4 &&
                  parsed->package_name.to_utf8() == "Legacy4");
            CHECK(parsed->custom_versions.size() == 1U);
            if (parsed->custom_versions.size() == 1U) {
                CHECK(parsed->custom_versions.entries()[0].key == libuasset::kCoreObjectVersionKey);
                CHECK(parsed->custom_versions.entries()[0].friendly_name.to_utf8() == "Core");
            }
            CHECK(parsed->has_num_texture_allocations);
            CHECK(parsed->asset_registry_data_offset == kLegacyAssetRegistryOffset);
            CHECK(parsed->bulk_data_start_offset == kLegacyAltBulkStart);
        }
    }
    for (const std::int32_t legacy : {kLegacyTexture, kLegacyNoTexture, kLegacyWithUe5}) {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.legacy_file_version = legacy;
        summary.versions.ue4 = kLegacyTestUe4;
        summary.versions.ue5 = legacy == kLegacyWithUe5 ? libuasset::kFirstUE5Version : 0;
        summary.versions.licensee = 0;
        summary.asset_registry_data_offset = kLoopAssetRegistryOffset;
        summary.bulk_data_start_offset = kLegacyBulkStart;
        summary.num_texture_allocations = kTextureAllocationsValue;
        summary.custom_versions.set(libuasset::kEditorObjectVersionKey, kEditorCustomVersion);
        const std::vector<std::uint8_t> bytes = write_summary_bytes(summary);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->versions.legacy_file_version == legacy);
            CHECK(parsed->versions.ue5_field_present == (legacy == kLegacyWithUe5));
            CHECK(parsed->versions.ue5 ==
                  (legacy == kLegacyWithUe5 ? libuasset::kFirstUE5Version : 0));
            CHECK(parsed->has_num_texture_allocations == (legacy > kLegacyNoTexture));
            CHECK(parsed->num_texture_allocations ==
                  (legacy > kLegacyNoTexture ? kTextureAllocationsValue : 0));
            CHECK(parsed->asset_registry_data_offset == kLoopAssetRegistryOffset);
            CHECK(parsed->custom_versions.size() == 1U);
            if (parsed->custom_versions.size() == 1U) {
                CHECK(parsed->custom_versions.entries()[0].key ==
                      libuasset::kEditorObjectVersionKey);
                CHECK(parsed->custom_versions.entries()[0].version == kEditorCustomVersion);
                CHECK(!parsed->custom_versions.entries()[0].has_friendly_name);
            }
        }
    }
    {
        const std::int32_t current_legacy = libuasset::kCurrentLegacyFileVersion;
        libuasset::ValueResult<std::int32_t> packed =
            libuasset::pack_legacy_file_version(current_legacy, kPackedOffsetTableLocation);
        CHECK(packed.has_value());
        if (packed) {
            libuasset::PackageSummary summary = libuasset::make_default_summary();
            summary.legacy_unpacked.offset_table_offset = kPackedOffsetTableLocation;
            const std::vector<std::uint8_t> bytes = write_summary_bytes(summary);
            libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
            CHECK(parsed.has_value());
            if (parsed) {
                CHECK(parsed->raw_legacy_file_version == *packed);
                CHECK(parsed->legacy_unpacked.legacy_file_version == current_legacy);
                CHECK(parsed->legacy_unpacked.offset_table_offset == kPackedOffsetTableLocation &&
                      parsed->legacy_unpacked.had_packed_offset);
                CHECK(parsed->versions.legacy_file_version == current_legacy &&
                      parsed->summary_end_offset == bytes.size());
            }
        }
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_u32_le(bytes, kLegacyVersionOffset, kHistoricalLegacyZeroOffsetRaw);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->raw_legacy_file_version == kHistoricalLegacyZeroOffsetRaw);
            CHECK(parsed->legacy_unpacked.legacy_file_version ==
                  libuasset::kCurrentLegacyFileVersion);
            CHECK(!parsed->legacy_unpacked.had_packed_offset &&
                  parsed->versions.legacy_file_version == libuasset::kCurrentLegacyFileVersion);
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
        {kUe4VersionOffset,
         static_cast<std::uint32_t>(libuasset::ue4_version::kOldestLoadable - 1)},
        {kUe4VersionOffset, static_cast<std::uint32_t>(libuasset::kCurrentUE4Version + 1)},
        {kUe5VersionOffset, static_cast<std::uint32_t>(libuasset::kFirstUE5Version - 1)},
        {kUe5VersionOffset, static_cast<std::uint32_t>(libuasset::kMaxSupportedUE5Version + 1)},
        {kLegacyVersionOffset, 0U},
        {kLegacyVersionOffset, static_cast<std::uint32_t>(kInvalidLegacyGeneration)},
        {kLicenseeVersionOffset,
         static_cast<std::uint32_t>(libuasset::kMaxSupportedLicenseeVersion + 1)},
    };
    for (const VersionPatch& test_case : bad_versions) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, test_case.offset, test_case.value);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_version);
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kUe4VersionOffset, 0U);
        patch_u32_le(bytes, kUe5VersionOffset, 0U);
        patch_u32_le(bytes, kLicenseeVersionOffset, 0U);
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
        CHECK_FAIL(loaded, libuasset::ErrorCategory::unsupported_unversioned);
        patch_u32_le(bytes, kUe5VersionOffset,
                     static_cast<std::uint32_t>(libuasset::kCurrentUE5Version));
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK_FAIL(parsed, libuasset::ErrorCategory::unsupported_version);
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
        patch_u32_le(bytes, kPackageFlagsOffset, flags);
        libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->package_flags == flags);
            libuasset::Diagnostics diagnostics;
            const libuasset::Status validated = libuasset::validate_package_summary(
                *parsed, bytes.size(), libuasset::ParseLimits{}, diagnostics);
            CHECK(!validated.has_value());
            if (!validated) {
                CHECK(validated.error().category == libuasset::ErrorCategory::unsupported_cooked);
                CHECK(validated.error().path == "summary.PackageFlags");
            }
        }
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(golden, libuasset::OpenOptions{});
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK_FAIL(loaded->set_package_flags(libuasset::package_flags::kLoadUncooked),
                   libuasset::ErrorCategory::unsupported_cooked);
        CHECK_FAIL(loaded->set_package_flags(libuasset::package_flags::kCookGenerated),
                   libuasset::ErrorCategory::unsupported_cooked);
        CHECK_FAIL(loaded->set_package_flags(libuasset::package_flags::kUnversionedProperties),
                   libuasset::ErrorCategory::unsupported_unversioned);
        CHECK(loaded->set_package_flags(libuasset::package_flags::kContainsMap).has_value());
    }
}
void check_legacy_engine_metadata(uasset_package* package, std::uint32_t changelist,
                                  bool legacy_layout) {
    uasset_error error{};
    uasset_package_details details{};
    CHECK(uasset_package_get_details(package, &details, &error) == UASSET_OK);
    CHECK((details.has_legacy_engine_changelist != 0U) == legacy_layout);
    CHECK((details.has_saved_engine_version == 0U) == legacy_layout);
    if (legacy_layout) {
        CHECK(details.has_compatible_engine_version == 0U);
        CHECK(std::bit_cast<std::uint32_t>(details.legacy_engine_changelist) == changelist);
    }

    uasset_engine_version_info untouched{};
    untouched.major = 123U;
    CHECK(uasset_package_get_engine_version(package, UASSET_ENGINE_VERSION_SAVED, &untouched,
                                            nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched.major == 123U);
    uasset_string untouched_branch{};
    CHECK(uasset_package_get_engine_version(package, UASSET_ENGINE_VERSION_SAVED, nullptr,
                                            &untouched_branch,
                                            &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched_branch.data == nullptr && untouched_branch.length == 0U);

    for (const uasset_engine_version_kind kind :
         {UASSET_ENGINE_VERSION_SAVED, UASSET_ENGINE_VERSION_COMPATIBLE}) {
        uasset_engine_version_info version{};
        uasset_string branch{};
        CHECK(uasset_package_get_engine_version(package, kind, &version, &branch, &error) ==
              UASSET_OK);
        const bool present = !legacy_layout || changelist != 0U;
        CHECK((version.present != 0U) == present);
        CHECK(version.major == (legacy_layout ? (present ? 4U : 0U) : 5U));
        CHECK(version.minor == (legacy_layout ? 0U : 6U));
        CHECK(version.patch == (legacy_layout ? 0U : 7U));
        CHECK(version.changelist == changelist);
        CHECK(version.changelist_number == (changelist & 0x7FFFFFFFU));
        CHECK((version.is_licensee_build != 0U) == ((changelist & 0x80000000U) != 0U));
        CHECK(branch.length == 0U);
        uasset_string_release(&branch);
    }
}

void test_legacy_engine_metadata_view() {
    for (const bool swapped : {false, true}) {
        for (const std::pair<std::int32_t, std::uint32_t>& entry :
             {std::pair<std::int32_t, std::uint32_t>{335, 0U},
              std::pair<std::int32_t, std::uint32_t>{335, 123456U},
              std::pair<std::int32_t, std::uint32_t>{335, 0x81234567U},
              std::pair<std::int32_t, std::uint32_t>{336, 234567U}}) {
            const std::int32_t ue4 = entry.first;
            const std::uint32_t changelist = entry.second;
            libuasset::ValueResult<libuasset::Package> original = libuasset::create_empty_package();
            CHECK(original.has_value());
            if (!original) {
                return;
            }
            original->summary.versions.legacy_file_version = kLegacyNoTexture;
            original->summary.versions.ue4 = ue4;
            original->summary.versions.ue5 = 0;
            original->summary.engine_changelist = std::bit_cast<std::int32_t>(changelist);
            original->summary.saved_by_engine_version.major = 5;
            original->summary.saved_by_engine_version.minor = 6;
            original->summary.saved_by_engine_version.patch = 7;
            original->summary.saved_by_engine_version.changelist = changelist;
            original->byte_swapped = swapped;
            const libuasset::ValueResult<libuasset::WriteResult> encoded =
                libuasset::serialize_package(*original);
            CHECK(encoded.has_value());
            if (!encoded) {
                continue;
            }
            uasset_error error{};
            uasset_package* package = uasset_package_open_memory(
                encoded->bytes.data(), encoded->bytes.size(), nullptr, &error);
            CHECK(package != nullptr);
            if (!package) {
                continue;
            }
            check_legacy_engine_metadata(package, changelist, ue4 == 335);
            std::uint8_t* written = nullptr;
            std::size_t size = 0U;
            CHECK(uasset_package_write_memory(package, nullptr, &written, &size, &error) ==
                  UASSET_OK);
            if (written) {
                CHECK(size == encoded->bytes.size() &&
                      std::equal(encoded->bytes.begin(), encoded->bytes.end(), written));
                uasset_package* reopened =
                    uasset_package_open_memory(written, size, nullptr, &error);
                CHECK(reopened != nullptr);
                if (reopened) {
                    check_legacy_engine_metadata(reopened, changelist, ue4 == 335);
                    uasset_package_release(reopened);
                }
            }
            uasset_buffer_release(written);
            uasset_package_release(package);
        }
    }
}

void test_historical_engine_version_correction() {
    struct CorrectionCase {
        std::int32_t ue4;
        std::uint32_t changelist;
        bool expect_licensee;
    };
    const CorrectionCase cases[] = {
        {kPreCorrectionUe4, kLicenseeFlag | kHistoricalChangelistThreshold, false},
        {kPreCorrectionUe4, kLicenseeFlag | kHistoricalChangelistBelow, true},
    };
    for (const CorrectionCase& test_case : cases) {
        libuasset::PackageSummary summary = libuasset::make_default_summary();
        summary.versions.ue4 = test_case.ue4;
        summary.versions.ue5 = 0;
        summary.saved_by_engine_version.major = kHistoricalEngineMajor;
        summary.saved_by_engine_version.minor = kHistoricalEngineMinor;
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
                  (test_case.changelist & kChangelistNumberMask));
        }
    }
}

} // namespace

int main() {
    test_swapped_package();
    test_world_setting_custom_version();
    test_legacy_summary_variants();
    test_legacy_engine_metadata_view();
    test_version_and_flag_rejections();
    test_historical_engine_version_correction();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_format_matrix\n";
        return 0;
    }
    std::cerr << GFailures << " package format matrix check(s) failed\n";
    return 1;
}
