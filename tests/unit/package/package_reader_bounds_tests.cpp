// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "core/parse_limits.h"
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

/** Serialized field sizes used by the synthetic readers tests. */
constexpr std::uint64_t kInt32Size = 4U;
constexpr std::uint64_t kTableOffset = 8U;
constexpr std::uint64_t kPackageGuidSize = 16U;
constexpr std::uint64_t kWorldTileMinSize = 76U;
constexpr std::uint64_t kWorldTileLodCountOffset = 68U;
constexpr std::uint64_t kWorldTileLodEntrySize = 20U;
constexpr std::uint64_t kImportObjectNameOffset = 20U;
constexpr std::uint64_t kExportObjectNameOffset = 12U;
constexpr std::uint64_t kExportLegacyMinSize = 64U;
constexpr std::uint64_t kExportTruncatedRemaining = 60U;
constexpr std::int32_t kInvalidNameIndex = 5;
constexpr std::int32_t kExistingNameIndex = 2;
constexpr std::uint64_t kTrailerHeaderLengthFieldOffset = 12U;
constexpr std::uint64_t kTrailerNumPayloadsFieldOffset = 24U;
constexpr std::uint64_t kTrailerHeaderFixedSize = 28U;
constexpr std::uint64_t kTrailerEntryV2Size = 49U;
constexpr std::uint64_t kTrailerFooterSize = 20U;
constexpr std::uint64_t kTrailerAccessModeOffsetInEntry = 48U;
constexpr std::uint64_t kTrailerHeaderMagic = 0xD1C43B2E80A5F697ULL;
constexpr std::uint64_t kTrailerFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::uint32_t kPackageFileTag = 0x9E2A83C1U;
constexpr std::size_t kTrailerIdentifierSize = 20U;
constexpr std::uint8_t kTrailerAccessModeVirtualized = 2U;
constexpr std::uint8_t kInvalidAccessMode = 0xFFU;
constexpr std::int32_t kImportExportLegacyUe4 = 300;
constexpr std::int32_t kWorldTileSupportedUe4 = 522;
constexpr std::int32_t kWorldTileOlderUe4 = 521;
constexpr std::uint64_t kVirtualRawSize = 16U;
constexpr unsigned kBitsPerByte = 8U;
constexpr unsigned kUint32Bits = 32U;
constexpr unsigned kUint64Bits = 64U;
constexpr std::uint32_t kLowByteMask = 0xFFU;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < kUint32Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kLowByteMask));
    }
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0U; shift < kUint64Bits; shift += kBitsPerByte) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kLowByteMask));
    }
}

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & kLowByteMask));
    out.push_back(static_cast<std::uint8_t>((value >> kBitsPerByte) & kLowByteMask));
}

void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::string(text).size();
    append_i32(out, static_cast<std::int32_t>(length + 1U));
    for (std::size_t index = 0U; index < length; ++index) {
        out.push_back(static_cast<std::uint8_t>(text[index]));
    }
    out.push_back(0U);
}

void write_i32_at(std::vector<std::uint8_t>& bytes, std::uint64_t offset, std::int32_t value) {
    if (offset + kInt32Size > bytes.size()) {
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

void check_malformed(const libuasset::Status& status) {
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
    }
}

libuasset::PackageFileVersion legacy_versions(std::int32_t ue4_version) {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = ue4_version;
    versions.ue5 = 0;
    return versions;
}

libuasset::NameTable make_none_name_table() {
    libuasset::NameTable names;
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii("None");
    names.entries().push_back(std::move(entry));
    return names;
}

void test_name_table_bounds_and_transaction() {
    libuasset::ParseLimits limits;
    libuasset::PackageFileVersion versions = legacy_versions(kImportExportLegacyUe4);
    libuasset::Diagnostics diagnostics;
    std::uint64_t end = 777U;
    libuasset::NameTable table;
    libuasset::NameEntry existing;
    existing.name = libuasset::FString::from_ascii("Existing");
    table.entries().push_back(existing);

    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        libuasset::BinaryReader reader(bytes);
        check_malformed(table.read(reader, -1, static_cast<std::int32_t>(kTableOffset), versions,
                                   bytes.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && table.entries()[0].name.to_utf8() == "Existing" &&
              end == 777U && diagnostics.items().empty());
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_i32(bytes, 0);
        libuasset::BinaryReader reader(bytes);
        libuasset::ParseLimits tight;
        tight.max_section_entries = 0U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   bytes.size(), tight, diagnostics, end));
        CHECK(table.size() == 1U && end == 777U);
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_i32(bytes, 0);
        libuasset::BinaryReader reader(bytes);
        check_malformed(table.read(reader, 2, static_cast<std::int32_t>(kTableOffset), versions,
                                   bytes.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && end == 777U);
    }
    {
        libuasset::PackageFileVersion hashed = legacy_versions(504);
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_i32(bytes, 0); // Empty FString; hashes below are missing.
        libuasset::BinaryReader reader(bytes);
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), hashed,
                                   bytes.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && end == 777U);
    }
    {
        libuasset::PackageFileVersion hashed = legacy_versions(504);
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_i32(bytes, 0); // Empty FString.
        append_i32(bytes, 0); // Two zero hash words.
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable parsed;
        libuasset::Diagnostics parsed_diagnostics;
        std::uint64_t parsed_end = 0U;
        CHECK(parsed
                  .read(reader, 1, static_cast<std::int32_t>(kTableOffset), hashed, bytes.size(),
                        limits, parsed_diagnostics, parsed_end)
                  .has_value());
        CHECK(parsed.size() == 1U && parsed_end == bytes.size());
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_fstring(bytes, "Foo");
        append_i32(bytes, 1); // Truncated second FString.
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable parsed;
        libuasset::Diagnostics parsed_diagnostics;
        std::uint64_t parsed_end = 777U;
        check_malformed(parsed.read(reader, 2, static_cast<std::int32_t>(kTableOffset), versions,
                                    bytes.size(), limits, parsed_diagnostics, parsed_end));
        CHECK(parsed.empty() && parsed_end == 777U && parsed_diagnostics.items().empty());
    }
}

void test_import_table_bounds_and_transaction() {
    const libuasset::PackageFileVersion versions = legacy_versions(kImportExportLegacyUe4);
    const libuasset::NameTable names = make_none_name_table();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    std::vector<std::uint8_t> valid(kTableOffset, 0U);
    append_i32(valid, 0); // ClassPackage.
    append_i32(valid, 0);
    append_i32(valid, 0); // ClassName.
    append_i32(valid, 0);
    append_i32(valid, 0); // OuterIndex.
    append_i32(valid, 0); // ObjectName.
    append_i32(valid, 0);
    {
        libuasset::BinaryReader reader(valid);
        libuasset::ImportTable table;
        std::uint64_t end = 0U;
        CHECK(table
                  .read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions, names,
                        valid.size(), limits, diagnostics, end)
                  .has_value());
        CHECK(table.size() == 1U && end == valid.size());
    }
    {
        libuasset::BinaryReader reader(valid);
        libuasset::ImportTable table;
        libuasset::ImportEntry existing;
        existing.object_name = libuasset::NameRef{kExistingNameIndex, 0};
        table.entries().push_back(existing);
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, -1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, valid.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && table.entries()[0].object_name.index == kExistingNameIndex &&
              end == 777U);
    }
    {
        std::vector<std::uint8_t> truncated = valid;
        truncated.resize(kTableOffset + kInt32Size);
        libuasset::BinaryReader reader(truncated);
        libuasset::ImportTable table;
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, truncated.size(), limits, diagnostics, end));
        CHECK(table.empty() && end == 777U);
    }
    {
        libuasset::BinaryReader reader(valid);
        libuasset::ImportTable table;
        libuasset::ParseLimits tight;
        tight.max_section_entries = 0U;
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, valid.size(), tight, diagnostics, end));
        CHECK(table.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> invalid_ref = valid;
        write_i32_at(invalid_ref, kTableOffset + kImportObjectNameOffset, kInvalidNameIndex);
        libuasset::BinaryReader reader(invalid_ref);
        libuasset::ImportTable table;
        libuasset::ImportEntry existing;
        existing.object_name = libuasset::NameRef{kExistingNameIndex, 0};
        table.entries().push_back(existing);
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, invalid_ref.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && table.entries()[0].object_name.index == kExistingNameIndex &&
              end == 777U);
    }
}

void test_export_table_bounds_and_transaction() {
    const libuasset::PackageFileVersion versions = legacy_versions(kImportExportLegacyUe4);
    const libuasset::NameTable names = make_none_name_table();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    std::vector<std::uint8_t> valid(kTableOffset, 0U);
    append_i32(valid, 0); // ClassIndex.
    append_i32(valid, 0); // SuperIndex.
    append_i32(valid, 0); // OuterIndex.
    append_i32(valid, 0); // ObjectName index/number.
    append_i32(valid, 0);
    append_i32(valid, 0);                            // ObjectFlags.
    append_i32(valid, 0);                            // SerialSize.
    append_i32(valid, 0);                            // SerialOffset.
    append_i32(valid, 0);                            // ForcedExport.
    append_i32(valid, 0);                            // NotForClient.
    append_i32(valid, 0);                            // NotForServer.
    valid.insert(valid.end(), kPackageGuidSize, 0U); // PackageGuid.
    append_i32(valid, 0);                            // PackageFlags.
    CHECK(valid.size() == kTableOffset + kExportLegacyMinSize);
    {
        libuasset::BinaryReader reader(valid);
        libuasset::ExportTable table;
        std::uint64_t end = 0U;
        CHECK(table
                  .read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions, names,
                        valid.size(), limits, diagnostics, end)
                  .has_value());
        CHECK(table.size() == 1U && end == valid.size());
    }
    {
        libuasset::BinaryReader reader(valid);
        libuasset::ExportTable table;
        libuasset::ExportEntry existing;
        existing.object_name = libuasset::NameRef{kExistingNameIndex, 0};
        table.entries().push_back(existing);
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, -1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, valid.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && table.entries()[0].object_name.index == kExistingNameIndex &&
              end == 777U);
    }
    {
        std::vector<std::uint8_t> truncated(
            valid.begin(),
            valid.begin() + static_cast<std::ptrdiff_t>(kTableOffset + kExportTruncatedRemaining));
        libuasset::BinaryReader reader(truncated);
        libuasset::ExportTable table;
        std::uint64_t end = 777U;
        const libuasset::Status status =
            table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions, names,
                       truncated.size(), limits, diagnostics, end);
        check_malformed(status);
        CHECK(table.empty() && end == 777U);
        if (!status) {
            CHECK(status.error().message.find("minimum size exceeds remaining header") !=
                  std::string::npos);
        }
    }
    {
        libuasset::BinaryReader reader(valid);
        libuasset::ExportTable table;
        libuasset::ParseLimits tight;
        tight.max_section_entries = 0U;
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, valid.size(), tight, diagnostics, end));
        CHECK(table.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> invalid_ref = valid;
        write_i32_at(invalid_ref, kTableOffset + kExportObjectNameOffset, kInvalidNameIndex);
        libuasset::BinaryReader reader(invalid_ref);
        libuasset::ExportTable table;
        libuasset::ExportEntry existing;
        existing.object_name = libuasset::NameRef{kExistingNameIndex, 0};
        table.entries().push_back(existing);
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, invalid_ref.size(), limits, diagnostics, end));
        CHECK(table.size() == 1U && table.entries()[0].object_name.index == kExistingNameIndex &&
              end == 777U);
    }
}

void test_depends_map_bounds_and_transaction() {
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    std::vector<std::uint8_t> valid(kTableOffset, 0U);
    append_i32(valid, 0);
    {
        libuasset::BinaryReader reader(valid);
        libuasset::DependsMap map;
        std::uint64_t end = 0U;
        CHECK(map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 0, valid.size(), limits,
                       diagnostics, end)
                  .has_value());
        CHECK(map.present && map.export_dependencies.size() == 1U &&
              map.export_dependencies[0].empty() && end == valid.size());
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::DependsMap map;
        map.present = true;
        map.export_dependencies = {{7}};
        std::uint64_t end = 777U;
        check_malformed(map.read(reader, -1, static_cast<std::int32_t>(kTableOffset), 0,
                                 bytes.size(), limits, diagnostics, end));
        CHECK(map.present && map.export_dependencies.size() == 1U &&
              map.export_dependencies[0].size() == 1U && map.export_dependencies[0][0] == 7 &&
              end == 777U);
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        bytes.insert(bytes.end(), 8U, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::DependsMap map;
        libuasset::ParseLimits tight;
        tight.max_section_entries = 1U;
        std::uint64_t end = 777U;
        check_malformed(map.read(reader, 2, static_cast<std::int32_t>(kTableOffset), 0,
                                 bytes.size(), tight, diagnostics, end));
        CHECK(map.export_dependencies.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> truncated(kTableOffset, 0U);
        append_i32(truncated, 0);
        libuasset::BinaryReader reader(truncated);
        libuasset::DependsMap map;
        std::uint64_t end = 777U;
        check_malformed(map.read(reader, 2, static_cast<std::int32_t>(kTableOffset), 0,
                                 truncated.size(), limits, diagnostics, end));
        CHECK(map.export_dependencies.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> negative(kTableOffset, 0U);
        append_i32(negative, -1);
        libuasset::BinaryReader reader(negative);
        libuasset::DependsMap map;
        std::uint64_t end = 777U;
        check_malformed(map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 0,
                                 negative.size(), limits, diagnostics, end));
        CHECK(map.export_dependencies.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> oversized(kTableOffset, 0U);
        append_i32(oversized, 2);
        oversized.insert(oversized.end(), 8U, 0U);
        libuasset::BinaryReader reader(oversized);
        libuasset::DependsMap map;
        libuasset::ParseLimits tight;
        tight.max_container_elements = 1U;
        std::uint64_t end = 777U;
        check_malformed(map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 0,
                                 oversized.size(), tight, diagnostics, end));
        CHECK(map.export_dependencies.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> overrun(kTableOffset, 0U);
        append_i32(overrun, 2);
        append_i32(overrun, 0);
        libuasset::BinaryReader reader(overrun);
        libuasset::DependsMap map;
        std::uint64_t end = 777U;
        check_malformed(map.read(reader, 1, static_cast<std::int32_t>(kTableOffset), 0,
                                 overrun.size(), limits, diagnostics, end));
        CHECK(map.export_dependencies.empty() && end == 777U);
    }
}

void test_soft_object_path_table_bounds_and_transaction() {
    libuasset::PackageFileVersion files = legacy_versions(kImportExportLegacyUe4);
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::NameTable names = make_none_name_table();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    std::vector<std::uint8_t> valid(kTableOffset, 0U);
    append_i32(valid, 0);
    {
        libuasset::BinaryReader reader(valid);
        libuasset::SoftObjectPathTable table;
        libuasset::Diagnostics parsed_diagnostics;
        std::uint64_t end = 0U;
        CHECK(table
                  .read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions, names,
                        valid.size(), limits, parsed_diagnostics, end)
                  .has_value());
        CHECK(table.entries.size() == 1U &&
              table.entries[0].variant == libuasset::SoftObjectPath::Variant::legacy_fstring_only &&
              table.entries[0].legacy_full_path.to_utf8().empty() && end == valid.size());
        CHECK(!parsed_diagnostics.items().empty());
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftObjectPathTable table;
        table.entries.push_back(libuasset::SoftObjectPath{});
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, -1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, bytes.size(), limits, diagnostics, end));
        CHECK(table.entries.size() == 1U && end == 777U);
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_i32(bytes, 0);
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftObjectPathTable table;
        libuasset::ParseLimits tight;
        tight.max_section_entries = 0U;
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 1, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, bytes.size(), tight, diagnostics, end));
        CHECK(table.entries.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> truncated(kTableOffset, 0U);
        append_i32(truncated, 0);
        libuasset::BinaryReader reader(truncated);
        libuasset::SoftObjectPathTable table;
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 2, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, truncated.size(), limits, diagnostics, end));
        CHECK(table.entries.empty() && end == 777U);
    }
    {
        std::vector<std::uint8_t> bytes(kTableOffset, 0U);
        append_fstring(bytes, "A");
        append_i32(bytes, 5); // Truncated second FString.
        libuasset::BinaryReader reader(bytes);
        libuasset::SoftObjectPathTable table;
        libuasset::Diagnostics parsed_diagnostics;
        std::uint64_t end = 777U;
        check_malformed(table.read(reader, 2, static_cast<std::int32_t>(kTableOffset), versions,
                                   names, bytes.size(), limits, parsed_diagnostics, end));
        CHECK(table.entries.empty() && end == 777U && parsed_diagnostics.items().empty());
    }
}

void test_world_tile_bounds_and_transaction() {
    libuasset::PackageFileVersion versions = legacy_versions(kWorldTileSupportedUe4);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    std::vector<std::uint8_t> valid(kTableOffset, 0U);
    valid.insert(valid.end(), kWorldTileMinSize, 0U);
    {
        libuasset::WorldTileInfoSection section;
        libuasset::BinaryReader reader(valid);
        CHECK(section
                  .read(reader, static_cast<std::int32_t>(kTableOffset), versions, valid.size(),
                        limits, diagnostics)
                  .has_value());
        CHECK(section.present && section.offset == kTableOffset &&
              section.end_offset == valid.size() && section.info.lod_info.empty());
    }
    {
        std::vector<std::uint8_t> boundary(kTableOffset, 0U);
        boundary.insert(boundary.end(), kWorldTileMinSize, 0U);
        write_i32_at(boundary, kTableOffset + kWorldTileLodCountOffset, 1);
        boundary.insert(boundary.end(), kWorldTileLodEntrySize, 0U);
        libuasset::WorldTileInfoSection section;
        libuasset::BinaryReader reader(boundary);
        CHECK(section
                  .read(reader, static_cast<std::int32_t>(kTableOffset), versions, boundary.size(),
                        limits, diagnostics)
                  .has_value());
        CHECK(section.present && section.info.lod_info.size() == 1U &&
              section.end_offset == boundary.size());
    }
    {
        std::vector<std::uint8_t> negative = valid;
        write_i32_at(negative, kTableOffset + kWorldTileLodCountOffset, -1);
        libuasset::WorldTileInfoSection section;
        section.present = true;
        section.offset = 99U;
        section.end_offset = 111U;
        section.info.position_x = 7;
        section.info.lod_info.resize(1U);
        section.info.lod_info[0].relative_streaming_distance = 9;
        libuasset::BinaryReader reader(negative);
        check_malformed(section.read(reader, static_cast<std::int32_t>(kTableOffset), versions,
                                     negative.size(), limits, diagnostics));
        CHECK(section.offset == 99U && section.end_offset == 111U && section.info.position_x == 7 &&
              section.info.lod_info.size() == 1U &&
              section.info.lod_info[0].relative_streaming_distance == 9);
    }
    {
        std::vector<std::uint8_t> oversized = valid;
        write_i32_at(oversized, kTableOffset + kWorldTileLodCountOffset, 2);
        libuasset::WorldTileInfoSection section;
        libuasset::ParseLimits tight;
        tight.max_container_elements = 1U;
        libuasset::BinaryReader reader(oversized);
        check_malformed(section.read(reader, static_cast<std::int32_t>(kTableOffset), versions,
                                     oversized.size(), tight, diagnostics));
        CHECK(section.info.lod_info.empty() && section.end_offset == 0U);
    }
    {
        std::vector<std::uint8_t> truncated = valid;
        write_i32_at(truncated, kTableOffset + kWorldTileLodCountOffset, 1);
        libuasset::WorldTileInfoSection section;
        libuasset::BinaryReader reader(truncated);
        check_malformed(section.read(reader, static_cast<std::int32_t>(kTableOffset), versions,
                                     truncated.size(), limits, diagnostics));
        CHECK(section.info.lod_info.empty() && section.end_offset == 0U);
    }
    {
        libuasset::PackageFileVersion older = legacy_versions(kWorldTileOlderUe4);
        libuasset::WorldTileInfoSection section;
        section.present = true;
        section.offset = 99U;
        section.end_offset = 111U;
        section.info.position_x = 7;
        libuasset::BinaryReader reader(valid);
        const libuasset::Status status =
            section.read(reader, static_cast<std::int32_t>(kTableOffset), older, valid.size(),
                         limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::unsupported_operation);
        }
        CHECK(section.offset == 99U && section.end_offset == 111U && section.info.position_x == 7);
    }
}

/** Serialized fields in a synthetic version 2 trailer lookup entry. */
struct TestTrailerEntry {
    /** Deterministic 20-byte payload identifier. */
    std::array<std::uint8_t, kTrailerIdentifierSize> identifier{};
    /** Payload-data-relative offset or virtualized sentinel. */
    std::int64_t offset_in_file = 0;
    /** Compressed payload size. */
    std::uint64_t compressed_size = 0;
    /** Uncompressed payload size. */
    std::uint64_t raw_size = 0;
    /** Payload flags. */
    std::uint16_t flags = 0;
    /** Filter flags. */
    std::uint16_t filter_flags = 0;
    /** Access mode byte. */
    std::uint8_t access_mode = 0;
};

TestTrailerEntry make_virtualized_entry(std::uint8_t seed) {
    TestTrailerEntry entry;
    for (std::size_t index = 0U; index < kTrailerIdentifierSize; ++index) {
        entry.identifier[index] = static_cast<std::uint8_t>(seed + index);
    }
    entry.offset_in_file = -1;
    entry.compressed_size = std::numeric_limits<std::uint64_t>::max();
    entry.raw_size = kVirtualRawSize;
    entry.access_mode = kTrailerAccessModeVirtualized;
    return entry;
}

std::vector<std::uint8_t> build_trailer_v2(const std::vector<TestTrailerEntry>& entries) {
    const std::uint32_t header_length =
        static_cast<std::uint32_t>(kTrailerHeaderFixedSize + kTrailerEntryV2Size * entries.size());
    std::vector<std::uint8_t> bytes;
    append_u64(bytes, kTrailerHeaderMagic);
    append_i32(bytes, 2);
    append_u32(bytes, header_length);
    append_u64(bytes, 0U); // PayloadsDataLength.
    append_i32(bytes, static_cast<std::int32_t>(entries.size()));
    for (const TestTrailerEntry& entry : entries) {
        for (std::uint8_t identifier_byte : entry.identifier) {
            bytes.push_back(identifier_byte);
        }
        append_i64(bytes, entry.offset_in_file);
        append_u64(bytes, entry.compressed_size);
        append_u64(bytes, entry.raw_size);
        append_u16(bytes, entry.flags);
        append_u16(bytes, entry.filter_flags);
        bytes.push_back(entry.access_mode);
    }
    append_u64(bytes, kTrailerFooterMagic);
    append_u64(bytes, static_cast<std::uint64_t>(header_length) + kTrailerFooterSize);
    append_u32(bytes, kPackageFileTag);
    return bytes;
}

void seed_trailer_info(libuasset::PackageTrailerInfo& info) {
    info.present = true;
    info.offset = 77U;
    info.version = 2;
    info.header_length = 88U;
    info.payloads_data_length = 99U;
    info.num_payloads = 1;
    info.trailer_length = 111U;
    libuasset::TrailerLookupEntry entry;
    entry.access_mode = kTrailerAccessModeVirtualized;
    entry.offset_in_file = -1;
    entry.compressed_size = std::numeric_limits<std::uint64_t>::max();
    info.entries.push_back(entry);
}

void check_trailer_info_unchanged(const libuasset::PackageTrailerInfo& info) {
    CHECK(info.present && info.offset == 77U && info.version == 2 && info.header_length == 88U &&
          info.payloads_data_length == 99U && info.num_payloads == 1 &&
          info.trailer_length == 111U && info.entries.size() == 1U &&
          info.entries[0].access_mode == kTrailerAccessModeVirtualized);
}

void test_trailer_bounds_and_transaction() {
    libuasset::ParseLimits limits;
    {
        std::vector<std::uint8_t> bytes = build_trailer_v2({});
        write_i32_at(bytes, kTrailerNumPayloadsFieldOffset, -1);
        libuasset::PackageTrailerInfo info;
        seed_trailer_info(info);
        libuasset::Diagnostics diagnostics;
        diagnostics.info("existing diagnostic", "test");
        libuasset::BinaryReader reader(bytes);
        check_malformed(info.read(reader, 0U, bytes.size(), limits, diagnostics));
        check_trailer_info_unchanged(info);
        CHECK(diagnostics.items().size() == 1U &&
              diagnostics.items()[0].message == "existing diagnostic");
    }
    {
        const std::vector<TestTrailerEntry> entries = {make_virtualized_entry(1U)};
        const std::vector<std::uint8_t> bytes = build_trailer_v2(entries);
        libuasset::PackageTrailerInfo info;
        libuasset::Diagnostics diagnostics;
        libuasset::BinaryReader reader(bytes);
        CHECK(info.read(reader, 0U, bytes.size(), limits, diagnostics).has_value());
        CHECK(info.present && info.num_payloads == 1 && info.entries.size() == 1U);
    }
    {
        const std::vector<TestTrailerEntry> entries = {make_virtualized_entry(1U),
                                                       make_virtualized_entry(2U)};
        const std::vector<std::uint8_t> bytes = build_trailer_v2(entries);
        libuasset::PackageTrailerInfo info;
        seed_trailer_info(info);
        libuasset::ParseLimits tight;
        tight.max_section_entries = 1U;
        libuasset::BinaryReader reader(bytes);
        libuasset::Diagnostics diagnostics;
        check_malformed(info.read(reader, 0U, bytes.size(), tight, diagnostics));
        check_trailer_info_unchanged(info);
        CHECK(diagnostics.items().empty());
    }
    {
        std::vector<TestTrailerEntry> entries = {make_virtualized_entry(1U), TestTrailerEntry{}};
        std::vector<std::uint8_t> bytes = build_trailer_v2(entries);
        const std::size_t invalid_access_offset = static_cast<std::size_t>(
            kTrailerHeaderFixedSize + kTrailerEntryV2Size + kTrailerAccessModeOffsetInEntry);
        bytes[invalid_access_offset] = kInvalidAccessMode;
        libuasset::PackageTrailerInfo info;
        seed_trailer_info(info);
        libuasset::Diagnostics diagnostics;
        diagnostics.warning(libuasset::ErrorCategory::none, "existing diagnostic", "test");
        libuasset::BinaryReader reader(bytes);
        check_malformed(info.read(reader, 0U, bytes.size(), limits, diagnostics));
        check_trailer_info_unchanged(info);
        CHECK(diagnostics.items().size() == 1U &&
              diagnostics.items()[0].message == "existing diagnostic");
    }
    {
        std::vector<std::uint8_t> bytes = build_trailer_v2({});
        write_i32_at(bytes, static_cast<std::int32_t>(kTrailerHeaderLengthFieldOffset), 0);
        libuasset::PackageTrailerInfo info;
        seed_trailer_info(info);
        libuasset::Diagnostics diagnostics;
        libuasset::BinaryReader reader(bytes);
        check_malformed(info.read(reader, 0U, bytes.size(), limits, diagnostics));
        check_trailer_info_unchanged(info);
    }
}

} // namespace

int main() {
    test_name_table_bounds_and_transaction();
    test_import_table_bounds_and_transaction();
    test_export_table_bounds_and_transaction();
    test_depends_map_bounds_and_transaction();
    test_soft_object_path_table_bounds_and_transaction();
    test_world_tile_bounds_and_transaction();
    test_trailer_bounds_and_transaction();
    if (GFailures == 0) {
        std::printf("[PASS] unit.package_reader_bounds\n");
        return 0;
    }
    std::fprintf(stderr, "%d package reader bound check(s) failed\n", GFailures);
    return 1;
}
