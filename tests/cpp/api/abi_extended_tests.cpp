// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "support/package/golden_packages.h"

namespace {
int GFailures = 0;
void check_impl(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check_impl((expression), #expression, __LINE__)
constexpr std::uint32_t kPackageTag = 0x9E2A83C1u;
constexpr std::uint8_t kCoreObjectVersionGuid[16] = {
    0x3C, 0xC1, 0x5E, 0x37, 0xFB, 0x48, 0xE4, 0x06, 0xF0, 0x84, 0x00, 0xB5, 0x7E, 0x71, 0x2A, 0x26,
};
constexpr std::uint8_t kEditorObjectVersionGuid[16] = {
    0xED, 0x68, 0xB0, 0xE4, 0xE9, 0x42, 0x94, 0xF4, 0x0B, 0xDA, 0x31, 0xA2, 0x41, 0xBB, 0x46, 0x2E,
};
constexpr std::uint8_t kFortniteMainBranchGuid[16] = {
    0x86, 0x18, 0x1D, 0x60, 0x84, 0x4F, 0x64, 0xAC, 0xDE, 0xD3, 0x16, 0xAA, 0xD6, 0xC7, 0xEA, 0x0D,
};

constexpr std::size_t kExtendedSummarySize = 328;
constexpr std::size_t kExtendedPayloadOffset = 844;
constexpr std::size_t kExtendedBulkDataStart = 857;
constexpr std::size_t kExtendedFileSize = 861;
constexpr std::size_t kExtendedSoftPathOffset = 535;
constexpr std::size_t kExtendedSoftRefOffset = 788;
constexpr std::size_t kExtendedRegistryOffset = 812;
constexpr std::size_t kExtendedPreloadOffset = 844, kSavedHashSize = 20U;
constexpr std::size_t kExtendedNameCount = 12U, kExtendedImportCount = 2U,
                      kExtendedExportCount = 1U, kExtendedSoftPathCount = 2U,
                      kExtendedSoftRefCount = 2U, kExtendedPayloadSize = 13U;
constexpr std::int32_t kExtendedMetadataOffset = 584;
constexpr std::int32_t kExtendedImportsOffset = 592;
constexpr std::int32_t kExtendedExportsOffset = 672;
constexpr std::int32_t kExtendedDependsOffset = 784;
constexpr std::int32_t kExtendedSearchableNamesOffset = 804;
constexpr std::int32_t kExtendedImportTypeHierarchiesOffset = 808;
constexpr std::size_t kExtendedRegistryDependencyOffset = 824U;
constexpr std::size_t kTrailerHeaderFixedSize = 28U, kTrailerLength = 48U, kTrailerFooterSize = 20U,
                      kPayloadTocFieldOffset = 296U;
constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL,
                        kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::size_t kTruncatedPrefixSize = 300U, kEndTagPaddingSize = 4U,
                      kSentinelPayloadSize = 123U;
constexpr std::int32_t kMissingExportReference = 3;
constexpr std::int64_t kExtendedScriptSerializationEnd = 9;
constexpr std::uint32_t kTrailerVersion = 2U, kLegacyUe3Version = 864U, kPackageUe4Version = 522U,
                        kPackageUe5Version = 1018U, kCustomVersionCount = 3U,
                        kAllBits32 = 0xFFFFFFFFU;
constexpr std::size_t kGuidSize = 16U, kEngineVersionSize = 14U;
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 8u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 16u) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 24u) & 0xFFu));
}
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    const std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (unsigned int shift = 0; shift < 64u; shift += 8u) {
        out.push_back(static_cast<std::uint8_t>((bits >> shift) & 0xFFu));
    }
}
void append_zeros(std::vector<std::uint8_t>& out, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        out.push_back(0);
    }
}
void append_bytes(std::vector<std::uint8_t>& out, const std::uint8_t* data, std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        out.push_back(data[index]);
    }
}
std::size_t ascii_length(const char* text) {
    std::size_t length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}
void append_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = ascii_length(text);
    append_u32(out, static_cast<std::uint32_t>(length + 1u));
    for (std::size_t index = 0; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0);
}
void append_name_entry(std::vector<std::uint8_t>& out, const char* text) {
    append_fstring(out, text);
    append_zeros(out, 4);
}
void append_name_ref(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number) {
    append_u32(out, index);
    append_u32(out, number);
}
void append_utf8_string(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = ascii_length(text);
    append_u32(out, static_cast<std::uint32_t>(length));
    for (std::size_t index = 0; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
}
void append_extended_summary(std::vector<std::uint8_t>& out) {
    append_u32(out, kPackageTag);
    append_i32(out, -9);
    append_u32(out, kLegacyUe3Version);
    append_u32(out, kPackageUe4Version);
    append_u32(out, kPackageUe5Version);
    append_u32(out, 0u);
    append_zeros(out, kSavedHashSize);
    append_u32(out, static_cast<std::uint32_t>(kExtendedPayloadOffset));
    append_u32(out, kCustomVersionCount);
    append_bytes(out, kCoreObjectVersionGuid, kGuidSize);
    append_i32(out, 4);
    append_bytes(out, kEditorObjectVersionGuid, kGuidSize);
    append_i32(out, 3);
    append_bytes(out, kFortniteMainBranchGuid, kGuidSize);
    append_i32(out, 192);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_i32(out, static_cast<std::int32_t>(kExtendedNameCount));
    append_i32(out, static_cast<std::int32_t>(kExtendedSummarySize));
    append_i32(out, static_cast<std::int32_t>(kExtendedSoftPathCount));
    append_i32(out, static_cast<std::int32_t>(kExtendedSoftPathOffset));
    append_u32(out, 0u);
    append_i32(out, 0);
    append_i32(out, kExtendedMetadataOffset);
    append_i32(out, static_cast<std::int32_t>(kExtendedExportCount));
    append_i32(out, kExtendedExportsOffset);
    append_i32(out, static_cast<std::int32_t>(kExtendedImportCount));
    append_i32(out, kExtendedImportsOffset);
    append_i32(out, 0);
    append_i32(out, kExtendedDependsOffset);
    append_i32(out, 0);
    append_i32(out, kExtendedDependsOffset);
    append_i32(out, kExtendedMetadataOffset);
    append_i32(out, kExtendedDependsOffset);
    append_i32(out, static_cast<std::int32_t>(kExtendedSoftRefCount));
    append_i32(out, static_cast<std::int32_t>(kExtendedSoftRefOffset));
    append_i32(out, kExtendedSearchableNamesOffset);
    append_u32(out, 0u);
    append_i32(out, 0);
    append_i32(out, kExtendedImportTypeHierarchiesOffset);
    append_zeros(out, kGuidSize);
    append_i32(out, 1);
    append_i32(out, 1);
    append_i32(out, static_cast<std::int32_t>(kExtendedNameCount));
    append_zeros(out, kEngineVersionSize);
    append_zeros(out, kEngineVersionSize);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_i32(out, static_cast<std::int32_t>(kExtendedRegistryOffset));
    append_i64(out, static_cast<std::int64_t>(kExtendedBulkDataStart));
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_i32(out, -1);
    append_i32(out, static_cast<std::int32_t>(kExtendedPreloadOffset));
    append_i32(out, 1);
    append_i64(out, -1);
    append_u32(out, kAllBits32);
}
void append_import(std::vector<std::uint8_t>& out, std::uint32_t class_package_index,
                   std::uint32_t class_name_index, std::int32_t outer_index,
                   std::uint32_t object_name_index, std::uint32_t package_name_index) {
    append_name_ref(out, class_package_index, 0);
    append_name_ref(out, class_name_index, 0);
    append_i32(out, outer_index);
    append_name_ref(out, object_name_index, 0);
    append_name_ref(out, package_name_index, 0);
    append_u32(out, 0u);
}
void append_export(std::vector<std::uint8_t>& out, std::int32_t outer_index,
                   std::uint32_t object_name_index, std::uint64_t serial_size,
                   std::uint64_t serial_offset, std::uint64_t script_end_offset) {
    append_i32(out, -2);
    append_i32(out, 0);
    append_i32(out, 0);
    append_i32(out, outer_index);
    append_name_ref(out, object_name_index, 0);
    append_u32(out, 0u);
    append_i64(out, static_cast<std::int64_t>(serial_size));
    append_i64(out, static_cast<std::int64_t>(serial_offset));
    append_zeros(out, 32);
    append_i32(out, -1);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_u32(out, 0u);
    append_i64(out, 0);
    append_i64(out, static_cast<std::int64_t>(script_end_offset));
}
std::vector<std::uint8_t> build_extended_fixture() {
    const char* names[kExtendedNameCount] = {
        "None",     "/Script/CoreUObject", "Class",     "Object",   "Package",   "TV01", "SoftPkgA",
        "SoftPkgB", "SoftPackage",         "SoftAsset", "OtherPkg", "OtherAsset"};

    std::vector<std::uint8_t> names_section;
    for (std::size_t index = 0; index < kExtendedNameCount; ++index) {
        append_name_entry(names_section, names[index]);
    }

    std::vector<std::uint8_t> soft_paths_section;
    append_name_ref(soft_paths_section, 8, 0);
    append_name_ref(soft_paths_section, 9, 0);
    append_utf8_string(soft_paths_section, "SubObject");
    append_name_ref(soft_paths_section, 10, 0);
    append_name_ref(soft_paths_section, 11, 0);
    append_utf8_string(soft_paths_section, "");

    std::vector<std::uint8_t> metadata_section;
    append_i32(metadata_section, 0);
    append_i32(metadata_section, 0);

    std::vector<std::uint8_t> imports_section;
    append_import(imports_section, 1, 4, 0, 1, 0);
    append_import(imports_section, 1, 2, -1, 3, 0);

    std::vector<std::uint8_t> depends_section;
    append_i32(depends_section, 0);

    std::vector<std::uint8_t> soft_refs_section;
    append_name_ref(soft_refs_section, 6, 0);
    append_name_ref(soft_refs_section, 7, 2);

    std::vector<std::uint8_t> searchable_section;
    append_i32(searchable_section, 0);
    std::vector<std::uint8_t> ith_section;
    append_i32(ith_section, 0);

    const std::size_t dependency_offset = kExtendedRegistryDependencyOffset;
    const std::size_t payload_offset = kExtendedPayloadOffset;

    std::vector<std::uint8_t> exports_section;
    append_export(exports_section, 0, 5, kExtendedPayloadSize, payload_offset,
                  kExtendedScriptSerializationEnd);

    std::vector<std::uint8_t> registry_section;
    append_i64(registry_section, static_cast<std::int64_t>(dependency_offset));
    append_i32(registry_section, 0);
    append_i32(registry_section, 2);
    append_u32(registry_section, 3u);
    append_i32(registry_section, 2);
    append_u32(registry_section, 3u);
    append_i32(registry_section, 0);

    std::vector<std::uint8_t> out;
    out.reserve(kExtendedFileSize);
    append_extended_summary(out);
    out.insert(out.end(), names_section.begin(), names_section.end());
    out.insert(out.end(), soft_paths_section.begin(), soft_paths_section.end());
    out.insert(out.end(), metadata_section.begin(), metadata_section.end());
    out.insert(out.end(), imports_section.begin(), imports_section.end());
    out.insert(out.end(), exports_section.begin(), exports_section.end());
    out.insert(out.end(), depends_section.begin(), depends_section.end());
    out.insert(out.end(), soft_refs_section.begin(), soft_refs_section.end());
    out.insert(out.end(), searchable_section.begin(), searchable_section.end());
    out.insert(out.end(), ith_section.begin(), ith_section.end());
    out.insert(out.end(), registry_section.begin(), registry_section.end());
    out.push_back(0u);
    append_name_ref(out, 0, 0);
    append_zeros(out, kEndTagPaddingSize);
    append_u32(out, kPackageTag);
    return out;
}
void append_trailer_footer(std::vector<std::uint8_t>& out, std::uint64_t trailer_length) {
    const std::uint64_t footer_tag = kTrailerFooterMagic;
    for (unsigned int shift = 0; shift < 64u; shift += 8u) {
        out.push_back(static_cast<std::uint8_t>((footer_tag >> shift) & 0xFFu));
    }
    for (unsigned int shift = 0; shift < 64u; shift += 8u) {
        out.push_back(static_cast<std::uint8_t>((trailer_length >> shift) & 0xFFu));
    }
    append_u32(out, kPackageTag);
}
std::vector<std::uint8_t> build_trailer_fixture() {
    std::vector<std::uint8_t> out = test_fixtures::build_f1_package();
    const std::size_t trailer_offset = out.size();
    const std::size_t trailer_length = kTrailerLength;

    const std::uint32_t payload_toc_field = static_cast<std::uint32_t>(kPayloadTocFieldOffset);
    out[payload_toc_field] = static_cast<std::uint8_t>(trailer_offset & 0xFFu);
    out[payload_toc_field + 1U] = static_cast<std::uint8_t>((trailer_offset >> 8u) & 0xFFu);
    out[payload_toc_field + 2U] = static_cast<std::uint8_t>((trailer_offset >> 16u) & 0xFFu);
    out[payload_toc_field + 3U] = static_cast<std::uint8_t>((trailer_offset >> 24u) & 0xFFu);
    out[payload_toc_field + 4U] = 0;
    out[payload_toc_field + 5U] = 0;
    out[payload_toc_field + 6U] = 0;
    out[payload_toc_field + 7U] = 0;

    const std::uint64_t header_tag = kTrailerHeaderMagic;
    for (unsigned int shift = 0; shift < 64u; shift += 8u) {
        out.push_back(static_cast<std::uint8_t>((header_tag >> shift) & 0xFFu));
    }
    append_i32(out, static_cast<std::int32_t>(kTrailerVersion));
    append_u32(out, kTrailerHeaderFixedSize);
    append_i64(out, 0);
    append_i32(out, 0);
    append_trailer_footer(out, trailer_length);
    return out;
}
std::string read_uasset_string(uasset_string* value) {
    std::string text;
    if (value->data != nullptr) {
        text.assign(value->data, value->length);
    }
    uasset_string_release(value);
    return text;
}
void test_extended_soft_reference_fixture() {
    std::vector<std::uint8_t> bytes = build_extended_fixture();
    CHECK(bytes.size() == kExtendedFileSize);

    uasset_error error;
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_INTERNAL;
    error.has_offset = 1U;
    error.offset = 99U;
    std::strcpy(error.section, "stale");

    uasset_open_options options;
    uasset_open_options_init(&options);
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::cerr << "extended fixture open error: " << error.message << "\n";
        return;
    }
    CHECK(error.code == UASSET_OK);
    CHECK(error.has_offset == 0U);
    CHECK(error.offset == 0U);
    CHECK(error.section[0] == '\0');

    bytes.clear();
    CHECK(uasset_package_name_count(package) == static_cast<std::uint32_t>(kExtendedNameCount));
    CHECK(uasset_package_import_count(package) == static_cast<std::uint32_t>(kExtendedImportCount));
    CHECK(uasset_package_export_count(package) == static_cast<std::uint32_t>(kExtendedExportCount));
    CHECK(uasset_package_soft_package_reference_count(package) ==
          static_cast<std::uint32_t>(kExtendedSoftRefCount));
    CHECK(uasset_package_soft_object_path_count(package) ==
          static_cast<std::uint32_t>(kExtendedSoftPathCount));

    uasset_package_info info;
    std::memset(&info, 0xAA, sizeof(info));
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(uasset_package_info)));
    CHECK(info.name_count == static_cast<std::uint32_t>(kExtendedNameCount));
    CHECK(info.import_count == static_cast<std::uint32_t>(kExtendedImportCount));
    CHECK(info.export_count == static_cast<std::uint32_t>(kExtendedExportCount));
    CHECK(info.soft_package_reference_count == static_cast<std::uint32_t>(kExtendedSoftRefCount));
    CHECK(info.soft_object_path_count == static_cast<std::uint32_t>(kExtendedSoftPathCount));
    CHECK(info.total_header_size == static_cast<std::int32_t>(kExtendedPayloadOffset));
    CHECK(info.bulk_data_start_offset == static_cast<std::int64_t>(kExtendedBulkDataStart));
    CHECK(info.payload_toc_offset == -1);
    CHECK(info.data_resource_offset == -1);
    CHECK(info.has_saved_hash == 1U);
    CHECK(info.saved_hash_verified == 0U);
    CHECK(info.has_trailer == 0U);
    CHECK(info.byte_swapped == 0U);
    CHECK(info.reserved[0] == 0U);
    CHECK(info.reserved[1] == 0U);
    CHECK(info.diagnostic_count >= 1U);

    uasset_name_ref reference{};
    CHECK(uasset_package_get_soft_package_reference(package, 0U, &reference, &error) == UASSET_OK);
    CHECK(reference.index == 6);
    CHECK(reference.number == 0);
    CHECK(uasset_package_get_soft_package_reference(package, 1U, &reference, &error) == UASSET_OK);
    CHECK(reference.index == 7);
    CHECK(reference.number == 2);

    uasset_string resolved{};
    CHECK(uasset_package_resolve_name(package, reference, &resolved, &error) == UASSET_OK);
    CHECK(read_uasset_string(&resolved) == "SoftPkgB_2");

    uasset_name_ref unreferenced{};
    CHECK(uasset_package_get_soft_package_reference(package, 2U, &unreferenced, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_soft_package_reference(package, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_soft_package_reference(nullptr, 0U, &unreferenced, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    uasset_string path{};
    CHECK(uasset_package_get_soft_object_path(package, 0U, &path, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(std::string(path.data, path.length) == "SoftPackage.SoftAsset:SubObject");
    CHECK(path.data[path.length] == '\0');
    uasset_string_release(&path);
    CHECK(path.data == nullptr);
    CHECK(path.length == 0U);
    uasset_string_release(&path);

    CHECK(uasset_package_get_soft_object_path(package, 1U, &path, &error) == UASSET_OK);
    CHECK(read_uasset_string(&path) == "OtherPkg.OtherAsset");

    uasset_string out_of_range{};
    CHECK(uasset_package_get_soft_object_path(package, 2U, &out_of_range, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_string_release(&out_of_range);
    CHECK(uasset_package_get_soft_object_path(package, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_soft_object_path(nullptr, 0U, &out_of_range, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0;
    CHECK(uasset_package_get_export_payload(package, 0U, &payload, &payload_size, &error) ==
          UASSET_OK);
    CHECK(payload_size == kExtendedPayloadSize);
    CHECK(payload != nullptr);
    if (payload != nullptr) {
        CHECK(payload[0] == 0U);
    }

    /* The zero SavedHash placeholder fails verification when requested. */
    uasset_open_options verify_options;
    uasset_open_options_init(&verify_options);
    verify_options.verify_saved_hash = 1U;
    std::vector<std::uint8_t> rebuilt = build_extended_fixture();
    uasset_package* unverified =
        uasset_package_open_memory(rebuilt.data(), rebuilt.size(), &verify_options, &error);
    CHECK(unverified == nullptr);
    CHECK(error.code == UASSET_ERROR_HASH_MISMATCH);
    CHECK(std::string(error.category) == "hash-mismatch");

    uasset_package_release(package);
}
void test_trailer_and_info_fields() {
    std::vector<std::uint8_t> bytes = build_trailer_fixture();
    CHECK(bytes.size() == test_fixtures::kF1Size + kTrailerLength);

    uasset_error error;
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1U;
    uasset_package* rejected =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
    CHECK(rejected == nullptr);
    CHECK(error.code == UASSET_ERROR_HASH_MISMATCH);

    options.verify_saved_hash = 0U;
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        std::cerr << "trailer fixture open error: " << error.message << "\n";
        return;
    }

    uasset_package_info info{};
    CHECK(uasset_package_get_info(package, &info, &error) == UASSET_OK);
    CHECK(info.has_trailer == 1U);
    CHECK(info.payload_toc_offset == static_cast<std::int64_t>(test_fixtures::kF1Size));
    CHECK(info.data_resource_offset == -1);
    CHECK(info.bulk_data_start_offset ==
          static_cast<std::int64_t>(test_fixtures::kF1BulkDataStartOffset));
    CHECK(info.total_header_size == test_fixtures::kF1PayloadOffset);
    CHECK(info.name_count == 6U);
    CHECK(info.export_count == 1U);
    CHECK(info.soft_package_reference_count == 0U);
    CHECK(info.soft_object_path_count == 0U);
    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);

    /* A bad trailer footer magic is a structural error. */
    std::vector<std::uint8_t> bad_trailer = bytes;
    bad_trailer[bad_trailer.size() - kTrailerFooterSize] ^= 0xFFU;
    uasset_package* malformed =
        uasset_package_open_memory(bad_trailer.data(), bad_trailer.size(), nullptr, &error);
    CHECK(malformed == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(error.message[0] != '\0');

    uasset_package_release(package);
}
void test_open_memory_options_and_errors() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error error;

    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    CHECK(error.code == UASSET_OK);
    uasset_package_release(package);

    uasset_open_options zero_options{};
    CHECK(zero_options.struct_size == 0U);
    package = uasset_package_open_memory(bytes.data(), bytes.size(), &zero_options, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    uasset_open_options init_options;
    uasset_open_options_init(&init_options);
    package = uasset_package_open_memory(bytes.data(), bytes.size(), &init_options, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    uasset_open_options large_options;
    uasset_open_options_init(&large_options);
    large_options.struct_size = static_cast<std::uint32_t>(sizeof(large_options) + 16U);
    package = uasset_package_open_memory(bytes.data(), bytes.size(), &large_options, &error);
    CHECK(package != nullptr);
    uasset_package_release(package);

    const std::uint32_t small_sizes[3] = {
        1U, 4U, static_cast<std::uint32_t>(sizeof(uasset_open_options) - 1U)};
    for (std::size_t index = 0; index < 3U; ++index) {
        uasset_open_options bad_options;
        uasset_open_options_init(&bad_options);
        bad_options.struct_size = small_sizes[index];
        uasset_package* bad =
            uasset_package_open_memory(bytes.data(), bytes.size(), &bad_options, &error);
        CHECK(bad == nullptr);
        CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
        CHECK(std::string(error.category) == "invalid-argument");
        CHECK(error.message[0] != '\0');
    }

    CHECK(uasset_package_open_memory(nullptr, 8U, nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package* empty_null = uasset_package_open_memory(nullptr, 0U, nullptr, &error);
    CHECK(empty_null == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");

    const std::uint8_t short_buffer[8] = {0};
    CHECK(uasset_package_open_memory(short_buffer, 0U, nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(uasset_package_open_memory(short_buffer, sizeof(short_buffer), nullptr, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);

    std::vector<std::uint8_t> truncated = bytes;
    truncated.resize(kTruncatedPrefixSize);
    CHECK(uasset_package_open_memory(truncated.data(), truncated.size(), nullptr, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.category[0] != '\0');

    std::vector<std::uint8_t> bad_end_tag = bytes;
    bad_end_tag[bad_end_tag.size() - 1U] ^= 0xFFU;
    CHECK(uasset_package_open_memory(bad_end_tag.data(), bad_end_tag.size(), nullptr, &error) ==
          nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");

    /* Null error output is accepted on both success and failure. */
    CHECK(uasset_package_open_memory(nullptr, 8U, nullptr, nullptr) == nullptr);
    package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    uasset_package_release(package);

    /* A successful call clears all previously populated error fields. */
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_INTERNAL;
    error.has_offset = 1U;
    error.offset = 123U;
    std::strcpy(error.category, "stale");
    std::strcpy(error.message, "stale message");
    std::strcpy(error.section, "stale-section");
    package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    CHECK(error.struct_size == static_cast<std::uint32_t>(sizeof(uasset_error)));
    CHECK(error.code == UASSET_OK);
    CHECK(error.category[0] == '\0');
    CHECK(error.message[0] == '\0');
    CHECK(error.section[0] == '\0');
    CHECK(error.has_offset == 0U);
    CHECK(error.offset == 0U);
    uasset_package_release(package);
}
void test_validate_malformed_and_hash() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error error;
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    CHECK(uasset_package_validate(package, 0U, &error) == UASSET_OK);
    CHECK(error.code == UASSET_OK);
    CHECK(uasset_package_validate(package, 1U, &error) == UASSET_ERROR_HASH_MISMATCH);
    CHECK(error.code == UASSET_ERROR_HASH_MISMATCH);
    CHECK(std::string(error.category) == "hash-mismatch");
    CHECK(error.message[0] != '\0');
    CHECK(uasset_package_validate(package, 1U, nullptr) == UASSET_ERROR_HASH_MISMATCH);

    /* A tampered payload also fails verification, including with NULL error. */
    std::vector<std::uint8_t> tampered = bytes;
    tampered[test_fixtures::kF1PayloadOffset] ^= 0x01U;
    uasset_package* tampered_package =
        uasset_package_open_memory(tampered.data(), tampered.size(), nullptr, &error);
    CHECK(tampered_package != nullptr);
    if (tampered_package != nullptr) {
        CHECK(uasset_package_validate(tampered_package, 1U, &error) == UASSET_ERROR_HASH_MISMATCH);
        CHECK(error.code == UASSET_ERROR_HASH_MISMATCH);
        uasset_package_release(tampered_package);
    }

    /* Structural failures are reported separately from hash mismatches. */
    std::vector<std::uint8_t> corrupt_offset = bytes;
    const std::size_t export_offset_field = 495U + 36U;
    corrupt_offset[export_offset_field] = 0xFFU;
    corrupt_offset[export_offset_field + 1U] = 0xFFU;
    corrupt_offset[export_offset_field + 2U] = 0xFFU;
    corrupt_offset[export_offset_field + 3U] = 0x7FU;
    uasset_package* malformed =
        uasset_package_open_memory(corrupt_offset.data(), corrupt_offset.size(), nullptr, &error);
    CHECK(malformed == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code != UASSET_ERROR_HASH_MISMATCH);
    CHECK(std::string(error.category) == "malformed-structure");
    uasset_package_release(package);

    /* Self-serialization validation rejects an invalid programmatic graph. */
    uasset_package* programmatic = uasset_package_create(&error);
    CHECK(programmatic != nullptr);
    if (programmatic != nullptr) {
        uasset_export_info export_info{};
        export_info.outer_index = 7;
        export_info.object_name = uasset_name_ref{0, 0};
        export_info.first_export_dependency = -1;
        const std::uint8_t payload[1] = {0};
        std::uint32_t export_index = 0;
        CHECK(uasset_package_add_export(programmatic, &export_info, payload, sizeof(payload),
                                        &export_index, &error) == UASSET_OK);
        CHECK(export_index == 0U);
        CHECK(uasset_package_validate(programmatic, 1U, &error) != UASSET_OK);
        CHECK(error.code == UASSET_ERROR_INTERNAL ||
              error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(error.code != UASSET_ERROR_HASH_MISMATCH);
        CHECK(error.message[0] != '\0');
        uasset_package_release(programmatic);
    }
}
void test_queries_invalid_arguments_and_lifetimes() {
    const std::vector<std::uint8_t> bytes = test_fixtures::build_f1_package();
    uasset_error error;
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }

    uasset_reference_kind kind = UASSET_REFERENCE_EXPORT;
    std::int32_t resolved_index = 42;
    const std::int32_t invalid_indexes[5] = {std::numeric_limits<std::int32_t>::min(), -3, 3,
                                             std::numeric_limits<std::int32_t>::max(), 100};
    for (std::size_t index = 0; index < 5U; ++index) {
        CHECK(uasset_package_classify_reference(package, invalid_indexes[index], &kind,
                                                &resolved_index, &error) == UASSET_OK);
        CHECK(kind == UASSET_REFERENCE_INVALID);
        CHECK(resolved_index == -1);
        CHECK(error.code == UASSET_OK);
    }

    CHECK(uasset_package_classify_reference(package, 0, &kind, &resolved_index, &error) ==
          UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_NULL);
    CHECK(resolved_index == -1);
    CHECK(uasset_package_classify_reference(package, 1, &kind, &resolved_index, &error) ==
          UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_EXPORT);
    CHECK(resolved_index == 0);
    CHECK(uasset_package_classify_reference(package, -1, &kind, &resolved_index, &error) ==
          UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_IMPORT);
    CHECK(resolved_index == 0);
    CHECK(uasset_package_classify_reference(package, -2, &kind, &resolved_index, &error) ==
          UASSET_OK);
    CHECK(kind == UASSET_REFERENCE_IMPORT);
    CHECK(resolved_index == 1);

    uasset_reference_kind kept_kind = UASSET_REFERENCE_NULL;
    std::int32_t kept_index = 77;
    CHECK(uasset_package_classify_reference(package, 1, nullptr, &kept_index, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(kept_index == 77);
    CHECK(uasset_package_classify_reference(package, 1, &kept_kind, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(kept_kind == UASSET_REFERENCE_NULL);

    uasset_string path{};
    CHECK(uasset_package_resolve_reference(package, kMissingExportReference, &path, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.category[0] != '\0');
    CHECK(path.data == nullptr);
    uasset_string_release(&path);

    const std::uint8_t* payload = reinterpret_cast<const std::uint8_t*>(&package);
    std::size_t payload_size = kSentinelPayloadSize;
    CHECK(uasset_package_get_export_payload(package, 0U, nullptr, &payload_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(payload_size == kSentinelPayloadSize);
    CHECK(uasset_package_get_export_payload(package, 0U, &payload, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(payload != nullptr);
    CHECK(uasset_package_get_export_payload(package, 5U, &payload, &payload_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_package_info info{};
    CHECK(uasset_package_get_info(nullptr, &info, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_info(package, nullptr, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_info(nullptr, nullptr, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_string_release(nullptr);
    uasset_buffer_release(nullptr);

    uasset_write_options zero_write{};
    uint8_t* output = nullptr;
    std::size_t output_size = 0;
    CHECK(uasset_package_write_memory(package, &zero_write, &output, &output_size, &error) ==
          UASSET_OK);
    CHECK(output != nullptr);
    CHECK(output_size > 32U);
    uasset_buffer_release(output);

    uasset_write_options bad_write;
    uasset_write_options_init(&bad_write);
    bad_write.struct_size = static_cast<std::uint32_t>(sizeof(uasset_write_options) - 1U);
    output = nullptr;
    output_size = 0;
    CHECK(uasset_package_write_memory(package, &bad_write, &output, &output_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(output == nullptr);
    CHECK(output_size == 0U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

} // namespace
int main(int argc, char** argv) {
    const char* output_path =
        argc > 1 && argv[1] != nullptr ? argv[1] : "abi_extended_cpp_output.uasset";
    (void)output_path;

    test_extended_soft_reference_fixture();
    test_trailer_and_info_fields();
    test_open_memory_options_and_errors();
    test_validate_malformed_and_hash();
    test_queries_invalid_arguments_and_lifetimes();

    if (GFailures == 0) {
        std::cout << "[PASS] integration.cpp.abi_extended\n";
        return 0;
    }
    std::cerr << GFailures << " C++ ABI extended check(s) failed\n";
    return 1;
}
