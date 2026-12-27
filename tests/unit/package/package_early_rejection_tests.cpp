// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "package/package.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kMagicOffset = 0U;
constexpr std::size_t kLegacyVersionOffset = 4U;
constexpr std::size_t kUe4VersionOffset = 12U;
constexpr std::size_t kUe5VersionOffset = 16U;
constexpr std::size_t kLicenseeVersionOffset = 20U;
constexpr std::size_t kFirstCustomVersionOffset = 68U;
constexpr std::size_t kPackageFlagsOffset = 96U;
constexpr std::size_t kNameOffsetField = 104U;
constexpr std::size_t kCompressionFlagsOffset = 248U;
constexpr std::size_t kCompressedChunksCountOffset = 252U;
constexpr std::size_t kDataResourceOffset = 304U;
constexpr std::size_t kAdvisoryMinimumPackageSize = 32U;
constexpr std::uint32_t kInvalidMagic = 0x12345678U;
constexpr std::uint32_t kNewerCoreCustomVersion = 5U;
constexpr std::uint32_t kOutOfBoundsOffset = 0x7FFFFFFFU;

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        bytes[offset + shift / 8U] = static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    }
}

libuasset::ValueResult<libuasset::Package>
load_with_source(const std::vector<std::uint8_t>& bytes, const char* source_name,
                 libuasset::ValidationMode validation_mode = libuasset::ValidationMode::lenient) {
    libuasset::OpenOptions options;
    options.source_name = source_name;
    options.validation_mode = validation_mode;
    return libuasset::load_package_from_memory(bytes, options);
}

bool contains(const std::string& text, const char* expected) {
    return text.find(expected) != std::string::npos;
}

void check_early_error(const libuasset::Error& error, libuasset::ErrorCategory category,
                       const char* path, const char* limit, const char* trigger) {
    CHECK(error.category == category);
    CHECK(error.path == path);
    CHECK(error.limit == limit);
    CHECK(error.no_output);
    CHECK(contains(error.message, trigger));
    CHECK(contains(error.message, "early-rejection.pkg:"));
    CHECK(contains(error.message, "no output or partial modification was produced"));
}

void test_early_rejection_order() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();

    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kMagicOffset, kInvalidMagic);
        patch_u32_le(bytes, kLegacyVersionOffset, 0U);
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            check_early_error(loaded.error(), libuasset::ErrorCategory::unsupported_container,
                              "summary.tag", "0x9E2A83C1|0xC1832A9E", "0x12345678");
        }
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kLegacyVersionOffset, 0U);
        patch_u32_le(bytes, kUe4VersionOffset,
                     static_cast<std::uint32_t>(libuasset::ue4_version::kOldestLoadable - 1));
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            check_early_error(loaded.error(), libuasset::ErrorCategory::unsupported_version,
                              "summary.LegacyFileVersion", "supported=-9..-1",
                              "LegacyFileVersion 0");
        }
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kUe4VersionOffset, 0U);
        patch_u32_le(bytes, kUe5VersionOffset, 0U);
        patch_u32_le(bytes, kLicenseeVersionOffset, 0U);
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            check_early_error(loaded.error(), libuasset::ErrorCategory::unsupported_unversioned,
                              "summary.global_versions", "nonzero-global-version-required",
                              "FileVersionUE4=0");
        }
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kUe4VersionOffset,
                     static_cast<std::uint32_t>(libuasset::ue4_version::kOldestLoadable - 1));
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            check_early_error(loaded.error(), libuasset::ErrorCategory::unsupported_version,
                              "summary.FileVersionUE4", "minimum=214", "FileVersionUE4 213");
        }
    }
    {
        // Specifications/27 §2 puts flags before compression; Specifications/22
        // §4's decision tree puts compression before flags. The summary reader
        // follows 27's field order and reports the forbidden flag first.
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        patch_u32_le(bytes, kCompressionFlagsOffset, 7U);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::unsupported_cooked);
            CHECK(loaded.error().path == "summary.PackageFlags");
        }
    }
    {
        // Specifications/27 §2 places summary bounds (step 5) before forbidden
        // package flags (step 6); an out-of-bounds summary offset wins over a
        // forbidden flag.
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        patch_u32_le(bytes, kNameOffsetField, kOutOfBoundsOffset);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(loaded.error().category != libuasset::ErrorCategory::unsupported_cooked);
            CHECK(loaded.error().no_output);
            CHECK(contains(loaded.error().message, "early-rejection.pkg:"));
        }
    }
    {
        // A flags-only package still reports the forbidden flag category and
        // structured summary field context after summary bounds succeed.
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            check_early_error(loaded.error(), libuasset::ErrorCategory::unsupported_cooked,
                              "summary.PackageFlags", "unsupported-mask=0x88082200", "PKG_Cooked");
            CHECK(loaded.error().has_offset && loaded.error().offset == kPackageFlagsOffset);
        }
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kCompressionFlagsOffset, 7U);
        patch_u32_le(bytes, kCompressedChunksCountOffset, 1U);
        patch_u32_le(bytes, kDataResourceOffset, 4U);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::unsupported_compression);
            CHECK(loaded.error().path == "summary.CompressionFlags");
        }
    }
    {
        // Specifications/22 §4.3 lists newer known custom versions before
        // package flags; the preflight enforces that order before summary flags.
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kFirstCustomVersionOffset, kNewerCoreCustomVersion);
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(bytes, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            check_early_error(loaded.error(), libuasset::ErrorCategory::unsupported_version,
                              "custom-versions/FCoreObjectVersion", "latest_supported=4",
                              "FCoreObjectVersion is 5");
        }
    }
    {
        // Specifications/27 §2 step 7 rejects non-negative DataResourceOffset
        // in strict mode, while lenient/suppress keep the documented 0 absent
        // compatibility exception.
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kDataResourceOffset, 0U);
        const libuasset::ValueResult<libuasset::Package> lenient =
            load_with_source(bytes, "early-rejection.pkg", libuasset::ValidationMode::lenient);
        CHECK(lenient.has_value());
        if (lenient) {
            CHECK(lenient->summary.data_resource_offset == 0);
        }
        const libuasset::ValueResult<libuasset::Package> suppressed = load_with_source(
            bytes, "early-rejection.pkg", libuasset::ValidationMode::suppress_warnings);
        CHECK(suppressed.has_value());
        if (suppressed) {
            CHECK(suppressed->summary.data_resource_offset == 0);
        }
        const libuasset::ValueResult<libuasset::Package> strict =
            load_with_source(bytes, "early-rejection.pkg", libuasset::ValidationMode::strict);
        CHECK(!strict.has_value());
        if (!strict) {
            check_early_error(strict.error(), libuasset::ErrorCategory::unsupported_cooked,
                              "summary.DataResourceOffset", "strict-required=-1",
                              "DataResourceOffset is non-negative (0)");
            CHECK(strict.error().section == "summary");
            CHECK(strict.error().has_offset && strict.error().offset == kDataResourceOffset);
        }
    }
    {
        // Unrelated clean package with the absent -1 sentinel still passes strict.
        const std::vector<std::uint8_t> clean = test_fixtures::build_metadata_rich_package();
        const libuasset::ValueResult<libuasset::Package> strict =
            load_with_source(clean, "strict-default.pkg", libuasset::ValidationMode::strict);
        CHECK(strict.has_value());
        if (strict) {
            CHECK(strict->summary.data_resource_offset == -1);
        }
    }
    {
        // Specifications/27 §2 says require only 4 tag bytes before magic, while
        // Specifications/02 §8 and 03 §2 document the advisory 32-byte precheck.
        const std::vector<std::uint8_t> short_input(kAdvisoryMinimumPackageSize - 1U, 0U);
        const libuasset::ValueResult<libuasset::Package> loaded =
            load_with_source(short_input, "early-rejection.pkg");
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
}

void test_path_classification_diagnostics(const std::filesystem::path& work_dir) {
    const std::filesystem::path segment_path = "asset.uexp";
    const libuasset::Status segment = libuasset::classify_package_path(segment_path);
    CHECK(!segment.has_value());
    if (!segment) {
        CHECK(segment.error().category == libuasset::ErrorCategory::unsupported_segment);
        CHECK(segment.error().section == "path-classification");
        CHECK(segment.error().path == segment_path.string());
        CHECK(segment.error().limit == ".uexp");
        CHECK(segment.error().no_output);
    }
    const std::filesystem::path text_path = "asset.utxtmap";
    const libuasset::Status text = libuasset::classify_package_path(text_path);
    CHECK(!text.has_value());
    if (!text) {
        CHECK(text.error().category == libuasset::ErrorCategory::unsupported_text_format);
        CHECK(text.error().path == text_path.string());
        CHECK(text.error().limit == ".utxtmap");
    }
    const std::filesystem::path container_path = "asset.pak";
    const libuasset::Status container = libuasset::classify_package_path(container_path);
    CHECK(!container.has_value());
    if (!container) {
        CHECK(container.error().category == libuasset::ErrorCategory::unsupported_container);
        CHECK(container.error().path == container_path.string());
        CHECK(container.error().limit == ".pak");
    }
    const std::filesystem::path payload_path = "asset.upayload";
    const libuasset::Status payload = libuasset::classify_package_path(payload_path);
    CHECK(!payload.has_value());
    if (!payload) {
        CHECK(payload.error().category == libuasset::ErrorCategory::unsupported_container);
        CHECK(payload.error().path == payload_path.string());
        CHECK(payload.error().limit == "requires-package-companion");
    }
    for (const char* bin_name : {"Registry.bin", "Registry.BIN", "Registry.Bin"}) {
        const std::filesystem::path bin_path = bin_name;
        const libuasset::Status bin = libuasset::classify_package_path(bin_path);
        CHECK(!bin.has_value());
        if (!bin) {
            CHECK(bin.error().category == libuasset::ErrorCategory::unsupported_container);
            CHECK(bin.error().section == "path-classification");
            CHECK(bin.error().path == bin_path.string());
            CHECK(bin.error().limit == "sidecar-not-package");
            CHECK(bin.error().no_output);
            CHECK(contains(bin.error().message, "asset-registry state sidecar"));
        }
    }

    std::error_code error;
    std::filesystem::remove_all(work_dir, error);
    std::filesystem::create_directories(work_dir, error);
    CHECK(!error);
    const std::filesystem::path package_path = work_dir / "sample.uasset";
    std::filesystem::path sibling_path = work_dir / "sample";
    sibling_path += ".ubulk";
    std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    patch_u32_le(bytes, kMagicOffset, kInvalidMagic);
    {
        std::ofstream package_stream(package_path, std::ios::binary | std::ios::trunc);
        package_stream.write(reinterpret_cast<const char*>(bytes.data()),
                             static_cast<std::streamsize>(bytes.size()));
        CHECK(static_cast<bool>(package_stream));
        std::ofstream sibling_stream(sibling_path, std::ios::binary | std::ios::trunc);
        sibling_stream.put('x');
        CHECK(static_cast<bool>(sibling_stream));
    }
    const libuasset::Status siblings = libuasset::check_split_segments(package_path);
    CHECK(!siblings.has_value());
    if (!siblings) {
        CHECK(siblings.error().category == libuasset::ErrorCategory::unsupported_segment);
        CHECK(siblings.error().section == "split-segments");
        CHECK(siblings.error().path == sibling_path.string());
        CHECK(siblings.error().limit == ".ubulk");
    }
    // Specifications/22 classifies sibling split segments at file level before
    // magic; Specifications/27 places split-segment detection last. The loader
    // follows the earlier file-level classification.
    const libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_file(package_path, libuasset::OpenOptions{});
    CHECK(!loaded.has_value());
    if (!loaded) {
        CHECK(loaded.error().category == libuasset::ErrorCategory::unsupported_segment);
        CHECK(loaded.error().section == "split-segments");
    }
    std::filesystem::remove_all(work_dir, error);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path work_dir =
        argc > 1 ? std::filesystem::path(std::string(argv[1]) + ".early")
                 : std::filesystem::temp_directory_path() / "package_early_rejection_tests";
    test_early_rejection_order();
    test_path_classification_diagnostics(work_dir);
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_early_rejection\n");
        return 0;
    }
    std::fprintf(stderr, "%d package early rejection check(s) failed\n", GFailures);
    return 1;
}
