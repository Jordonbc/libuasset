// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_section_validation.h"
#include "package/package_sections.h"
#include "package/package_tables.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::uint64_t kSectionOffset = 4U;
constexpr std::uint64_t kHeaderLimit = 8U;
constexpr std::uint64_t kWorldTileInputSize = 84U;
constexpr unsigned kBitsPerByte = 8U;
constexpr unsigned kUint32Bits = 32U;
constexpr std::uint32_t kLowByteMask = 0xFFU;
constexpr std::int32_t kInvalidMetadataType = 5;
constexpr std::int32_t kCurrentUE4 = 522;
constexpr std::int64_t kThumbnailWidthOffset = 0;
constexpr std::int64_t kThumbnailHeightOffset = 4;

void append_le_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (unsigned int shift = 0U; shift < kUint32Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((raw >> shift) & kLowByteMask));
    }
}

void write_le_i32_at(std::vector<std::uint8_t>& bytes, std::uint64_t offset, std::int32_t value) {
    if (offset + 4U > bytes.size()) {
        ++GFailures;
        std::fprintf(stderr, "FAIL write offset %llu is outside test fixture\n",
                     static_cast<unsigned long long>(offset));
        return;
    }
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (unsigned int shift = 0U; shift < kUint32Bits; shift += kBitsPerByte) {
        bytes[static_cast<std::size_t>(offset) + shift / kBitsPerByte] =
            static_cast<std::uint8_t>((raw >> shift) & kLowByteMask);
    }
}

void check_section_error(const libuasset::Status& status, const char* section, const char* path,
                         const char* message_fragment) {
    CHECK(!status.has_value());
    if (status) {
        return;
    }
    CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    CHECK(status.error().section == section);
    if (status.error().path != path ||
        status.error().message.find(message_fragment) == std::string::npos) {
        std::fprintf(stderr,
                     "section error mismatch: section='%s' path='%s' message='%s' "
                     "(expected path='%s' fragment='%s')\n",
                     status.error().section.c_str(), status.error().path.c_str(),
                     status.error().message.c_str(), path, message_fragment);
    }
    CHECK(status.error().path == path);
    CHECK(status.error().message.find(message_fragment) != std::string::npos);
}

void test_offset_and_count_validations() {
    libuasset::PackageFileVersion files;
    files.legacy_file_version = -9;
    files.ue4 = kCurrentUE4;
    files.ue5 = 1018;
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView versions(files, custom);
    libuasset::NameTable names;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    {
        const std::vector<std::uint8_t> bytes;
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftObjectPathTable table;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            table.read(reader, 0, -1, versions, names, kHeaderLimit, limits, diagnostics, end);
        check_section_error(status, "soft-object-path-list", "SoftObjectPathsOffset", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes;
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 0, -1, versions, kHeaderLimit, limits, diagnostics);
        check_section_error(status, "gatherable-text", "GatherableTextDataOffset", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::DependsMap map;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            map.read(reader, 0, -1, 0, kHeaderLimit, limits, diagnostics, end);
        check_section_error(status, "depends-map", "DependsOffset", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::DependsMap map;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            map.read(reader, -1, static_cast<std::int32_t>(kSectionOffset), 0, kHeaderLimit, limits,
                     diagnostics, end);
        check_section_error(status, "depends-map", "ExportCount", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::DependsMap map;
        std::uint64_t end = 0U;
        const libuasset::Status status =
            map.read(reader, 0, static_cast<std::int32_t>(kSectionOffset), -1, kHeaderLimit, limits,
                     diagnostics, end);
        check_section_error(status, "depends-map", "ImportCount", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kWorldTileInputSize, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::WorldTileInfoSection section;
        const libuasset::Status status =
            section.read(reader, -1, files, bytes.size(), limits, diagnostics);
        check_section_error(status, "world-tile-info", "WorldTileInfoDataOffset", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        const libuasset::Status status =
            section.read(reader, 0, -1, 1, 0, names, kHeaderLimit, limits, diagnostics);
        check_section_error(status, "import-type-hierarchies", "ImportTypeHierarchiesCount",
                            "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        const libuasset::Status status =
            section.read(reader, static_cast<std::int32_t>(kSectionOffset), 0, -1, 0, names,
                         kHeaderLimit, limits, diagnostics);
        check_section_error(status, "import-type-hierarchies", "ExportCount", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        const libuasset::Status status =
            section.read(reader, static_cast<std::int32_t>(kSectionOffset), 0, 1, -1, names,
                         kHeaderLimit, limits, diagnostics);
        check_section_error(status, "import-type-hierarchies", "ImportCount", "negative");
    }
    {
        const std::vector<std::uint8_t> bytes(kHeaderLimit, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::SearchableNamesSection section;
        const libuasset::Status status =
            section.read(reader, kSectionOffset, -1, 0, names, kHeaderLimit, limits, diagnostics);
        check_section_error(status, "searchable-names", "ExportCount", "negative");
    }
}

std::vector<std::uint8_t> build_gatherable_metadata_type(std::int32_t type) {
    std::vector<std::uint8_t> content;
    append_le_i32(content, 0);    // Namespace FString.
    append_le_i32(content, 0);    // Source string FString.
    append_le_i32(content, 1);    // Source metadata object entry count.
    append_le_i32(content, 0);    // Metadata entry key FString.
    append_le_i32(content, type); // Metadata value type discriminator.
    append_le_i32(content, 0);    // Minimum payload placeholder for the count bound.
    std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
    bytes.insert(bytes.end(), content.begin(), content.end());
    return bytes;
}

void append_nested_loc_metadata_object(std::vector<std::uint8_t>& out, std::size_t levels) {
    append_le_i32(out, levels == 0U ? 0 : 1);
    if (levels == 0U) {
        return;
    }
    append_le_i32(out, 0); // Entry key FString.
    append_le_i32(out, 4); // Object value type.
    append_nested_loc_metadata_object(out, levels - 1U);
}

std::vector<std::uint8_t> build_deep_gatherable_metadata(std::size_t levels) {
    std::vector<std::uint8_t> content;
    append_le_i32(content, 0); // Namespace FString.
    append_le_i32(content, 0); // Source string FString.
    append_nested_loc_metadata_object(content, levels);
    append_le_i32(content, 0); // Context count.
    std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
    bytes.insert(bytes.end(), content.begin(), content.end());
    return bytes;
}

void test_loc_metadata_nesting_limits() {
    libuasset::PackageFileVersion files;
    files.legacy_file_version = -9;
    files.ue4 = kCurrentUE4;
    files.ue5 = 1018;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::Diagnostics diagnostics;

    {
        libuasset::ParseLimits limits;
        limits.max_nesting_depth = std::numeric_limits<std::size_t>::max();
        const std::vector<std::uint8_t> bytes =
            build_deep_gatherable_metadata(libuasset::GAbsoluteMaxNestingDepth + 1U);
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_property);
            CHECK(status.error().section == "loc-metadata");
        }
    }
    {
        libuasset::ParseLimits limits;
        limits.max_nesting_depth = std::numeric_limits<std::size_t>::max();
        const std::vector<std::uint8_t> bytes =
            build_deep_gatherable_metadata(libuasset::GAbsoluteMaxNestingDepth);
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        CHECK(status.has_value());
    }
    {
        libuasset::ParseLimits limits;
        limits.max_nesting_depth = 2U;
        const std::vector<std::uint8_t> bytes = build_deep_gatherable_metadata(3U);
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_property);
        }
    }
}

void test_loc_metadata_type_validation() {
    libuasset::PackageFileVersion files;
    files.legacy_file_version = -9;
    files.ue4 = kCurrentUE4;
    files.ue5 = 1018;
    libuasset::CustomVersionContainer custom;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    {
        const std::vector<std::uint8_t> bytes = build_gatherable_metadata_type(0);
        libuasset::BinaryReader reader(bytes);
        libuasset::VersionView versions(files, custom);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        check_section_error(status, "loc-metadata", "LocMetadataValue.Type", "None");
    }
    {
        const std::vector<std::uint8_t> bytes =
            build_gatherable_metadata_type(kInvalidMetadataType);
        libuasset::BinaryReader reader(bytes);
        libuasset::VersionView versions(files, custom);
        libuasset::GatherableTextSection section;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                         bytes.size(), limits, diagnostics);
        check_section_error(status, "loc-metadata", "LocMetadataValue.Type",
                            "outside the supported range");
    }
}

void test_thumbnail_structure_validation() {
    constexpr std::uint64_t kTableOffset = 100U;
    constexpr std::uint64_t kPayloadOffset = 84U;
    constexpr std::uint64_t kPayloadSize = 16U;
    constexpr std::uint64_t kEmptyPayloadSize = 12U;
    libuasset::ThumbnailSection section;
    section.present = true;
    section.offset = kTableOffset;
    libuasset::ThumbnailTableEntry entry;
    entry.original_payload_offset = kPayloadOffset;
    entry.original_payload_size = kPayloadSize;
    entry.thumbnail.width = 64;
    entry.thumbnail.height = 32;
    entry.thumbnail.compressed_data = {1U, 2U, 3U, 4U};
    section.entries.push_back(entry);
    CHECK(libuasset::validate_thumbnail_section_structure(section).has_value());

    {
        libuasset::ThumbnailSection invalid = section;
        invalid.entries[0].thumbnail.width = 0;
        const libuasset::Status status = libuasset::validate_thumbnail_section_structure(invalid);
        check_section_error(status, "thumbnails", "thumbnails[0].ImageWidth/ImageHeight",
                            "mismatched zero");
    }
    {
        libuasset::ThumbnailSection invalid = section;
        invalid.entries[0].thumbnail.width = 0;
        invalid.entries[0].thumbnail.height = 0;
        const libuasset::Status status = libuasset::validate_thumbnail_section_structure(invalid);
        check_section_error(status, "thumbnails", "thumbnails[0].CompressedImageData",
                            "zero dimensions");
    }
    {
        libuasset::ThumbnailSection valid_empty = section;
        valid_empty.entries[0].thumbnail.width = 0;
        valid_empty.entries[0].thumbnail.height = 0;
        valid_empty.entries[0].thumbnail.compressed_data.clear();
        valid_empty.entries[0].original_payload_size = kEmptyPayloadSize;
        valid_empty.entries[0].original_payload_offset = kTableOffset - kEmptyPayloadSize;
        CHECK(libuasset::validate_thumbnail_section_structure(valid_empty).has_value());
    }
    {
        libuasset::ThumbnailSection invalid = section;
        invalid.entries[0].thumbnail.height = -1;
        const libuasset::Status status = libuasset::validate_thumbnail_section_structure(invalid);
        check_section_error(status, "thumbnails", "thumbnails[0].ImageHeight",
                            "negative after normalization");
    }
    {
        libuasset::ThumbnailSection invalid = section;
        invalid.entries[0].original_payload_offset = kTableOffset;
        const libuasset::Status status = libuasset::validate_thumbnail_section_structure(invalid);
        check_section_error(status, "thumbnails", "thumbnails[0].FileOffset", "not before");
    }
    {
        libuasset::ThumbnailSection invalid = section;
        invalid.entries[0].original_payload_offset = 0U;
        const libuasset::Status status = libuasset::validate_thumbnail_section_structure(invalid);
        check_section_error(status, "thumbnails", "thumbnails[0].FileOffset", "nonzero");
    }
}

void test_package_open_rejects_invalid_thumbnail_dimensions() {
    const std::vector<std::uint8_t> fixture = test_fixtures::build_metadata_rich_package();
    libuasset::ValueResult<libuasset::Package> parsed =
        libuasset::load_package_from_memory(fixture, libuasset::OpenOptions{});
    CHECK(parsed.has_value());
    if (!parsed) {
        std::fprintf(stderr, "valid metadata fixture failed to load: %s\n",
                     parsed.error().message.c_str());
        return;
    }
    CHECK(parsed->thumbnails.present && parsed->thumbnails.entries.size() == 1U);
    if (parsed->thumbnails.entries.empty()) {
        return;
    }
    const std::uint64_t payload_offset = parsed->thumbnails.entries[0].original_payload_offset;

    {
        std::vector<std::uint8_t> bytes = fixture;
        write_le_i32_at(bytes, payload_offset + static_cast<std::uint64_t>(kThumbnailWidthOffset),
                        0);
        const libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(loaded.error().section == "thumbnails");
            CHECK(loaded.error().message.find("mismatched zero") != std::string::npos);
        }
    }
    {
        std::vector<std::uint8_t> bytes = fixture;
        write_le_i32_at(bytes, payload_offset + static_cast<std::uint64_t>(kThumbnailWidthOffset),
                        0);
        write_le_i32_at(bytes, payload_offset + static_cast<std::uint64_t>(kThumbnailHeightOffset),
                        0);
        const libuasset::ValueResult<libuasset::Package> loaded =
            libuasset::load_package_from_memory(bytes, libuasset::OpenOptions{});
        CHECK(!loaded.has_value());
        if (!loaded) {
            CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
            CHECK(loaded.error().section == "thumbnails");
            CHECK(loaded.error().message.find("zero dimensions") != std::string::npos);
        }
    }
}

} // namespace

int main() {
    test_offset_and_count_validations();
    test_loc_metadata_nesting_limits();
    test_loc_metadata_type_validation();
    test_thumbnail_structure_validation();
    test_package_open_rejects_invalid_thumbnail_dimensions();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_section_validation\n");
        return 0;
    }
    std::fprintf(stderr, "%d package section validation check(s) failed\n", GFailures);
    return 1;
}
