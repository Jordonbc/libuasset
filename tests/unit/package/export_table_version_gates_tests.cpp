// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_summary.h"
#include "package/package_tables.h"
#include "support/package/version_gate_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kTableOffset = 8U;
constexpr std::size_t kPrefixBytes = 8U;
constexpr std::uint32_t kNameCount = 1U;
constexpr std::int32_t kSerialSize = 0x1234;
constexpr std::int32_t kSerialOffset = 0x80;
constexpr std::int32_t kTemplateIndex = 3;
constexpr std::int32_t kOuterIndex = 4;
constexpr std::uint32_t kObjectFlags = 0x1234U;
constexpr std::uint32_t kPackageFlags = 0x40U;
constexpr std::int32_t kDependencyValue = 5;
constexpr std::uint32_t kPackageGuidWord = 7U;
constexpr std::uint32_t kUe5NoStreamVersion = 0U;
constexpr std::uint32_t kUe4BeforeCookedAsset = 484U;
constexpr std::uint32_t kUe4CookedAssetGate = 485U;
constexpr std::uint32_t kUe4BeforeTemplateIndex = 507U;
constexpr std::uint32_t kUe4TemplateIndexGate = 508U;

/** Creates a name table with one valid entry used by export object names. */
libuasset::NameTable make_names() {
    libuasset::NameTable names;
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii("Asset");
    names.entries().push_back(std::move(entry));
    return names;
}

/** Builds package versions with UE5 absent for a UE4-era export table. */
libuasset::PackageFileVersion make_versions(std::uint32_t ue4) {
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = static_cast<std::int32_t>(ue4);
    versions.ue5 = static_cast<std::int32_t>(kUe5NoStreamVersion);
    versions.licensee = 0;
    return versions;
}

/** Creates a representative export entry carrying every gate field as nonzero. */
libuasset::ExportEntry make_entry() {
    libuasset::ExportEntry entry;
    entry.class_index = -2;
    entry.super_index = 0;
    entry.template_index = kTemplateIndex;
    entry.outer_index = kOuterIndex;
    entry.object_name = libuasset::NameRef{0, 0};
    entry.object_flags = kObjectFlags;
    entry.serial_size = kSerialSize;
    entry.serial_offset = kSerialOffset;
    entry.forced_export = true;
    entry.not_for_client = true;
    entry.not_for_server = false;
    entry.package_guid = libuasset::Guid{kPackageGuidWord, 0U, 0U, 0U};
    entry.is_inherited_instance = true;
    entry.package_flags = kPackageFlags;
    entry.not_always_loaded_for_editor_game = true;
    entry.is_asset = true;
    entry.generate_public_hash = true;
    entry.first_export_dependency = kDependencyValue;
    entry.serialization_before_serialization_dependencies = 1;
    entry.create_before_serialization_dependencies = 2;
    entry.serialization_before_create_dependencies = 3;
    entry.create_before_create_dependencies = 4;
    entry.has_script_offsets = true;
    entry.script_serialization_start_offset = 10;
    entry.script_serialization_end_offset = 20;
    return entry;
}

/** Serializes one export table entry with an 8-byte leading offset prefix. */
std::vector<std::uint8_t> write_table(const libuasset::PackageFileVersion& versions,
                                      const libuasset::ExportEntry& entry, bool swapped) {
    libuasset::ExportTable table;
    table.entries().push_back(entry);
    libuasset::BinaryWriter writer(swapped);
    for (std::size_t index = 0U; index < kPrefixBytes; ++index) {
        writer.write_u8(0U);
    }
    if (!table.write(writer, versions).has_value()) {
        return {};
    }
    return writer.bytes();
}

/** Parses one export table entry from the supplied bytes. */
libuasset::ValueResult<libuasset::ExportEntry>
read_table(const std::vector<std::uint8_t>& bytes, const libuasset::PackageFileVersion& versions,
           bool swapped, std::uint64_t* out_end_offset = nullptr) {
    libuasset::BinaryReader reader(bytes, swapped);
    libuasset::NameTable names = make_names();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::ExportTable table;
    std::uint64_t end_offset = 0U;
    const libuasset::Status status = table.read(
        reader, static_cast<std::int32_t>(kNameCount), static_cast<std::int32_t>(kTableOffset),
        versions, names, bytes.size(), limits, diagnostics, end_offset);
    if (!status) {
        return std::unexpected(status.error());
    }
    if (table.size() != 1U) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::malformed_structure,
                                                     "Export table entry count mismatch"));
    }
    if (out_end_offset != nullptr) {
        *out_end_offset = end_offset;
    }
    return table.entries()[0];
}

/** Overwrites the final four bytes with an unsigned word in archive byte order. */
void overwrite_trailing_word(std::vector<std::uint8_t>& bytes, std::uint32_t value, bool swapped) {
    const std::size_t start = bytes.size() - 4U;
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte_index = swapped ? 3U - index : index;
        bytes[start + index] = static_cast<std::uint8_t>((value >> (8U * byte_index)) & 0xFFU);
    }
}

/** Verifies the 484/485 bIsAsset export-entry gate. */
void test_cooked_asset_flag_gate(bool swapped) {
    const libuasset::ExportEntry input = make_entry();
    const libuasset::PackageFileVersion pre_versions = make_versions(kUe4BeforeCookedAsset);
    const libuasset::PackageFileVersion at_versions = make_versions(kUe4CookedAssetGate);
    const std::vector<std::uint8_t> pre_bytes = write_table(pre_versions, input, swapped);
    const std::vector<std::uint8_t> at_bytes = write_table(at_versions, input, swapped);
    CHECK(!pre_bytes.empty() && !at_bytes.empty());
    if (pre_bytes.empty() || at_bytes.empty()) {
        return;
    }
    CHECK(at_bytes.size() == pre_bytes.size() + 4U);

    std::uint64_t pre_end = 0U;
    const libuasset::ValueResult<libuasset::ExportEntry> pre_entry =
        read_table(pre_bytes, pre_versions, swapped, &pre_end);
    CHECK(pre_entry.has_value() && pre_end == pre_bytes.size());
    if (pre_entry.has_value()) {
        CHECK(!pre_entry->is_asset && pre_entry->serial_size == kSerialSize &&
              pre_entry->not_always_loaded_for_editor_game);
    }

    std::uint64_t at_end = 0U;
    const libuasset::ValueResult<libuasset::ExportEntry> at_entry =
        read_table(at_bytes, at_versions, swapped, &at_end);
    CHECK(at_entry.has_value() && at_end == at_bytes.size());
    if (at_entry.has_value()) {
        CHECK(at_entry->is_asset && at_entry->serial_size == kSerialSize &&
              at_entry->not_always_loaded_for_editor_game);
    }

    libuasset::ExportEntry false_input = input;
    false_input.is_asset = false;
    const std::vector<std::uint8_t> false_bytes = write_table(at_versions, false_input, swapped);
    const libuasset::ValueResult<libuasset::ExportEntry> false_entry =
        read_table(false_bytes, at_versions, swapped);
    CHECK(false_entry.has_value() && !false_entry->is_asset);

    const libuasset::ValueResult<libuasset::ExportEntry> short_read =
        read_table(pre_bytes, at_versions, swapped);
    CHECK(!short_read.has_value() &&
          short_read.error().category == libuasset::ErrorCategory::malformed_structure);

    std::vector<std::uint8_t> invalid_bool = at_bytes;
    overwrite_trailing_word(invalid_bool, 2U, swapped);
    const libuasset::ValueResult<libuasset::ExportEntry> invalid_bool_entry =
        read_table(invalid_bool, at_versions, swapped);
    CHECK(!invalid_bool_entry.has_value() &&
          (invalid_bool_entry.error().category == libuasset::ErrorCategory::malformed_structure ||
           invalid_bool_entry.error().category == libuasset::ErrorCategory::malformed_property));
}

/** Verifies the 507/508 TemplateIndex export-entry gate. */
void test_template_index_gate(bool swapped) {
    const libuasset::ExportEntry input = make_entry();
    const libuasset::PackageFileVersion pre_versions = make_versions(kUe4BeforeTemplateIndex);
    const libuasset::PackageFileVersion at_versions = make_versions(kUe4TemplateIndexGate);
    const std::vector<std::uint8_t> pre_bytes = write_table(pre_versions, input, swapped);
    const std::vector<std::uint8_t> at_bytes = write_table(at_versions, input, swapped);
    CHECK(!pre_bytes.empty() && !at_bytes.empty());
    if (pre_bytes.empty() || at_bytes.empty()) {
        return;
    }
    CHECK(at_bytes.size() == pre_bytes.size() + 4U);

    const libuasset::ValueResult<libuasset::ExportEntry> pre_entry =
        read_table(pre_bytes, pre_versions, swapped);
    CHECK(pre_entry.has_value() && pre_entry->template_index == 0 && pre_entry->is_asset &&
          pre_entry->first_export_dependency == kDependencyValue);

    const libuasset::ValueResult<libuasset::ExportEntry> at_entry =
        read_table(at_bytes, at_versions, swapped);
    CHECK(at_entry.has_value() && at_entry->template_index == kTemplateIndex && at_entry->is_asset);
    if (at_entry.has_value()) {
        CHECK(at_entry->first_export_dependency == kDependencyValue);
    }

    const libuasset::ValueResult<libuasset::ExportEntry> short_read =
        read_table(pre_bytes, at_versions, swapped);
    CHECK(!short_read.has_value() &&
          short_read.error().category == libuasset::ErrorCategory::malformed_structure);
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        test_cooked_asset_flag_gate(swapped);
        test_template_index_gate(swapped);
    }
    return GFailures == 0 ? 0 : 1;
}
