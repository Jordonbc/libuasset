// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_sections.h"
#include "package/package_writer_layout.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    append_u32(out, static_cast<std::uint32_t>(value), swapped);
}

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 2U; ++index) {
        const std::uint32_t shift = swapped ? (1U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number,
                 bool swapped) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_ascii(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    const std::size_t length = std::strlen(text);
    append_i32(out, static_cast<std::int32_t>(length + 1U), swapped);
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

void append_ascii_bytes(std::vector<std::uint8_t>& out, const char* text, bool swapped) {
    append_ascii(out, text, swapped);
}

libuasset::PackageFileVersion current_versions() {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    versions.licensee = 0;
    return versions;
}

void test_metadata_writer_vectors() {
    libuasset::MetadataSection section;
    section.present = true;
    libuasset::MetadataRootEntry root;
    root.key = libuasset::NameRef{5, 0};
    root.value = libuasset::FString::from_ascii("V");
    section.root_entries.push_back(root);
    for (const bool swapped : {false, true}) {
        libuasset::PackageFileVersion files = current_versions();
        libuasset::CustomVersionContainer custom;
        const libuasset::VersionView view(files, custom);
        libuasset::SoftObjectPathTable paths;
        libuasset::BinaryWriter writer(swapped);
        CHECK(section.write(writer, view, paths).has_value());
        std::vector<std::uint8_t> expected;
        append_i32(expected, 0, swapped);
        append_i32(expected, 1, swapped);
        append_name(expected, 5, 0, swapped);
        append_ascii(expected, "V", swapped);
        CHECK(expected.size() == 22U && writer.bytes() == expected);
    }

    libuasset::MetadataSection indexed;
    indexed.present = true;
    libuasset::MetadataObjectEntry object;
    object.object_path.variant = libuasset::SoftObjectPath::Variant::legacy_fstring_only;
    object.object_path.legacy_full_path = libuasset::FString::from_ascii("/Game/Thing");
    object.tags.push_back(
        libuasset::MetadataTag{libuasset::NameRef{6, 0}, libuasset::FString::from_ascii("TV")});
    indexed.object_entries.push_back(object);
    libuasset::SoftObjectPathTable paths;
    paths.entries.push_back(object.object_path);
    libuasset::PackageFileVersion files = current_versions();
    libuasset::CustomVersionContainer custom;
    libuasset::BinaryWriter indexed_writer(true);
    CHECK(indexed.write(indexed_writer, libuasset::VersionView(files, custom), paths).has_value());
    std::vector<std::uint8_t> indexed_expected;
    append_i32(indexed_expected, 1, true);
    append_i32(indexed_expected, 0, true);
    append_i32(indexed_expected, 0, true);
    append_i32(indexed_expected, 1, true);
    append_name(indexed_expected, 6, 0, true);
    append_ascii(indexed_expected, "TV", true);
    CHECK(indexed_writer.bytes() == indexed_expected);

    // Missing indexed path is refused instead of writing a dangling index.
    libuasset::SoftObjectPathTable other_paths;
    libuasset::SoftObjectPath other_path = object.object_path;
    other_path.legacy_full_path = libuasset::FString::from_ascii("/Game/Other");
    other_paths.entries.push_back(other_path);
    libuasset::BinaryWriter missing_path_writer(false);
    const libuasset::Status missing_path =
        indexed.write(missing_path_writer, libuasset::VersionView(files, custom), other_paths);
    CHECK(!missing_path.has_value() &&
          missing_path.error().category == libuasset::ErrorCategory::preservation &&
          missing_path.error().section == "package-metadata" &&
          missing_path_writer.bytes().size() == 8U);

    // Empty UTF-16 root strings retain their canonical legacy framing.
    libuasset::MetadataSection empty_utf16;
    empty_utf16.present = true;
    libuasset::MetadataRootEntry empty_utf16_root;
    empty_utf16_root.key = libuasset::NameRef{1, 0};
    empty_utf16_root.value.encoding = libuasset::FString::Encoding::utf16;
    empty_utf16_root.value.encoded_as_zero_length = false;
    empty_utf16.root_entries.push_back(empty_utf16_root);
    libuasset::BinaryWriter empty_utf16_writer(false);
    CHECK(empty_utf16
              .write(empty_utf16_writer, libuasset::VersionView(files, custom),
                     libuasset::SoftObjectPathTable{})
              .has_value());
    std::vector<std::uint8_t> empty_utf16_expected;
    append_i32(empty_utf16_expected, 0, false);
    append_i32(empty_utf16_expected, 1, false);
    append_name(empty_utf16_expected, 1, 0, false);
    append_i32(empty_utf16_expected, -1, false);
    append_u16(empty_utf16_expected, 0U, false);
    CHECK(empty_utf16_writer.bytes() == empty_utf16_expected);

    // Indexed metadata object entries referencing a path absent from the table are refused
    // before emitting the object record; see missing_path above. Overflow-count guards in
    // MetadataSection::write cannot be triggered without an infeasible vector allocation,
    // so they are not forced here.
    libuasset::MetadataSection empty;
    libuasset::BinaryWriter empty_writer(false);
    CHECK(empty
              .write(empty_writer, libuasset::VersionView(files, custom),
                     libuasset::SoftObjectPathTable{})
              .has_value() &&
          empty_writer.bytes().size() == 8U);
}

void test_gatherable_writer_warnings_and_errors() {
    libuasset::GatherableTextSection section;
    libuasset::GatherableTextData entry;
    entry.source_metadata.entries.push_back(libuasset::LocMetadataObject::Entry{});
    entry.source_metadata.entries.back().type = 99;
    section.entries.push_back(entry);
    libuasset::BinaryWriter writer(false);
    libuasset::PackageFileVersion files = current_versions();
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView view(files, custom);
    const libuasset::Status status = section.write(writer, view, false);
    CHECK(!status.has_value() &&
          status.error().category == libuasset::ErrorCategory::invalid_argument &&
          status.error().message.find("invalid type 99") != std::string::npos);

    // A malformed nested object value is refused before emitting its object body.
    libuasset::GatherableTextSection nested;
    libuasset::GatherableTextData nested_entry;
    libuasset::LocMetadataObject::Entry array;
    array.type = 3;
    libuasset::LocMetadataValue child;
    child.type = 4;
    child.object_value = nullptr;
    array.array_values.push_back(child);
    nested_entry.source_metadata.entries.push_back(array);
    nested.entries.push_back(nested_entry);
    libuasset::BinaryWriter nested_writer(false);
    const libuasset::Status nested_status = nested.write(nested_writer, view, false);
    CHECK(!nested_status.has_value() &&
          nested_status.error().category == libuasset::ErrorCategory::invalid_argument &&
          nested_status.error().message.find("object value is null") != std::string::npos);
}

void test_registry_writer_boundaries() {
    libuasset::AssetRegistrySection section;
    section.has_dependency_offset_field = false;
    section.objects.clear();
    for (const bool swapped : {false, true}) {
        libuasset::BinaryWriter writer(swapped);
        CHECK(section.write(writer, current_versions(), 0U).has_value());
        std::vector<std::uint8_t> expected;
        append_i32(expected, 0, swapped);
        CHECK(writer.bytes() == expected);
    }

    libuasset::AssetRegistrySection gated;
    gated.has_dependency_offset_field = true;
    gated.dependency.present = true;
    gated.dependency.extra_package_dependencies.push_back(
        libuasset::ExtraPackageDependency{libuasset::NameRef{1, 0}, 3U});
    libuasset::PackageFileVersion old_versions = current_versions();
    old_versions.ue5 = libuasset::ue5_version::kAssetRegistryPackageBuildDependencies - 1;
    libuasset::BinaryWriter old_writer(false);
    const libuasset::Status old_status = gated.write(old_writer, old_versions, 0U);
    CHECK(!old_status.has_value() &&
          old_status.error().category == libuasset::ErrorCategory::preservation &&
          old_status.error().section == "asset-registry-dependencies");

    libuasset::PackageFileVersion current = current_versions();
    libuasset::BinaryWriter current_writer(false);
    CHECK(gated.write(current_writer, current, 0U).has_value());

    // Invalid dependency bit arrays are refused without emitting partial data.
    libuasset::AssetRegistrySection malformed_bits = gated;
    malformed_bits.dependency.import_used_in_game.num_bits = -1;
    libuasset::BinaryWriter malformed_bits_writer(false);
    const libuasset::Status malformed_bits_status =
        malformed_bits.write(malformed_bits_writer, current, 0U);
    CHECK(!malformed_bits_status.has_value() &&
          malformed_bits_status.error().category == libuasset::ErrorCategory::invalid_argument);
    libuasset::AssetRegistrySection short_bits = gated;
    short_bits.dependency.soft_package_used_in_game.num_bits = 33;
    short_bits.dependency.soft_package_used_in_game.words.clear();
    libuasset::BinaryWriter short_bits_writer(false);
    const libuasset::Status short_bits_status = short_bits.write(short_bits_writer, current, 0U);
    CHECK(!short_bits_status.has_value() &&
          short_bits_status.error().category == libuasset::ErrorCategory::invalid_argument);

    libuasset::AssetRegistrySection malformed_registry;
    malformed_registry.has_dependency_offset_field = false;
    libuasset::RegistryObjectEntry bad_object;
    bad_object.object_path = libuasset::FString::from_ascii("/Game/A");
    bad_object.object_class_name = libuasset::FString::from_ascii("Class");
    bad_object.tags.push_back(libuasset::RegistryTag{libuasset::FString::from_ascii("k"),
                                                     libuasset::FString::from_ascii("v")});
    malformed_registry.objects.push_back(bad_object);
    libuasset::BinaryWriter malformed_registry_writer(true);
    CHECK(malformed_registry.write(malformed_registry_writer, current, 0U).has_value());
    std::vector<std::uint8_t> registry_expected;
    append_i32(registry_expected, 1, true);
    append_ascii_bytes(registry_expected, "/Game/A", true);
    append_ascii_bytes(registry_expected, "Class", true);
    append_i32(registry_expected, 1, true);
    append_ascii_bytes(registry_expected, "k", true);
    append_ascii_bytes(registry_expected, "v", true);
    CHECK(malformed_registry_writer.bytes() == registry_expected);

    section.dependency.present = false;
    section.has_dependency_offset_field = true;
    libuasset::BinaryWriter offset_writer(true);
    CHECK(section.write(offset_writer, current, 0U).has_value());
    std::vector<std::uint8_t> expected(8U, 0xFFU);
    append_i32(expected, 0, true);
    CHECK(offset_writer.bytes() == expected);
}

void test_thumbnail_writer_vectors_and_limits() {
    libuasset::ThumbnailSection section;
    libuasset::ThumbnailTableEntry entry;
    entry.thumbnail.width = 4;
    entry.thumbnail.height = 5;
    entry.thumbnail.is_jpeg = false;
    entry.thumbnail.compressed_data = {1U, 2U, 3U};
    entry.object_class_name = libuasset::FString::empty();
    entry.object_path_without_package_name = libuasset::FString::empty();
    section.entries.push_back(entry);
    for (const bool swapped : {false, true}) {
        libuasset::BinaryWriter writer(swapped);
        const std::uint64_t section_offset = 100U;
        CHECK(section.write(writer, section_offset).has_value());
        std::vector<std::uint8_t> expected;
        append_i32(expected, 4, swapped);
        append_i32(expected, 5, swapped);
        append_i32(expected, 3, swapped);
        expected.insert(expected.end(), {1U, 2U, 3U});
        append_i32(expected, 1, swapped);
        append_i32(expected, 0, swapped);
        append_i32(expected, 0, swapped);
        append_i32(expected, static_cast<std::int32_t>(section_offset), swapped);
        CHECK(expected.size() == 31U && writer.bytes() == expected);
    }
    libuasset::BinaryWriter overflow_writer(false);
    const libuasset::Status overflow = section.write(
        overflow_writer, static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) + 1U);
    CHECK(!overflow.has_value() &&
          overflow.error().category == libuasset::ErrorCategory::invalid_argument &&
          overflow.error().section == "thumbnails");
}

void test_world_tile_preservation_boundary() {
    libuasset::ValueResult<libuasset::Package> created = libuasset::create_empty_package();
    CHECK(created.has_value());
    if (!created) {
        return;
    }
    created->world_tile_info.present = true;
    created->world_tile_info.info.position_x = 7;
    libuasset::HeaderBlobs blobs;
    const libuasset::Status status = libuasset::build_section_blobs(*created, false, blobs);
    CHECK(status.has_value() && blobs.has_world_tile && blobs.world_tile.size() == 76U);
    if (status && blobs.world_tile.size() == 76U) {
        CHECK(blobs.world_tile[0] == 7U);
    }
    std::vector<std::uint8_t> file(8U, 0U);
    file.insert(file.end(), blobs.world_tile.begin(), blobs.world_tile.end());
    libuasset::BinaryReader reader(file);
    libuasset::Diagnostics diagnostics;
    libuasset::WorldTileInfoSection parsed;
    CHECK(parsed
              .read(reader, 8, created->summary.versions, file.size(), libuasset::ParseLimits{},
                    diagnostics)
              .has_value());
    CHECK(parsed.present && parsed.info.position_x == 7);

    // Older world-tile gates remain refused without guessing missing ordinals.
    libuasset::PackageFileVersion old_versions = created->summary.versions;
    old_versions.ue4 = 521;
    libuasset::BinaryWriter writer(false);
    const libuasset::Status older =
        created->world_tile_info.write(writer, old_versions, libuasset::ParseLimits{});
    CHECK(!older.has_value() &&
          older.error().category == libuasset::ErrorCategory::unsupported_operation &&
          older.error().path == "WorldTileInfoDataOffset" && writer.bytes().empty());
}

} // namespace

int main() {
    test_metadata_writer_vectors();
    test_gatherable_writer_warnings_and_errors();
    test_registry_writer_boundaries();
    test_thumbnail_writer_vectors_and_limits();
    test_world_tile_preservation_boundary();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.metadata_registry_writer\n";
        return 0;
    }
    std::cerr << GFailures << " metadata/registry writer check(s) failed\n";
    return 1;
}
