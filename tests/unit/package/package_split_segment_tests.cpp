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

constexpr std::size_t kPackageFlagsOffset = 96U;

void patch_u32_le(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        bytes[offset + shift / 8U] = static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    }
}

bool contains(const std::string& text, const char* expected) {
    return text.find(expected) != std::string::npos;
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
}

struct SegmentSuffixCase {
    const char* suffix;
    const char* upper_suffix;
    const char* limit;
};

void check_path_classification() {
    const SegmentSuffixCase segments[] = {
        {".uexp", "ASSET.UEXP", ".uexp"},
        {".ubulk", "ASSET.UBULK", ".ubulk"},
        {".uptnl", "ASSET.UPTNL", ".uptnl"},
        {".m.ubulk", "ASSET.M.UBULK", ".m.ubulk"},
    };
    for (const SegmentSuffixCase& segment : segments) {
        const std::filesystem::path path = std::string("asset") + segment.suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK(!status.has_value());
        if (!status) {
            const libuasset::Error& error = status.error();
            CHECK(error.category == libuasset::ErrorCategory::unsupported_segment);
            CHECK(error.section == "path-classification");
            CHECK(error.path == path.string());
            CHECK(error.limit == segment.limit);
            CHECK(error.no_output);
            CHECK(contains(error.message, "cooked split"));
        }
        const std::filesystem::path upper_path = segment.upper_suffix;
        const libuasset::Status upper_status = libuasset::classify_package_path(upper_path);
        CHECK(!upper_status.has_value());
        if (!upper_status) {
            const libuasset::Error& error = upper_status.error();
            CHECK(error.category == libuasset::ErrorCategory::unsupported_segment);
            CHECK(error.section == "path-classification");
            CHECK(error.path == upper_path.string());
            CHECK(error.limit == segment.limit);
        }
    }

    for (const bool upper : {false, true}) {
        const std::filesystem::path payload_path = upper ? std::filesystem::path("ASSET.UPAYLOAD")
                                                         : std::filesystem::path("asset.upayload");
        const libuasset::Status status = libuasset::classify_package_path(payload_path);
        CHECK(!status.has_value());
        if (!status) {
            const libuasset::Error& error = status.error();
            CHECK(error.category == libuasset::ErrorCategory::unsupported_container);
            CHECK(error.section == "path-classification");
            CHECK(error.path == payload_path.string());
            CHECK(error.limit == "requires-package-companion");
            CHECK(error.no_output);
            CHECK(contains(error.message, "payload sidecar"));
            CHECK(contains(error.message, "not a package file"));
        }
    }
}

void check_standalone_sidecar(const std::filesystem::path& work_dir) {
    const std::filesystem::path sidecar_path = work_dir / "standalone.upayload";
    write_file(sidecar_path, test_fixtures::build_f1_package());

    uasset_error error{};
    CHECK(uasset_package_open_file(sidecar_path.string().c_str(), nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_CONTAINER);
    CHECK(std::string(error.category) == "unsupported-container");
    CHECK(std::string(error.section) == "path-classification");
    CHECK(std::string(error.path) == sidecar_path.string());
    CHECK(std::string(error.limit) == "requires-package-companion");
    CHECK(error.no_output == 1U);
    CHECK(contains(error.message, sidecar_path.string().c_str()));
    CHECK(contains(error.message, "payload sidecar"));
    CHECK(contains(error.message, "no output or partial modification was produced"));

    error = uasset_error{};
    CHECK(uasset_package_open_file_mapped(sidecar_path.string().c_str(), nullptr, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_CONTAINER);
    CHECK(std::string(error.section) == "path-classification");
    CHECK(std::string(error.path) == sidecar_path.string());
    CHECK(std::string(error.limit) == "requires-package-companion");
    CHECK(error.no_output == 1U);
}

void check_cooked_summary_flags() {
    struct CookedFlagCase {
        std::uint32_t flag;
        const char* name;
    };
    const CookedFlagCase flags[] = {
        {libuasset::package_flags::kCooked, "PKG_Cooked"},
        {libuasset::package_flags::kFilterEditorOnly, "PKG_FilterEditorOnly"},
        {libuasset::package_flags::kLoadUncooked, "PKG_LoadUncooked"},
        {libuasset::package_flags::kCookGenerated, "PKG_CookGenerated"},
    };
    for (const CookedFlagCase& flag : flags) {
        std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
        patch_u32_le(bytes, kPackageFlagsOffset, flag.flag);
        uasset_error error{};
        CHECK(uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_COOKED);
        CHECK(std::string(error.category) == "unsupported-cooked");
        CHECK(std::string(error.section) == "summary");
        CHECK(std::string(error.path) == "summary.PackageFlags");
        CHECK(error.has_offset == 1U && error.offset == kPackageFlagsOffset);
        CHECK(error.no_output == 1U);
        CHECK(contains(error.limit, "unsupported-mask=0x88082200"));
        CHECK(contains(error.message, flag.name));
        CHECK(contains(error.message, "<memory>:"));
        CHECK(contains(error.message, "no output or partial modification was produced"));
    }
}

void check_siblings(const std::filesystem::path& work_dir) {
    const std::filesystem::path base_path = work_dir / "sample.uasset";
    write_file(base_path, test_fixtures::build_f1_package());

    uasset_package* package =
        uasset_package_open_file(base_path.string().c_str(), nullptr, nullptr);
    CHECK(package != nullptr);
    uasset_package_release(package);

    const SegmentSuffixCase segments[] = {
        {".uexp", "ASSET.UEXP", ".uexp"},
        {".ubulk", "ASSET.UBULK", ".ubulk"},
        {".uptnl", "ASSET.UPTNL", ".uptnl"},
        {".m.ubulk", "ASSET.M.UBULK", ".m.ubulk"},
    };
    for (const SegmentSuffixCase& segment : segments) {
        std::filesystem::path sibling_path = base_path;
        sibling_path.replace_extension();
        sibling_path += segment.suffix;
        write_file(sibling_path, {0x78U});

        const libuasset::Status split = libuasset::check_split_segments(base_path);
        CHECK(!split.has_value());
        if (!split) {
            const libuasset::Error& error = split.error();
            CHECK(error.category == libuasset::ErrorCategory::unsupported_segment);
            CHECK(error.section == "split-segments");
            CHECK(error.path == sibling_path.string());
            CHECK(error.limit == segment.limit);
            CHECK(error.no_output);
            CHECK(contains(error.message, sibling_path.string().c_str()));
            CHECK(contains(error.message, "split cooked layouts are unsupported"));
        }

        uasset_error error{};
        CHECK(uasset_package_open_file(base_path.string().c_str(), nullptr, &error) == nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_SEGMENT);
        CHECK(std::string(error.category) == "unsupported-segment");
        CHECK(std::string(error.section) == "split-segments");
        CHECK(std::string(error.path) == sibling_path.string());
        CHECK(std::string(error.limit) == segment.limit);
        CHECK(error.no_output == 1U);
        CHECK(contains(error.message, base_path.string().c_str()));
        CHECK(contains(error.message, sibling_path.string().c_str()));
        CHECK(contains(error.message, "split cooked layouts are unsupported"));
        CHECK(contains(error.message, "no output or partial modification was produced"));

        error = uasset_error{};
        CHECK(uasset_package_open_file_mapped(base_path.string().c_str(), nullptr, &error) ==
              nullptr);
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_SEGMENT);
        CHECK(std::string(error.section) == "split-segments");
        CHECK(std::string(error.path) == sibling_path.string());
        CHECK(std::string(error.limit) == segment.limit);
        CHECK(error.no_output == 1U);

        std::error_code remove_error;
        std::filesystem::remove(sibling_path, remove_error);
        CHECK(libuasset::check_split_segments(base_path).has_value());
    }
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path output_path =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "package_split_segment_tests.out";
    const std::filesystem::path work_dir = output_path.string() + ".split-segments";
    std::error_code error;
    std::filesystem::remove_all(work_dir, error);
    std::filesystem::create_directories(work_dir, error);
    CHECK(!error);

    check_path_classification();
    check_standalone_sidecar(work_dir);
    check_cooked_summary_flags();
    check_siblings(work_dir);

    std::filesystem::remove_all(work_dir, error);
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_split_segment_rejection\n";
        return 0;
    }
    std::cerr << GFailures << " split segment rejection check(s) failed\n";
    return 1;
}
