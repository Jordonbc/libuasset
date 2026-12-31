// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/binary_primitives.h>
#include <libuasset/advanced/package/metadata_views.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package_summary.h"
#include "package/package_writer.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::int32_t kLegacyFileVersion = -9;
constexpr std::int32_t kLegacyUe3Version = 864;
constexpr std::int32_t kPreCorrectionUe4 = 521;
constexpr std::int32_t kCorrectionGateUe4 = 522;
constexpr std::int32_t kCurrentUe5Version = 1018;
constexpr std::int32_t kDefaultTotalHeaderSize = 4096;
constexpr std::int32_t kBelowOldestUe4 = 213;
constexpr std::size_t kSavedHashSize = 20;
constexpr std::size_t kGuidSize = 16;
constexpr std::int32_t kAbsentSentinel = -1;
constexpr std::int32_t kLegacyVersionWithoutTextureAllocations = -7;
constexpr std::int32_t kPreCompatibleGateUe4 = 400;
constexpr std::int32_t kPreEngineVersionGateUe4 = 335;
constexpr std::size_t kUe4VersionFieldOffset = 12;
constexpr std::uint32_t kChangelistHighBit = 0x80000000U;
constexpr std::uint32_t kChangelistNumberMask = 0x7FFFFFFFU;
constexpr std::uint32_t kChangelistNumber = 12740027U;
constexpr std::uint32_t kChangelistBelowThreshold = 12740026U;
constexpr std::uint16_t kCorrectionMajor = 4U;
constexpr std::uint16_t kCorrectionMinor = 26U;
constexpr std::uint16_t kMismatchedMinor = 27U;
constexpr std::uint16_t kMismatchedMajor = 3U;
constexpr std::uint16_t kPatchNonZero = 1U;
constexpr std::uint16_t kFallbackMajor = 5U;
constexpr std::uint16_t kFallbackMinor = 6U;
constexpr std::uint16_t kFallbackPatch = 7U;
constexpr std::uint32_t kFallbackChangelist = 234567U;
constexpr std::uint32_t kLegacyChangelist = 123456U;
constexpr std::uint8_t kTrailingByte = 0xEEU;
constexpr std::uint32_t kDecodeChangelist = 0x2AU;
constexpr std::uint16_t kDecodeMajor = 5U;
constexpr std::uint16_t kDecodeMinor = 9U;
constexpr std::uint16_t kDecodePatch = 1U;

constexpr const char* kCorrectionBranch = "+++UE4+Release-4.26";
constexpr const char16_t kWideBranch[] = u"+++UE4+Release-4.26-\u00E9\u4E2D";
constexpr const char* kWideBranchUtf8 = "+++UE4+Release-4.26-\xC3\xA9\xE4\xB8\xAD";
constexpr const char16_t kFallbackBranchWide[] = u"+++UE5+Release-5.6-\u00E9";
constexpr const char* kFallbackBranchUtf8 = "+++UE5+Release-5.6-\xC3\xA9";

/** Appends one byte to a synthetic wire buffer. */
void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

/** Appends a 16-bit integer in the requested package byte order. */
void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped = false) {
    if (swapped) {
        append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
        return;
    }
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

/** Appends a 32-bit integer in the requested package byte order. */
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped = false) {
    if (swapped) {
        append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
        return;
    }
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

/** Appends a signed 32-bit integer in the requested package byte order. */
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped = false) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends a 64-bit integer in the requested package byte order. */
void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped = false) {
    for (unsigned int index = 0U; index < 8U; ++index) {
        const unsigned int shift = (swapped ? (7U - index) : index) * 8U;
        append_u8(out, static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a signed 64-bit integer in the requested package byte order. */
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value, bool swapped = false) {
    append_u64(out, static_cast<std::uint64_t>(value), swapped);
}

/** Appends a run of zero bytes. */
void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        append_u8(out, 0U);
    }
}

/** Appends an ANSI FString (zero-length when empty). */
void append_ascii_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::string_view value(text);
    if (value.empty()) {
        append_i32(out, 0, swapped);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(value.size() + 1U), swapped);
    for (char character : value) {
        append_u8(out, static_cast<std::uint8_t>(static_cast<unsigned char>(character)));
    }
    append_u8(out, 0U);
}

/** Appends a UTF-16 FString using the negative-length wire encoding. */
void append_utf16_fstring(std::vector<std::uint8_t>& out, const char16_t* text, bool swapped) {
    const std::u16string_view value(text);
    if (value.empty()) {
        append_i32(out, 0, swapped);
        return;
    }
    append_i32(out, -static_cast<std::int32_t>(value.size() + 1U), swapped);
    for (char16_t unit : value) {
        append_u16(out, static_cast<std::uint16_t>(unit), swapped);
    }
    append_u16(out, 0U, swapped);
}

/** Wire values for one synthetic FEngineVersion field. */
struct EngineVersionSpec {
    /** Major version. */
    std::uint16_t major = 0;
    /** Minor version. */
    std::uint16_t minor = 0;
    /** Patch version. */
    std::uint16_t patch = 0;
    /** Stored 32-bit changelist including any licensee flag. */
    std::uint32_t changelist = 0;
    /** ANSI branch text; ignored when utf16_branch is non-null. */
    const char* ansi_branch = "";
    /** UTF-16 branch text, or null to use ansi_branch. */
    const char16_t* utf16_branch = nullptr;
};

/** Appends an FEngineVersion record per 01 section 6.2. */
void append_engine_version(std::vector<std::uint8_t>& out, const EngineVersionSpec& version,
                           bool swapped) {
    append_u16(out, version.major, swapped);
    append_u16(out, version.minor, swapped);
    append_u16(out, version.patch, swapped);
    append_u32(out, version.changelist, swapped);
    if (version.utf16_branch != nullptr) {
        append_utf16_fstring(out, version.utf16_branch, swapped);
    } else {
        append_ascii_fstring(out, version.ansi_branch, swapped);
    }
}

/** Encodes a standalone FEngineVersion value in the requested byte order. */
std::vector<std::uint8_t> encode_engine_version(const EngineVersionSpec& version, bool swapped) {
    std::vector<std::uint8_t> out;
    append_engine_version(out, version, swapped);
    return out;
}

/** Builds an independently encoded current-layout summary for the given versions. */
std::vector<std::uint8_t> build_summary_bytes(bool swapped, std::int32_t ue4,
                                              const EngineVersionSpec& saved,
                                              const EngineVersionSpec& compatible) {
    std::vector<std::uint8_t> out;
    append_u32(out, libuasset::kPackageFileTag, swapped);
    append_i32(out, kLegacyFileVersion, swapped);
    append_i32(out, kLegacyUe3Version, swapped);
    append_i32(out, ue4, swapped);
    append_i32(out, kCurrentUe5Version, swapped);
    append_i32(out, 0, swapped);                       // FileVersionLicenseeUE
    append_zeros(out, kSavedHashSize);                 // SavedHash placeholder
    const std::size_t total_header_field = out.size();
    append_i32(out, kDefaultTotalHeaderSize, swapped); // TotalHeaderSize patched below.
    append_i32(out, 0, swapped);                       // CustomVersions.Count
    append_i32(out, 0, swapped);                       // PackageName (empty FString)
    append_u32(out, 0U, swapped);                      // PackageFlags
    append_i32(out, 0, swapped);                       // NameCount
    append_i32(out, 0, swapped);                       // NameOffset
    append_i32(out, 0, swapped);                       // SoftObjectPathsCount
    append_i32(out, 0, swapped);                       // SoftObjectPathsOffset
    append_i32(out, 0, swapped);                       // LocalizationId (empty FString)
    append_i32(out, 0, swapped);                       // GatherableTextDataCount
    append_i32(out, 0, swapped);                       // GatherableTextDataOffset
    append_i32(out, 0, swapped);                       // ExportCount
    append_i32(out, 0, swapped);                       // ExportOffset
    append_i32(out, 0, swapped);                       // ImportCount
    append_i32(out, 0, swapped);                       // ImportOffset
    append_i32(out, 0, swapped);                       // CellExportCount
    append_i32(out, 0, swapped);                       // CellExportOffset
    append_i32(out, 0, swapped);                       // CellImportCount
    append_i32(out, 0, swapped);                       // CellImportOffset
    append_i32(out, 0, swapped);                       // MetaDataOffset
    append_i32(out, 0, swapped);                       // DependsOffset
    append_i32(out, 0, swapped);                       // SoftPackageReferencesCount
    append_i32(out, 0, swapped);                       // SoftPackageReferencesOffset
    append_i32(out, 0, swapped);                       // SearchableNamesOffset
    append_i32(out, 0, swapped);                       // ThumbnailTableOffset
    append_i32(out, 0, swapped);                       // ImportTypeHierarchiesCount
    append_i32(out, 0, swapped);                       // ImportTypeHierarchiesOffset
    append_zeros(out, kGuidSize);                      // PersistentGuid
    append_i32(out, 0, swapped);                       // GenerationCount
    append_engine_version(out, saved, swapped);
    append_engine_version(out, compatible, swapped);
    append_u32(out, 0U, swapped);              // CompressionFlags
    append_i32(out, 0, swapped);               // CompressedChunks count
    append_u32(out, 0U, swapped);              // PackageSource
    append_i32(out, 0, swapped);               // AdditionalPackagesToCook count
    append_i32(out, 0, swapped);               // AssetRegistryDataOffset
    append_i64(out, 0, swapped);               // BulkDataStartOffset
    append_i32(out, 0, swapped);               // WorldTileInfoDataOffset
    append_i32(out, 0, swapped);               // ChunkIDs count
    append_i32(out, kAbsentSentinel, swapped); // PreloadDependencyCount
    append_i32(out, 0, swapped);               // PreloadDependencyOffset
    append_i32(out, 0, swapped);               // NamesReferencedFromExportDataCount
    append_i64(out, kAbsentSentinel, swapped); // PayloadTocOffset
    append_i32(out, kAbsentSentinel, swapped); // DataResourceOffset
    const std::uint32_t summary_size = static_cast<std::uint32_t>(out.size());
    for (std::size_t index = 0U; index < 4U; ++index) {
        const unsigned shift =
            swapped ? static_cast<unsigned>(3U - index) * 8U : static_cast<unsigned>(index) * 8U;
        out[total_header_field + index] =
            static_cast<std::uint8_t>((summary_size >> shift) & 0xFFU);
    }
    return out;
}

/** Returns the baseline correction-triggering engine version specification. */
EngineVersionSpec baseline_correction_spec() {
    EngineVersionSpec spec;
    spec.major = kCorrectionMajor;
    spec.minor = kCorrectionMinor;
    spec.patch = 0U;
    spec.changelist = kChangelistHighBit | kChangelistNumber;
    spec.ansi_branch = kCorrectionBranch;
    return spec;
}

/** Builds the original current-layout correction test summary. */
std::vector<std::uint8_t> build_summary_bytes() {
    const EngineVersionSpec spec = baseline_correction_spec();
    return build_summary_bytes(false, kPreCorrectionUe4, spec, spec);
}

/** Parses one independent summary byte stream. */
libuasset::ValueResult<libuasset::PackageSummary>
parse_summary(const std::vector<std::uint8_t>& bytes) {
    libuasset::BinaryReader reader(bytes);
    return libuasset::read_package_summary(reader, libuasset::ParseLimits{},
                                           libuasset::SummaryReadOptions{});
}

/** Serializes a parsed summary back to independent bytes. */
std::vector<std::uint8_t> write_summary_bytes(const libuasset::PackageSummary& summary) {
    libuasset::BinaryWriter writer(summary.byte_swapped);
    const libuasset::Status status = libuasset::write_package_summary(writer, summary);
    CHECK(status.has_value());
    return writer.bytes();
}

/** Takes ownership of a uasset_string payload as std::string and releases it. */
std::string take_uasset_string(uasset_string& value) {
    std::string text;
    if (value.data != nullptr) {
        text.assign(value.data, value.length);
    }
    uasset_string_release(&value);
    return text;
}

/** Checks that a branch view is absent/empty. */
void check_empty_branch_view(const uasset_package* package, uasset_engine_version_kind kind) {
    uasset_fstring_view view{};
    uasset_error error{};
    CHECK(uasset_package_get_engine_version_branch_view(package, kind, &view, &error) == UASSET_OK);
    CHECK(view.form == UASSET_FSTRING_EMPTY);
    CHECK(view.units == 0U);
    CHECK(view.ansi == nullptr);
    CHECK(view.utf16 == nullptr);
}

/** Checks that a branch view is a UTF-16 view matching expected code units. */
void check_utf16_branch_view(const uasset_package* package, uasset_engine_version_kind kind,
                             const char16_t* expected) {
    uasset_fstring_view view{};
    uasset_error error{};
    CHECK(uasset_package_get_engine_version_branch_view(package, kind, &view, &error) == UASSET_OK);
    const std::u16string_view text(expected);
    CHECK(view.form == UASSET_FSTRING_UTF16);
    CHECK(view.ansi == nullptr);
    CHECK(view.units == text.size());
    if (view.form == UASSET_FSTRING_UTF16 && view.utf16 != nullptr) {
        for (std::size_t index = 0U; index < text.size(); ++index) {
            CHECK(view.utf16[index] == static_cast<std::uint16_t>(text[index]));
        }
    }
}

/** Checks that a branch view is an ANSI byte view matching expected UTF-8 bytes. */
void check_ansi_branch_view(const uasset_package* package, uasset_engine_version_kind kind,
                            const char* expected) {
    uasset_fstring_view view{};
    uasset_error error{};
    CHECK(uasset_package_get_engine_version_branch_view(package, kind, &view, &error) == UASSET_OK);
    const std::string_view text(expected);
    CHECK(view.form == UASSET_FSTRING_ANSI);
    CHECK(view.utf16 == nullptr);
    CHECK(view.units == text.size());
    if (view.form == UASSET_FSTRING_ANSI && view.ansi != nullptr) {
        const std::string_view actual(reinterpret_cast<const char*>(view.ansi), view.units);
        CHECK(actual == text);
    }
}

/** Checks public engine-version info for one kind. */
void check_public_engine_version(const uasset_package* package, uasset_engine_version_kind kind,
                                 std::uint16_t major, std::uint16_t minor, std::uint16_t patch,
                                 std::uint32_t changelist, const char* expected_branch) {
    uasset_engine_version_info info{};
    uasset_string branch{};
    uasset_error error{};
    CHECK(uasset_package_get_engine_version(const_cast<uasset_package*>(package), kind, &info,
                                            &branch, &error) == UASSET_OK);
    CHECK(info.struct_size == sizeof(uasset_engine_version_info));
    CHECK(info.present == 1U);
    CHECK(info.major == major);
    CHECK(info.minor == minor);
    CHECK(info.patch == patch);
    CHECK(info.changelist == changelist);
    CHECK(info.changelist_number == (changelist & kChangelistNumberMask));
    CHECK((info.is_licensee_build != 0U) == ((changelist & kChangelistHighBit) != 0U));
    CHECK(take_uasset_string(branch) == expected_branch);
}

/** Checks that public raw accessors are absent for derived/legacy versions. */
void check_absent_raw_engine_version(const uasset_package* package,
                                     uasset_engine_version_kind kind) {
    uasset_engine_version_info info{};
    uasset_string branch{};
    uasset_error error{};
    CHECK(uasset_package_get_engine_version(const_cast<uasset_package*>(package), kind, &info,
                                            &branch, &error) == UASSET_OK);
    CHECK(info.struct_size == sizeof(uasset_engine_version_info));
    CHECK(info.present == 0U);
    CHECK(info.major == 0U);
    CHECK(info.minor == 0U);
    CHECK(info.patch == 0U);
    CHECK(info.changelist == 0U);
    CHECK(info.changelist_number == 0U);
    CHECK(info.is_licensee_build == 0U);
    CHECK(take_uasset_string(branch).empty());
    check_empty_branch_view(package, kind);
}

/** Verifies raw exposure of the baseline 4.26 licensee correction. */
void test_raw_engine_version_exposure() {
    const std::vector<std::uint8_t> bytes = build_summary_bytes();
    libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    CHECK(parsed->versions.ue4 == kPreCorrectionUe4);
    CHECK(parsed->saved_by_engine_version.changelist == kChangelistNumber);
    CHECK(!parsed->saved_by_engine_version.is_licensee_build());
    CHECK(parsed->raw_saved_by_engine_version.changelist ==
          (kChangelistHighBit | kChangelistNumber));
    CHECK(parsed->raw_saved_by_engine_version.is_licensee_build());
    CHECK(parsed->raw_compatible_with_engine_version.changelist ==
          (kChangelistHighBit | kChangelistNumber));

    uasset_package handle{};
    handle.package.summary = *parsed;

    for (const uasset_engine_version_kind kind :
         {UASSET_ENGINE_VERSION_SAVED, UASSET_ENGINE_VERSION_RAW_SAVED,
          UASSET_ENGINE_VERSION_COMPATIBLE, UASSET_ENGINE_VERSION_RAW_COMPATIBLE}) {
        uasset_engine_version_info info{};
        uasset_string branch{};
        uasset_error error{};
        CHECK(uasset_package_get_engine_version(&handle, kind, &info, &branch, &error) ==
              UASSET_OK);
        const bool raw =
            kind == UASSET_ENGINE_VERSION_RAW_SAVED || kind == UASSET_ENGINE_VERSION_RAW_COMPATIBLE;
        CHECK(info.struct_size == sizeof(uasset_engine_version_info));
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
        CHECK(take_uasset_string(branch) == kCorrectionBranch);
    }
}

/** Verifies correction boundaries plus UTF-16/UTF-8 branch preservation. */
void test_correction_boundaries_and_branch_preservation() {
    struct CorrectionCase {
        std::int32_t ue4;
        std::uint16_t major;
        std::uint16_t minor;
        std::uint16_t patch;
        std::uint32_t changelist;
        bool expect_corrected;
    };
    const CorrectionCase cases[] = {
        {kPreCorrectionUe4, kCorrectionMajor, kCorrectionMinor, 0U,
         kChangelistHighBit | kChangelistNumber, true},
        {kCorrectionGateUe4, kCorrectionMajor, kCorrectionMinor, 0U,
         kChangelistHighBit | kChangelistNumber, false},
        {kPreCorrectionUe4, kCorrectionMajor, kCorrectionMinor, kPatchNonZero,
         kChangelistHighBit | kChangelistNumber, false},
        {kPreCorrectionUe4, kCorrectionMajor, kMismatchedMinor, 0U,
         kChangelistHighBit | kChangelistNumber, false},
        {kPreCorrectionUe4, kMismatchedMajor, kCorrectionMinor, 0U,
         kChangelistHighBit | kChangelistNumber, false},
        {kPreCorrectionUe4, kCorrectionMajor, kCorrectionMinor, 0U,
         kChangelistHighBit | kChangelistBelowThreshold, false},
        {kPreCorrectionUe4, kCorrectionMajor, kCorrectionMinor, 0U, kChangelistNumber, false},
    };

    for (const bool swapped : {false, true}) {
        for (const CorrectionCase& test_case : cases) {
            EngineVersionSpec saved;
            saved.major = test_case.major;
            saved.minor = test_case.minor;
            saved.patch = test_case.patch;
            saved.changelist = test_case.changelist;
            saved.utf16_branch = kWideBranch;
            EngineVersionSpec compatible = saved;
            compatible.utf16_branch = nullptr;
            compatible.ansi_branch = kWideBranchUtf8;

            const std::vector<std::uint8_t> original =
                build_summary_bytes(swapped, test_case.ue4, saved, compatible);
            libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(original);
            CHECK(parsed.has_value());
            if (!parsed) {
                continue;
            }
            const std::uint32_t expected_changelist =
                test_case.expect_corrected ? (test_case.changelist & kChangelistNumberMask)
                                           : test_case.changelist;
            CHECK(parsed->saved_by_engine_version.changelist == expected_changelist);
            CHECK(parsed->compatible_with_engine_version.changelist == expected_changelist);
            CHECK(parsed->saved_by_engine_version.branch.encoding ==
                  libuasset::FString::Encoding::utf16);
            CHECK(parsed->compatible_with_engine_version.branch.encoding ==
                  libuasset::FString::Encoding::ansi);
            CHECK(parsed->saved_by_engine_version.branch.to_utf8() == kWideBranchUtf8);
            CHECK(parsed->compatible_with_engine_version.branch.to_utf8() == kWideBranchUtf8);
            CHECK(parsed->has_raw_saved_by_engine_version);
            CHECK(parsed->raw_saved_by_engine_version.changelist == test_case.changelist);
            CHECK(parsed->raw_saved_by_engine_version.branch.to_utf8() == kWideBranchUtf8);
            CHECK(parsed->has_raw_compatible_with_engine_version);
            CHECK(parsed->raw_compatible_with_engine_version.changelist == test_case.changelist);
            CHECK(parsed->raw_compatible_with_engine_version.branch.to_utf8() == kWideBranchUtf8);
            CHECK(write_summary_bytes(*parsed) == original);

            uasset_package handle{};
            handle.package.summary = *parsed;
            check_public_engine_version(&handle, UASSET_ENGINE_VERSION_SAVED, test_case.major,
                                        test_case.minor, test_case.patch, expected_changelist,
                                        kWideBranchUtf8);
            check_public_engine_version(&handle, UASSET_ENGINE_VERSION_COMPATIBLE, test_case.major,
                                        test_case.minor, test_case.patch, expected_changelist,
                                        kWideBranchUtf8);
            check_public_engine_version(&handle, UASSET_ENGINE_VERSION_RAW_SAVED, test_case.major,
                                        test_case.minor, test_case.patch, test_case.changelist,
                                        kWideBranchUtf8);
            check_public_engine_version(&handle, UASSET_ENGINE_VERSION_RAW_COMPATIBLE,
                                        test_case.major, test_case.minor, test_case.patch,
                                        test_case.changelist, kWideBranchUtf8);
            check_utf16_branch_view(&handle, UASSET_ENGINE_VERSION_SAVED, kWideBranch);
            check_ansi_branch_view(&handle, UASSET_ENGINE_VERSION_COMPATIBLE, kWideBranchUtf8);
            check_utf16_branch_view(&handle, UASSET_ENGINE_VERSION_RAW_SAVED, kWideBranch);
            check_ansi_branch_view(&handle, UASSET_ENGINE_VERSION_RAW_COMPATIBLE, kWideBranchUtf8);
        }
    }
}

/** Verifies public binary FEngineVersion decoding for wide and UTF-8 branches. */
void test_engine_version_decode_branches() {
    for (const bool swapped : {false, true}) {
        for (const bool wide : {false, true}) {
            EngineVersionSpec spec;
            spec.major = kDecodeMajor;
            spec.minor = kDecodeMinor;
            spec.patch = kDecodePatch;
            spec.changelist = kChangelistHighBit | kDecodeChangelist;
            if (wide) {
                spec.utf16_branch = kWideBranch;
            } else {
                spec.ansi_branch = kWideBranchUtf8;
            }
            std::vector<std::uint8_t> bytes = encode_engine_version(spec, swapped);
            bytes.push_back(kTrailingByte);

            uasset_engine_version_info info{};
            uasset_string branch{};
            std::size_t consumed = 0U;
            CHECK(uasset_engine_version_decode(swapped ? 1U : 0U, bytes.data(), bytes.size(), &info,
                                               &branch, &consumed, nullptr) == UASSET_OK);
            CHECK(info.struct_size == sizeof(uasset_engine_version_info));
            CHECK(info.present == 1U);
            CHECK(info.major == kDecodeMajor);
            CHECK(info.minor == kDecodeMinor);
            CHECK(info.patch == kDecodePatch);
            CHECK(info.is_licensee_build == 1U);
            CHECK(info.changelist == (kChangelistHighBit | kDecodeChangelist));
            CHECK(info.changelist_number == kDecodeChangelist);
            CHECK(take_uasset_string(branch) == kWideBranchUtf8);
            CHECK(consumed == bytes.size() - 1U);
        }
    }
}

/** Builds a non-empty UTF-16 branch FString for full-package fixtures. */
libuasset::FString make_wide_branch(const char16_t* text) {
    const std::u16string_view value(text);
    libuasset::FString branch;
    branch.encoding = libuasset::FString::Encoding::utf16;
    branch.encoded_as_zero_length = false;
    branch.utf16.assign(value.begin(), value.end());
    return branch;
}

/** Serializes a synthetic package with the given versions and engine-version state. */
template <typename Configure>
std::vector<std::uint8_t> serialize_synthetic_package(bool swapped, Configure configure) {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return {};
    }
    created->summary.versions.legacy_file_version = kLegacyVersionWithoutTextureAllocations;
    created->summary.versions.ue5 = 0;
    created->summary.versions.licensee = 0;
    created->byte_swapped = swapped;
    configure(created->summary);
    const libuasset::ValueResult<libuasset::WriteResult> encoded =
        libuasset::serialize_package(*created);
    CHECK(encoded.has_value());
    if (!encoded) {
        return {};
    }
    return encoded->bytes;
}

/** Verifies pre-444 compatible fallback and branch views for both byte orders. */
void test_pre_444_compatible_fallback_preserves_bytes() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> original =
            serialize_synthetic_package(swapped, [](libuasset::PackageSummary& summary) {
                summary.versions.ue4 = kPreCompatibleGateUe4;
                summary.saved_by_engine_version.major = kFallbackMajor;
                summary.saved_by_engine_version.minor = kFallbackMinor;
                summary.saved_by_engine_version.patch = kFallbackPatch;
                summary.saved_by_engine_version.changelist = kFallbackChangelist;
                summary.saved_by_engine_version.branch = make_wide_branch(kFallbackBranchWide);
            });
        if (original.empty()) {
            continue;
        }
        uasset_error error{};
        uasset_package* package =
            uasset_package_open_memory(original.data(), original.size(), nullptr, &error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        uasset_package_details details{};
        CHECK(uasset_package_get_details(package, &details, &error) == UASSET_OK);
        CHECK(details.has_saved_engine_version == 1U);
        CHECK(details.has_legacy_engine_changelist == 0U);

        check_public_engine_version(package, UASSET_ENGINE_VERSION_SAVED, kFallbackMajor,
                                    kFallbackMinor, kFallbackPatch, kFallbackChangelist,
                                    kFallbackBranchUtf8);
        check_public_engine_version(package, UASSET_ENGINE_VERSION_COMPATIBLE, kFallbackMajor,
                                    kFallbackMinor, kFallbackPatch, kFallbackChangelist,
                                    kFallbackBranchUtf8);
        check_public_engine_version(package, UASSET_ENGINE_VERSION_RAW_SAVED, kFallbackMajor,
                                    kFallbackMinor, kFallbackPatch, kFallbackChangelist,
                                    kFallbackBranchUtf8);
        check_absent_raw_engine_version(package, UASSET_ENGINE_VERSION_RAW_COMPATIBLE);
        check_utf16_branch_view(package, UASSET_ENGINE_VERSION_SAVED, kFallbackBranchWide);
        check_utf16_branch_view(package, UASSET_ENGINE_VERSION_COMPATIBLE, kFallbackBranchWide);
        check_utf16_branch_view(package, UASSET_ENGINE_VERSION_RAW_SAVED, kFallbackBranchWide);
        check_empty_branch_view(package, UASSET_ENGINE_VERSION_RAW_COMPATIBLE);

        std::uint8_t* written = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_write_memory(package, nullptr, &written, &size, &error) == UASSET_OK);
        CHECK(written != nullptr && size == original.size() &&
              std::equal(original.begin(), original.end(), written));
        uasset_buffer_release(written);
        uasset_package_release(package);
    }
}

/** Verifies pre-336 legacy changelist reconstruction and absent raw/derived fields. */
void test_legacy_changelist_public_views() {
    const std::uint32_t expected_changelist = kChangelistHighBit | kLegacyChangelist;
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> original =
            serialize_synthetic_package(swapped, [](libuasset::PackageSummary& summary) {
                summary.versions.ue4 = kPreEngineVersionGateUe4;
                summary.engine_changelist =
                    std::bit_cast<std::int32_t>(kChangelistHighBit | kLegacyChangelist);
            });
        if (original.empty()) {
            continue;
        }
        uasset_error error{};
        uasset_package* package =
            uasset_package_open_memory(original.data(), original.size(), nullptr, &error);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        uasset_package_details details{};
        CHECK(uasset_package_get_details(package, &details, &error) == UASSET_OK);
        CHECK(details.has_legacy_engine_changelist == 1U);
        CHECK(details.has_saved_engine_version == 0U);
        CHECK(details.has_compatible_engine_version == 0U);
        CHECK(std::bit_cast<std::uint32_t>(details.legacy_engine_changelist) ==
              expected_changelist);

        check_public_engine_version(package, UASSET_ENGINE_VERSION_SAVED, 4U, 0U, 0U,
                                    expected_changelist, "");
        check_public_engine_version(package, UASSET_ENGINE_VERSION_COMPATIBLE, 4U, 0U, 0U,
                                    expected_changelist, "");
        check_absent_raw_engine_version(package, UASSET_ENGINE_VERSION_RAW_SAVED);
        check_absent_raw_engine_version(package, UASSET_ENGINE_VERSION_RAW_COMPATIBLE);
        for (const uasset_engine_version_kind kind :
             {UASSET_ENGINE_VERSION_SAVED, UASSET_ENGINE_VERSION_COMPATIBLE,
              UASSET_ENGINE_VERSION_RAW_SAVED, UASSET_ENGINE_VERSION_RAW_COMPATIBLE}) {
            check_empty_branch_view(package, kind);
        }

        std::uint8_t* written = nullptr;
        std::size_t size = 0U;
        CHECK(uasset_package_write_memory(package, nullptr, &written, &size, &error) == UASSET_OK);
        CHECK(written != nullptr && size == original.size() &&
              std::equal(original.begin(), original.end(), written));
        uasset_buffer_release(written);
        uasset_package_release(package);
    }
}

/** Verifies structured version error fields remain unchanged by new read paths. */
void test_version_error_structured_fields() {
    std::vector<std::uint8_t> bytes = build_summary_bytes();
    bytes[kUe4VersionFieldOffset] = static_cast<std::uint8_t>(kBelowOldestUe4 & 0xFF);
    bytes[kUe4VersionFieldOffset + 1U] = 0U;
    bytes[kUe4VersionFieldOffset + 2U] = 0U;
    bytes[kUe4VersionFieldOffset + 3U] = 0U;
    libuasset::ValueResult<libuasset::PackageSummary> parsed = parse_summary(bytes);
    CHECK(!parsed.has_value());
    if (!parsed) {
        CHECK(parsed.error().category == libuasset::ErrorCategory::unsupported_version);
        CHECK(parsed.error().path == "summary.FileVersionUE4");
        CHECK(parsed.error().limit == "minimum=214");
        CHECK(parsed.error().no_output);
        CHECK(parsed.error().has_offset);
        CHECK(parsed.error().offset == kUe4VersionFieldOffset);
    }
}

} // namespace

int main() {
    test_raw_engine_version_exposure();
    test_correction_boundaries_and_branch_preservation();
    test_engine_version_decode_branches();
    test_pre_444_compatible_fallback_preserves_bytes();
    test_legacy_changelist_public_views();
    test_version_error_structured_fields();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_engine_version\n";
        return 0;
    }
    std::cerr << GFailures << " package engine version check(s) failed\n";
    return 1;
}
