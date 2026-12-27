// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kNameCountField = 100U;
constexpr std::size_t kNameOffsetField = 104U;
constexpr std::size_t kSoftObjectPathsCountField = 108U;
constexpr std::size_t kSoftObjectPathsOffsetField = 112U;
constexpr std::size_t kGatherableTextCountField = 120U;
constexpr std::size_t kGatherableTextOffsetField = 124U;
constexpr std::size_t kExportCountField = 128U;
constexpr std::size_t kExportOffsetField = 132U;
constexpr std::size_t kImportCountField = 136U;
constexpr std::size_t kImportOffsetField = 140U;
constexpr std::size_t kSoftPackageReferencesCountField = 168U;
constexpr std::size_t kSoftPackageReferencesOffsetField = 172U;
constexpr std::size_t kImportTypeHierarchiesCountField = 184U;
constexpr std::size_t kImportTypeHierarchiesOffsetField = 188U;
constexpr std::size_t kGenerationExportCountField = 212U;
constexpr std::size_t kBulkDataStartOffsetField = 268U;
constexpr std::size_t kPreloadDependencyCountField = 284U;
constexpr std::size_t kPreloadDependencyOffsetField = 288U;
constexpr std::size_t kPayloadTocOffsetField = 296U;
constexpr std::size_t kDataResourceOffsetField = 304U;
constexpr std::uint64_t kExpectedDataResourceOffset = 304U;
constexpr std::uint64_t kExpectedGenerationOffset = 212U;
constexpr std::uint64_t kNoExpectedOffset = std::numeric_limits<std::uint64_t>::max();
constexpr std::int32_t kNegativeCount = -1;
constexpr std::int32_t kInvalidDataResourceOffset = -2;
constexpr std::uint64_t kEarlyBulkOffset = 100U;
constexpr std::int64_t kEarlyTrailerOffset = 308;

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t index = 0U; index < sizeof(std::uint32_t); ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void patch_u64(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint64_t value) {
    for (std::size_t index = 0U; index < sizeof(std::uint64_t); ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

bool contains(const std::string& text, const char* expected) {
    return text.find(expected) != std::string::npos;
}

void expect_malformed(const std::vector<std::uint8_t>& bytes, const char* expected_path,
                      const char* expected_limit, const char* expected_trigger,
                      std::uint64_t expected_offset = kNoExpectedOffset) {
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package == nullptr);
    if (package != nullptr) {
        uasset_package_release(package);
        return;
    }
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "summary");
    CHECK(std::string(error.path) == expected_path);
    CHECK(contains(std::string(error.limit), expected_limit));
    CHECK(contains(std::string(error.message), expected_trigger));
    CHECK(error.no_output == 1U);
    if (expected_offset != kNoExpectedOffset) {
        CHECK(error.has_offset == 1U && error.offset == expected_offset);
    }
}

void test_data_resource_sentinel() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(golden.data(), golden.size(), nullptr, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    std::vector<std::uint8_t> bytes = golden;
    patch_u32(bytes, kDataResourceOffsetField,
              static_cast<std::uint32_t>(kInvalidDataResourceOffset));
    expect_malformed(bytes, "summary.DataResourceOffset", "absent-sentinel=-1|0",
                     "below the -1 absent sentinel", kExpectedDataResourceOffset);
}

void test_generation_negative_count() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    patch_u32(bytes, kGenerationExportCountField, static_cast<std::uint32_t>(kNegativeCount));
    expect_malformed(bytes, "summary.Generations", "minimum=0", "negative export or name count",
                     kExpectedGenerationOffset);
}

void test_positive_count_requires_offset() {
    struct CountOffsetCase {
        std::size_t count_field;
        std::size_t offset_field;
        const char* field_name;
    };
    const CountOffsetCase cases[] = {
        {kNameCountField, kNameOffsetField, "NameOffset"},
        {kSoftObjectPathsCountField, kSoftObjectPathsOffsetField, "SoftObjectPathsOffset"},
        {kGatherableTextCountField, kGatherableTextOffsetField, "GatherableTextDataOffset"},
        {kExportCountField, kExportOffsetField, "ExportOffset"},
        {kImportCountField, kImportOffsetField, "ImportOffset"},
        {kSoftPackageReferencesCountField, kSoftPackageReferencesOffsetField,
         "SoftPackageReferencesOffset"},
        {kImportTypeHierarchiesCountField, kImportTypeHierarchiesOffsetField,
         "ImportTypeHierarchiesOffset"},
        {kPreloadDependencyCountField, kPreloadDependencyOffsetField, "PreloadDependencyOffset"},
    };
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    for (const CountOffsetCase& test_case : cases) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32(bytes, test_case.count_field, 1U);
        patch_u32(bytes, test_case.offset_field, 0U);
        expect_malformed(bytes, test_case.field_name, "nonzero-required-for-positive-count",
                         test_case.field_name);
    }
}

void test_header_relative_offset_bounds() {
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_u64(bytes, kBulkDataStartOffsetField, kEarlyBulkOffset);
        expect_malformed(bytes, "summary.BulkDataStartOffset", "minimum=TotalHeaderSize",
                         "precedes TotalHeaderSize");
    }
    {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_u64(bytes, kPayloadTocOffsetField, static_cast<std::uint64_t>(kEarlyTrailerOffset));
        expect_malformed(bytes, "summary.PayloadTocOffset", "minimum=TotalHeaderSize+4",
                         "overlaps the header or leaves no room");
    }
}

} // namespace

int main() {
    test_data_resource_sentinel();
    test_generation_negative_count();
    test_positive_count_requires_offset();
    test_header_relative_offset_bounds();
    if (GFailures == 0) {
        std::printf("[PASS] unit.summary_header_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d summary header validation check(s) failed\n", GFailures);
    return 1;
}
