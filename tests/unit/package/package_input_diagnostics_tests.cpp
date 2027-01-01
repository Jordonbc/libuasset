// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/stream.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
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

constexpr std::size_t kMagicOffset = 0;
constexpr std::size_t kUe4VersionOffset = 12;
constexpr std::size_t kUe5VersionOffset = 16;
constexpr std::size_t kLicenseeVersionOffset = 20;
constexpr std::size_t kPackageFlagsOffset = 96;
constexpr std::size_t kNameOffsetFieldOffset = 104;
constexpr std::size_t kCompressionFlagsOffset = 248;
constexpr std::size_t kCompressedChunksCountOffset = 252;
constexpr std::size_t kDataResourceOffset = 304;
constexpr std::uint32_t kOutOfBoundsFieldValue = 0x7FFFFFFFU;
constexpr std::uint32_t kInvalidCompressionFlags = 7U;
constexpr std::uint32_t kNegativeCompressedChunks = 0xFFFFFFFFU;
constexpr std::uint32_t kInvalidDataResourceSentinel = 0xFFFFFFFEU;
constexpr std::size_t kWordBytes = sizeof(std::uint32_t);
constexpr unsigned int kBitsPerByte = 8U;

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    if (offset > bytes.size() || bytes.size() - offset < kWordBytes) {
        check(false, "patch_u32_le fits within bytes", __LINE__);
        return;
    }
    for (std::size_t byte_index = 0U; byte_index < kWordBytes; ++byte_index) {
        bytes[offset + byte_index] =
            static_cast<std::uint8_t>((value >> (kBitsPerByte * byte_index)) & 0xFFU);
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

libuasset::ValueResult<libuasset::Package> load_with_source(const std::vector<std::uint8_t>& bytes,
                                                            const char* source_name) {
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
         libuasset::ErrorCategory::unsupported_cooked, "summary.PackageFlags", kPackageFlagsOffset,
         "unsupported-mask=0x88082200", "PKG_FilterEditorOnly"},
        {kPackageFlagsOffset, libuasset::package_flags::kUnversionedProperties,
         libuasset::ErrorCategory::unsupported_unversioned, "summary.PackageFlags",
         kPackageFlagsOffset, "unsupported-mask=0x88082200", "PKG_UnversionedProperties"},
        {kCompressionFlagsOffset, 7U, libuasset::ErrorCategory::unsupported_compression,
         "summary.CompressionFlags", kCompressionFlagsOffset, "required=0", "0x00000007"},
        {kCompressedChunksCountOffset, 1U, libuasset::ErrorCategory::unsupported_compression,
         "summary.CompressedChunks", kCompressedChunksCountOffset, "count=0", "count 1"},
        {kDataResourceOffset, 0U, libuasset::ErrorCategory::unsupported_cooked,
         "summary.DataResourceOffset", kDataResourceOffset, "absent-sentinel=-1", "0"},
        {kDataResourceOffset, 4U, libuasset::ErrorCategory::unsupported_cooked,
         "summary.DataResourceOffset", kDataResourceOffset, "absent-sentinel=-1", "4"},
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
    uasset_error error{};
    CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_COOKED);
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
    uasset_error error{};
    CHECK(uasset_package_open_file(text_path.string().c_str(), nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT);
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
    CHECK(uasset_package_open_file(package_path.string().c_str(), nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_SEGMENT);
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

/** Checks one path-classification rejection through the public file API. */
void check_path_rejection(const std::filesystem::path& path, uasset_status expected_code,
                          const char* expected_category, const char* expected_limit,
                          const char* expected_trigger) {
    uasset_error error{};
    CHECK(uasset_package_open_file(path.string().c_str(), nullptr, &error) == nullptr);
    CHECK(error.code == expected_code);
    CHECK(std::string(error.category) == expected_category);
    CHECK(std::string(error.section) == "path-classification");
    CHECK(std::string(error.path) == path.string());
    CHECK(std::string(error.limit) == expected_limit);
    CHECK(error.no_output == 1U);
    CHECK(error.has_offset == 0U);
    CHECK(contains(error.message, path.string().c_str()));
    CHECK(contains(error.message, expected_trigger));
    CHECK(contains(error.message, "no output or partial modification was produced"));
}

void test_file_rejection_taxonomy(const std::filesystem::path& output_path) {
    const std::filesystem::path base = output_path.string() + ".taxonomy";
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();

    check_path_rejection(base.string() + ".utxt", UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT,
                         "unsupported-text-format", ".utxt", "text structured-archive");
    check_path_rejection(base.string() + ".UTXTMAP", UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT,
                         "unsupported-text-format", ".utxtmap", "grammar is unresolved");
    check_path_rejection(base.string() + ".pak", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", ".pak", "unsupported packaged-game container");
    check_path_rejection(base.string() + ".utoc", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", ".utoc", "unsupported packaged-game container");
    check_path_rejection(base.string() + ".ucas", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", ".ucas", "unsupported packaged-game container");
    check_path_rejection(base.string() + ".UPAYLOAD", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", "requires-package-companion", ".upayload");
    check_path_rejection(base.string() + ".bin", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", "sidecar-not-package",
                         "asset-registry state sidecar");
    check_path_rejection(base.string() + ".BIN", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", "sidecar-not-package",
                         "asset-registry state sidecar");
    check_path_rejection(base.string() + ".Bin", UASSET_ERROR_UNSUPPORTED_CONTAINER,
                         "unsupported-container", "sidecar-not-package",
                         "asset-registry state sidecar");

    const char* segment_suffixes[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk"};
    for (const char* suffix : segment_suffixes) {
        check_path_rejection(base.string() + suffix, UASSET_ERROR_UNSUPPORTED_SEGMENT,
                             "unsupported-segment", suffix, "cooked split");
    }

    const std::filesystem::path package_path = base.string() + ".uasset";
    std::error_code remove_error;
    std::filesystem::remove(package_path, remove_error);
    {
        std::ofstream package_stream(package_path, std::ios::binary | std::ios::trunc);
        package_stream.write(reinterpret_cast<const char*>(golden.data()),
                             static_cast<std::streamsize>(golden.size()));
        CHECK(static_cast<bool>(package_stream));
    }

    const std::filesystem::path upayload_path = base.string() + ".upayload";
    {
        const char sidecar_bytes[] = "not-a-binary-package-payload";
        std::ofstream sidecar_stream(upayload_path, std::ios::binary | std::ios::trunc);
        sidecar_stream.write(sidecar_bytes,
                             static_cast<std::streamsize>(sizeof(sidecar_bytes) - 1U));
        CHECK(static_cast<bool>(sidecar_stream));
    }
    const std::filesystem::path registry_bin_path = base.string() + ".Bin";
    {
        std::ofstream registry_stream(registry_bin_path, std::ios::binary | std::ios::trunc);
        registry_stream.write(reinterpret_cast<const char*>(golden.data()),
                              static_cast<std::streamsize>(golden.size()));
        CHECK(static_cast<bool>(registry_stream));
    }
    uasset_error bin_error{};
    CHECK(uasset_package_open_file(registry_bin_path.string().c_str(), nullptr, &bin_error) ==
          nullptr);
    CHECK(bin_error.code == UASSET_ERROR_UNSUPPORTED_CONTAINER);
    CHECK(std::string(bin_error.category) == "unsupported-container");
    CHECK(std::string(bin_error.section) == "path-classification");
    CHECK(std::string(bin_error.path) == registry_bin_path.string());
    CHECK(std::string(bin_error.limit) == "sidecar-not-package");
    CHECK(bin_error.no_output == 1U);
    CHECK(bin_error.has_offset == 0U);
    CHECK(contains(bin_error.message, "asset-registry state sidecar"));
    CHECK(contains(bin_error.message, "no output or partial modification was produced"));
    std::error_code registry_remove_error;
    std::filesystem::remove(registry_bin_path, registry_remove_error);
    uasset_error error{};
    uasset_package* companion =
        uasset_package_open_file(package_path.string().c_str(), nullptr, &error);
    CHECK(companion != nullptr);
    if (companion != nullptr) {
        uasset_package_release(companion);
    }
    companion = uasset_package_open_file_mapped(package_path.string().c_str(), nullptr, &error);
    CHECK(companion != nullptr);
    if (companion != nullptr) {
        uasset_package_release(companion);
    }
    std::filesystem::remove(upayload_path, remove_error);

    for (const char* suffix : segment_suffixes) {
        std::filesystem::path sibling = package_path;
        sibling.replace_extension();
        sibling += suffix;
        {
            std::ofstream sibling_stream(sibling, std::ios::binary | std::ios::trunc);
            sibling_stream.put('x');
            CHECK(static_cast<bool>(sibling_stream));
        }
        error = uasset_error{};
        CHECK(uasset_package_open_file(package_path.string().c_str(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_SEGMENT);
        CHECK(std::string(error.category) == "unsupported-segment");
        CHECK(std::string(error.section) == "split-segments");
        CHECK(std::string(error.path) == sibling.string());
        CHECK(std::string(error.limit) == suffix);
        CHECK(error.no_output == 1U);
        CHECK(contains(error.message, package_path.string().c_str()));
        CHECK(contains(error.message, sibling.string().c_str()));
        CHECK(contains(error.message, "split cooked layouts are unsupported"));
        CHECK(contains(error.message, "no output or partial modification was produced"));
        std::filesystem::remove(sibling, remove_error);
    }
    std::filesystem::remove(package_path, remove_error);
}

void test_c_api_unversioned_and_flag_taxonomy() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kUe4VersionOffset, 0U);
        patch_u32_le(bytes, kUe5VersionOffset, 0U);
        patch_u32_le(bytes, kLicenseeVersionOffset, 0U);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_UNVERSIONED);
        CHECK(std::string(error.category) == "unsupported-unversioned");
        CHECK(std::string(error.section) == "summary");
        CHECK(std::string(error.path) == "summary.global_versions");
        CHECK(std::string(error.limit) == "nonzero-global-version-required");
        CHECK(error.has_offset == 1U && error.offset == kUe4VersionOffset);
        CHECK(error.no_output == 1U);
        CHECK(contains(error.message, "<memory>:"));
        CHECK(contains(error.message, "FileVersionUE4=0"));
        CHECK(contains(error.message, "FileVersionUE5=0"));
        CHECK(contains(error.message, "FileVersionLicenseeUE=0"));
        CHECK(contains(error.message, "no output or partial modification was produced"));
    }
    struct FlagCase {
        std::uint32_t mask;
        uasset_status code;
        const char* category;
        const char* name;
    };
    const FlagCase flag_cases[] = {
        {libuasset::package_flags::kCooked, UASSET_ERROR_UNSUPPORTED_COOKED, "unsupported-cooked",
         "PKG_Cooked"},
        {libuasset::package_flags::kUnversionedProperties, UASSET_ERROR_UNSUPPORTED_UNVERSIONED,
         "unsupported-unversioned", "PKG_UnversionedProperties"},
        {libuasset::package_flags::kLoadUncooked, UASSET_ERROR_UNSUPPORTED_COOKED,
         "unsupported-cooked", "PKG_LoadUncooked"},
        {libuasset::package_flags::kCookGenerated, UASSET_ERROR_UNSUPPORTED_COOKED,
         "unsupported-cooked", "PKG_CookGenerated"},
        {libuasset::package_flags::kFilterEditorOnly, UASSET_ERROR_UNSUPPORTED_COOKED,
         "unsupported-cooked", "PKG_FilterEditorOnly"},
        {libuasset::package_flags::kCooked | libuasset::package_flags::kLoadUncooked |
             libuasset::package_flags::kCookGenerated | libuasset::package_flags::kFilterEditorOnly,
         UASSET_ERROR_UNSUPPORTED_COOKED, "unsupported-cooked", "PKG_Cooked"},
    };
    for (const FlagCase& flag_case : flag_cases) {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kPackageFlagsOffset, flag_case.mask);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == flag_case.code);
        CHECK(std::string(error.category) == flag_case.category);
        CHECK(std::string(error.section) == "summary");
        CHECK(std::string(error.path) == "summary.PackageFlags");
        CHECK(error.has_offset == 1U && error.offset == kPackageFlagsOffset);
        CHECK(error.no_output == 1U);
        CHECK(std::string(error.limit).find("unsupported-mask=0x") != std::string::npos);
        CHECK(contains(error.message, flag_case.name));
        CHECK(contains(error.message, "no output or partial modification was produced"));
        if ((flag_case.mask & libuasset::package_flags::kCooked) != 0U) {
            CHECK(contains(error.message, "PKG_Cooked"));
        }
        if ((flag_case.mask & libuasset::package_flags::kFilterEditorOnly) != 0U) {
            CHECK(contains(error.message, "PKG_FilterEditorOnly"));
        }
        if ((flag_case.mask & libuasset::package_flags::kLoadUncooked) != 0U) {
            CHECK(contains(error.message, "PKG_LoadUncooked"));
        }
        if ((flag_case.mask & libuasset::package_flags::kCookGenerated) != 0U) {
            CHECK(contains(error.message, "PKG_CookGenerated"));
        }
    }
}

void test_corrupt_vs_unsupported_taxonomy() {
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kPackageFlagsOffset, libuasset::package_flags::kCooked);
        patch_u32_le(bytes, kNameOffsetFieldOffset, kOutOfBoundsFieldValue);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.category) == "malformed-structure");
        CHECK(std::string(error.category) != "unsupported-cooked");
        CHECK(error.section[0] != '\0' && error.message[0] != '\0');
        CHECK(error.no_output == 1U);
        CHECK(contains(error.message, "<memory>:"));
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kNameOffsetFieldOffset, kOutOfBoundsFieldValue);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.category) == "malformed-structure");
        CHECK(std::string(error.category) != "unsupported-cooked");
        CHECK(error.section[0] != '\0' && error.message[0] != '\0');
        CHECK(error.no_output == 1U);
        CHECK(contains(error.message, "<memory>:"));
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kCompressedChunksCountOffset, kNegativeCompressedChunks);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.category) == "malformed-structure");
        CHECK(error.section[0] != '\0' && error.message[0] != '\0');
        CHECK(error.no_output == 1U);
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kCompressionFlagsOffset, kInvalidCompressionFlags);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_COMPRESSION);
        CHECK(std::string(error.category) == "unsupported-compression");
        CHECK(std::string(error.path) == "summary.CompressionFlags");
        CHECK(error.no_output == 1U);
    }
    {
        std::vector<std::uint8_t> bytes = golden;
        patch_u32_le(bytes, kDataResourceOffset, kInvalidDataResourceSentinel);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.category) == "malformed-structure");
        CHECK(error.section[0] != '\0' && error.message[0] != '\0');
        CHECK(error.no_output == 1U);
    }
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path output_path =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "package_input_diagnostics_tests";
    test_summary_diagnostic_fields();
    test_c_api_diagnostic_fields();
    test_file_classification_diagnostics(output_path);
    test_file_rejection_taxonomy(output_path);
    test_c_api_unversioned_and_flag_taxonomy();
    test_corrupt_vs_unsupported_taxonomy();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_input_diagnostics\n";
        return 0;
    }
    std::cerr << GFailures << " package input diagnostic check(s) failed\n";
    return 1;
}
