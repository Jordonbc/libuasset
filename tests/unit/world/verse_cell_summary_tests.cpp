// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/world/verse_cells.h>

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
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::int32_t GBeforeVerseCellsUe5 = libuasset::ue5_version::kVerseCells - 1;
constexpr std::int32_t GVerseCellsUe5 = libuasset::ue5_version::kVerseCells;
constexpr std::int32_t GCurrentUe5 = libuasset::kCurrentUE5Version;
constexpr std::int32_t GTotalHeaderSize = 4096;
constexpr std::int32_t GCellOffsetValue = 1024;
constexpr std::int32_t GCellImportOffsetValue = 1088;
constexpr std::uint64_t GFileSize = 4096U;
constexpr std::size_t GSavedHashSize = 20U;
constexpr std::size_t GGuidSize = 16U;
constexpr std::size_t GEngineVersionEmptySize = 14U;
constexpr std::uint64_t GCellExportCountFieldOffset = 104U;
constexpr std::uint64_t GCellImportCountFieldOffset = 112U;

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    }
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    if (swapped) {
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(
                static_cast<std::uint8_t>((value >> static_cast<unsigned>(shift)) & 0xFFU));
        }
    } else {
        for (unsigned shift = 0U; shift < 64U; shift += 8U) {
            out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
        }
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped) {
    append_u64(out, static_cast<std::uint64_t>(value), swapped);
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    out.insert(out.end(), count, 0U);
}

void append_empty_engine_version(std::vector<std::uint8_t>& out, bool swapped) {
    append_u16(out, 0U, swapped);
    append_u16(out, 0U, swapped);
    append_u16(out, 0U, swapped);
    append_u32(out, 0U, swapped);
    append_i32(out, 0, swapped);
    CHECK(out.size() >= GEngineVersionEmptySize);
}

std::vector<std::uint8_t> build_summary(bool swapped, std::int32_t ue5, std::int32_t export_count,
                                        std::int32_t export_offset, std::int32_t import_count,
                                        std::int32_t import_offset) {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag, swapped);
    append_i32(out, libuasset::kCurrentLegacyFileVersion, swapped);
    append_i32(out, libuasset::kLegacyUE3VersionCurrent, swapped);
    append_i32(out, libuasset::kCurrentUE4Version, swapped);
    append_i32(out, ue5, swapped);
    append_i32(out, libuasset::kCurrentLicenseeVersion, swapped);

    const bool saved_hash_gate = ue5 >= libuasset::ue5_version::kPackageSavedHash;
    if (saved_hash_gate) {
        append_zeros(out, GSavedHashSize);
        append_i32(out, GTotalHeaderSize, swapped);
    }
    append_i32(out, 0, swapped); // CustomVersions.Count
    if (!saved_hash_gate) {
        append_i32(out, GTotalHeaderSize, swapped);
    }
    append_i32(out, 0, swapped);  // PackageName empty FString
    append_u32(out, 0U, swapped); // PackageFlags
    append_i32(out, 0, swapped);  // NameCount
    append_i32(out, 0, swapped);  // NameOffset
    if (ue5 >= libuasset::ue5_version::kAddSoftObjectPathList) {
        append_i32(out, 0, swapped); // SoftObjectPathsCount
        append_i32(out, 0, swapped); // SoftObjectPathsOffset
    }
    append_i32(out, 0, swapped); // LocalizationId empty FString
    append_i32(out, 0, swapped); // GatherableTextDataCount
    append_i32(out, 0, swapped); // GatherableTextDataOffset
    append_i32(out, 0, swapped); // ExportCount
    append_i32(out, 0, swapped); // ExportOffset
    append_i32(out, 0, swapped); // ImportCount
    append_i32(out, 0, swapped); // ImportOffset
    if (ue5 >= libuasset::ue5_version::kVerseCells) {
        append_i32(out, export_count, swapped);
        append_i32(out, export_offset, swapped);
        append_i32(out, import_count, swapped);
        append_i32(out, import_offset, swapped);
    }
    if (ue5 >= libuasset::ue5_version::kMetadataSerializationOffset) {
        append_i32(out, 0, swapped); // MetaDataOffset
    }
    append_i32(out, 0, swapped); // DependsOffset
    append_i32(out, 0, swapped); // SoftPackageReferencesCount
    append_i32(out, 0, swapped); // SoftPackageReferencesOffset
    append_i32(out, 0, swapped); // SearchableNamesOffset
    append_i32(out, 0, swapped); // ThumbnailTableOffset
    if (ue5 >= libuasset::ue5_version::kImportTypeHierarchies) {
        append_i32(out, 0, swapped); // ImportTypeHierarchiesCount
        append_i32(out, 0, swapped); // ImportTypeHierarchiesOffset
    }
    if (!saved_hash_gate) {
        append_zeros(out, GGuidSize); // Legacy Guid
    }
    append_zeros(out, GGuidSize);              // PersistentGuid
    append_i32(out, 0, swapped);               // GenerationCount
    append_empty_engine_version(out, swapped); // SavedByEngineVersion
    append_empty_engine_version(out, swapped); // CompatibleWithEngineVersion
    append_u32(out, 0U, swapped);              // CompressionFlags
    append_i32(out, 0, swapped);               // CompressedChunks count
    append_u32(out, 0U, swapped);              // PackageSource
    append_i32(out, 0, swapped);               // AdditionalPackagesToCook count
    append_i32(out, 0, swapped);               // AssetRegistryDataOffset
    append_u64(out, 0U, swapped);              // BulkDataStartOffset
    append_i32(out, 0, swapped);               // WorldTileInfoDataOffset
    append_i32(out, 0, swapped);               // ChunkIDs count
    append_i32(out, -1, swapped);              // PreloadDependencyCount
    append_i32(out, 0, swapped);               // PreloadDependencyOffset
    append_i32(out, 0, swapped);               // NamesReferencedFromExportDataCount
    append_i64(out, -1, swapped);              // PayloadTocOffset
    append_i32(out, -1, swapped);              // DataResourceOffset
    if (out.size() < static_cast<std::size_t>(GTotalHeaderSize)) {
        out.resize(static_cast<std::size_t>(GTotalHeaderSize), 0U);
    }
    return out;
}

libuasset::ValueResult<libuasset::PackageSummary>
parse_summary(const std::vector<std::uint8_t>& bytes, bool swapped) {
    libuasset::BinaryReader reader(bytes, swapped);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

libuasset::Status validate_summary(const libuasset::PackageSummary& summary) {
    libuasset::Diagnostics diagnostics;
    return libuasset::validate_package_summary(summary, GFileSize, libuasset::ParseLimits{},
                                               diagnostics);
}

void check_accepted_summary(bool swapped, std::int32_t ue5, std::int32_t export_offset,
                            std::int32_t import_offset, std::uint8_t expected_present) {
    const std::vector<std::uint8_t> bytes =
        build_summary(swapped, ue5, 0, export_offset, 0, import_offset);
    const libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes, swapped);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK(validate_summary(*parsed).has_value());

    uasset_package handle{};
    handle.package.summary = *parsed;
    uasset_verse_cell_summary_info info;
    std::memset(&info, 0x5A, sizeof(info));
    CHECK(uasset_package_get_verse_cell_summary(&handle, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.present == expected_present);
    CHECK(info.reserved[0] == 0U && info.reserved[1] == 0U && info.reserved[2] == 0U);
    CHECK(info.cell_export_count == 0);
    CHECK(info.cell_export_offset == (expected_present != 0U ? export_offset : 0));
    CHECK(info.cell_import_count == 0);
    CHECK(info.cell_import_offset == (expected_present != 0U ? import_offset : 0));

    uasset_package_details details{};
    CHECK(uasset_package_get_details(&handle, &details, nullptr) == UASSET_OK);
    CHECK(details.cell_export_count == 0);
    CHECK(details.cell_import_count == 0);
    CHECK(details.cell_export_offset ==
          static_cast<std::uint64_t>(expected_present != 0U ? export_offset : 0));
    CHECK(details.cell_import_offset ==
          static_cast<std::uint64_t>(expected_present != 0U ? import_offset : 0));
}

void check_nonzero_rejected(bool swapped) {
    {
        const std::vector<std::uint8_t> bytes = build_summary(swapped, GCurrentUe5, 1, 0, 0, 0);
        const libuasset::ValueResult<libuasset::PackageSummary> parsed =
            parse_summary(bytes, swapped);
        CHECK(parsed.has_value());
        if (!parsed) {
            return;
        }
        const libuasset::Status status = validate_summary(*parsed);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::unsupported_operation);
            CHECK(status.error().message.find("Non-empty Verse cell") != std::string::npos);
            CHECK(status.error().path == "summary.CellExportCount");
            CHECK(status.error().limit == "count=0");
            CHECK(status.error().has_offset &&
                  status.error().offset == GCellExportCountFieldOffset);
            CHECK(status.error().no_output);
        }
    }
    {
        const std::vector<std::uint8_t> bytes = build_summary(swapped, GCurrentUe5, 0, 0, 1, 0);
        const libuasset::ValueResult<libuasset::PackageSummary> parsed =
            parse_summary(bytes, swapped);
        CHECK(parsed.has_value());
        if (!parsed) {
            return;
        }
        const libuasset::Status status = validate_summary(*parsed);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::unsupported_operation);
            CHECK(status.error().path == "summary.CellImportCount");
            CHECK(status.error().limit == "count=0");
            CHECK(status.error().has_offset &&
                  status.error().offset == GCellImportCountFieldOffset);
            CHECK(status.error().no_output);
        }
    }
    {
        const std::vector<std::uint8_t> bytes = build_summary(swapped, GCurrentUe5, -1, 0, 0, 0);
        const libuasset::ValueResult<libuasset::PackageSummary> parsed =
            parse_summary(bytes, swapped);
        CHECK(parsed.has_value());
        if (!parsed) {
            return;
        }
        const libuasset::Status status = validate_summary(*parsed);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        const std::vector<std::uint8_t> bytes = build_summary(swapped, GCurrentUe5, 0, -1, 0, 0);
        const libuasset::ValueResult<libuasset::PackageSummary> parsed =
            parse_summary(bytes, swapped);
        CHECK(parsed.has_value());
        if (!parsed) {
            return;
        }
        const libuasset::Status status = validate_summary(*parsed);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
}

void check_getter_errors() {
    uasset_verse_cell_summary_info sentinel;
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    const uasset_verse_cell_summary_info before = sentinel;
    CHECK(uasset_package_get_verse_cell_summary(nullptr, &sentinel, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
    uasset_package handle{};
    CHECK(uasset_package_get_verse_cell_summary(&handle, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        check_accepted_summary(swapped, GBeforeVerseCellsUe5, 0, 0, 0U);
        check_accepted_summary(swapped, GVerseCellsUe5, GCellOffsetValue, GCellImportOffsetValue,
                               1U);
        check_accepted_summary(swapped, GCurrentUe5, 0, 0, 1U);
        check_accepted_summary(swapped, GCurrentUe5, GCellOffsetValue, GCellImportOffsetValue, 1U);
        check_nonzero_rejected(swapped);
    }
    check_getter_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.verse_cell_summary\n");
        return 0;
    }
    std::fprintf(stderr, "%d Verse cell summary check(s) failed\n", GFailures);
    return 1;
}
