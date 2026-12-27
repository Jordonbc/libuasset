// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "core/blake3.h"
#include "package/package.h"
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

bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

using test_fixtures::kF1Size;
using test_fixtures::trailer::attach_trailer;
using test_fixtures::trailer::build_trailer;
using test_fixtures::trailer::kHashFieldEndOffset;
using test_fixtures::trailer::kSavedHashOffset;
using test_fixtures::trailer::kSavedHashSize;
using test_fixtures::trailer::kTrailerEntryV1Size;
using test_fixtures::trailer::kTrailerEntryV2Size;
using test_fixtures::trailer::kTrailerFooterSize;
using test_fixtures::trailer::kTrailerHeaderFixedSize;
using test_fixtures::trailer::make_identifier;
using test_fixtures::trailer::TrailerEntry;

constexpr std::size_t kLooseEntryCount = 8U;
constexpr std::size_t kExactV1HeaderLength =
    kTrailerHeaderFixedSize + kLooseEntryCount * kTrailerEntryV1Size;
constexpr std::size_t kLooseV1HeaderLength = kLooseEntryCount * kTrailerEntryV2Size;
constexpr std::size_t kTrailerHeaderLengthFieldOffset = 12U;
constexpr std::size_t kTrailerPayloadsLengthFieldOffset = 16U;
constexpr std::size_t kTrailerPayloadCountFieldOffset = 24U;
constexpr std::size_t kFooterLengthFieldOffset = 8U;
constexpr std::size_t kFixtureEmptyTrailerLength = kTrailerHeaderFixedSize + kTrailerFooterSize;
constexpr std::size_t kTruncatedTrailerHeaderBytes = 24U;
constexpr std::uint32_t kAllOnes32 = 0xFFFFFFFFU;
constexpr std::uint64_t kAllOnes64 = 0xFFFFFFFFFFFFFFFFULL;
constexpr std::int32_t kMaxPayloadCount = std::numeric_limits<std::int32_t>::max();
constexpr std::uint64_t kVirtualRawSize = 16U;

void write_u32_order(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value,
                     bool byte_swapped) {
    if (offset > data.size() || data.size() - offset < 4U) {
        return;
    }
    for (std::uint32_t shift = 0U; shift < 32U; shift += 8U) {
        const std::uint32_t source_shift = byte_swapped ? 24U - shift : shift;
        data[offset + (shift / 8U)] = static_cast<std::uint8_t>((value >> source_shift) & 0xFFU);
    }
}

void write_u64_order(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value,
                     bool byte_swapped) {
    if (offset > data.size() || data.size() - offset < 8U) {
        return;
    }
    for (std::uint32_t shift = 0U; shift < 64U; shift += 8U) {
        const std::uint32_t source_shift = byte_swapped ? 56U - shift : shift;
        data[offset + (shift / 8U)] = static_cast<std::uint8_t>((value >> source_shift) & 0xFFU);
    }
}

libuasset::ValueResult<libuasset::Package> load_package(const std::vector<std::uint8_t>& bytes,
                                                        bool verify_saved_hash) {
    libuasset::OpenOptions options;
    options.verify_saved_hash = verify_saved_hash;
    return libuasset::load_package_from_memory(bytes, options);
}

std::vector<TrailerEntry> make_virtualized_entries(std::size_t count) {
    std::vector<TrailerEntry> entries;
    entries.reserve(count);
    for (std::size_t index = 0U; index < count; ++index) {
        TrailerEntry entry;
        entry.identifier = make_identifier(static_cast<std::uint8_t>(0x20U + index));
        entry.offset_in_file = -1;
        entry.compressed_size = std::numeric_limits<std::uint64_t>::max();
        entry.raw_size = kVirtualRawSize;
        entry.access_mode = 2U;
        entries.push_back(entry);
    }
    return entries;
}

std::vector<std::uint8_t> build_loose_v1_trailer(bool byte_swapped) {
    const std::vector<TrailerEntry> entries = make_virtualized_entries(kLooseEntryCount);
    std::vector<std::uint8_t> trailer = build_trailer(1, entries, {}, byte_swapped);
    const std::size_t original_footer_offset = trailer.size() - kTrailerFooterSize;
    if (original_footer_offset < kLooseV1HeaderLength) {
        const std::size_t padding = kLooseV1HeaderLength - original_footer_offset;
        trailer.insert(trailer.begin() + static_cast<std::ptrdiff_t>(original_footer_offset),
                       padding, 0U);
    }
    write_u32_order(trailer, kTrailerHeaderLengthFieldOffset,
                    static_cast<std::uint32_t>(kLooseV1HeaderLength), byte_swapped);
    write_u64_order(trailer, kLooseV1HeaderLength + kFooterLengthFieldOffset,
                    static_cast<std::uint64_t>(trailer.size()), byte_swapped);
    return trailer;
}

void update_swapped_saved_hash(std::vector<std::uint8_t>& bytes, std::size_t hash_end) {
    for (std::size_t index = kSavedHashOffset; index < kHashFieldEndOffset; ++index) {
        bytes[index] = 0U;
    }
    const std::array<std::uint8_t, kSavedHashSize> digest =
        libuasset::blake3_20(std::span<const std::uint8_t>(bytes.data(), hash_end));
    for (std::size_t index = 0U; index < kSavedHashSize; ++index) {
        bytes[kSavedHashOffset + index] = digest[index];
    }
}

std::vector<std::uint8_t>
build_swapped_package_with_trailer(const std::vector<std::uint8_t>& trailer,
                                   std::size_t& trailer_offset) {
    std::vector<std::uint8_t> bytes = test_fixtures::build_metadata_rich_package_swapped();
    trailer_offset = bytes.size() - kFixtureEmptyTrailerLength;
    bytes.resize(trailer_offset);
    bytes.insert(bytes.end(), trailer.begin(), trailer.end());
    update_swapped_saved_hash(bytes, trailer_offset);
    return bytes;
}

void check_v1_loaded(const libuasset::Package& loaded, std::size_t trailer_offset,
                     std::size_t expected_header_length, std::size_t trailer_length,
                     bool byte_swapped) {
    CHECK(loaded.has_trailer);
    CHECK(loaded.byte_swapped == byte_swapped);
    CHECK(loaded.trailer.present);
    CHECK(loaded.trailer.offset == trailer_offset);
    CHECK(loaded.trailer.version == 1);
    CHECK(loaded.trailer.header_length == expected_header_length);
    CHECK(loaded.trailer.num_payloads == static_cast<std::int32_t>(kLooseEntryCount));
    CHECK(loaded.trailer.trailer_length == trailer_length);
    CHECK(loaded.trailer.entries.size() == kLooseEntryCount);
    if (loaded.trailer.entries.size() == kLooseEntryCount) {
        const libuasset::TrailerLookupEntry& entry = loaded.trailer.entries[0];
        CHECK(entry.identifier == make_identifier(0x20U));
        CHECK(entry.offset_in_file == -1);
        CHECK(entry.compressed_size == std::numeric_limits<std::uint64_t>::max());
        CHECK(entry.raw_size == kVirtualRawSize);
        CHECK(entry.access_mode == 2U);
        CHECK(loaded.trailer.entries.back().access_mode == 2U);
    }
}

void test_loose_v1_accepted_both_endians() {
    const std::vector<std::uint8_t> little_trailer = build_loose_v1_trailer(false);
    const std::vector<std::uint8_t> little_bytes =
        attach_trailer(test_fixtures::build_f1_package(), little_trailer);
    const libuasset::ValueResult<libuasset::Package> little_loaded =
        load_package(little_bytes, true);
    CHECK(little_loaded.has_value());
    if (little_loaded) {
        check_v1_loaded(*little_loaded, kF1Size, kLooseV1HeaderLength, little_trailer.size(),
                        false);
    }

    const std::vector<std::uint8_t> swapped_trailer = build_loose_v1_trailer(true);
    std::size_t swapped_offset = 0U;
    const std::vector<std::uint8_t> swapped_bytes =
        build_swapped_package_with_trailer(swapped_trailer, swapped_offset);
    const libuasset::ValueResult<libuasset::Package> swapped_loaded =
        load_package(swapped_bytes, true);
    CHECK(swapped_loaded.has_value());
    if (swapped_loaded) {
        CHECK(swapped_loaded->byte_swapped);
        check_v1_loaded(*swapped_loaded, swapped_offset, kLooseV1HeaderLength,
                        swapped_trailer.size(), true);
    }
}

void test_tight_v1_accepted_both_endians() {
    CHECK(kLooseV1HeaderLength > kExactV1HeaderLength);
    const std::vector<TrailerEntry> entries = make_virtualized_entries(kLooseEntryCount);
    const std::vector<std::uint8_t> little_trailer = build_trailer(1, entries, {}, false);
    CHECK(little_trailer.size() == kExactV1HeaderLength + kTrailerFooterSize);
    const std::vector<std::uint8_t> little_bytes =
        attach_trailer(test_fixtures::build_f1_package(), little_trailer);
    const libuasset::ValueResult<libuasset::Package> little_loaded =
        load_package(little_bytes, true);
    CHECK(little_loaded.has_value());
    if (little_loaded) {
        check_v1_loaded(*little_loaded, kF1Size, kExactV1HeaderLength, little_trailer.size(),
                        false);
    }

    const std::vector<std::uint8_t> swapped_trailer = build_trailer(1, entries, {}, true);
    std::size_t swapped_offset = 0U;
    const std::vector<std::uint8_t> swapped_bytes =
        build_swapped_package_with_trailer(swapped_trailer, swapped_offset);
    const libuasset::ValueResult<libuasset::Package> swapped_loaded =
        load_package(swapped_bytes, true);
    CHECK(swapped_loaded.has_value());
    if (swapped_loaded) {
        check_v1_loaded(*swapped_loaded, swapped_offset, kExactV1HeaderLength,
                        swapped_trailer.size(), true);
    }
}

void test_version_capacity_still_enforced() {
    const std::vector<TrailerEntry> one_entry = make_virtualized_entries(1U);
    std::vector<std::uint8_t> one_little_trailer = build_trailer(1, one_entry, {}, false);
    CHECK(one_little_trailer.size() ==
          kTrailerHeaderFixedSize + kTrailerEntryV1Size + kTrailerFooterSize);
    write_u32_order(one_little_trailer, kTrailerHeaderLengthFieldOffset,
                    static_cast<std::uint32_t>(kTrailerEntryV2Size), false);
    const std::vector<std::uint8_t> one_bytes =
        attach_trailer(test_fixtures::build_f1_package(), one_little_trailer);
    const libuasset::ValueResult<libuasset::Package> one_loaded = load_package(one_bytes, false);
    CHECK(!one_loaded.has_value());
    if (!one_loaded) {
        CHECK(one_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(one_loaded.error().section == "trailer-header");
        CHECK(one_loaded.error().offset == kF1Size + kTrailerHeaderLengthFieldOffset);
    }

    const std::vector<TrailerEntry> many_entries = make_virtualized_entries(kLooseEntryCount);
    std::vector<std::uint8_t> v2_trailer = build_trailer(2, many_entries, {}, false);
    CHECK(v2_trailer.size() ==
          kTrailerHeaderFixedSize + kLooseEntryCount * kTrailerEntryV2Size + kTrailerFooterSize);
    write_u32_order(v2_trailer, kTrailerHeaderLengthFieldOffset,
                    static_cast<std::uint32_t>(kLooseV1HeaderLength), false);
    const std::vector<std::uint8_t> v2_bytes =
        attach_trailer(test_fixtures::build_f1_package(), v2_trailer);
    const libuasset::ValueResult<libuasset::Package> v2_loaded = load_package(v2_bytes, false);
    CHECK(!v2_loaded.has_value());
    if (!v2_loaded) {
        CHECK(v2_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(v2_loaded.error().section == "trailer-header");
        CHECK(v2_loaded.error().offset == kF1Size + kTrailerHeaderLengthFieldOffset);
    }
}

void test_malformed_count_and_length_overflow() {
    const std::vector<std::uint8_t> valid =
        attach_trailer(test_fixtures::build_f1_package(), build_trailer(2, {}, {}));

    std::vector<std::uint8_t> huge_header = valid;
    write_u32_order(huge_header, kF1Size + kTrailerHeaderLengthFieldOffset, kAllOnes32, false);
    const libuasset::ValueResult<libuasset::Package> header_loaded =
        load_package(huge_header, false);
    CHECK(!header_loaded.has_value());
    if (!header_loaded) {
        CHECK(header_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(header_loaded.error().section == "trailer-header");
        CHECK(header_loaded.error().offset == kF1Size + kTrailerHeaderLengthFieldOffset);
    }

    std::vector<std::uint8_t> huge_payloads = valid;
    write_u64_order(huge_payloads, kF1Size + kTrailerPayloadsLengthFieldOffset, kAllOnes64, false);
    const libuasset::ValueResult<libuasset::Package> payloads_loaded =
        load_package(huge_payloads, false);
    CHECK(!payloads_loaded.has_value());
    if (!payloads_loaded) {
        CHECK(payloads_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(payloads_loaded.error().section == "trailer-header");
        CHECK(payloads_loaded.error().offset == kF1Size + kTrailerHeaderLengthFieldOffset);
    }

    std::vector<std::uint8_t> huge_count = valid;
    write_u32_order(huge_count, kF1Size + kTrailerHeaderLengthFieldOffset, kAllOnes32, false);
    write_u32_order(huge_count, kF1Size + kTrailerPayloadCountFieldOffset,
                    static_cast<std::uint32_t>(kMaxPayloadCount), false);
    libuasset::OpenOptions options;
    options.limits.max_section_entries = std::numeric_limits<std::size_t>::max();
    const libuasset::ValueResult<libuasset::Package> count_loaded =
        libuasset::load_package_from_memory(huge_count, options);
    CHECK(!count_loaded.has_value());
    if (!count_loaded) {
        CHECK(count_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(count_loaded.error().section == "trailer-header");
        CHECK(count_loaded.error().offset == kF1Size + kTrailerHeaderLengthFieldOffset);
    }
}

void test_truncated_trailer_inputs() {
    const std::vector<std::uint8_t> empty_trailer = build_trailer(2, {}, {});
    const std::vector<std::uint8_t> short_trailer(
        empty_trailer.begin(),
        empty_trailer.begin() + static_cast<std::ptrdiff_t>(kTruncatedTrailerHeaderBytes));
    const std::vector<std::uint8_t> short_bytes =
        attach_trailer(test_fixtures::build_f1_package(), short_trailer);
    const libuasset::ValueResult<libuasset::Package> short_loaded =
        load_package(short_bytes, false);
    CHECK(!short_loaded.has_value());
    if (!short_loaded) {
        CHECK(short_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(short_loaded.error().section == "trailer");
        CHECK(short_loaded.error().has_offset);
        CHECK(short_loaded.error().offset == kF1Size);
    }

    std::vector<std::uint8_t> missing_footer_byte =
        attach_trailer(test_fixtures::build_f1_package(), empty_trailer);
    missing_footer_byte.pop_back();
    const libuasset::ValueResult<libuasset::Package> footer_loaded =
        load_package(missing_footer_byte, false);
    CHECK(!footer_loaded.has_value());
    if (!footer_loaded) {
        CHECK(footer_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(footer_loaded.error().section == "trailer");
        CHECK(footer_loaded.error().offset == kF1Size);
    }

    const std::vector<std::uint8_t> loose_trailer = build_loose_v1_trailer(false);
    std::vector<std::uint8_t> missing_entry_byte = loose_trailer;
    missing_entry_byte.erase(missing_entry_byte.begin() +
                             static_cast<std::ptrdiff_t>(kTrailerHeaderFixedSize));
    const std::vector<std::uint8_t> entry_bytes =
        attach_trailer(test_fixtures::build_f1_package(), missing_entry_byte);
    const libuasset::ValueResult<libuasset::Package> entry_loaded =
        load_package(entry_bytes, false);
    CHECK(!entry_loaded.has_value());
    if (!entry_loaded) {
        CHECK(entry_loaded.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(entry_loaded.error().section == "trailer-footer");
    }
}

void test_version_zero_trailer_rejected_with_context() {
    const std::vector<std::uint8_t> zero_trailer = build_trailer(0, {}, {});
    const std::vector<std::uint8_t> bytes =
        attach_trailer(test_fixtures::build_f1_package(), zero_trailer);
    const libuasset::ValueResult<libuasset::Package> loaded = load_package(bytes, false);
    CHECK(!loaded.has_value());
    if (!loaded) {
        const libuasset::Error& error = loaded.error();
        CHECK(error.category == libuasset::ErrorCategory::unsupported_operation);
        CHECK(error.section == "trailer-header");
        CHECK(error.path == "trailer-header.version");
        CHECK(error.limit == "supported=1|2");
        CHECK(error.has_offset && error.offset == kF1Size);
        CHECK(error.no_output);
        CHECK(contains(error.message, "version 0"));
        CHECK(contains(error.message, "no output or partial modification was produced"));
    }
}

} // namespace

int main() {
    test_loose_v1_accepted_both_endians();
    test_tight_v1_accepted_both_endians();
    test_version_capacity_still_enforced();
    test_malformed_count_and_length_overflow();
    test_truncated_trailer_inputs();
    test_version_zero_trailer_rejected_with_context();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.trailer_header_validation\n";
        return 0;
    }
    std::cerr << GFailures << " trailer header validation check(s) failed\n";
    return 1;
}
