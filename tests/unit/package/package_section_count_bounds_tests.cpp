// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package.h"
#include "package/package_sections.h"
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
constexpr std::uint64_t kInt32Size = 4U;
constexpr std::uint64_t kInt64Size = 8U;
constexpr std::uint64_t kRegistryMainFixedHeaderSize = kInt64Size + kInt32Size;
constexpr unsigned kBitsPerByte = 8U;
constexpr unsigned kUint32Bits = 32U;
constexpr unsigned kUint64Bits = 64U;
constexpr std::uint32_t kLowByteMask = 0xFFU;

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (unsigned int shift = 0U; shift < kUint32Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((raw >> shift) & kLowByteMask));
    }
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    const std::uint64_t raw = static_cast<std::uint64_t>(value);
    for (unsigned int shift = 0U; shift < kUint64Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((raw >> shift) & kLowByteMask));
    }
}

void write_i32_at(std::vector<std::uint8_t>& bytes, std::uint64_t offset, std::int32_t value) {
    if (offset + kInt32Size > bytes.size()) {
        return;
    }
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (unsigned int shift = 0U; shift < kUint32Bits; shift += kBitsPerByte) {
        bytes[static_cast<std::size_t>(offset) + shift / kBitsPerByte] =
            static_cast<std::uint8_t>((raw >> shift) & kLowByteMask);
    }
}

std::vector<std::uint8_t> section_bytes(const std::vector<std::uint8_t>& content) {
    std::vector<std::uint8_t> bytes(kSectionOffset, 0U);
    bytes.insert(bytes.end(), content.begin(), content.end());
    return bytes;
}

void check_malformed(const libuasset::Status& status) {
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

void test_searchable_names_count_bounds() {
    const std::vector<std::uint8_t> bytes = section_bytes({0x02, 0x00, 0x00, 0x00});
    libuasset::BinaryReader reader(bytes);
    libuasset::NameTable names;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::SearchableNamesSection section;
    check_malformed(
        section.read(reader, kSectionOffset, 1, 0, names, bytes.size(), limits, diagnostics));
}

void test_metadata_count_bounds() {
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView versions(files, custom);
    libuasset::NameTable names;
    libuasset::SoftObjectPathTable soft_paths;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    {
        std::vector<std::uint8_t> content;
        append_i32(content, 2);
        append_i32(content, 0);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::MetadataSection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions,
                                     names, soft_paths, bytes.size(), limits, diagnostics));
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 0);
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::MetadataSection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions,
                                     names, soft_paths, bytes.size(), limits, diagnostics));
    }
}

void test_gatherable_text_count_bounds() {
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    const libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    {
        const std::vector<std::uint8_t> bytes = section_bytes(std::vector<std::uint8_t>(16U, 0U));
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        check_malformed(section.read(reader, 2, static_cast<std::int32_t>(kSectionOffset), versions,
                                     bytes.size(), limits, diagnostics));
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 0); // Empty namespace FString.
        append_i32(content, 0); // Empty source FString.
        append_i32(content, 2); // Source metadata entry count.
        content.insert(content.end(), 8U, 0U);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        check_malformed(section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                                     bytes.size(), limits, diagnostics));
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 0); // Empty namespace FString.
        append_i32(content, 0); // Empty source FString.
        append_i32(content, 0); // Empty source metadata object.
        append_i32(content, 2); // Site context count without context bytes.
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        check_malformed(section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                                     bytes.size(), limits, diagnostics));
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 0); // Empty namespace FString.
        append_i32(content, 0); // Empty source FString.
        append_i32(content, 1); // Source metadata object count.
        append_i32(content, 0); // Empty key FString.
        append_i32(content, 3); // Array metadata type.
        append_i32(content, 2); // Array element count without values.
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::GatherableTextSection section;
        check_malformed(section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), versions,
                                     bytes.size(), limits, diagnostics));
    }
}

void test_import_type_hierarchy_count_bounds() {
    libuasset::NameTable names;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), 2, 1, 0,
                                     names, bytes.size(), limits, diagnostics));
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 1); // Entry count matches summary.
        append_i32(content, 0); // Null package index.
        append_i32(content, 2); // Supertype count without resource bytes.
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), 1, 1, 0,
                                     names, bytes.size(), limits, diagnostics));
    }
}

void test_thumbnail_and_registry_count_bounds() {
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::ThumbnailSection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset),
                                     bytes.size(), limits, diagnostics));
    }
    {
        libuasset::PackageFileVersion versions;
        versions.ue4 = libuasset::kCurrentUE4Version;
        versions.ue5 = libuasset::kCurrentUE5Version;
        libuasset::NameTable names;
        std::vector<std::uint8_t> content;
        append_i64(content, -1);
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::AssetRegistrySection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions, 0,
                                     0, names, bytes.size(), limits, diagnostics));
    }
    {
        libuasset::PackageFileVersion versions;
        versions.ue4 = libuasset::kCurrentUE4Version;
        versions.ue5 = libuasset::kCurrentUE5Version;
        libuasset::NameTable names;
        std::vector<std::uint8_t> content;
        const std::int64_t dependency_offset =
            static_cast<std::int64_t>(kSectionOffset + kRegistryMainFixedHeaderSize);
        append_i64(content, dependency_offset);
        append_i32(content, 0); // Object count.
        append_i32(content, 0); // ImportUsedInGame NumBits.
        append_i32(content, 0); // SoftPackageUsedInGame NumBits.
        append_i32(content, 2); // Extra dependency count without records.
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::AssetRegistrySection section;
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions, 0,
                                     0, names, bytes.size(), limits, diagnostics));
    }
}

void test_reader_failure_preserves_previous_state() {
    libuasset::NameTable names;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 1);
        append_i32(content, 1);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftPackageReferenceList section;
        section.present = true;
        section.offset = 99U;
        section.references = {{1, 2}};
        std::uint64_t end = 777U;
        const libuasset::Status status =
            section.read(reader, 1, static_cast<std::int32_t>(kSectionOffset), names, bytes.size(),
                         limits, diagnostics, end);
        check_malformed(status);
        CHECK(section.present && section.offset == 99U && section.references.size() == 1U &&
              end == 777U);
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, -1);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftPackageReferenceList section;
        section.present = true;
        section.offset = 99U;
        std::uint64_t end = 777U;
        check_malformed(section.read(reader, -1, static_cast<std::int32_t>(kSectionOffset), names,
                                     bytes.size(), limits, diagnostics, end));
        CHECK(section.present && section.offset == 99U && end == 777U);
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftPackageReferenceList section;
        section.present = true;
        libuasset::ParseLimits tight;
        tight.max_section_entries = 1U;
        std::uint64_t end = 777U;
        check_malformed(section.read(reader, 2, static_cast<std::int32_t>(kSectionOffset), names,
                                     bytes.size(), tight, diagnostics, end));
        CHECK(section.present && end == 777U);
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 1);
        append_i32(content, 0);
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        section.present = true;
        section.offset = 99U;
        section.end_offset = 111U;
        libuasset::ImportTypeHierarchyEntry entry;
        entry.package_index = 3;
        section.entries.push_back(entry);
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), 1, 1, 0,
                                     names, bytes.size(), limits, diagnostics));
        CHECK(section.present && section.offset == 99U && section.end_offset == 111U &&
              section.entries.size() == 1U && section.entries[0].package_index == 3);
    }
    {
        std::vector<std::uint8_t> content;
        append_i32(content, 1);
        append_i32(content, 0);
        append_i32(content, 2);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTypeHierarchySection section;
        section.present = true;
        section.offset = 99U;
        libuasset::ImportTypeHierarchyEntry entry;
        entry.package_index = 3;
        section.entries.push_back(entry);
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), -1, 1, 0,
                                     names, bytes.size(), limits, diagnostics));
        CHECK(section.present && section.offset == 99U && section.entries.size() == 1U &&
              section.entries[0].package_index == 3);
    }
    {
        libuasset::PackageFileVersion versions;
        versions.ue4 = libuasset::kCurrentUE4Version;
        versions.ue5 = libuasset::kCurrentUE5Version;
        std::vector<std::uint8_t> content;
        append_i64(content, -1);
        append_i32(content, -1);
        const std::vector<std::uint8_t> bytes = section_bytes(content);
        libuasset::BinaryReader reader(bytes);
        libuasset::AssetRegistrySection section;
        section.present = true;
        section.offset = 99U;
        section.end_offset = 111U;
        libuasset::RegistryObjectEntry entry;
        entry.object_path = libuasset::FString::from_ascii("/Game/A");
        section.objects.push_back(entry);
        check_malformed(section.read(reader, static_cast<std::int32_t>(kSectionOffset), versions, 0,
                                     0, names, bytes.size(), limits, diagnostics));
        CHECK(section.present && section.offset == 99U && section.end_offset == 111U &&
              section.objects.size() == 1U);
    }
}

bool open_memory_rejects_malformed(const std::vector<std::uint8_t>& bytes) {
    uasset_open_options options{};
    uasset_open_options_init(&options);
    uasset_error error{};
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error);
    if (package != nullptr) {
        uasset_package_release(package);
        return false;
    }
    return error.code == UASSET_ERROR_MALFORMED_STRUCTURE;
}

void test_public_package_open_rejects_count_overflow() {
    const std::vector<std::uint8_t> fixture = test_fixtures::build_metadata_rich_package();
    libuasset::OpenOptions options;
    libuasset::ValueResult<libuasset::Package> parsed =
        libuasset::load_package_from_memory(fixture, options);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const std::int32_t oversized_count =
        static_cast<std::int32_t>(libuasset::ParseLimits{}.max_section_entries);
    const libuasset::PackageSummary& summary = parsed->summary;
    const std::array<std::pair<std::uint64_t, std::string>, 5> targets = {{
        {static_cast<std::uint64_t>(summary.searchable_names_offset), "searchable names"},
        {static_cast<std::uint64_t>(summary.metadata_offset), "package metadata"},
        {static_cast<std::uint64_t>(summary.thumbnail_table_offset), "thumbnail table"},
        {static_cast<std::uint64_t>(summary.asset_registry_data_offset) + 8U,
         "asset registry objects"},
        {static_cast<std::uint64_t>(summary.import_type_hierarchies_offset),
         "import type hierarchies"},
    }};
    for (const std::pair<std::uint64_t, std::string>& target : targets) {
        std::vector<std::uint8_t> mutated = fixture;
        write_i32_at(mutated, target.first, oversized_count);
        const bool rejected = open_memory_rejects_malformed(mutated);
        if (!rejected) {
            std::fprintf(stderr, "FAIL public open accepted oversized %s count\n",
                         target.second.c_str());
            ++GFailures;
        }
    }
}

} // namespace

int main() {
    test_searchable_names_count_bounds();
    test_metadata_count_bounds();
    test_gatherable_text_count_bounds();
    test_import_type_hierarchy_count_bounds();
    test_thumbnail_and_registry_count_bounds();
    test_reader_failure_preserves_previous_state();
    test_public_package_open_rejects_count_overflow();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_section_count_bounds\n");
        return 0;
    }
    std::fprintf(stderr, "%d package section count bound check(s) failed\n", GFailures);
    return 1;
}
