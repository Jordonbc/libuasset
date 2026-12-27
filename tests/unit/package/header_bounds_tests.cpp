// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

#include "package/package.h"
#include "support/package/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kSearchableNamesOffsetField = 176U;
constexpr std::size_t kSoftPackageReferencesOffsetField = 172U;
constexpr std::size_t kPackageFlagsValueOffset = 96U;
constexpr std::size_t kDependsSectionOffset = 607U;
constexpr std::uint32_t kOutOfHeaderOffset = 700U;
constexpr std::size_t kF1SummaryLength = test_fixtures::kF1SummarySize;

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset + sizeof(std::uint32_t) > bytes.size()) {
        return;
    }
    for (std::size_t index = 0; index < sizeof(std::uint32_t); ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void expect_load_error(const std::vector<std::uint8_t>& bytes) {
    libuasset::OpenOptions options;
    options.limits = libuasset::ParseLimits{};
    const libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(bytes, options);
    CHECK(!loaded.has_value());
    if (!loaded) {
        CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_header_section_bounds() {
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();
    CHECK(base.size() > kF1SummaryLength);
    {
        libuasset::OpenOptions options;
        const libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(base, options);
        CHECK(loaded.has_value());
    }
    {
        std::vector<std::uint8_t> bytes = base;
        patch_u32(bytes, kSearchableNamesOffsetField,
                  static_cast<std::uint32_t>(kPackageFlagsValueOffset));
        expect_load_error(bytes);
    }
    {
        std::vector<std::uint8_t> bytes = base;
        patch_u32(bytes, kSoftPackageReferencesOffsetField, kOutOfHeaderOffset);
        expect_load_error(bytes);
    }
    {
        std::vector<std::uint8_t> bytes = base;
        patch_u32(bytes, kSearchableNamesOffsetField,
                  static_cast<std::uint32_t>(kDependsSectionOffset));
        expect_load_error(bytes);
    }
}

} // namespace

int main() {
    test_header_section_bounds();
    return GFailures == 0 ? 0 : 1;
}
