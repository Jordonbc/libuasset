// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/summary_metadata.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_summary.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint32_t GStoredPackageFlags =
    libuasset::package_flags::kContainsMap | libuasset::package_flags::kIsSaving;
constexpr std::uint32_t GStoredPackageSource = 0xAABBCCDDU;
constexpr std::int32_t GTotalHeaderSize = 4096;
constexpr std::int64_t GBulkDataStartOffset = 8192;
constexpr std::size_t GFileSize = 16384U;
constexpr std::size_t GSavedHashBytes = 20U;
constexpr std::size_t GGuidBytes = 16U;
constexpr unsigned GBitsPerByte = 8U;
constexpr unsigned GByteShift1 = 8U;
constexpr unsigned GByteShift2 = 16U;
constexpr unsigned GByteShift3 = 24U;
constexpr std::uint32_t GByteMask = 0xFFU;
constexpr std::uint32_t GInt64ByteCount = 8U;
constexpr std::uint8_t GFirstHashByte = 0x10U;
constexpr std::uint16_t GEngineMajor = 5U;
constexpr std::uint16_t GEngineMinor = 9U;
constexpr std::uint16_t GEnginePatch = 0U;
constexpr std::uint32_t GEngineChangelist = 381232U;
constexpr std::uint8_t GCanary = 0x5AU;

// Raw stored summary values deliberately differ from any derived table sizes.
constexpr std::int32_t GNameCount = 7;
constexpr std::int32_t GNameOffset = 308;
constexpr std::int32_t GSoftObjectPathsCount = 2;
constexpr std::int32_t GSoftObjectPathsOffset = 407;
constexpr std::int32_t GGatherableTextDataCount = 3;
constexpr std::int32_t GGatherableTextDataOffset = 417;
constexpr std::int32_t GExportCount = 4;
constexpr std::int32_t GExportOffset = 495;
constexpr std::int32_t GImportCount = 5;
constexpr std::int32_t GImportOffset = 427;
constexpr std::int32_t GMetadataOffset = 437;
constexpr std::int32_t GDependsOffset = 607;
constexpr std::int32_t GSoftPackageReferencesCount = 6;
constexpr std::int32_t GSoftPackageReferencesOffset = 447;
constexpr std::int32_t GSearchableNamesOffset = 611;
constexpr std::int32_t GThumbnailTableOffset = 615;
constexpr std::int32_t GImportTypeHierarchiesCount = 7;
constexpr std::int32_t GImportTypeHierarchiesOffset = 619;
constexpr std::int32_t GGenerationCount = 1;
constexpr std::int32_t GGenerationExportCount = 4;
constexpr std::int32_t GGenerationNameCount = 7;
constexpr std::int32_t GAssetRegistryDataOffset = 623;
constexpr std::int32_t GWorldTileInfoDataOffset = 627;
constexpr std::int32_t GChunkIdCount = 1;
constexpr std::int32_t GChunkIdValue = 101;
constexpr std::int32_t GPreloadDependencyCount = 2;
constexpr std::int32_t GPreloadDependencyOffset = 647;
constexpr std::int32_t GNamesReferencedFromExportDataCount = 7;
constexpr std::int64_t GPayloadTocOffset = -1;
constexpr std::int32_t GDataResourceOffset = -1;
constexpr std::int64_t GPopulatedPayloadTocOffset = 16300;
constexpr std::int32_t GStoredZeroDataResourceOffset = 0;
constexpr std::uint64_t GExpectedSavedHashOffset = 24U;
constexpr std::int32_t GHighUe4WithLocalization = libuasset::kCurrentUE4Version;
constexpr std::int32_t GLowUe4WithoutLocalization = libuasset::ue4_version::kLocalizationId - 1;

/** Writes a 16-bit word in the selected byte order. */
void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift1) & GByteMask));
        out.push_back(static_cast<std::uint8_t>(value & GByteMask));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & GByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift1) & GByteMask));
    }
}

/** Writes a 32-bit word in the selected byte order. */
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift3) & GByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift2) & GByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift1) & GByteMask));
        out.push_back(static_cast<std::uint8_t>(value & GByteMask));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & GByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift1) & GByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift2) & GByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> GByteShift3) & GByteMask));
    }
}

/** Writes a signed 32-bit word in the selected byte order. */
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Writes a signed 64-bit word in the selected byte order. */
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    const std::uint64_t word = static_cast<std::uint64_t>(value);
    for (std::uint32_t index = 0U; index < GInt64ByteCount; ++index) {
        const std::uint32_t byte = swapped ? GInt64ByteCount - 1U - index : index;
        out.push_back(static_cast<std::uint8_t>((word >> (GBitsPerByte * byte)) & GByteMask));
    }
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    if (length == 0U) {
        append_i32(out, 0, swapped);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(length + 1U), swapped);
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

void append_engine_version(std::vector<std::uint8_t>& out, bool swapped) {
    append_u16(out, GEngineMajor, swapped);
    append_u16(out, GEngineMinor, swapped);
    append_u16(out, GEnginePatch, swapped);
    append_u32(out, GEngineChangelist, swapped);
    append_fstring(out, "", swapped);
}

std::vector<std::uint8_t> build_summary(bool swapped, std::int32_t ue4, bool has_localization,
                                        std::int64_t payload_toc_offset,
                                        std::int32_t data_resource_offset) {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag, swapped);
    append_i32(out, libuasset::kCurrentLegacyFileVersion, swapped);
    append_i32(out, libuasset::kLegacyUE3VersionCurrent, swapped);
    append_i32(out, ue4, swapped);
    append_i32(out, libuasset::kCurrentUE5Version, swapped);
    append_i32(out, libuasset::kCurrentLicenseeVersion, swapped);
    for (std::size_t index = 0U; index < GSavedHashBytes; ++index) {
        out.push_back(static_cast<std::uint8_t>(GFirstHashByte + index));
    }
    append_i32(out, GTotalHeaderSize, swapped);
    append_i32(out, 0, swapped); // CustomVersions count
    append_fstring(out, "Pkg", swapped);
    append_u32(out, GStoredPackageFlags, swapped);
    append_i32(out, GNameCount, swapped);
    append_i32(out, GNameOffset, swapped);
    append_i32(out, GSoftObjectPathsCount, swapped);
    append_i32(out, GSoftObjectPathsOffset, swapped);
    if (has_localization) {
        append_fstring(out, "Loc", swapped);
    }
    append_i32(out, GGatherableTextDataCount, swapped);
    append_i32(out, GGatherableTextDataOffset, swapped);
    append_i32(out, GExportCount, swapped);
    append_i32(out, GExportOffset, swapped);
    append_i32(out, GImportCount, swapped);
    append_i32(out, GImportOffset, swapped);
    append_i32(out, 0, swapped); // CellExportCount
    append_i32(out, 0, swapped); // CellExportOffset
    append_i32(out, 0, swapped); // CellImportCount
    append_i32(out, 0, swapped); // CellImportOffset
    append_i32(out, GMetadataOffset, swapped);
    append_i32(out, GDependsOffset, swapped);
    append_i32(out, GSoftPackageReferencesCount, swapped);
    append_i32(out, GSoftPackageReferencesOffset, swapped);
    append_i32(out, GSearchableNamesOffset, swapped);
    append_i32(out, GThumbnailTableOffset, swapped);
    append_i32(out, GImportTypeHierarchiesCount, swapped);
    append_i32(out, GImportTypeHierarchiesOffset, swapped);
    if (ue4 >= libuasset::ue4_version::kPackageOwner) {
        append_zeros(out, GGuidBytes);
        if (ue4 < libuasset::ue4_version::kNonOuterPackageImport) {
            append_zeros(out, GGuidBytes);
        }
    }
    append_i32(out, GGenerationCount, swapped);
    append_i32(out, GGenerationExportCount, swapped);
    append_i32(out, GGenerationNameCount, swapped);
    append_engine_version(out, swapped);
    append_engine_version(out, swapped);
    append_u32(out, 0U, swapped); // CompressionFlags
    append_i32(out, 0, swapped);  // CompressedChunks count
    append_u32(out, GStoredPackageSource, swapped);
    append_i32(out, 0, swapped); // AdditionalPackagesToCook count
    append_i32(out, GAssetRegistryDataOffset, swapped);
    append_i64(out, GBulkDataStartOffset, swapped);
    append_i32(out, GWorldTileInfoDataOffset, swapped);
    append_i32(out, GChunkIdCount, swapped);
    append_i32(out, GChunkIdValue, swapped);
    append_i32(out, GPreloadDependencyCount, swapped);
    append_i32(out, GPreloadDependencyOffset, swapped);
    append_i32(out, GNamesReferencedFromExportDataCount, swapped);
    append_i64(out, payload_toc_offset, swapped);
    append_i32(out, data_resource_offset, swapped);
    return out;
}

libuasset::ValueResult<libuasset::PackageSummary>
parse_summary(const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

/** Builds a summary header with non-default raw counts, offsets and gates. */
void check_metadata_case(bool swapped, std::int32_t ue4, bool expected_localization,
                         std::int64_t payload_toc_offset, std::int32_t data_resource_offset) {
    std::vector<std::uint8_t> bytes = build_summary(swapped, ue4, expected_localization,
                                                    payload_toc_offset, data_resource_offset);
    if (bytes.size() < static_cast<std::size_t>(GTotalHeaderSize)) {
        bytes.resize(static_cast<std::size_t>(GTotalHeaderSize), 0U);
    }
    const libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK(parsed->byte_swapped == swapped);
    libuasset::Diagnostics diagnostics;
    const libuasset::Status summary_status = libuasset::validate_package_summary(
        *parsed, GFileSize, libuasset::ParseLimits{}, diagnostics);
    if (data_resource_offset < 0) {
        CHECK(summary_status.has_value());
    } else {
        // Non-negative DataResourceOffset including legacy 0 is cooked-only.
        CHECK(!summary_status.has_value());
        if (!summary_status) {
            CHECK(summary_status.error().category == libuasset::ErrorCategory::unsupported_cooked);
            CHECK(summary_status.error().path == "summary.DataResourceOffset");
        }
    }

    uasset_package handle{};
    handle.package.summary = *parsed;
    handle.package.byte_swapped = parsed->byte_swapped;

    uasset_package_summary_metadata metadata;
    std::memset(&metadata, GCanary, sizeof(metadata));
    CHECK(uasset_package_get_summary_metadata(&handle, &metadata, nullptr) == UASSET_OK);
    CHECK(metadata.struct_size == static_cast<std::uint32_t>(sizeof(metadata)));
    CHECK(metadata.reserved0 == 0U);
    for (std::size_t index = 0U; index < sizeof(metadata.reserved1); ++index) {
        CHECK(metadata.reserved1[index] == 0U);
    }
    CHECK(metadata.saved_hash_offset == GExpectedSavedHashOffset);
    CHECK(metadata.name_count == GNameCount);
    CHECK(metadata.name_offset == GNameOffset);
    CHECK(metadata.soft_object_paths_count == GSoftObjectPathsCount);
    CHECK(metadata.soft_object_paths_offset == GSoftObjectPathsOffset);
    CHECK(metadata.gatherable_text_data_count == GGatherableTextDataCount);
    CHECK(metadata.gatherable_text_data_offset == GGatherableTextDataOffset);
    CHECK(metadata.export_count == GExportCount);
    CHECK(metadata.export_offset == GExportOffset);
    CHECK(metadata.import_count == GImportCount);
    CHECK(metadata.import_offset == GImportOffset);
    CHECK(metadata.metadata_offset == GMetadataOffset);
    CHECK(metadata.depends_offset == GDependsOffset);
    CHECK(metadata.soft_package_references_count == GSoftPackageReferencesCount);
    CHECK(metadata.soft_package_references_offset == GSoftPackageReferencesOffset);
    CHECK(metadata.searchable_names_offset == GSearchableNamesOffset);
    CHECK(metadata.thumbnail_table_offset == GThumbnailTableOffset);
    CHECK(metadata.import_type_hierarchies_count == GImportTypeHierarchiesCount);
    CHECK(metadata.import_type_hierarchies_offset == GImportTypeHierarchiesOffset);
    CHECK(metadata.generation_count == GGenerationCount);
    CHECK(metadata.asset_registry_data_offset == GAssetRegistryDataOffset);
    CHECK(metadata.world_tile_info_data_offset == GWorldTileInfoDataOffset);
    CHECK(metadata.preload_dependency_offset == GPreloadDependencyOffset);
    CHECK(metadata.has_localization_id == (expected_localization ? 1U : 0U));
    CHECK(metadata.total_header_size == GTotalHeaderSize);
    CHECK(metadata.bulk_data_start_offset == GBulkDataStartOffset);
    CHECK(metadata.payload_toc_offset == payload_toc_offset);
    CHECK(metadata.data_resource_offset == data_resource_offset);

    uasset_package_info info{};
    CHECK(uasset_package_get_info(&handle, &info, nullptr) == UASSET_OK);
    CHECK(info.package_flags == GStoredPackageFlags);
    CHECK(info.effective_package_flags ==
          (GStoredPackageFlags & ~libuasset::package_flags::kTransientMask));
    CHECK(info.name_count == 0U && info.export_count == 0U && info.import_count == 0U);

    uasset_package_details details{};
    CHECK(uasset_package_get_details(&handle, &details, nullptr) == UASSET_OK);
    CHECK(details.package_source == GStoredPackageSource);
    CHECK(details.gatherable_text_count == 0U);
    CHECK(details.import_type_hierarchy_count == 0U);
    CHECK(details.generation_count == static_cast<std::uint32_t>(GGenerationCount));
    CHECK(details.summary_end_offset == parsed->summary_end_offset);
}

/** Verifies failure leaves the output structure byte-unchanged. */
void check_getter_errors() {
    uasset_package_summary_metadata sentinel;
    std::memset(&sentinel, GCanary, sizeof(sentinel));
    const uasset_package_summary_metadata before = sentinel;
    CHECK(uasset_package_get_summary_metadata(nullptr, &sentinel, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    uasset_package handle{};
    CHECK(uasset_package_get_summary_metadata(&handle, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    check_metadata_case(false, GHighUe4WithLocalization, true, GPayloadTocOffset,
                        GDataResourceOffset);
    check_metadata_case(true, GHighUe4WithLocalization, true, GPayloadTocOffset,
                        GDataResourceOffset);
    check_metadata_case(false, GLowUe4WithoutLocalization, false, GPayloadTocOffset,
                        GDataResourceOffset);
    check_metadata_case(true, GLowUe4WithoutLocalization, false, GPayloadTocOffset,
                        GDataResourceOffset);
    check_metadata_case(false, GHighUe4WithLocalization, true, GPopulatedPayloadTocOffset,
                        GStoredZeroDataResourceOffset);
    check_metadata_case(true, GHighUe4WithLocalization, true, GPopulatedPayloadTocOffset,
                        GStoredZeroDataResourceOffset);
    check_getter_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.summary_metadata\n");
        return 0;
    }
    std::fprintf(stderr, "%d summary metadata check(s) failed\n", GFailures);
    return 1;
}
