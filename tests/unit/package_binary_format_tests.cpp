#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "binary_io.h"
#include "binary_types.h"
#include "error.h"
#include "package_sections.h"
#include "package_tables.h"
#include "parse_limits.h"
#include "versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) { out.push_back(value); }

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    append_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    append_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}

void append_fstring(std::vector<std::uint8_t>& out, const char* text) {
    const std::size_t length = std::char_traits<char>::length(text);
    append_i32(out, static_cast<std::int32_t>(length + 1U));
    for (std::size_t index = 0; index < length; ++index) {
        append_u8(out, static_cast<std::uint8_t>(text[index]));
    }
    append_u8(out, 0U);
}

void append_fourcc(std::vector<std::uint8_t>& out, const char* fourcc) {
    for (std::size_t index = 0; index < 4U; ++index) {
        append_u8(out, static_cast<std::uint8_t>(fourcc[index]));
    }
}

void test_fstring_utf16_legacy_terminator_and_preservation() {
    // Independent golden bytes: N=-4, units U+0041, U+FFFF, U+0042, U+0000.
    std::vector<std::uint8_t> bytes;
    append_i32(bytes, -4);
    append_u16(bytes, 0x0041U);
    append_u16(bytes, 0xFFFFU);
    append_u16(bytes, 0x0042U);
    append_u16(bytes, 0x0000U);
    libuasset::BinaryReader reader(bytes);
    libuasset::ValueResult<libuasset::FString> parsed =
        reader.read_fstring(libuasset::ParseLimits{});
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->is_wide());
        CHECK(parsed->stored_character_units() == 3U);
        CHECK(parsed->to_utf8() == "A");
        CHECK(parsed->utf16.size() == 3U);
        if (parsed->utf16.size() == 3U) {
            CHECK(parsed->utf16[1] == static_cast<char16_t>(0xFFFFU));
            CHECK(parsed->utf16[2] == static_cast<char16_t>(0x0042U));
        }
        // Encoding and trailing units after U+FFFF are preserved byte-for-byte.
        libuasset::BinaryWriter writer;
        CHECK(writer.write_fstring(*parsed).has_value());
        CHECK(writer.bytes() == bytes);
    }
    // Legacy empty forms N=1 and N=-1 remain distinct and round-trip.
    const std::vector<std::uint8_t> ans_empty = {0x01, 0x00, 0x00, 0x00, 0x00};
    libuasset::BinaryReader ansi_reader(ans_empty);
    libuasset::ValueResult<libuasset::FString> ansi_empty =
        ansi_reader.read_fstring(libuasset::ParseLimits{});
    CHECK(ansi_empty.has_value());
    if (ansi_empty) {
        CHECK(ansi_empty->is_legacy_empty_nul());
        CHECK(!ansi_empty->is_wide());
        libuasset::BinaryWriter writer;
        CHECK(writer.write_fstring(*ansi_empty).has_value());
        CHECK(writer.bytes() == ans_empty);
    }
    const std::vector<std::uint8_t> wide_empty = {0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00};
    libuasset::BinaryReader wide_reader(wide_empty);
    libuasset::ValueResult<libuasset::FString> wide_empty_value =
        wide_reader.read_fstring(libuasset::ParseLimits{});
    CHECK(wide_empty_value.has_value());
    if (wide_empty_value) {
        CHECK(wide_empty_value->is_legacy_empty_nul());
        CHECK(wide_empty_value->is_wide());
        libuasset::BinaryWriter writer;
        CHECK(writer.write_fstring(*wide_empty_value).has_value());
        CHECK(writer.bytes() == wide_empty);
    }
}

std::vector<std::uint8_t> build_extended_offset_table(std::uint8_t entry_size,
                                                       std::uint32_t span_size) {
    const std::size_t table_offset = 16U;
    std::vector<std::uint8_t> data(table_offset + span_size, 0U);
    const std::size_t p = table_offset;
    data[p] = 'S';
    data[p + 1] = 'P';
    data[p + 2] = 'O';
    data[p + 3] = 'T';
    data[p + 4] = 1U;          // version
    data[p + 5] = entry_size;  // entry size
    data[p + 6] = 0U;          // offset high
    data[p + 7] = 0U;          // size high
    // offset low = 0, size low = span_size
    data[p + 8] = 0U;
    data[p + 9] = 0U;
    data[p + 10] = 0U;
    data[p + 11] = 0U;
    data[p + 12] = static_cast<std::uint8_t>(span_size & 0xFFU);
    data[p + 13] = static_cast<std::uint8_t>((span_size >> 8U) & 0xFFU);
    data[p + 14] = static_cast<std::uint8_t>((span_size >> 16U) & 0xFFU);
    data[p + 15] = static_cast<std::uint8_t>((span_size >> 24U) & 0xFFU);
    // Extension bytes of the header entry are non-zero and must be skipped.
    for (std::size_t index = 16U; index < entry_size; ++index) {
        data[p + index] = 0xAAU;
    }
    const std::size_t row = table_offset + entry_size;
    data[row] = 'n';
    data[row + 1] = 'm';
    data[row + 2] = 'a';
    data[row + 3] = 'p';
    data[row + 4] = 7U; // reserved
    data[row + 5] = 0U;
    data[row + 6] = 0U; // offset high
    data[row + 7] = 0U; // size high
    data[row + 8] = 0x12U;
    data[row + 9] = 0U; // offset low = 0x12
    data[row + 10] = 0U;
    data[row + 11] = 0U;
    data[row + 12] = 0x10U; // size low = 0x10
    data[row + 13] = 0U;
    data[row + 14] = 0U;
    data[row + 15] = 0U;
    for (std::size_t index = 16U; index < entry_size; ++index) {
        data[row + index] = 0xBBU;
    }
    return data;
}

void test_offset_table_extended_entry_size() {
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    {
        constexpr std::uint8_t kEntrySize = 20U;
        const std::vector<std::uint8_t> data =
            build_extended_offset_table(kEntrySize, 2U * kEntrySize);
        libuasset::BinaryReader reader(data);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, 16U, data.size(), limits, diagnostics);
        CHECK(status.has_value());
        if (status) {
            CHECK(table.present);
            CHECK(table.entry_size == kEntrySize);
            CHECK(table.rows.size() == 1U);
            CHECK(table.end_offset == data.size());
            if (table.rows.size() == 1U) {
                CHECK(table.rows[0].fourcc[0] == 'n');
                CHECK(table.rows[0].fourcc[3] == 'p');
                CHECK(table.rows[0].reserved == 7U);
                CHECK(table.rows[0].offset == 0x12U);
                CHECK(table.rows[0].size == 0x10U);
                CHECK(table.rows[0].wire_offset == 16U + kEntrySize);
            }
        }
    }
    {
        std::vector<std::uint8_t> data(16U + 64U, 0U);
        const std::size_t p = 16U;
        data[p] = 'S';
        data[p + 1] = 'P';
        data[p + 2] = 'O';
        data[p + 3] = 'T';
        data[p + 4] = 1U;   // version
        data[p + 5] = 15U;  // entry size below 16
        data[p + 12] = 30U; // size low divisible by 15 but entry size invalid
        libuasset::BinaryReader reader(data);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, 16U, data.size(), limits, diagnostics);
        CHECK(!status.has_value());
        if (!status) {
            CHECK(status.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        constexpr std::uint8_t kEntrySize = 20U;
        const std::vector<std::uint8_t> data =
            build_extended_offset_table(kEntrySize, 2U * kEntrySize + 4U);
        libuasset::BinaryReader reader(data);
        libuasset::OffsetTable table;
        const libuasset::Status status =
            table.read(reader, 16U, data.size(), limits, diagnostics);
        CHECK(!status.has_value());
    }
}

void test_name_table_duplicates_and_malformed() {
    libuasset::ParseLimits limits;
    libuasset::PackageFileVersion versions;
    versions.ue4 = 400; // Below the name-hash gate.
    std::vector<std::uint8_t> bytes(8U, 0U);
    const std::size_t table_offset = 8U;
    append_fstring(bytes, "Dup");
    append_fstring(bytes, "Dup");
    {
        libuasset::BinaryReader reader(bytes);
        libuasset::NameTable names;
        libuasset::Diagnostics diagnostics;
        std::uint64_t end = 0;
        const libuasset::Status status =
            names.read(reader, 2, static_cast<std::int32_t>(table_offset), versions, bytes.size(),
                       limits, diagnostics, end);
        CHECK(status.has_value());
        if (status) {
            CHECK(names.size() == 2U);
            CHECK(end == bytes.size());
            bool saw_duplicate = false;
            for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
                if (diagnostic.severity == libuasset::Severity::warning &&
                    diagnostic.message.find("Duplicate name table entry") != std::string::npos) {
                    saw_duplicate = true;
                }
            }
            CHECK(saw_duplicate);
        }
    }
    {
        std::vector<std::uint8_t> truncated(8U, 0U);
        append_i32(truncated, 100); // Name longer than remaining input.
        libuasset::BinaryReader reader(truncated);
        libuasset::NameTable names;
        libuasset::Diagnostics diagnostics;
        std::uint64_t end = 0;
        CHECK(!names.read(reader, 1, static_cast<std::int32_t>(table_offset), versions,
                          truncated.size(), limits, diagnostics, end)
                   .has_value());
    }
}

void test_import_filtered_normalization() {
    libuasset::NameTable names;
    const char* entries[] = {"None", "/Script/CoreUObject", "SameName"};
    for (const char* text : entries) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(text);
        names.entries().push_back(std::move(entry));
    }
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 522;
    versions.ue5 = 1018;
    libuasset::ParseLimits limits;

    std::vector<std::uint8_t> bytes(8U, 0U);
    append_i32(bytes, 1); // ClassPackage
    append_i32(bytes, 0);
    append_i32(bytes, 1); // ClassName
    append_i32(bytes, 0);
    append_i32(bytes, 0); // OuterIndex
    append_i32(bytes, 2); // ObjectName
    append_i32(bytes, 0);
    append_i32(bytes, 2); // PackageName == ObjectName
    append_i32(bytes, 0);
    append_u32(bytes, 0U); // bImportOptional

    for (const bool filter : {false, true}) {
        libuasset::BinaryReader reader(bytes);
        libuasset::ImportTable table;
        libuasset::Diagnostics diagnostics;
        std::uint64_t end = 0;
        const libuasset::Status status =
            table.read(reader, 1, 8, versions, names, bytes.size(), limits, diagnostics, end,
                       filter);
        CHECK(status.has_value());
        if (status) {
            CHECK(table.size() == 1U);
            CHECK(end == bytes.size());
            if (table.size() == 1U) {
                const libuasset::ImportEntry& entry = table.entries()[0];
                if (filter) {
                    CHECK(entry.package_name.index == 0);
                    CHECK(entry.package_name.number == 0);
                } else {
                    CHECK(entry.package_name.index == 2);
                    CHECK(entry.package_name.number == 0);
                }
            }
            bool saw_workaround = false;
            for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
                if (diagnostic.message.find("PackageName equals ObjectName") !=
                    std::string::npos) {
                    saw_workaround = true;
                }
            }
            CHECK(saw_workaround);
        }
    }
}

void test_world_tile_older_gate_precise_rejection() {
    std::vector<std::uint8_t> bytes(8U + 76U, 0U);
    libuasset::BinaryReader reader(bytes);
    libuasset::PackageFileVersion versions;
    versions.legacy_file_version = -9;
    versions.ue4 = 521;
    versions.ue5 = 1018;
    libuasset::WorldTileInfoSection section;
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::Status status = section.read(reader, 8, versions, bytes.size(), limits,
                                                  diagnostics);
    CHECK(!status.has_value());
    if (!status) {
        CHECK(status.error().category == libuasset::ErrorCategory::unsupported_operation);
        CHECK(status.error().section == "world-tile-info");
        CHECK(status.error().message.find("VER_UE4_WORLD_LEVEL_INFO_UPDATED") !=
              std::string::npos);
        CHECK(status.error().message.find("AbsolutePosition") != std::string::npos);
        CHECK(status.error().no_output);
    }
    // Current UE4=522 76-byte golden minimal layout still parses.
    libuasset::PackageFileVersion current = versions;
    current.ue4 = 522;
    libuasset::BinaryReader current_reader(bytes);
    libuasset::WorldTileInfoSection current_section;
    const libuasset::Status current_status =
        current_section.read(current_reader, 8, current, bytes.size(), limits, diagnostics);
    CHECK(current_status.has_value());
    if (current_status) {
        CHECK(current_section.present);
        CHECK(current_section.end_offset == bytes.size());
        CHECK(current_section.info.lod_info.empty());
    }
}

} // namespace

int main() {
    test_fstring_utf16_legacy_terminator_and_preservation();
    test_offset_table_extended_entry_size();
    test_name_table_duplicates_and_malformed();
    test_import_filtered_normalization();
    test_world_tile_older_gate_precise_rejection();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.package_binary_format\n";
        return 0;
    }
    std::cerr << GFailures << " package binary format check(s) failed\n";
    return 1;
}
