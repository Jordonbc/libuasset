#include <libuasset/advanced/package/metadata.h>
#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/section_inspection.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "core/versioning.h"
#include "support/package/golden_packages.h"
#include "support/package/metadata_fixture.h"
#include "support/package/trailer_fixtures.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kLegacyVersionFieldOffset = 4U;
constexpr std::size_t kOffsetTableHeaderSize = 16U;
constexpr std::size_t kOffsetTableRowSize = 16U;
constexpr std::size_t kOffsetTableBlockSize = 64U;
constexpr std::uint8_t kOffsetTableVersion = 1U;
constexpr std::uint8_t kOffsetTableEntrySize = 16U;
constexpr std::uint32_t kOffsetTableSizeLow = 64U;
constexpr std::uint32_t kOffsetTableAlignment = 4U;
constexpr std::uint16_t kFirstRowReserved = 7U;
constexpr std::uint32_t kFirstRowOffset = 0x80U;
constexpr std::uint32_t kFirstRowSize = 0x20U;
constexpr std::uint32_t kSecondRowOffset = 0xC0U;
constexpr std::uint32_t kSecondRowSize = 0x40U;
constexpr const char* kFirstRowFourCC = "nmap";
constexpr const char* kSecondRowFourCC = "imap";
constexpr std::size_t kFourCCBytes = 4U;
constexpr std::int64_t kLegacyVersion = -9;
constexpr std::uint32_t kTrailerEntryCount = 1U;
constexpr std::uint32_t kSwappedTrailerEntryCount = 0U;
constexpr std::int32_t kExpectedTrailerVersion = 2;
constexpr std::uint32_t kExpectedTrailerHeaderLength = 77U;
constexpr std::uint32_t kEmptyTrailerHeaderLength = 28U;
constexpr std::uint64_t kEmptyTrailerLength = 48U;
constexpr std::uint64_t kExpectedRawLength = 4U;
constexpr std::uint16_t kExpectedEntryFlags = 2U;
constexpr std::uint16_t kExpectedFilterFlags = 1U;
constexpr std::uint8_t kLocalAccessMode = 0U;
constexpr std::uint8_t kEntrySeed = 0x40U;
constexpr std::uint32_t kInvalidRowIndex = 2U;
constexpr std::uint32_t kInvalidNestedIndex = 1U;
constexpr std::uint32_t kInvalidTrailerEntryIndex = 1U;
constexpr std::uint8_t kSentinelByte = 0xAAU;
constexpr std::uint64_t kSentinelOffset = 0x1122334455667788ULL;

void write_u8(std::vector<std::uint8_t>& data, std::size_t offset, std::uint8_t value) {
    data[offset] = value;
}

void write_u16(std::vector<std::uint8_t>& data, std::size_t offset, std::uint16_t value,
               bool byte_swapped) {
    const std::uint16_t encoded = byte_swapped ? std::byteswap(value) : value;
    write_u8(data, offset, static_cast<std::uint8_t>(encoded & 0xFFU));
    write_u8(data, offset + 1U, static_cast<std::uint8_t>((encoded >> 8U) & 0xFFU));
}

void write_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value,
               bool byte_swapped) {
    const std::uint32_t encoded = byte_swapped ? std::byteswap(value) : value;
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U) {
        write_u8(data, offset + (shift / 8U),
                 static_cast<std::uint8_t>((encoded >> shift) & 0xFFU));
    }
}

void write_fourcc(std::vector<std::uint8_t>& data, std::size_t offset, const char* fourcc) {
    for (std::size_t index = 0U; index < kFourCCBytes; ++index) {
        write_u8(data, offset + index,
                 static_cast<std::uint8_t>(static_cast<unsigned char>(fourcc[index])));
    }
}

std::vector<std::uint8_t> build_offset_table_block(bool byte_swapped) {
    std::vector<std::uint8_t> block(kOffsetTableBlockSize, 0U);
    write_fourcc(block, 0U, "SPOT");
    write_u8(block, 4U, kOffsetTableVersion);
    write_u8(block, 5U, kOffsetTableEntrySize);
    write_u8(block, 6U, 0U);
    write_u8(block, 7U, 0U);
    write_u32(block, 8U, 0U, byte_swapped);
    write_u32(block, 12U, kOffsetTableSizeLow, byte_swapped);

    const std::size_t first_row = kOffsetTableHeaderSize;
    write_fourcc(block, first_row, kFirstRowFourCC);
    write_u16(block, first_row + 4U, kFirstRowReserved, byte_swapped);
    write_u8(block, first_row + 6U, 0U);
    write_u8(block, first_row + 7U, 0U);
    write_u32(block, first_row + 8U, kFirstRowOffset, byte_swapped);
    write_u32(block, first_row + 12U, kFirstRowSize, byte_swapped);

    const std::size_t second_row = first_row + kOffsetTableRowSize;
    write_fourcc(block, second_row, kSecondRowFourCC);
    write_u16(block, second_row + 4U, 0U, byte_swapped);
    write_u8(block, second_row + 6U, 0U);
    write_u8(block, second_row + 7U, 0U);
    write_u32(block, second_row + 8U, kSecondRowOffset, byte_swapped);
    write_u32(block, second_row + 12U, kSecondRowSize, byte_swapped);
    return block;
}

bool find_section(const std::vector<std::uint8_t>& bytes, const char* wanted,
                  uasset_section_info& out) {
    uasset_error error{};
    uasset_package* package = uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, &error);
    if (package == nullptr) {
        return false;
    }
    const std::uint32_t count = uasset_package_section_count(package);
    bool found = false;
    for (std::uint32_t index = 0U; index < count; ++index) {
        uasset_string name{};
        uasset_section_info info{};
        if (uasset_package_get_section(package, index, &name, &info, &error) != UASSET_OK) {
            continue;
        }
        const bool match = name.data != nullptr && std::string(name.data) == wanted;
        uasset_string_release(&name);
        if (match) {
            out = info;
            found = true;
            break;
        }
    }
    uasset_package_release(package);
    return found;
}

bool patch_offset_table(std::vector<std::uint8_t>& bytes, bool byte_swapped,
                        std::uint64_t& out_table_offset) {
    uasset_section_info name_section{};
    if (!find_section(bytes, "name table", name_section) || !name_section.present) {
        return false;
    }
    const std::uint64_t table_offset = (name_section.offset + kOffsetTableAlignment - 1U) &
                                       ~static_cast<std::uint64_t>(kOffsetTableAlignment - 1U);
    if (table_offset < name_section.offset ||
        table_offset + kOffsetTableBlockSize > name_section.end_offset) {
        return false;
    }
    libuasset::ValueResult<std::int32_t> packed = libuasset::pack_legacy_file_version(
        kLegacyVersion, static_cast<std::int64_t>(table_offset));
    if (!packed) {
        return false;
    }
    write_u32(bytes, kLegacyVersionFieldOffset, static_cast<std::uint32_t>(*packed), byte_swapped);
    const std::vector<std::uint8_t> block = build_offset_table_block(byte_swapped);
    std::copy(block.begin(), block.end(),
              bytes.begin() + static_cast<std::ptrdiff_t>(table_offset));
    out_table_offset = table_offset;
    return true;
}

void check_offset_table_inspection(const std::vector<std::uint8_t>& bytes,
                                   std::uint64_t table_offset, bool byte_swapped) {
    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE), nullptr,
        &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        std::cerr << "offset table inspection failed: " << error.message << "\n";
        return;
    }
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    CHECK(summary.requested_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE));
    CHECK(summary.loaded_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE));
    CHECK(summary.has_offset_table == 1U);
    CHECK(summary.has_trailer == 1U);
    CHECK(summary.byte_swapped == (byte_swapped ? 1U : 0U));
    CHECK(uasset_package_inspection_offset_table_row_count(inspection) == 2U);
    uasset_offset_table_row_info row{};
    CHECK(uasset_package_inspection_get_offset_table_row(inspection, 0U, &row, &error) == UASSET_OK);
    CHECK(row.struct_size == static_cast<std::uint32_t>(sizeof(row)));
    CHECK(std::memcmp(row.fourcc, kFirstRowFourCC, kFourCCBytes) == 0);
    CHECK(row.reserved_field == kFirstRowReserved);
    CHECK(row.reserved_padding == 0U);
    CHECK(row.offset == kFirstRowOffset);
    CHECK(row.size == kFirstRowSize);
    CHECK(uasset_package_inspection_get_offset_table_row(inspection, 1U, &row, &error) == UASSET_OK);
    CHECK(std::memcmp(row.fourcc, kSecondRowFourCC, kFourCCBytes) == 0);
    CHECK(row.reserved_field == 0U);
    CHECK(row.offset == kSecondRowOffset);
    CHECK(row.size == kSecondRowSize);
    CHECK(uasset_package_inspection_offset_table_nested_offset_count(inspection) == 1U);
    std::uint64_t nested_offset = 0U;
    CHECK(uasset_package_inspection_get_offset_table_nested_offset(inspection, 0U, &nested_offset,
                                                               &error) == UASSET_OK);
    CHECK(nested_offset == table_offset);
    CHECK(uasset_package_inspection_offset_table_range_count(inspection) == 1U);
    uasset_offset_table_range_info range{};
    std::memset(&range, kSentinelByte, sizeof(range));
    CHECK(uasset_package_inspection_get_offset_table_range(inspection, 0U, &range, &error) == UASSET_OK);
    CHECK(range.struct_size == static_cast<std::uint32_t>(sizeof(range)));
    CHECK(range.reserved0 == 0U);
    CHECK(range.offset == table_offset);
    CHECK(range.end == table_offset + kOffsetTableBlockSize);
    uasset_package_inspection_release(inspection);
}

void test_offset_table_selection() {
    std::vector<std::uint8_t> little = test_fixtures::build_metadata_rich_package();
    std::uint64_t little_table_offset = 0U;
    CHECK(patch_offset_table(little, false, little_table_offset));
    check_offset_table_inspection(little, little_table_offset, false);

    std::vector<std::uint8_t> swapped = test_fixtures::build_metadata_rich_package_swapped();
    std::uint64_t swapped_table_offset = 0U;
    CHECK(patch_offset_table(swapped, true, swapped_table_offset));
    check_offset_table_inspection(swapped, swapped_table_offset, true);
}

void test_trailer_selection() {
    const std::vector<std::uint8_t> payload =
        test_fixtures::trailer::build_uncompressed_buffer({0x11U, 0x22U, 0x33U, 0x44U});
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        kEntrySeed, static_cast<std::uint64_t>(payload.size()), kExpectedRawLength);
    entry.flags = kExpectedEntryFlags;
    entry.filter_flags = kExpectedFilterFlags;
    const std::vector<std::uint8_t> trailer =
        test_fixtures::trailer::build_trailer(2, {entry}, payload);
    const std::vector<std::uint8_t> bytes =
        test_fixtures::trailer::attach_trailer(test_fixtures::build_f1_package(), trailer);

    uasset_error error{};
    uasset_package_inspection* inspection = uasset_package_inspection_open_memory(
        bytes.data(), bytes.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER), nullptr,
        &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        std::cerr << "trailer inspection failed: " << error.message << "\n";
        return;
    }
    uasset_package_inspection_summary summary{};
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    CHECK(summary.requested_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER));
    CHECK(summary.loaded_sections == static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER));
    CHECK(summary.has_trailer == 1U);
    CHECK(summary.has_offset_table == 0U);
    uasset_trailer_info info{};
    CHECK(uasset_package_inspection_trailer_info(inspection, &info, &error) == UASSET_OK);
    CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
    CHECK(info.present == 1U);
    CHECK(info.version == kExpectedTrailerVersion);
    CHECK(info.num_payloads == static_cast<std::int32_t>(kTrailerEntryCount));
    CHECK(info.header_length == kExpectedTrailerHeaderLength);
    CHECK(info.entry_count == kTrailerEntryCount);
    CHECK(info.payloads_data_length == payload.size());
    CHECK(info.trailer_length == trailer.size());
    CHECK(info.offset == test_fixtures::kF1Size);
    CHECK(uasset_package_inspection_trailer_entry_count(inspection) == kTrailerEntryCount);

    uasset_trailer_entry_info entry_info{};
    uasset_string mode_name{};
    CHECK(uasset_package_inspection_get_trailer_entry(inspection, 0U, &entry_info, &mode_name,
                                                  &error) == UASSET_OK);
    CHECK(entry_info.struct_size == static_cast<std::uint32_t>(sizeof(entry_info)));
    CHECK(entry_info.flags == kExpectedEntryFlags);
    CHECK(entry_info.filter_flags == kExpectedFilterFlags);
    CHECK(entry_info.access_mode == kLocalAccessMode);
    CHECK(entry_info.offset_in_file == 0);
    CHECK(entry_info.compressed_size == payload.size());
    CHECK(entry_info.raw_size == kExpectedRawLength);
    for (std::size_t index = 0U; index < 20U; ++index) {
        CHECK(entry_info.identifier[index] == static_cast<std::uint8_t>(kEntrySeed + index));
    }
    CHECK(mode_name.data != nullptr && std::string(mode_name.data) == "Local");
    uasset_string_release(&mode_name);
    uasset_package_inspection_release(inspection);

    const std::vector<std::uint8_t> swapped = test_fixtures::build_metadata_rich_package_swapped();
    inspection = uasset_package_inspection_open_memory(
        swapped.data(), swapped.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER), nullptr,
        &error);
    CHECK(inspection != nullptr);
    if (inspection == nullptr) {
        return;
    }
    CHECK(uasset_package_inspection_get_summary(inspection, &summary, &error) == UASSET_OK);
    CHECK(summary.byte_swapped == 1U);
    CHECK(summary.has_trailer == 1U);
    CHECK(uasset_package_inspection_trailer_info(inspection, &info, &error) == UASSET_OK);
    CHECK(info.present == 1U);
    CHECK(info.version == kExpectedTrailerVersion);
    CHECK(info.num_payloads == 0);
    CHECK(info.header_length == kEmptyTrailerHeaderLength);
    CHECK(info.entry_count == kSwappedTrailerEntryCount);
    CHECK(info.payloads_data_length == 0U);
    CHECK(info.trailer_length == kEmptyTrailerLength);
    CHECK(info.offset > 0U);
    CHECK(uasset_package_inspection_trailer_entry_count(inspection) == kSwappedTrailerEntryCount);
    uasset_package_inspection_release(inspection);
}

void test_selected_unselected_failures() {
    const std::vector<std::uint8_t> base = test_fixtures::build_metadata_rich_package();
    uasset_error error{};

    std::vector<std::uint8_t> patched = base;
    std::uint64_t table_offset = 0U;
    CHECK(patch_offset_table(patched, false, table_offset));
    write_u8(patched, table_offset, static_cast<std::uint8_t>('X'));
    uasset_package_inspection* trailer_only = uasset_package_inspection_open_memory(
        patched.data(), patched.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER), nullptr,
        &error);
    CHECK(trailer_only != nullptr);
    if (trailer_only != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(trailer_only, &summary, &error) == UASSET_OK);
        CHECK(summary.has_offset_table == 1U);
        CHECK(summary.has_trailer == 1U);
        CHECK(uasset_package_inspection_offset_table_row_count(trailer_only) == 0U);
        uasset_trailer_info info{};
        CHECK(uasset_package_inspection_trailer_info(trailer_only, &info, &error) == UASSET_OK);
        CHECK(info.present == 1U && info.entry_count == 0U);
        uasset_package_inspection_release(trailer_only);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(patched.data(), patched.size(),
                                            static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE),
                                            nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_trailer = base;
    uasset_section_info trailer_section{};
    CHECK(find_section(base, "package trailer", trailer_section));
    CHECK(trailer_section.present && trailer_section.size > 0U);
    write_u8(bad_trailer, trailer_section.offset,
             static_cast<std::uint8_t>(bad_trailer[trailer_section.offset] ^ 0xFFU));
    uasset_package_inspection* names_only = uasset_package_inspection_open_memory(
        bad_trailer.data(), bad_trailer.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES),
        nullptr, &error);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(names_only, &summary, &error) == UASSET_OK);
        CHECK(summary.has_trailer == 1U);
        CHECK(uasset_package_inspection_name_count(names_only) == 24U);
        CHECK(uasset_package_inspection_trailer_entry_count(names_only) == 0U);
        uasset_package_inspection_release(names_only);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(bad_trailer.data(), bad_trailer.size(),
                                            static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER),
                                            nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);

    std::vector<std::uint8_t> bad_end_tag = base;
    write_u32(bad_end_tag, trailer_section.offset - 4U, 0U, false);
    names_only = uasset_package_inspection_open_memory(bad_end_tag.data(), bad_end_tag.size(),
                                                   static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES),
                                                   nullptr, &error);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        uasset_package_inspection_release(names_only);
    }
    error = {};
    CHECK(uasset_package_inspection_open_memory(bad_end_tag.data(), bad_end_tag.size(),
                                            static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER),
                                            nullptr, &error) == nullptr);
    CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(error.no_output == 1U);
}

void test_failure_outputs() {
    const std::vector<std::uint8_t> package = test_fixtures::build_metadata_rich_package();
    uasset_error error{};
    CHECK(uasset_package_inspection_offset_table_row_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_offset_table_range_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_offset_table_nested_offset_count(nullptr) == 0U);
    CHECK(uasset_package_inspection_trailer_entry_count(nullptr) == 0U);

    uasset_package_inspection* names_only = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_NAMES), nullptr,
        &error);
    CHECK(names_only != nullptr);
    if (names_only != nullptr) {
        uasset_offset_table_row_info row{};
        std::memset(&row, kSentinelByte, sizeof(row));
        const uasset_offset_table_row_info row_sentinel = row;
        CHECK(uasset_package_inspection_get_offset_table_row(names_only, 0U, &row, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&row, &row_sentinel, sizeof(row)) == 0);
        uasset_offset_table_range_info range{};
        std::memset(&range, kSentinelByte, sizeof(range));
        const uasset_offset_table_range_info range_sentinel = range;
        CHECK(uasset_package_inspection_get_offset_table_range(names_only, 0U, &range, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&range, &range_sentinel, sizeof(range)) == 0);
        std::uint64_t nested_offset = kSentinelOffset;
        CHECK(uasset_package_inspection_get_offset_table_nested_offset(
                  names_only, 0U, &nested_offset, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(nested_offset == kSentinelOffset);
        uasset_trailer_info trailer_info{};
        std::memset(&trailer_info, kSentinelByte, sizeof(trailer_info));
        const uasset_trailer_info trailer_sentinel = trailer_info;
        CHECK(uasset_package_inspection_trailer_info(names_only, &trailer_info, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&trailer_info, &trailer_sentinel, sizeof(trailer_info)) == 0);
        uasset_trailer_entry_info entry_info{};
        std::memset(&entry_info, kSentinelByte, sizeof(entry_info));
        const uasset_trailer_entry_info entry_sentinel = entry_info;
        uasset_string mode_name{};
        CHECK(uasset_package_inspection_get_trailer_entry(names_only, 0U, &entry_info, &mode_name,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&entry_info, &entry_sentinel, sizeof(entry_info)) == 0);
        CHECK(mode_name.data == nullptr && mode_name.length == 0U);
        uasset_package_inspection_release(names_only);
    }

    const std::vector<std::uint8_t> f1 = test_fixtures::build_f1_package();
    uasset_package_inspection* absent_trailer = uasset_package_inspection_open_memory(
        f1.data(), f1.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER), nullptr, &error);
    CHECK(absent_trailer != nullptr);
    if (absent_trailer != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(absent_trailer, &summary, &error) == UASSET_OK);
        CHECK(summary.has_trailer == 0U);
        uasset_trailer_info info{};
        CHECK(uasset_package_inspection_trailer_info(absent_trailer, &info, &error) == UASSET_OK);
        CHECK(info.struct_size == static_cast<std::uint32_t>(sizeof(info)));
        CHECK(info.present == 0U);
        CHECK(uasset_package_inspection_trailer_entry_count(absent_trailer) == 0U);
        uasset_trailer_entry_info entry_info{};
        uasset_string mode_name{};
        CHECK(uasset_package_inspection_get_trailer_entry(absent_trailer, 0U, &entry_info, &mode_name,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_inspection_release(absent_trailer);
    }

    uasset_package_inspection* offset_absent = uasset_package_inspection_open_memory(
        package.data(), package.size(), static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE),
        nullptr, &error);
    CHECK(offset_absent != nullptr);
    if (offset_absent != nullptr) {
        uasset_package_inspection_summary summary{};
        CHECK(uasset_package_inspection_get_summary(offset_absent, &summary, &error) == UASSET_OK);
        CHECK(summary.has_offset_table == 0U);
        CHECK(uasset_package_inspection_offset_table_row_count(offset_absent) == 0U);
        CHECK(uasset_package_inspection_offset_table_range_count(offset_absent) == 0U);
        CHECK(uasset_package_inspection_offset_table_nested_offset_count(offset_absent) == 0U);
        uasset_offset_table_row_info row{};
        std::memset(&row, kSentinelByte, sizeof(row));
        const uasset_offset_table_row_info row_sentinel = row;
        CHECK(uasset_package_inspection_get_offset_table_row(offset_absent, 0U, &row, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&row, &row_sentinel, sizeof(row)) == 0);
        std::uint64_t nested_offset = kSentinelOffset;
        CHECK(uasset_package_inspection_get_offset_table_nested_offset(
                  offset_absent, 0U, &nested_offset, &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(nested_offset == kSentinelOffset);
        uasset_package_inspection_release(offset_absent);
    }

    std::vector<std::uint8_t> offset_table_package = package;
    std::uint64_t table_offset = 0U;
    CHECK(patch_offset_table(offset_table_package, false, table_offset));
    uasset_package_inspection* offset_rows = uasset_package_inspection_open_memory(
        offset_table_package.data(), offset_table_package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_OFFSET_TABLE), nullptr, &error);
    CHECK(offset_rows != nullptr);
    if (offset_rows != nullptr) {
        uasset_offset_table_row_info row{};
        std::memset(&row, kSentinelByte, sizeof(row));
        const uasset_offset_table_row_info row_sentinel = row;
        CHECK(uasset_package_inspection_get_offset_table_row(offset_rows, kInvalidRowIndex, &row,
                                                         &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&row, &row_sentinel, sizeof(row)) == 0);
        uasset_offset_table_range_info range{};
        std::memset(&range, kSentinelByte, sizeof(range));
        const uasset_offset_table_range_info range_sentinel = range;
        CHECK(uasset_package_inspection_get_offset_table_range(offset_rows, kInvalidNestedIndex, &range,
                                                           &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&range, &range_sentinel, sizeof(range)) == 0);
        std::uint64_t nested_offset = kSentinelOffset;
        CHECK(uasset_package_inspection_get_offset_table_nested_offset(offset_rows, kInvalidNestedIndex,
                                                                   &nested_offset, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(nested_offset == kSentinelOffset);
        uasset_package_inspection_release(offset_rows);
    }

    const std::vector<std::uint8_t> payload =
        test_fixtures::trailer::build_uncompressed_buffer({0x11U, 0x22U, 0x33U, 0x44U});
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        kEntrySeed, static_cast<std::uint64_t>(payload.size()), kExpectedRawLength);
    const std::vector<std::uint8_t> trailer =
        test_fixtures::trailer::build_trailer(2, {entry}, payload);
    const std::vector<std::uint8_t> trailer_package =
        test_fixtures::trailer::attach_trailer(test_fixtures::build_f1_package(), trailer);
    uasset_package_inspection* trailer_loaded = uasset_package_inspection_open_memory(
        trailer_package.data(), trailer_package.size(),
        static_cast<std::uint32_t>(UASSET_INSPECTION_TRAILER), nullptr, &error);
    CHECK(trailer_loaded != nullptr);
    if (trailer_loaded != nullptr) {
        uasset_trailer_entry_info info{};
        std::memset(&info, kSentinelByte, sizeof(info));
        const uasset_trailer_entry_info info_sentinel = info;
        uasset_string mode_name{};
        CHECK(uasset_package_inspection_get_trailer_entry(trailer_loaded, kInvalidTrailerEntryIndex,
                                                      &info, &mode_name,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(std::memcmp(&info, &info_sentinel, sizeof(info)) == 0);
        CHECK(mode_name.data == nullptr && mode_name.length == 0U);
        uasset_package_inspection_release(trailer_loaded);
    }
}

} // namespace

int main() {
    test_offset_table_selection();
    test_trailer_selection();
    test_selected_unselected_failures();
    test_failure_outputs();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.section_inspection_offset_trailer\n";
        return 0;
    }
    std::cerr << GFailures << " section inspection offset/trailer check(s) failed\n";
    return 1;
}
