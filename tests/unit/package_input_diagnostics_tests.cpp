#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "package.h"
#include "support/golden_packages.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kMagicOffset = 0;
constexpr std::size_t kUe4VersionOffset = 12;
constexpr std::size_t kUe5VersionOffset = 16;
constexpr std::size_t kLicenseeVersionOffset = 20;
constexpr std::size_t kPackageFlagsOffset = 96;
constexpr std::size_t kCompressionFlagsOffset = 248;
constexpr std::size_t kCompressedChunksCountOffset = 252;
constexpr std::size_t kDataResourceOffset = 304;

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        bytes[offset + shift / 8U] = static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    }
}

bool contains(const std::string& text, const char* expected) {
    return text.find(expected) != std::string::npos;
}

struct DiagnosticCase {
    std::size_t patch_offset;
    std::uint32_t patch_value;
    libuasset::ErrorCategory category;
    const char* path;
    std::uint64_t error_offset;
    const char* limit;
    const char* trigger;
};

libuasset::ValueResult<libuasset::Package>
load_with_source(const std::vector<std::uint8_t>& bytes, const char* source_name) {
    libuasset::OpenOptions options;
    options.source_name = source_name;
    return libuasset::load_package_from_memory(bytes, options);
}

void test_summary_diagnostic_fields() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    const DiagnosticCase cases[] = {
        {kMagicOffset, 0x12345678U, libuasset::ErrorCategory::unsupported_container, "summary.tag",
         0U, "0x9E2A83C1|0xC1832A9E", "0x12345678"},
        {kPackageFlagsOffset,
         libuasset::package_flags::kCooked | libuasset::package_flags::kFilterEditorOnly,
         libuasset::ErrorCategory::unsupported_cooked, "summary.PackageFlags",
         kPackageFlagsOffset, "unsupported-mask=0x88082200", "PKG_FilterEditorOnly"},
        {kPackageFlagsOffset, libuasset::package_flags::kUnversionedProperties,
         libuasset::ErrorCategory::unsupported_unversioned, "summary.PackageFlags",
         kPackageFlagsOffset, "unsupported-mask=0x88082200", "PKG_UnversionedProperties"},
        {kCompressionFlagsOffset, 7U, libuasset::ErrorCategory::unsupported_compression,
         "summary.CompressionFlags", kCompressionFlagsOffset, "required=0", "0x00000007"},
        {kCompressedChunksCountOffset, 1U, libuasset::ErrorCategory::unsupported_compression,
         "summary.CompressedChunks", kCompressedChunksCountOffset, "count=0", "count 1"},
        {kDataResourceOffset, 4U, libuasset::ErrorCategory::unsupported_cooked,
         "summary.DataResourceOffset", kDataResourceOffset, "absent-sentinel=-1|0", "4"},
    };
    for (const DiagnosticCase& test_case : cases) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, test_case.patch_offset, test_case.patch_value);
        libuasset::ValueResult<libuasset::Package> parsed =
            load_with_source(bytes, "diagnostic-source.pkg");
        CHECK(!parsed.has_value());
        if (parsed) {
            continue;
        }
        const libuasset::Error& error = parsed.error();
        CHECK(error.category == test_case.category);
        CHECK(error.path == test_case.path);
        CHECK(error.has_offset && error.offset == test_case.error_offset);
        CHECK(error.limit == test_case.limit);
        CHECK(error.no_output);
        CHECK(error.section == "summary");
        CHECK(contains(error.message, test_case.trigger));
        CHECK(contains(error.message, "diagnostic-source.pkg:"));
        CHECK(contains(error.message, "no output or partial modification was produced"));
    }

    std::vector<std::uint8_t> unversioned = golden;
    patch_u32_le(unversioned, kUe4VersionOffset, 0U);
    patch_u32_le(unversioned, kUe5VersionOffset, 0U);
    patch_u32_le(unversioned, kLicenseeVersionOffset, 0U);
    libuasset::ValueResult<libuasset::Package> parsed_unversioned =
        load_with_source(unversioned, "unversioned.pkg");
    CHECK(!parsed_unversioned.has_value());
    if (!parsed_unversioned) {
        const libuasset::Error& error = parsed_unversioned.error();
        CHECK(error.category == libuasset::ErrorCategory::unsupported_unversioned);
        CHECK(error.path == "summary.global_versions");
        CHECK(error.has_offset && error.offset == kUe4VersionOffset);
        CHECK(error.limit == "nonzero-global-version-required");
        CHECK(contains(error.message, "FileVersionUE4=0"));
        CHECK(contains(error.message, "FileVersionUE5=0"));
        CHECK(contains(error.message, "FileVersionLicenseeUE=0"));
    }
}

void test_c_api_diagnostic_fields() {
    std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    patch_u32_le(bytes, kPackageFlagsOffset,
                 libuasset::package_flags::kCooked | libuasset::package_flags::kFilterEditorOnly);
    lu_error error{};
    CHECK(lu_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
    CHECK(error.code == LU_ERROR_UNSUPPORTED_COOKED);
    CHECK(std::string(error.category) == "unsupported-cooked");
    CHECK(std::string(error.section) == "summary");
    CHECK(error.has_offset == 1U && error.offset == kPackageFlagsOffset);
    CHECK(error.no_output == 1U);
    CHECK(std::string(error.path) == "summary.PackageFlags");
    CHECK(contains(error.limit, "unsupported-mask=0x88082200"));
    CHECK(contains(error.message, "PKG_Cooked"));
    CHECK(contains(error.message, "PKG_FilterEditorOnly"));
    CHECK(contains(error.message, "<memory>:"));
    CHECK(contains(error.message, "no output or partial modification was produced"));
}

void test_file_classification_diagnostics(const std::filesystem::path& output_path) {
    const std::filesystem::path text_path = output_path.string() + ".utxt";
    lu_error error{};
    CHECK(lu_package_open_file(text_path.string().c_str(), nullptr, &error) == nullptr);
    CHECK(error.code == LU_ERROR_UNSUPPORTED_TEXT_FORMAT);
    CHECK(std::string(error.category) == "unsupported-text-format");
    CHECK(std::string(error.section) == "path-classification");
    CHECK(error.no_output == 1U);
    CHECK(contains(error.message, text_path.string().c_str()));
    CHECK(contains(error.message, "text structured-archive"));
    CHECK(contains(error.message, "no output or partial modification was produced"));

    const std::filesystem::path package_path = output_path.string() + ".diag.uasset";
    std::filesystem::path sibling_path = package_path;
    sibling_path.replace_extension();
    sibling_path += ".uexp";
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    {
        std::ofstream package_stream(package_path, std::ios::binary | std::ios::trunc);
        package_stream.write(reinterpret_cast<const char*>(golden.data()),
                             static_cast<std::streamsize>(golden.size()));
        CHECK(static_cast<bool>(package_stream));
        std::ofstream sibling_stream(sibling_path, std::ios::binary | std::ios::trunc);
        sibling_stream.put('x');
        CHECK(static_cast<bool>(sibling_stream));
    }
    CHECK(lu_package_open_file(package_path.string().c_str(), nullptr, &error) == nullptr);
    CHECK(error.code == LU_ERROR_UNSUPPORTED_SEGMENT);
    CHECK(std::string(error.category) == "unsupported-segment");
    CHECK(std::string(error.section) == "split-segments");
    CHECK(error.no_output == 1U);
    CHECK(contains(error.message, package_path.string().c_str()));
    CHECK(contains(error.message, sibling_path.string().c_str()));
    CHECK(contains(error.message, "split cooked layouts are unsupported"));
    CHECK(contains(error.message, "no output or partial modification was produced"));
    std::error_code remove_error;
    std::filesystem::remove(package_path, remove_error);
    std::filesystem::remove(sibling_path, remove_error);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path output_path =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "package_input_diagnostics_tests";
    test_summary_diagnostic_fields();
    test_c_api_diagnostic_fields();
    test_file_classification_diagnostics(output_path);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_input_diagnostics\n";
        return 0;
    }
    std::cerr << GFailures << " package input diagnostic check(s) failed\n";
    return 1;
}
