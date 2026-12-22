#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "c_api_internal.h"
#include "package_summary.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) { out.push_back(value); }

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    append_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFU));
    append_u32(out, static_cast<std::uint32_t>((value >> 32U) & 0xFFFFFFFFU));
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        append_u8(out, 0U);
    }
}

void append_ascii_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::string(text).size();
    append_i32(out, static_cast<std::int32_t>(length + 1U));
    for (std::size_t index = 0; index < length; ++index) {
        append_u8(out, static_cast<std::uint8_t>(text[index]));
    }
    append_u8(out, 0U);
}

constexpr std::uint32_t kChangelistHighBit = 0x80000000U;
constexpr std::uint32_t kChangelistNumber = 12740027U;
constexpr std::uint16_t kCorrectionMajor = 4U;
constexpr std::uint16_t kCorrectionMinor = 26U;

void append_engine_version(std::vector<std::uint8_t>& out, std::uint16_t major, std::uint16_t minor,
                           std::uint16_t patch, std::uint32_t changelist, const char* branch) {
    append_u16(out, major);
    append_u16(out, minor);
    append_u16(out, patch);
    append_u32(out, changelist);
    append_ascii_fstring(out, branch);
}

// Independent synthetic current-layout summary with UE4=521 and a 4.26.0
// licensee-bit changelist that triggers the historical correction.
std::vector<std::uint8_t> build_summary_bytes() {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag);
    append_i32(out, -9);
    append_i32(out, 864);
    append_i32(out, 521);  // Below the 522 correction gate.
    append_i32(out, 1018);
    append_i32(out, 0);
    append_zeros(out, 20); // SavedHash placeholder
    append_i32(out, 4096); // TotalHeaderSize
    append_i32(out, 0);    // CustomVersions.Count
    append_i32(out, 0);    // PackageName (empty FString)
    append_u32(out, 0);    // PackageFlags
    append_i32(out, 0);    // NameCount
    append_i32(out, 0);    // NameOffset
    append_i32(out, 0);    // SoftObjectPathsCount
    append_i32(out, 0);    // SoftObjectPathsOffset
    append_i32(out, 0);    // LocalizationId (empty FString, UE4 >= 516)
    append_i32(out, 0);    // GatherableTextDataCount
    append_i32(out, 0);    // GatherableTextDataOffset
    append_i32(out, 0);    // ExportCount
    append_i32(out, 0);    // ExportOffset
    append_i32(out, 0);    // ImportCount
    append_i32(out, 0);    // ImportOffset
    append_i32(out, 0);    // CellExportCount
    append_i32(out, 0);    // CellExportOffset
    append_i32(out, 0);    // CellImportCount
    append_i32(out, 0);    // CellImportOffset
    append_i32(out, 0);    // MetaDataOffset
    append_i32(out, 0);    // DependsOffset
    append_i32(out, 0);    // SoftPackageReferencesCount
    append_i32(out, 0);    // SoftPackageReferencesOffset
    append_i32(out, 0);    // SearchableNamesOffset
    append_i32(out, 0);    // ThumbnailTableOffset
    append_i32(out, 0);    // ImportTypeHierarchiesCount
    append_i32(out, 0);    // ImportTypeHierarchiesOffset
    append_zeros(out, 16); // PersistentGuid
    append_i32(out, 0);    // GenerationCount
    append_engine_version(out, kCorrectionMajor, kCorrectionMinor, 0,
                          kChangelistHighBit | kChangelistNumber, "+++UE4+Release-4.26");
    append_engine_version(out, kCorrectionMajor, kCorrectionMinor, 0,
                          kChangelistHighBit | kChangelistNumber, "+++UE4+Release-4.26");
    append_u32(out, 0); // CompressionFlags
    append_i32(out, 0); // CompressedChunks count
    append_u32(out, 0); // PackageSource
    append_i32(out, 0); // AdditionalPackagesToCook count
    append_i32(out, 0); // AssetRegistryDataOffset
    append_i64(out, 0); // BulkDataStartOffset
    append_i32(out, 0); // WorldTileInfoDataOffset
    append_i32(out, 0); // ChunkIDs count
    append_i32(out, -1); // PreloadDependencyCount
    append_i32(out, 0);  // PreloadDependencyOffset
    append_i32(out, 0);  // NamesReferencedFromExportDataCount
    append_i64(out, -1); // PayloadTocOffset
    append_i32(out, -1); // DataResourceOffset
    return out;
}

void test_raw_engine_version_exposure() {
    const std::vector<std::uint8_t> bytes = build_summary_bytes();
    libuasset::BinaryReader reader(bytes);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::PackageSummary> parsed =
        libuasset::read_package_summary(reader, limits, libuasset::SummaryReadOptions{});
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK(parsed->versions.ue4 == 521);
    CHECK(parsed->saved_by_engine_version.changelist == kChangelistNumber);
    CHECK(!parsed->saved_by_engine_version.is_licensee_build());
    CHECK(parsed->raw_saved_by_engine_version.changelist ==
          (kChangelistHighBit | kChangelistNumber));
    CHECK(parsed->raw_saved_by_engine_version.is_licensee_build());
    CHECK(parsed->raw_compatible_with_engine_version.changelist ==
          (kChangelistHighBit | kChangelistNumber));

    lu_package handle{};
    handle.package.summary = *parsed;

    for (const lu_engine_version_kind kind :
         {LU_ENGINE_VERSION_SAVED, LU_ENGINE_VERSION_RAW_SAVED,
          LU_ENGINE_VERSION_COMPATIBLE, LU_ENGINE_VERSION_RAW_COMPATIBLE}) {
        lu_engine_version_info info{};
        lu_string branch{};
        lu_error error{};
        CHECK(lu_package_get_engine_version(&handle, kind, &info, &branch, &error) == LU_OK);
        const bool raw =
            kind == LU_ENGINE_VERSION_RAW_SAVED || kind == LU_ENGINE_VERSION_RAW_COMPATIBLE;
        CHECK(info.struct_size == sizeof(lu_engine_version_info));
        CHECK(info.present == 1U);
        CHECK(info.major == kCorrectionMajor);
        CHECK(info.minor == kCorrectionMinor);
        CHECK(info.patch == 0U);
        if (raw) {
            CHECK(info.is_licensee_build == 1U);
            CHECK(info.changelist == (kChangelistHighBit | kChangelistNumber));
            CHECK(info.changelist_number == kChangelistNumber);
        } else {
            CHECK(info.is_licensee_build == 0U);
            CHECK(info.changelist == kChangelistNumber);
            CHECK(info.changelist_number == kChangelistNumber);
        }
        CHECK(branch.data != nullptr &&
              std::string(branch.data, branch.length) == "+++UE4+Release-4.26");
        lu_string_release(&branch);
    }
}

void test_version_error_structured_fields() {
    std::vector<std::uint8_t> bytes = build_summary_bytes();
    // FileVersionUE4 at offset 12 in the documented summary prefix.
    bytes[12] = 213U;
    bytes[13] = 0U;
    bytes[14] = 0U;
    bytes[15] = 0U;
    libuasset::BinaryReader reader(bytes);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::PackageSummary> parsed =
        libuasset::read_package_summary(reader, limits, libuasset::SummaryReadOptions{});
    CHECK(!parsed.has_value());
    if (!parsed) {
        CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_version);
        CHECK(parsed.error().path == "summary.FileVersionUE4");
        CHECK(parsed.error().limit == "minimum=214");
        CHECK(parsed.error().no_output);
        CHECK(parsed.error().has_offset);
        CHECK(parsed.error().offset == 12U);
    }
}

} // namespace

int main() {
    test_raw_engine_version_exposure();
    test_version_error_structured_fields();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_engine_version\n";
        return 0;
    }
    std::cerr << GFailures << " package engine version check(s) failed\n";
    return 1;
}
