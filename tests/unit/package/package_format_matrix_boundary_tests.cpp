// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <libuasset/advanced/package/custom_versions.h>

#include "core/error.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_summary.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"
#include "support/package/package_matrix_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)
#define CHECK_FAIL(result, expected_category)                                                      \
    do {                                                                                           \
        CHECK(!(result).has_value());                                                              \
        if (!(result)) {                                                                           \
            CHECK((result).error().category == (expected_category));                               \
        }                                                                                          \
    } while (false)

using namespace test_fixtures::package_matrix;

std::vector<std::uint8_t> write_summary_bytes(const libuasset::PackageSummary& summary) {
    libuasset::BinaryWriter writer;
    const libuasset::Status status = libuasset::write_package_summary(writer, summary);
    CHECK(status.has_value());
    return writer.bytes();
}

std::vector<std::uint8_t> build_f2_header_skeleton() {
    libuasset::PackageSummary summary = libuasset::make_default_summary();
    summary.package_flags = libuasset::package_flags::kContainsMap;
    summary.total_header_size = kF2HeaderSize;
    summary.name_count = kF2NameCount;
    summary.name_offset = test_fixtures::kF1SummarySize;
    summary.soft_object_paths_offset = kF2SoftPathOffset;
    summary.gatherable_text_data_offset = kF2SoftPathOffset;
    summary.export_count = kF2ExportCount;
    summary.export_offset = kF2ExportOffset;
    summary.import_count = kF2ImportCount;
    summary.import_offset = kF2ImportOffset;
    summary.cell_export_offset = kF2MapSectionOffset;
    summary.cell_import_offset = kF2MapSectionOffset;
    summary.metadata_offset = kF2SoftPathOffset;
    summary.depends_offset = kF2MapSectionOffset;
    summary.soft_package_references_offset = kF2SoftRefOffset;
    summary.searchable_names_offset = kF2SoftRefOffset;
    summary.import_type_hierarchies_offset = kF2IthOffset;
    summary.asset_registry_data_offset = kF2RegistryOffset;
    summary.preload_dependency_count = -1;
    summary.preload_dependency_offset = kF2HeaderSize;
    summary.names_referenced_from_export_data_count = 1;
    summary.custom_versions.set(libuasset::kCoreObjectVersionKey, kCoreCustomVersion);
    summary.custom_versions.set(libuasset::kEditorObjectVersionKey, kEditorCustomVersion);
    summary.generations.push_back(
        libuasset::GenerationInfo{kF2GenerationExportCount, kF2GenerationNameCount});
    std::vector<std::uint8_t> out = write_summary_bytes(summary);
    CHECK(out.size() == test_fixtures::kF1SummarySize);
    const char* names[] = {
        "None",    "/Script/CoreUObject", "/Script/Engine", "Class", "Level", "MapWorld",
        "Package", "PersistentLevel",     "World"};
    for (const char* name : names) {
        append_fstring_ascii(out, name);
        append_zeros(out, kU32Size);
    }
    append_zeros(out, kNameTableMetadataSize);
    append_zeros(out, kF2ImportCount * kImportEntrySize);
    append_zeros(out, kF2ExportCount * kExportEntrySize);
    append_zeros(out, 2U * kU32Size); // Depends map: two zero-count arrays.
    append_zeros(out, kU32Size);      // Searchable names.
    append_zeros(out, kU32Size);      // Import type hierarchies.
    append_u64(out, kF2HeaderSize);
    append_zeros(out, kRegistryDependencyWords * kU32Size);
    CHECK(out.size() == kF2HeaderSize);
    return out;
}

void test_f2_map_header_skeleton() {
    const std::vector<std::uint8_t> f2 = build_f2_header_skeleton();
    CHECK(f2.size() == kF2HeaderSize);
    CHECK(read_u32_le(f2, kTagOffset) == libuasset::kPackageFileTag);
    CHECK(read_u32_le(f2, kPackageFlagsOffset) == libuasset::package_flags::kContainsMap);
    libuasset::BinaryReader reader(f2);
    libuasset::ValueResult<libuasset::PackageSummary> parsed = libuasset::read_package_summary(
        reader, libuasset::ParseLimits{}, libuasset::SummaryReadOptions{});
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->package_flags == libuasset::package_flags::kContainsMap);
        CHECK(parsed->name_count == kF2NameCount &&
              parsed->name_offset == test_fixtures::kF1SummarySize &&
              parsed->soft_object_paths_offset == kF2SoftPathOffset &&
              parsed->gatherable_text_data_offset == kF2SoftPathOffset &&
              parsed->metadata_offset == kF2SoftPathOffset &&
              parsed->total_header_size == kF2HeaderSize);
        CHECK(parsed->export_count == kF2ExportCount && parsed->export_offset == kF2ExportOffset &&
              parsed->import_count == kF2ImportCount && parsed->import_offset == kF2ImportOffset &&
              parsed->preload_dependency_count == -1 &&
              parsed->preload_dependency_offset == kF2HeaderSize &&
              parsed->names_referenced_from_export_data_count == 1 &&
              parsed->payload_toc_offset == -1 && parsed->data_resource_offset == -1);
        CHECK(parsed->generations.size() == 1U);
        if (parsed->generations.size() == 1U) {
            const libuasset::GenerationInfo expected_generation{kF2GenerationExportCount,
                                                                kF2GenerationNameCount};
            CHECK(parsed->generations[0] == expected_generation);
        }
    }
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(f2, libuasset::OpenOptions{});
    CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
}

void test_path_classification_and_split_segments(const std::filesystem::path& work_dir) {
    CHECK(libuasset::classify_package_path(std::filesystem::path("asset.uasset")).has_value());
    CHECK(libuasset::classify_package_path(std::filesystem::path("asset.umap")).has_value());
    const char* segments[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk", "ASSET.UEXP"};
    for (const char* suffix : segments) {
        const std::filesystem::path path = std::string("asset") + suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_segment);
    }
    const char* containers[] = {".pak", ".utoc", ".ucas", ".upayload"};
    for (const char* suffix : containers) {
        const std::filesystem::path path = std::string("asset") + suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_container);
    }
    const char* texts[] = {".utxt", ".utxtmap", "ASSET.UTXTMAP"};
    for (const char* suffix : texts) {
        const std::filesystem::path path = std::string("asset") + suffix;
        const libuasset::Status status = libuasset::classify_package_path(path);
        CHECK_FAIL(status, libuasset::ErrorCategory::unsupported_text_format);
    }
    std::error_code error;
    std::filesystem::remove_all(work_dir, error);
    std::filesystem::create_directories(work_dir, error);
    CHECK(!error);
    const std::filesystem::path base = work_dir / "sample.uasset";
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    {
        std::ofstream stream(base, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(golden.data()),
                     static_cast<std::streamsize>(golden.size()));
        CHECK(static_cast<bool>(stream));
    }
    CHECK(libuasset::check_split_segments(base).has_value());
    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> base_loaded =
        libuasset::load_package_from_file(base, open_options);
    CHECK(base_loaded.has_value());
    if (base_loaded) {
        CHECK(base_loaded->summary.name_count == kF1NameCount);
    }
    const char* suffixes[] = {".uexp", ".ubulk", ".uptnl", ".m.ubulk"};
    for (const char* suffix : suffixes) {
        std::filesystem::path sibling = work_dir / "sample";
        sibling += suffix;
        {
            std::ofstream stream(sibling, std::ios::binary | std::ios::trunc);
            stream.put('x');
            CHECK(static_cast<bool>(stream));
        }
        const libuasset::Status sibling_status = libuasset::check_split_segments(base);
        CHECK_FAIL(sibling_status, libuasset::ErrorCategory::unsupported_segment);
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_file(base, open_options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::unsupported_segment);
        std::filesystem::remove(sibling, error);
    }
    libuasset::ValueResult<libuasset::Package> missing_loaded =
        libuasset::load_package_from_file(work_dir / "missing.uasset", open_options);
    CHECK_FAIL(missing_loaded, libuasset::ErrorCategory::io_error);
    libuasset::ValueResult<libuasset::Package> missing_pak =
        libuasset::load_package_from_file(work_dir / "missing.pak", open_options);
    CHECK_FAIL(missing_pak, libuasset::ErrorCategory::unsupported_container);
    std::filesystem::remove_all(work_dir, error);
}

void test_truncated_summaries() {
    libuasset::OpenOptions options;
    const std::vector<std::uint8_t> golden = test_fixtures::build_f1_package();
    const std::vector<std::vector<std::uint8_t>> inputs = {
        {},
        std::vector<std::uint8_t>(kAdvisoryMinimumPackageSize - 1U, 0),
        std::vector<std::uint8_t>(golden.begin(), golden.begin() + kTruncatedSummaryBytes),
        std::vector<std::uint8_t>(golden.begin(),
                                  golden.begin() +
                                      static_cast<std::ptrdiff_t>(test_fixtures::kF1EndTagOffset)),
    };
    for (const std::vector<std::uint8_t>& input : inputs) {
        libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(input, options);
        CHECK_FAIL(loaded, libuasset::ErrorCategory::malformed_structure);
    }
}

} // namespace

int main(int argc, char** argv) {
    std::filesystem::path work_dir =
        argc > 1 ? std::filesystem::path(argv[1])
                 : std::filesystem::temp_directory_path() / "libuasset_package_format_matrix";
    work_dir += ".d";
    test_f2_map_header_skeleton();
    test_path_classification_and_split_segments(work_dir);
    test_truncated_summaries();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_format_matrix_boundary\n";
        return 0;
    }
    std::cerr << GFailures << " package format boundary check(s) failed\n";
    return 1;
}
