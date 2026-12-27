// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/property/soft_path.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_sections.h"
#include "package/package_tables.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

enum NameIndex : std::int32_t {
    GNameNone = 0,
    GNamePackage = 1,
    GNameAsset = 2,
    GNameLegacyPath = 3,
    GNameCount = 4
};

constexpr std::uint16_t GIndexedModern = 0U;
constexpr std::uint16_t GIndexedLegacy = 1U;
constexpr std::int32_t GPreSoftObjectPathUe4 = 214;
constexpr std::int32_t GLegacySoftPathUe4 = 514;
constexpr std::int32_t GCurrentUe4 = 522;
constexpr std::int32_t GCurrentUe5 = 1018;
constexpr std::size_t GMetadataSectionOffset = 8U;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number,
                     bool swapped) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_utf8_string(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    append_i32(out, static_cast<std::int32_t>(length), swapped);
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    if (length == 0U) {
        append_i32(out, 0, swapped);
        return;
    }
    append_i32(out, static_cast<std::int32_t>(length + 1U), swapped);
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

libuasset::NameTable make_names() {
    libuasset::NameTable names;
    names.entries().resize(GNameCount);
    names.entries()[GNameNone].name = libuasset::FString::from_ascii("None");
    names.entries()[GNamePackage].name = libuasset::FString::from_ascii("Package");
    names.entries()[GNameAsset].name = libuasset::FString::from_ascii("Asset");
    names.entries()[GNameLegacyPath].name = libuasset::FString::from_ascii("LegacyPath");
    return names;
}

std::vector<std::uint8_t> build_metadata_object_prefix(std::int32_t object_count, bool swapped) {
    std::vector<std::uint8_t> out;
    append_i32(out, object_count, swapped);
    append_i32(out, 0, swapped); // NumRootMetaDataMap
    return out;
}

std::vector<std::uint8_t> build_modern_direct(bool swapped, std::int32_t package_name,
                                              std::int32_t asset_name, const char* sub_path) {
    std::vector<std::uint8_t> out = build_metadata_object_prefix(1, swapped);
    append_name_ref(out, package_name, 0, swapped);
    append_name_ref(out, asset_name, 0, swapped);
    append_utf8_string(out, sub_path, swapped);
    append_i32(out, 0, swapped); // tag count
    return out;
}

std::vector<std::uint8_t> build_legacy_fname_direct(bool swapped, std::int32_t asset_path,
                                                    const char* sub_path) {
    std::vector<std::uint8_t> out = build_metadata_object_prefix(1, swapped);
    append_name_ref(out, asset_path, 0, swapped);
    append_fstring(out, sub_path, swapped);
    append_i32(out, 0, swapped); // tag count
    return out;
}

std::vector<std::uint8_t> build_legacy_string_direct(bool swapped, const char* full_path) {
    std::vector<std::uint8_t> out = build_metadata_object_prefix(1, swapped);
    append_fstring(out, full_path, swapped);
    append_i32(out, 0, swapped); // tag count
    return out;
}

std::vector<std::uint8_t> build_indexed_key(bool swapped, std::int32_t path_index) {
    std::vector<std::uint8_t> out = build_metadata_object_prefix(1, swapped);
    append_i32(out, path_index, swapped);
    append_i32(out, 0, swapped); // tag count
    return out;
}

bool load_metadata_handle(const std::vector<std::uint8_t>& bytes, bool swapped,
                          const libuasset::PackageFileVersion& versions,
                          const libuasset::CustomVersionContainer& custom,
                          const libuasset::SoftObjectPathTable& soft_paths,
                          uasset_package& handle) {
    handle.package.names = make_names();
    handle.package.summary.versions = versions;
    handle.package.summary.custom_versions = custom;
    std::vector<std::uint8_t> padded(GMetadataSectionOffset, 0U);
    padded.insert(padded.end(), bytes.begin(), bytes.end());
    libuasset::BinaryReader reader(padded, swapped);
    libuasset::Diagnostics diagnostics;
    const libuasset::VersionView view(versions, custom);
    const libuasset::Status status = handle.package.metadata.read(
        reader, static_cast<std::int32_t>(GMetadataSectionOffset), view, handle.package.names,
        soft_paths, padded.size(), libuasset::ParseLimits{}, diagnostics);
    return status.has_value();
}

libuasset::PackageFileVersion make_versions(std::int32_t ue4, std::int32_t ue5) {
    libuasset::PackageFileVersion versions;
    versions.ue4 = ue4;
    versions.ue5 = ue5;
    versions.legacy_file_version = libuasset::kCurrentLegacyFileVersion;
    return versions;
}

libuasset::CustomVersionContainer make_modern_soft_path_versions() {
    libuasset::CustomVersionContainer custom;
    custom.set(libuasset::kFortniteMainBranchObjectVersionKey,
               libuasset::custom_version::kFortniteMainSoftObjectPathTrailingNulsMaintained);
    return custom;
}

libuasset::SoftObjectPathTable make_indexed_paths() {
    libuasset::SoftObjectPathTable table;
    libuasset::SoftObjectPath modern;
    modern.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    modern.package_name = {GNamePackage, 0};
    modern.asset_name = {GNameAsset, 0};
    modern.sub_path.bytes = "Sub/Index";
    table.entries.push_back(modern);
    libuasset::SoftObjectPath legacy;
    legacy.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
    legacy.legacy_asset_path = {GNameLegacyPath, 0};
    legacy.legacy_sub_path = libuasset::FString::from_ascii("IndexedLegacySub");
    table.entries.push_back(legacy);
    return table;
}

void check_formatted_getter(uasset_package& handle, const char* expected) {
    uasset_string formatted = {};
    std::uint32_t tag_count = 9U;
    uasset_error error = {};
    CHECK(uasset_package_get_metadata_object(&handle, 0U, &formatted, &tag_count, &error) ==
          UASSET_OK);
    CHECK(tag_count == 0U);
    CHECK(formatted.data != nullptr);
    if (formatted.data != nullptr) {
        CHECK(std::string(formatted.data, formatted.length) == expected);
    }
    uasset_string_release(&formatted);
}

void check_modern_direct(bool swapped) {
    const std::vector<std::uint8_t> bytes =
        build_modern_direct(swapped, GNamePackage, GNameAsset, "Sub/Key");
    const libuasset::PackageFileVersion versions = make_versions(GCurrentUe4, GCurrentUe5);
    const libuasset::CustomVersionContainer custom = make_modern_soft_path_versions();
    const libuasset::SoftObjectPathTable soft_paths;
    uasset_package handle{};
    CHECK(load_metadata_handle(bytes, swapped, versions, custom, soft_paths, handle));
    check_formatted_getter(handle, "Package.Asset:Sub/Key");

    uasset_soft_path_decoded key{};
    uasset_error error = {};
    CHECK(uasset_package_get_metadata_object_key(&handle, 0U, &key, &error) == UASSET_OK);
    CHECK(key.struct_size == static_cast<std::uint32_t>(sizeof(key)));
    CHECK(key.encoding == static_cast<std::uint32_t>(UASSET_SOFT_PATH_ENCODING_MODERN));
    CHECK(key.flags == 0U);
    CHECK(key.table_index == -1);
    CHECK(key.package_name.index == GNamePackage && key.package_name.number == 0);
    CHECK(key.asset_name.index == GNameAsset && key.asset_name.number == 0);
    CHECK(key.legacy_asset_path.index == 0 && key.legacy_asset_path.number == 0);
    CHECK(key.sub_path.data != nullptr && key.sub_path.length == 7U &&
          std::string(key.sub_path.data, key.sub_path.length) == "Sub/Key");
    CHECK(key.full_path.data == nullptr && key.full_path.length == 0U);
    CHECK(key.rendered_path.data != nullptr &&
          std::string(key.rendered_path.data, key.rendered_path.length) == "Package.Asset:Sub/Key");
    uasset_soft_path_decoded_release(&key);

    const std::vector<std::uint8_t> null_bytes =
        build_modern_direct(swapped, GNameNone, GNameNone, "");
    uasset_package null_handle{};
    CHECK(load_metadata_handle(null_bytes, swapped, versions, custom, soft_paths, null_handle));
    check_formatted_getter(null_handle, "");
    CHECK(uasset_package_get_metadata_object_key(&null_handle, 0U, &key, nullptr) == UASSET_OK);
    CHECK(key.encoding == static_cast<std::uint32_t>(UASSET_SOFT_PATH_ENCODING_MODERN));
    CHECK(key.table_index == -1);
    CHECK(key.sub_path.data != nullptr && key.sub_path.length == 0U);
    CHECK(key.rendered_path.data != nullptr && key.rendered_path.length == 0U);
    uasset_soft_path_decoded_release(&key);
}

void check_legacy_fname_direct(bool swapped) {
    const std::vector<std::uint8_t> bytes =
        build_legacy_fname_direct(swapped, GNameLegacyPath, "LegacySub");
    const libuasset::PackageFileVersion versions = make_versions(GLegacySoftPathUe4, 0);
    const libuasset::CustomVersionContainer custom;
    const libuasset::SoftObjectPathTable soft_paths;
    uasset_package handle{};
    CHECK(load_metadata_handle(bytes, swapped, versions, custom, soft_paths, handle));
    check_formatted_getter(handle, "LegacyPath:LegacySub");

    uasset_soft_path_decoded key{};
    CHECK(uasset_package_get_metadata_object_key(&handle, 0U, &key, nullptr) == UASSET_OK);
    CHECK(key.encoding ==
          static_cast<std::uint32_t>(UASSET_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING));
    CHECK(key.table_index == -1);
    CHECK(key.legacy_asset_path.index == GNameLegacyPath && key.legacy_asset_path.number == 0);
    CHECK(key.package_name.index == 0 && key.asset_name.index == 0);
    CHECK(key.sub_path.data != nullptr && key.sub_path.length == 9U &&
          std::string(key.sub_path.data, key.sub_path.length) == "LegacySub");
    CHECK(key.full_path.data == nullptr && key.full_path.length == 0U);
    CHECK(key.rendered_path.data != nullptr &&
          std::string(key.rendered_path.data, key.rendered_path.length) == "LegacyPath:LegacySub");
    uasset_soft_path_decoded_release(&key);
}

void check_legacy_string_direct(bool swapped) {
    const std::vector<std::uint8_t> bytes =
        build_legacy_string_direct(swapped, "/Game/Old/Asset.Old:Sub");
    const libuasset::PackageFileVersion versions = make_versions(GPreSoftObjectPathUe4, 0);
    const libuasset::CustomVersionContainer custom;
    const libuasset::SoftObjectPathTable soft_paths;
    uasset_package handle{};
    CHECK(load_metadata_handle(bytes, swapped, versions, custom, soft_paths, handle));
    check_formatted_getter(handle, "/Game/Old/Asset.Old:Sub");

    uasset_soft_path_decoded key{};
    CHECK(uasset_package_get_metadata_object_key(&handle, 0U, &key, nullptr) == UASSET_OK);
    CHECK(key.encoding ==
          static_cast<std::uint32_t>(UASSET_SOFT_PATH_ENCODING_LEGACY_FSTRING_ONLY));
    CHECK(key.table_index == -1);
    CHECK(key.package_name.index == 0 && key.asset_name.index == 0);
    CHECK(key.legacy_asset_path.index == 0);
    CHECK(key.sub_path.data == nullptr && key.sub_path.length == 0U);
    CHECK(key.full_path.data != nullptr &&
          std::string(key.full_path.data, key.full_path.length) == "/Game/Old/Asset.Old:Sub");
    CHECK(key.rendered_path.data != nullptr &&
          std::string(key.rendered_path.data, key.rendered_path.length) ==
              "/Game/Old/Asset.Old:Sub");
    uasset_soft_path_decoded_release(&key);
}

void check_indexed_keys(bool swapped) {
    const libuasset::PackageFileVersion versions = make_versions(GCurrentUe4, GCurrentUe5);
    const libuasset::CustomVersionContainer custom = make_modern_soft_path_versions();
    const libuasset::SoftObjectPathTable soft_paths = make_indexed_paths();

    std::vector<std::uint8_t> bytes =
        build_indexed_key(swapped, static_cast<std::int32_t>(GIndexedModern));
    uasset_package modern_handle{};
    CHECK(load_metadata_handle(bytes, swapped, versions, custom, soft_paths, modern_handle));
    check_formatted_getter(modern_handle, "Package.Asset:Sub/Index");
    uasset_soft_path_decoded key{};
    CHECK(uasset_package_get_metadata_object_key(&modern_handle, 0U, &key, nullptr) == UASSET_OK);
    CHECK(key.table_index == static_cast<std::int32_t>(GIndexedModern));
    CHECK(key.encoding == static_cast<std::uint32_t>(UASSET_SOFT_PATH_ENCODING_MODERN));
    CHECK(key.package_name.index == GNamePackage && key.asset_name.index == GNameAsset);
    CHECK(key.sub_path.data != nullptr &&
          std::string(key.sub_path.data, key.sub_path.length) == "Sub/Index");
    CHECK(key.rendered_path.data != nullptr &&
          std::string(key.rendered_path.data, key.rendered_path.length) ==
              "Package.Asset:Sub/Index");
    uasset_soft_path_decoded_release(&key);

    bytes = build_indexed_key(swapped, static_cast<std::int32_t>(GIndexedLegacy));
    uasset_package legacy_handle{};
    CHECK(load_metadata_handle(bytes, swapped, versions, custom, soft_paths, legacy_handle));
    check_formatted_getter(legacy_handle, "LegacyPath:IndexedLegacySub");
    CHECK(uasset_package_get_metadata_object_key(&legacy_handle, 0U, &key, nullptr) == UASSET_OK);
    CHECK(key.table_index == static_cast<std::int32_t>(GIndexedLegacy));
    CHECK(key.encoding ==
          static_cast<std::uint32_t>(UASSET_SOFT_PATH_ENCODING_LEGACY_FNAME_FSTRING));
    CHECK(key.legacy_asset_path.index == GNameLegacyPath);
    CHECK(key.sub_path.data != nullptr &&
          std::string(key.sub_path.data, key.sub_path.length) == "IndexedLegacySub");
    CHECK(key.rendered_path.data != nullptr &&
          std::string(key.rendered_path.data, key.rendered_path.length) ==
              "LegacyPath:IndexedLegacySub");
    uasset_soft_path_decoded_release(&key);
}

void check_errors() {
    const std::vector<std::uint8_t> bytes =
        build_modern_direct(false, GNamePackage, GNameAsset, "Sub/Key");
    const libuasset::PackageFileVersion versions = make_versions(GCurrentUe4, GCurrentUe5);
    const libuasset::CustomVersionContainer custom = make_modern_soft_path_versions();
    const libuasset::SoftObjectPathTable soft_paths;
    uasset_package handle{};
    CHECK(load_metadata_handle(bytes, false, versions, custom, soft_paths, handle));

    uasset_soft_path_decoded sentinel;
    std::memset(&sentinel, 0x5A, sizeof(sentinel));
    const uasset_soft_path_decoded before = sentinel;
    CHECK(uasset_package_get_metadata_object_key(nullptr, 0U, &sentinel, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_metadata_object_key(&handle, 0U, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_package_get_metadata_object_key(&handle, 1U, &sentinel, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&sentinel, &before, sizeof(sentinel)) == 0);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        check_modern_direct(swapped);
        check_legacy_fname_direct(swapped);
        check_legacy_string_direct(swapped);
        check_indexed_keys(swapped);
    }
    check_errors();
    if (GFailures == 0) {
        std::printf("[PASS] unit.metadata_object_key\n");
        return 0;
    }
    std::fprintf(stderr, "%d metadata object key check(s) failed\n", GFailures);
    return 1;
}
