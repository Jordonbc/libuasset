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

#include <libuasset/libuasset_custom_versions.h>

#include "binary_io.h"
#include "binary_types.h"
#include "error.h"
#include "package.h"
#include "package_summary.h"
#include "package_writer.h"
#include "support/golden_packages.h"
#include "versioning.h"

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
constexpr std::size_t kGuidSize = 16, kBitsPerByte = 8;
constexpr std::uint32_t kU32Bits = 32, kU64Bits = 64, kByteMask = 0xFFU;
constexpr std::size_t kF1NameCount = 6, kF1ImportCount = 2, kF1ExportCount = 1;
constexpr std::size_t kCustomVersionCount = 2;
constexpr std::size_t kImportEntrySize = 40, kExportEntrySize = 112;
constexpr std::size_t kNameTableMetadataSize = 8;
constexpr std::size_t kRegistryWordCount = 5;
constexpr std::size_t kExportScalarWordsBeforeSizes = 7;
constexpr std::size_t kExportSerialSizeOffset = 28, kExportSerialOffsetOffset = 36;
constexpr std::size_t kExportFlagsAndDepsOffset = 44, kExportFlagsAndDepsWords = 13;
constexpr std::size_t kExportScriptStartOffset = 96, kExportScriptEndOffset = 104;
constexpr std::size_t kFnameSize = 8, kFnameNumberOffset = 4, kPayloadRootSize = 1;
constexpr std::size_t kRegistryDependencyWords = 5;

// Synthetic summary/version test values.
constexpr std::int32_t kLegacyMinus4 = -4, kLegacyTexture = -6;
constexpr std::int32_t kLegacyNoTexture = -7, kLegacyWithUe5 = -8;
constexpr std::int32_t kLegacyTestUe4 = 400;
constexpr std::uint32_t kHistoricalLegacyZeroOffsetRaw = 0x000000F7U;
constexpr std::int32_t kInvalidLegacyGeneration = -10;
constexpr std::int32_t kCoreCustomVersion = 4, kEditorCustomVersion = 3;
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
constexpr std::uint32_t kChangelistNumberMask = 0x7FFFFFFFU;
constexpr std::uint16_t kHistoricalEngineMajor = 4, kHistoricalEngineMinor = 26;
constexpr std::int32_t kPreCorrectionUe4 = libuasset::ue4_version::kCorrectLicenseeFlag - 1;
constexpr std::size_t kF2HeaderSize = 867, kF2NameCount = 9;
constexpr std::size_t kF2SoftPathOffset = 471, kF2ImportOffset = 479;
constexpr std::size_t kF2ExportOffset = 599, kF2MapSectionOffset = 823;
constexpr std::size_t kF2SoftRefOffset = 831, kF2IthOffset = 835;
constexpr std::size_t kF2RegistryOffset = 839, kF2ImportCount = 3, kF2ExportCount = 2;
constexpr std::size_t kF2GenerationExportCount = 2, kF2GenerationNameCount = 9;
constexpr std::size_t kAdvisoryMinimumPackageSize = 32;
constexpr std::size_t kTruncatedSummaryBytes = 100;

libuasset::ValueResult<libuasset::PackageSummary>
parse_summary(const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0; shift < kU32Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0; shift < kU64Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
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

std::uint32_t read_u32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    if (offset + kU32Size > bytes.size()) {
        return 0;
    }
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1U]) << kBitsPerByte) |
           (static_cast<std::uint32_t>(bytes[offset + kU16Size]) << (kU16Size * kBitsPerByte)) |
           (static_cast<std::uint32_t>(bytes[offset + 3U]) << (3U * kBitsPerByte));
}

std::int32_t read_i32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::int32_t>(read_u32_le(bytes, offset));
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
    libuasset::BinaryWriter writer;
    const libuasset::Status status = libuasset::write_package_summary(writer, summary);
    CHECK(status.has_value());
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
    append_i32(out, 0); // TotalHeaderSize.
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
    constexpr lu_custom_version_key world{0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU};
    for (const bool swapped : {false, true}) {
        for (const std::int32_t version : {-1, 0, 1, 2}) {
            auto bytes = test_fixtures::build_f1_package();
            const std::array<std::uint32_t, 5> entry{world.a, world.b, world.c, world.d,
                                                     static_cast<std::uint32_t>(version)};
            for (std::size_t i = 0; i < entry.size(); ++i) {
                patch_u32_le(bytes, kCustomVersionEntryOffset + i * kU32Size, entry[i]);
            }
            if (swapped) {
                bytes = convert_f1_to_swapped(bytes);
            }
            lu_error error{};
            lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
            if (version < 0 || version > 1) {
                CHECK(package == nullptr);
                CHECK(error.code == (version < 0 ? LU_ERROR_MALFORMED_STRUCTURE
                                                 : LU_ERROR_UNSUPPORTED_VERSION));
            } else {
                CHECK(package != nullptr);
                std::uint8_t found = 0;
                std::int32_t stored = -99;
                CHECK(lu_package_find_custom_version(package, world, &found, &stored, &error) == LU_OK);
                CHECK(found == 1 && stored == version);
                std::uint8_t* written = nullptr;
                std::size_t size = 0;
                CHECK(lu_package_write_memory(package, nullptr, &written, &size, &error) == LU_OK);
                CHECK(size == bytes.size());
                if (size == bytes.size() && written != nullptr) {
                    // Synthetic fixture's hash placeholder is replaced by a real SavedHash.
                    CHECK(std::equal(bytes.begin(), bytes.begin() + kSavedHashOffset, written));
                    const auto first = kSavedHashOffset + kSavedHashSize;
                    CHECK(std::equal(bytes.begin() + first, bytes.end(), written + first));
                }
                lu_buffer_release(written);
            }
            lu_package_release(package);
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
        CHECK(swapped_package->names.entries().size() == little_package->names.entries().size());
        CHECK(swapped_package->names.entries()[0].name.to_utf8() == "None");
        CHECK(swapped_package->imports.entries().size() ==
              little_package->imports.entries().size());
        CHECK(swapped_package->exports.entries().size() ==
              little_package->exports.entries().size());
        if (swapped_package->exports.entries().size() == 1U) {
            CHECK(swapped_package->exports.entries()[0].serial_size ==
                      little_package->exports.entries()[0].serial_size &&
                  swapped_package->exports.entries()[0].serial_offset ==
                      little_package->exports.entries()[0].serial_offset);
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
                CHECK(validated.error().category ==
                      libuasset::ErrorCategory::unsupported_cooked);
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
void check_legacy_engine_metadata(lu_package* package, std::uint32_t changelist,
                                  bool legacy_layout) {
    lu_error error{};
    lu_package_details details{};
    CHECK(lu_package_get_details(package, &details, &error) == LU_OK);
    CHECK((details.has_legacy_engine_changelist != 0U) == legacy_layout);
    CHECK((details.has_saved_engine_version == 0U) == legacy_layout);
    if (legacy_layout) {
        CHECK(details.has_compatible_engine_version == 0U);
        CHECK(std::bit_cast<std::uint32_t>(details.legacy_engine_changelist) == changelist);
    }

    lu_engine_version_info untouched{};
    untouched.major = 123U;
    CHECK(lu_package_get_engine_version(package, LU_ENGINE_VERSION_SAVED,
                                        &untouched, nullptr, &error) == LU_ERROR_INVALID_ARGUMENT);
    CHECK(untouched.major == 123U);
    lu_string untouched_branch{};
    CHECK(lu_package_get_engine_version(package, LU_ENGINE_VERSION_SAVED,
                                        nullptr, &untouched_branch, &error) ==
          LU_ERROR_INVALID_ARGUMENT);
    CHECK(untouched_branch.data == nullptr && untouched_branch.length == 0U);

    for (const auto kind : {LU_ENGINE_VERSION_SAVED, LU_ENGINE_VERSION_COMPATIBLE}) {
        lu_engine_version_info version{};
        lu_string branch{};
        CHECK(lu_package_get_engine_version(package, kind, &version, &branch, &error) == LU_OK);
        const bool present = !legacy_layout || changelist != 0U;
        CHECK((version.present != 0U) == present);
        CHECK(version.major == (legacy_layout ? (present ? 4U : 0U) : 5U));
        CHECK(version.minor == (legacy_layout ? 0U : 6U));
        CHECK(version.patch == (legacy_layout ? 0U : 7U));
        CHECK(version.changelist == changelist);
        CHECK(version.changelist_number == (changelist & 0x7FFFFFFFU));
        CHECK((version.is_licensee_build != 0U) == ((changelist & 0x80000000U) != 0U));
        CHECK(branch.length == 0U);
        lu_string_release(&branch);
    }
}

void test_legacy_engine_metadata_view() {
    for (const bool swapped : {false, true}) {
        for (const auto& [ue4, changelist] : {
                 std::pair{335, 0U}, std::pair{335, 123456U}, std::pair{335, 0x81234567U},
                 std::pair{336, 234567U}}) {
            auto original = libuasset::create_empty_package();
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
            const auto encoded = libuasset::serialize_package(*original);
            CHECK(encoded.has_value());
            if (!encoded) {
                continue;
            }
            lu_error error{};
            lu_package* package =
                lu_package_open_memory(encoded->bytes.data(), encoded->bytes.size(), nullptr, &error);
            CHECK(package != nullptr);
            if (!package) {
                continue;
            }
            check_legacy_engine_metadata(package, changelist, ue4 == 335);
            std::uint8_t* written = nullptr;
            std::size_t size = 0U;
            CHECK(lu_package_write_memory(package, nullptr, &written, &size, &error) == LU_OK);
            if (written) {
                CHECK(size == encoded->bytes.size() &&
                      std::equal(encoded->bytes.begin(), encoded->bytes.end(), written));
                lu_package* reopened = lu_package_open_memory(written, size, nullptr, &error);
                CHECK(reopened != nullptr);
                if (reopened) {
                    check_legacy_engine_metadata(reopened, changelist, ue4 == 335);
                    lu_package_release(reopened);
                }
            }
            lu_buffer_release(written);
            lu_package_release(package);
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

std::vector<std::uint8_t> build_f2_header_skeleton() {
    libuasset::PackageSummary summary = libuasset::make_default_summary();
    summary.package_flags = libuasset::package_flags::kContainsMap;
    summary.total_header_size = kF2HeaderSize;
    summary.name_count = kF2NameCount;
    summary.name_offset = test_fixtures::kF1SummarySize;
    summary.soft_object_paths_offset = kF2SoftPathOffset;
    summary.gatherable_text_data_offset = kF2SoftPathOffset;
    summary.export_count = kF2ExportCount;
    summary.export_offset = kF2ExportOffset;
    summary.import_count = kF2ImportCount;
    summary.import_offset = kF2ImportOffset;
    summary.cell_export_offset = kF2MapSectionOffset;
    summary.cell_import_offset = kF2MapSectionOffset;
    summary.metadata_offset = kF2SoftPathOffset;
    summary.depends_offset = kF2MapSectionOffset;
    summary.soft_package_references_offset = kF2SoftRefOffset;
    summary.searchable_names_offset = kF2SoftRefOffset;
    summary.import_type_hierarchies_offset = kF2IthOffset;
    summary.asset_registry_data_offset = kF2RegistryOffset;
    summary.preload_dependency_count = -1;
    summary.preload_dependency_offset = kF2HeaderSize;
    summary.names_referenced_from_export_data_count = 1;
    summary.custom_versions.set(libuasset::kCoreObjectVersionKey, kCoreCustomVersion);
    summary.custom_versions.set(libuasset::kEditorObjectVersionKey, kEditorCustomVersion);
    summary.generations.push_back(
        libuasset::GenerationInfo{kF2GenerationExportCount, kF2GenerationNameCount});
    std::vector<std::uint8_t> out = write_summary_bytes(summary);
    CHECK(out.size() == test_fixtures::kF1SummarySize);
    const char* names[] = {
        "None",    "/Script/CoreUObject", "/Script/Engine", "Class", "Level", "MapWorld",
        "Package", "PersistentLevel",     "World"};
    for (const char* name : names) {
        append_fstring_ascii(out, name);
        append_zeros(out, kU32Size);
    }
    append_zeros(out, kNameTableMetadataSize);
    append_zeros(out, kF2ImportCount * kImportEntrySize);
    append_zeros(out, kF2ExportCount * kExportEntrySize);
    append_zeros(out, 2U * kU32Size); // Depends map: two zero-count arrays.
    append_zeros(out, kU32Size);      // Searchable names.
    append_zeros(out, kU32Size);      // Import type hierarchies.
    append_u64(out, kF2HeaderSize);
    append_zeros(out, kRegistryDependencyWords * kU32Size);
    CHECK(out.size() == kF2HeaderSize);
    return out;
}
void test_f2_map_header_skeleton() {
    const std::vector<std::uint8_t> f2 = build_f2_header_skeleton();
    CHECK(f2.size() == kF2HeaderSize);
    CHECK(read_u32_le(f2, kTagOffset) == libuasset::kPackageFileTag);
    CHECK(read_u32_le(f2, kPackageFlagsOffset) == libuasset::package_flags::kContainsMap);
    libuasset::BinaryReader reader(f2);
    libuasset::ValueResult<libuasset::PackageSummary> parsed = libuasset::read_package_summary(
        reader, libuasset::ParseLimits{}, libuasset::SummaryReadOptions{});
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->package_flags == libuasset::package_flags::kContainsMap);
        CHECK(parsed->name_count == kF2NameCount &&
              parsed->name_offset == test_fixtures::kF1SummarySize &&
              parsed->soft_object_paths_offset == kF2SoftPathOffset &&
              parsed->gatherable_text_data_offset == kF2SoftPathOffset &&
              parsed->metadata_offset == kF2SoftPathOffset &&
              parsed->total_header_size == kF2HeaderSize);
        CHECK(parsed->export_count == kF2ExportCount && parsed->export_offset == kF2ExportOffset &&
              parsed->import_count == kF2ImportCount && parsed->import_offset == kF2ImportOffset &&
              parsed->preload_dependency_count == -1 &&
              parsed->preload_dependency_offset == kF2HeaderSize &&
              parsed->names_referenced_from_export_data_count == 1 &&
              parsed->payload_toc_offset == -1 && parsed->data_resource_offset == -1);
        CHECK(parsed->generations.size() == 1U);
        if (parsed->generations.size() == 1U) {
            const libuasset::GenerationInfo expected_generation{kF2GenerationExportCount,
                                                                kF2GenerationNameCount};
            CHECK(parsed->generations[0] == expected_generation);
        }
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(f2, libuasset::OpenOptions{});
    CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
}
void test_path_classification_and_split_segments(const std::filesystem::path& work_dir) {
    CHECK(libuasset::classify_package_path(std::filesystem::path("asset.uasset")).has_value());
    CHECK(libuasset::classify_package_path(std::filesystem::path("asset.umap")).has_value());
    const char* segments[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk", "ASSET.UEXP"};
    for (const char* suffix : segments) {
        const std::filesystem::path path = std::string("asset") + suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_segment);
    }
    const char* containers[] = {".pak", ".utoc", ".ucas", ".upayload"};
    for (const char* suffix : containers) {
        const std::filesystem::path path = std::string("asset") + suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_container);
    }
    const char* texts[] = {".utxt", ".utxtmap", "ASSET.UTXTMAP"};
    for (const char* suffix : texts) {
        const std::filesystem::path path = std::string("asset") + suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_text_format);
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
    if (base_loaded) {
        CHECK(base_loaded->summary.name_count == kF1NameCount);
    }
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
        std::vector<std::uint8_t>(kAdvisoryMinimumPackageSize - 1U, 0),
        std::vector<std::uint8_t>(golden.begin(), golden.begin() + kTruncatedSummaryBytes),
        std::vector<std::uint8_t>(golden.begin(),
                                  golden.begin() +
                                      static_cast<std::ptrdiff_t>(test_fixtures::kF1EndTagOffset)),
    };
    for (const std::vector<std::uint8_t>& input : inputs) {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(input, options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path work_dir =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "libuasset_package_format_matrix";
    work_dir += ".d";
    test_swapped_package();
    test_world_setting_custom_version();
    test_legacy_summary_variants();
    test_legacy_engine_metadata_view();
    test_version_and_flag_rejections();
    test_historical_engine_version_correction();
    test_f2_map_header_skeleton();
    test_path_classification_and_split_segments(work_dir);
    test_truncated_summaries();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_format_matrix\n";
        return 0;
    }
    std::cerr << GFailures << " package format matrix check(s) failed\n";
    return 1;
}
