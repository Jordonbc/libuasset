// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "package/package_writer.h"
#include "package/package_writer_spot.h"
#include "support/package/golden_packages.h"
#include "support/package/offset_table_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace test_fixtures::offset_table;

/** First/second row locations in the synthetic name/import-only SPOT fixture. */
constexpr std::size_t kNameRow = test_fixtures::kF1SummarySize + kOffsetTableHeaderSize;
constexpr std::size_t kImportRow = kNameRow + kOffsetTableRowSize;
constexpr std::size_t kPayloadRow = kImportRow + kOffsetTableRowSize;
constexpr std::size_t kOriginalPayload = test_fixtures::kF1PayloadOffset + kOffsetTableShift;
constexpr std::uint32_t kPayloadRowIndex = 2U;
constexpr std::size_t kRowReservedField = 4U;
constexpr std::size_t kRowOffsetLowField = 8U;
constexpr std::uint8_t kReplacementByte = 0xA6U;
constexpr std::uint32_t kFirstExport = 0U;

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;

/** A checked, immutable SPOT fixture must have no flags/reserved data. */
std::vector<std::uint8_t> build_header_only_spot_package(bool with_payload_row = false) {
    std::vector<std::uint8_t> bytes = build_package_with_offset_table();
    write_u16(bytes, kNameRow + kRowReservedField, 0U);
    if (with_payload_row) {
        write_table_row(bytes, kPayloadRow, "uexp", 0U, kOriginalPayload,
                        test_fixtures::kF1PayloadSize);
    }
    update_saved_hash(bytes);
    return bytes;
}

/** Opens from actual serialized bytes with SavedHash verification on. */
CPackage open_checked_c_package(std::span<const std::uint8_t> bytes, uasset_error& error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    uasset_package_release);
}

/** Verified header rows stay intact; an exact payload row follows the export size. */
void test_public_spot_resize(std::size_t replacement_size, bool with_payload_row = false) {
    const std::vector<std::uint8_t> input = build_header_only_spot_package(with_payload_row);
    uasset_error error;
    CPackage package = open_checked_c_package(input, error);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    CHECK(uasset_package_write_memory(package.get(), nullptr, &data, &size, &error) == UASSET_OK);
    const CBuffer unchanged(data, uasset_buffer_release);
    CHECK(data != nullptr && std::ranges::equal(std::span(data, size), input));
    CHECK(uasset_package_offset_table_range_count(package.get()) == 1U);
    uasset_offset_table_range_info table_range{};
    std::memset(&table_range, 0xA5, sizeof(table_range));
    CHECK(uasset_package_get_offset_table_range(package.get(), 0U, &table_range, &error) ==
          UASSET_OK);
    CHECK(table_range.struct_size == static_cast<std::uint32_t>(sizeof(table_range)));
    CHECK(table_range.reserved0 == 0U);
    CHECK(table_range.offset == test_fixtures::kF1SummarySize);
    CHECK(table_range.end == test_fixtures::kF1NameTableOffset + kOffsetTableShift);

    const std::vector<std::uint8_t> replacement(replacement_size, kReplacementByte);
    CHECK(uasset_package_set_export_payload(package.get(), kFirstExport, replacement.data(),
                                            replacement.size(), 0, 0, &error) == UASSET_OK);
    CHECK(uasset_package_validate(package.get(), 0U, &error) == UASSET_OK);
    data = nullptr;
    size = 0;
    const uasset_status result =
        uasset_package_write_memory(package.get(), nullptr, &data, &size, &error);
    const CBuffer resized(data, uasset_buffer_release);
    CHECK(result == UASSET_OK);
    if (result != UASSET_OK || data == nullptr) {
        std::cerr << error.message << '\n';
        return;
    }
    const std::span<const std::uint8_t> output(data, size);
    CPackage reopened = open_checked_c_package(output, error);
    CHECK(reopened != nullptr);
    if (reopened == nullptr) {
        return;
    }
    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0;
    CHECK(uasset_package_get_export_payload(reopened.get(), kFirstExport, &payload, &payload_size,
                                            &error) == UASSET_OK);
    CHECK(payload != nullptr && std::ranges::equal(std::span(payload, payload_size), replacement));
    CHECK(size + test_fixtures::kF1PayloadSize == input.size() + replacement_size);
    const std::size_t spot_start = test_fixtures::kF1SummarySize;
    const std::size_t header_end = test_fixtures::kF1ExportOffset + kOffsetTableShift;
    const std::size_t stable_length = header_end - spot_start;
    std::vector<std::uint8_t> expected(input.begin() + static_cast<std::ptrdiff_t>(spot_start),
                                       input.begin() + static_cast<std::ptrdiff_t>(header_end));
    if (with_payload_row) {
        uasset_offset_table_row_info row{};
        CHECK(uasset_package_get_offset_table_row(reopened.get(), kPayloadRowIndex, &row, &error) ==
              UASSET_OK);
        uasset_export_info exported{};
        CHECK(uasset_package_get_export(reopened.get(), kFirstExport, &exported, &error) ==
              UASSET_OK);
        CHECK(row.offset == kOriginalPayload &&
              row.offset == static_cast<std::uint64_t>(exported.serial_offset) &&
              row.size == replacement_size &&
              row.size == static_cast<std::uint64_t>(exported.serial_size));
        write_u32(expected, kPayloadRow + kOffsetTableSizeLowFieldOffset - spot_start,
                  static_cast<std::uint32_t>(replacement_size));
    }
    CHECK(std::ranges::equal(output.subspan(spot_start, stable_length), expected));
}

/** Valid, non-whitelisted SPOT rows remain readable, but cannot authorize a resize. */
void check_public_spot_resize_refusal(std::vector<std::uint8_t> bytes) {
    update_saved_hash(bytes);
    uasset_error error;
    CPackage package = open_checked_c_package(bytes, error);
    if (package == nullptr) {
        CHECK(error.code == UASSET_ERROR_MALFORMED_STRUCTURE &&
              std::string(error.section) == "offset-table" && error.has_offset != 0U &&
              error.path[0] != '\0' && error.limit[0] != '\0');
        return;
    }
    std::uint8_t* data = nullptr;
    std::size_t size = 0;
    CHECK(uasset_package_write_memory(package.get(), nullptr, &data, &size, &error) == UASSET_OK);
    const CBuffer unchanged(data, uasset_buffer_release);
    CHECK(data != nullptr && std::ranges::equal(std::span(data, size), bytes));

    const std::vector<std::uint8_t> replacement(test_fixtures::kF1PayloadSize + 1U,
                                                kReplacementByte);
    CHECK(uasset_package_set_export_payload(package.get(), kFirstExport, replacement.data(),
                                            replacement.size(), 0, 0, &error) == UASSET_OK);
    uasset_write_options options;
    uasset_write_options_init(&options);
    options.verify_after_write = 0;
    data = nullptr;
    size = 0;
    const uasset_status write_status =
        uasset_package_write_memory(package.get(), &options, &data, &size, &error);
    if (write_status != UASSET_ERROR_PRESERVATION) {
        std::cerr << "unexpected write status " << write_status << " section=" << error.section
                  << " message=" << error.message << "\n";
    }
    CHECK(write_status == UASSET_ERROR_PRESERVATION);
    CHECK(std::string(error.section) == "offset-table");
    const CBuffer refused(data, uasset_buffer_release);
    CHECK(data == nullptr && size == 0);
}

void test_public_spot_resize_refusals() {
    const std::vector<std::uint8_t> baseline = build_header_only_spot_package();
    std::vector<std::uint8_t> unknown = baseline;
    write_u8(unknown, kNameRow, static_cast<std::uint8_t>('u'));
    check_public_spot_resize_refusal(std::move(unknown));

    std::vector<std::uint8_t> wrong_span = baseline;
    const std::size_t name_offset = test_fixtures::kF1NameTableOffset + kOffsetTableShift;
    write_u32(wrong_span, kNameRow + kRowOffsetLowField,
              static_cast<std::uint32_t>(name_offset + 1U));
    check_public_spot_resize_refusal(std::move(wrong_span));

    std::vector<std::uint8_t> overlapping = baseline;
    const std::span<const std::uint8_t> first =
        std::span(baseline).subspan(kNameRow, kOffsetTableRowSize);
    std::ranges::copy(first, overlapping.begin() + static_cast<std::ptrdiff_t>(kImportRow));
    check_public_spot_resize_refusal(std::move(overlapping));

    std::vector<std::uint8_t> tail_row = baseline;
    const std::size_t payload_offset = test_fixtures::kF1PayloadOffset + kOffsetTableShift;
    write_table_row(tail_row, kImportRow, "imap", 0U, payload_offset, 1U);
    check_public_spot_resize_refusal(std::move(tail_row));

    for (const std::size_t invalid_size : {std::size_t{0}, test_fixtures::kF1PayloadSize - 1U}) {
        std::vector<std::uint8_t> invalid_payload_row = build_header_only_spot_package(true);
        write_table_row(invalid_payload_row, kPayloadRow, "uexp", 0U, kOriginalPayload,
                        invalid_size);
        check_public_spot_resize_refusal(std::move(invalid_payload_row));
    }
    std::vector<std::uint8_t> ambiguous_payload_row = build_header_only_spot_package(true);
    write_table_row(ambiguous_payload_row, kNameRow, "uexp", 0U, kOriginalPayload,
                    test_fixtures::kF1PayloadSize);
    check_public_spot_resize_refusal(std::move(ambiguous_payload_row));

    std::vector<std::uint8_t> opaque_tail = build_header_only_spot_package(true);
    opaque_tail.insert(opaque_tail.end() - static_cast<std::ptrdiff_t>(sizeof(std::uint32_t)),
                       kReplacementByte);
    check_public_spot_resize_refusal(std::move(opaque_tail));
    std::vector<std::uint8_t> overflow = baseline;
    const std::size_t overflow_offset = test_fixtures::kF1EndTagOffset + kOffsetTableShift;
    overflow.insert(overflow.begin() + static_cast<std::ptrdiff_t>(overflow_offset),
                    kOffsetTableHeaderSize, 0U);
    write_table_header(overflow, test_fixtures::kF1SummarySize, 1U, kOffsetTableRowSize,
                       overflow_offset, kOffsetTableBlockSize);
    write_table_header(overflow, overflow_offset, 1U, kOffsetTableRowSize, 0U,
                       kOffsetTableHeaderSize);
    check_public_spot_resize_refusal(std::move(overflow));
}

/** Even a recognized row cannot authorize a changed or relocated name-table span. */
void test_spot_refuses_changed_header() {
    const std::vector<std::uint8_t> bytes = build_header_only_spot_package();
    const std::vector<std::uint8_t> replacement(test_fixtures::kF1PayloadSize + 1U,
                                                kReplacementByte);
    for (const char* name : {"Note", "LongName"}) {
        libuasset::OpenOptions open_options;
        open_options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::Package> package =
            libuasset::load_package_from_memory(bytes, open_options);
        CHECK(package.has_value());
        if (!package || package->names.entries().empty()) {
            return;
        }
        package->names.entries().front().name = libuasset::FString::from_ascii(name);
        CHECK(package->set_export_payload(kFirstExport, replacement, 0, 0).has_value());
        libuasset::WriteOptions options;
        options.verify_after_write = false;
        const libuasset::ValueResult<libuasset::WriteResult> rewritten =
            libuasset::serialize_package(*package, options);
        CHECK(!rewritten && rewritten.error().category == libuasset::ErrorCategory::preservation);
    }
}

/** Reject unrepresentable offsets/sizes before changing any row byte. */
void test_spot_span_width_limit() {
    constexpr std::uint64_t kOutside40Bits = 1ULL << 40U;
    std::vector<std::uint8_t> row(kOffsetTableRowSize, 0U);
    write_table_row(row, 0U, "uexp", 0U, 12U, 7U);
    const std::vector<std::uint8_t> original = row;
    CHECK(!libuasset::patch_spot_payload_span(row, false, kOutside40Bits, 1U));
    CHECK(!libuasset::patch_spot_payload_span(row, false, 1U, kOutside40Bits));
    CHECK(row == original);
}

} // namespace

int main() {
    test_public_spot_resize(test_fixtures::kF1PayloadSize + 1U);
    test_public_spot_resize(test_fixtures::kF1PayloadSize - 1U);
    test_public_spot_resize(test_fixtures::kF1PayloadSize + 1U, true);
    test_public_spot_resize(test_fixtures::kF1PayloadSize - 1U, true);
    test_public_spot_resize_refusals();
    test_spot_refuses_changed_header();
    test_spot_span_width_limit();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.offset_table_public\n";
        return 0;
    }
    std::cerr << GFailures << " public offset table check(s) failed\n";
    return 1;
}
