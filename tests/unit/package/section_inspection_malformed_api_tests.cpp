// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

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

constexpr std::uint32_t kAllSections = static_cast<std::uint32_t>(UASSET_INSPECTION_ALL);
constexpr std::size_t kTotalHeaderField = 44U;
constexpr std::size_t kNameCountField = 100U;
constexpr std::size_t kNameOffsetField = 104U;
constexpr std::size_t kSoftPathsOffsetField = 112U;
constexpr std::size_t kExportCountField = 128U;
constexpr std::size_t kExportOffsetField = 132U;
constexpr std::size_t kImportCountField = 136U;
constexpr std::size_t kImportOffsetField = 140U;
constexpr std::size_t kMetadataOffsetField = 160U;
constexpr std::size_t kSoftRefCountField = 168U;
constexpr std::size_t kAssetRegistryField = 264U;
constexpr std::size_t kWorldTileField = 276U;
constexpr std::size_t kPreloadCountField = 284U;
constexpr std::size_t kPayloadTocField = 296U;

void patch_u32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((value >> (index * 8U)) & 0xFFU);
    }
}

void patch_i64(std::vector<std::uint8_t>& bytes, std::size_t offset, std::int64_t value) {
    const std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (std::size_t index = 0U; index < 8U; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>((bits >> (index * 8U)) & 0xFFU);
    }
}

void write_file(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!bytes.empty()) {
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
    }
    CHECK(static_cast<bool>(stream));
}

bool structured_error(const uasset_error& error, uasset_status expected) {
    return error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
           error.category[0] != '\0' && error.message[0] != '\0';
}

void test_invalid_arguments(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    const std::filesystem::path file = base.string() + ".malformed_invalid.uasset";
    write_file(file, bytes);
    uasset_error error{};
    std::memset(&error, 0x5A, sizeof(error));
    CHECK(uasset_package_inspection_open_memory(nullptr, 1U, 0U, nullptr, &error) == nullptr);
    CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_parse_limits invalid_limits{};
    invalid_limits.struct_size = 1U;
    CHECK(uasset_package_inspection_open_memory(bytes.data(), bytes.size(), 0U, &invalid_limits,
                                                &error) == nullptr);
    CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
    CHECK(uasset_package_inspection_open_file(file.string().c_str(), 0U, &invalid_limits, &error) ==
          nullptr);
    CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
    CHECK(uasset_package_inspection_open_file_mapped(file.string().c_str(), 0U, &invalid_limits,
                                                     &error) == nullptr);
    CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));

    CHECK(uasset_package_inspection_open_file(nullptr, 0U, nullptr, &error) == nullptr);
    CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
    CHECK(uasset_package_inspection_open_file_mapped(nullptr, 0U, nullptr, &error) == nullptr);
    CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));

    const std::uint32_t unknown_flags[] = {0x00010000U, 0x80000000U, 0xFFFFFFFFU};
    for (const std::uint32_t flags : unknown_flags) {
        CHECK(uasset_package_inspection_open_memory(bytes.data(), bytes.size(), flags, nullptr,
                                                    &error) == nullptr);
        CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
        CHECK(std::string(error.category) == "invalid-argument");
        CHECK(uasset_package_inspection_open_file(file.string().c_str(), flags, nullptr, &error) ==
              nullptr);
        CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
        CHECK(uasset_package_inspection_open_file_mapped(file.string().c_str(), flags, nullptr,
                                                         &error) == nullptr);
        CHECK(structured_error(error, UASSET_ERROR_INVALID_ARGUMENT));
    }
    std::filesystem::remove(file);
}

void expect_all_opens_fail(const std::vector<std::uint8_t>& bytes, std::uint32_t flags,
                           const std::filesystem::path& file, const char* label,
                           uasset_status expected, const char* expected_category) {
    uasset_error error{};
    std::memset(&error, 0x5A, sizeof(error));
    uasset_package_inspection* memory =
        uasset_package_inspection_open_memory(bytes.data(), bytes.size(), flags, nullptr, &error);
    if (memory != nullptr) {
        std::cerr << "case " << label << ": memory open unexpectedly succeeded\n";
        uasset_package_inspection_release(memory);
        ++GFailures;
    } else {
        CHECK(structured_error(error, expected));
        CHECK(std::string(error.category) == expected_category);
        CHECK(error.section[0] != '\0');
    }
    write_file(file, bytes);
    std::memset(&error, 0x5A, sizeof(error));
    uasset_package_inspection* positioned =
        uasset_package_inspection_open_file(file.string().c_str(), flags, nullptr, &error);
    if (positioned != nullptr) {
        std::cerr << "case " << label << ": file open unexpectedly succeeded\n";
        uasset_package_inspection_release(positioned);
        ++GFailures;
    } else {
        CHECK(structured_error(error, expected));
        CHECK(std::string(error.category) == expected_category);
        CHECK(error.section[0] != '\0');
    }
    std::memset(&error, 0x5A, sizeof(error));
    uasset_package_inspection* mapped =
        uasset_package_inspection_open_file_mapped(file.string().c_str(), flags, nullptr, &error);
    if (mapped != nullptr) {
        std::cerr << "case " << label << ": mapped open unexpectedly succeeded\n";
        uasset_package_inspection_release(mapped);
        ++GFailures;
    } else {
        CHECK(structured_error(error, expected));
        CHECK(std::string(error.category) == expected_category);
        CHECK(error.section[0] != '\0');
    }
}

void test_truncated_packages(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> full = test_fixtures::build_f1_package();
    const std::filesystem::path file = base.string() + ".malformed_truncated.uasset";
    const std::size_t lengths[] = {0U,   1U,   31U,  32U,  64U,  307U, 308U, 414U,
                                   415U, 494U, 495U, 606U, 607U, 646U, 647U};
    for (const std::size_t length : lengths) {
        std::vector<std::uint8_t> bytes(full.begin(),
                                        full.begin() + static_cast<std::ptrdiff_t>(length));
        expect_all_opens_fail(bytes, kAllSections, file, "truncated",
                              UASSET_ERROR_MALFORMED_STRUCTURE, "malformed-structure");
    }
    std::filesystem::remove(file);
}

struct PatchCase {
    const char* label;
    std::size_t offset;
    std::uint32_t value;
    std::uint32_t flags;
};

void test_malformed_summary_fields(const std::filesystem::path& base) {
    const std::vector<std::uint8_t> base_bytes = test_fixtures::build_f1_package();
    const std::filesystem::path file = base.string() + ".malformed_summary.uasset";
    const std::int32_t int32_max = std::numeric_limits<std::int32_t>::max();
    const PatchCase cases[] = {
        {"negative_name_count", kNameCountField, static_cast<std::uint32_t>(-1),
         UASSET_INSPECTION_NAMES},
        {"negative_import_count", kImportCountField, static_cast<std::uint32_t>(-1),
         UASSET_INSPECTION_IMPORTS},
        {"negative_export_count", kExportCountField, static_cast<std::uint32_t>(-1),
         UASSET_INSPECTION_EXPORTS},
        {"negative_soft_ref_count", kSoftRefCountField, static_cast<std::uint32_t>(-1),
         UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES},
        {"negative_preload_count", kPreloadCountField, static_cast<std::uint32_t>(-2),
         UASSET_INSPECTION_PRELOAD_DEPENDENCIES},
        {"negative_total_header", kTotalHeaderField, static_cast<std::uint32_t>(-1), kAllSections},
        {"name_offset_int32_max", kNameOffsetField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_NAMES},
        {"soft_paths_offset_int32_max", kSoftPathsOffsetField,
         static_cast<std::uint32_t>(int32_max), UASSET_INSPECTION_SOFT_OBJECT_PATHS},
        {"export_offset_negative", kExportOffsetField, static_cast<std::uint32_t>(-1),
         UASSET_INSPECTION_EXPORTS},
        {"import_offset_int32_max", kImportOffsetField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_IMPORTS},
        {"metadata_offset_int32_max", kMetadataOffsetField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_PACKAGE_METADATA},
        {"registry_offset_int32_max", kAssetRegistryField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_ASSET_REGISTRY},
        {"world_tile_offset_int32_max", kWorldTileField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_WORLD_TILE_INFO},
        {"name_count_int32_max", kNameCountField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_NAMES},
        {"import_count_int32_max", kImportCountField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_IMPORTS},
        {"export_count_int32_max", kExportCountField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_EXPORTS},
        {"soft_ref_count_int32_max", kSoftRefCountField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_SOFT_PACKAGE_REFERENCES},
        {"preload_count_int32_max", kPreloadCountField, static_cast<std::uint32_t>(int32_max),
         UASSET_INSPECTION_PRELOAD_DEPENDENCIES},
        {"total_header_int32_max", kTotalHeaderField, static_cast<std::uint32_t>(int32_max),
         kAllSections},
    };
    for (const PatchCase& item : cases) {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_u32(bytes, item.offset, item.value);
        expect_all_opens_fail(bytes, item.flags, file, item.label, UASSET_ERROR_MALFORMED_STRUCTURE,
                              "malformed-structure");
    }
    {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_u32(bytes, 0U, 0U);
        expect_all_opens_fail(bytes, kAllSections, file, "bad_package_tag",
                              UASSET_ERROR_UNSUPPORTED_CONTAINER, "unsupported-container");
    }
    {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_i64(bytes, kPayloadTocField, std::numeric_limits<std::int64_t>::max());
        expect_all_opens_fail(bytes, UASSET_INSPECTION_TRAILER, file, "payload_toc_int64_max",
                              UASSET_ERROR_MALFORMED_STRUCTURE, "malformed-structure");
    }
    {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_i64(bytes, kPayloadTocField, 665);
        expect_all_opens_fail(bytes, UASSET_INSPECTION_TRAILER, file, "payload_toc_past_eof",
                              UASSET_ERROR_MALFORMED_STRUCTURE, "malformed-structure");
    }
    {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_i64(bytes, kPayloadTocField, 4);
        expect_all_opens_fail(bytes, UASSET_INSPECTION_TRAILER, file, "payload_toc_inside_header",
                              UASSET_ERROR_MALFORMED_STRUCTURE, "malformed-structure");
    }
    {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_i64(bytes, 268U, std::numeric_limits<std::int64_t>::max());
        expect_all_opens_fail(bytes, kAllSections, file, "bulk_data_start_int64_max",
                              UASSET_ERROR_MALFORMED_STRUCTURE, "malformed-structure");
    }
    {
        std::vector<std::uint8_t> bytes = base_bytes;
        patch_i64(bytes, 268U, static_cast<std::int64_t>(-1));
        expect_all_opens_fail(bytes, kAllSections, file, "bulk_data_start_negative",
                              UASSET_ERROR_MALFORMED_STRUCTURE, "malformed-structure");
    }
    std::filesystem::remove(file);
}

void test_missing_section_query_behavior() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error error{};
    uasset_package_inspection* inspection =
        uasset_package_inspection_open_memory(bytes.data(), bytes.size(), 0U, nullptr, &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    char sentinel = 0;
    uasset_string name{&sentinel, 77U};
    CHECK(uasset_package_inspection_get_name(inspection, 0U, &name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(name.data == &sentinel && name.length == 77U);
    uasset_string package_name{&sentinel, 77U};
    CHECK(uasset_package_inspection_get_package_name(inspection, &package_name, &error) ==
          UASSET_OK);
    uasset_string_release(&package_name);

    uasset_import_info import_info{};
    std::memset(&import_info, 0x5A, sizeof(import_info));
    const uasset_import_info import_before = import_info;
    CHECK(uasset_package_inspection_get_import(inspection, 0U, &import_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&import_info, &import_before, sizeof(import_info)) == 0);

    uasset_export_info export_info{};
    std::memset(&export_info, 0x5A, sizeof(export_info));
    const uasset_export_info export_before = export_info;
    CHECK(uasset_package_inspection_get_export(inspection, 0U, &export_info, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&export_info, &export_before, sizeof(export_info)) == 0);

    std::int32_t index_value = 123;
    CHECK(uasset_package_inspection_get_preload_dependency(inspection, 0U, &index_value, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(index_value == 123);
    CHECK(uasset_package_inspection_get_depends(inspection, 0U, 0U, &index_value, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(index_value == 123);
    CHECK(uasset_package_inspection_depends_count(inspection, 0U, &error) == 0U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_name_ref soft_ref{};
    std::memset(&soft_ref, 0x5A, sizeof(soft_ref));
    const uasset_name_ref soft_ref_before = soft_ref;
    CHECK(uasset_package_inspection_get_soft_package_reference(inspection, 0U, &soft_ref, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&soft_ref, &soft_ref_before, sizeof(soft_ref)) == 0);

    uasset_inspection_soft_object_path_info path_info{};
    path_info.struct_size = 123U;
    uasset_string sub_path{&sentinel, 77U};
    uasset_string legacy_sub{&sentinel, 77U};
    uasset_string legacy_full{&sentinel, 77U};
    CHECK(uasset_package_inspection_get_soft_object_path(inspection, 0U, &path_info, &sub_path,
                                                         &legacy_sub, &legacy_full,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(path_info.struct_size == 123U);
    CHECK(sub_path.data == &sentinel && sub_path.length == 77U);
    CHECK(legacy_sub.data == &sentinel && legacy_sub.length == 77U);
    CHECK(legacy_full.data == &sentinel && legacy_full.length == 77U);

    uasset_string key{&sentinel, 77U};
    uasset_string value{&sentinel, 77U};
    CHECK(uasset_package_inspection_get_metadata_root(inspection, 0U, &key, &value, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(key.data == &sentinel && key.length == 77U);
    CHECK(value.data == &sentinel && value.length == 77U);

    uasset_string object_path{&sentinel, 77U};
    uasset_string class_name{&sentinel, 77U};
    std::uint32_t tag_count = 99U;
    CHECK(uasset_package_inspection_get_asset_registry_object(inspection, 0U, &object_path,
                                                              &class_name, &tag_count, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(object_path.data == &sentinel && object_path.length == 77U);
    CHECK(class_name.data == &sentinel && class_name.length == 77U);
    CHECK(tag_count == 99U);

    uasset_offset_table_row_info row{};
    row.struct_size = 123U;
    CHECK(uasset_package_inspection_get_offset_table_row(inspection, 0U, &row, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(row.struct_size == 123U);

    uasset_trailer_info trailer{};
    trailer.struct_size = 123U;
    CHECK(uasset_package_inspection_trailer_info(inspection, &trailer, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(trailer.struct_size == 123U);

    uasset_world_tile_info tile{};
    tile.struct_size = 123U;
    uasset_string layer{&sentinel, 77U};
    uasset_string parent{&sentinel, 77U};
    CHECK(uasset_package_inspection_world_tile_info(inspection, &tile, &layer, &parent, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(tile.struct_size == 123U);
    CHECK(layer.data == &sentinel && layer.length == 77U);
    CHECK(parent.data == &sentinel && parent.length == 77U);

    uasset_object_metadata metadata{};
    uasset_inspection_object_resolution resolution{};
    std::memset(&metadata, 0x33, sizeof(metadata));
    std::memset(&resolution, 0x44, sizeof(resolution));
    const uasset_object_metadata metadata_before = metadata;
    const uasset_inspection_object_resolution resolution_before = resolution;
    CHECK(uasset_package_inspection_get_object_metadata(inspection, UASSET_OBJECT_IMPORT, 0U,
                                                        nullptr, &metadata, &resolution, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(std::string(error.section) == "inspection-section-unavailable");
    CHECK(std::memcmp(&metadata, &metadata_before, sizeof(metadata)) == 0);
    CHECK(std::memcmp(&resolution, &resolution_before, sizeof(resolution)) == 0);

    uasset_dependency_snapshot* snapshot = nullptr;
    uasset_inspection_dependency_scope scope{};
    std::memset(&scope, 0x77, sizeof(scope));
    const uasset_inspection_dependency_scope scope_before = scope;
    CHECK(uasset_package_inspection_read_dependencies(inspection, UASSET_INSPECTION_IMPORTS,
                                                      &snapshot, &scope, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(snapshot == nullptr);
    CHECK(std::memcmp(&scope, &scope_before, sizeof(scope)) == 0);

    CHECK(uasset_package_inspection_get_summary(nullptr, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_inspection_release(inspection);
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path base = argc > 1 ? std::filesystem::path(argv[1])
                                                : std::filesystem::temp_directory_path() /
                                                      "libuasset_section_inspection_malformed_api";
    test_invalid_arguments(base);
    test_truncated_packages(base);
    test_malformed_summary_fields(base);
    test_missing_section_query_behavior();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package.section_inspection_malformed_api\n";
        return 0;
    }
    return 1;
}
