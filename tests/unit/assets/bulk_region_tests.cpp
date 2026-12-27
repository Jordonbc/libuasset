// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "core/error.h"
#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"

namespace {

// Opaque end-of-package bulk region tests. FBulkMetaResource parsing, split
// cooked bulk files (.ubulk/.uptnl/.m.ubulk), and data-resource tables are
// unsupported and intentionally not exercised here; the implementation
// preserves the bulk region between export payloads and the end tag opaquely.

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kBulkDataStartFieldOffset = 268u;
constexpr std::size_t kF6ExportEndOffset = 725u;
constexpr std::size_t kF6ExportSerialSizeFieldOffset = 556u;
constexpr std::size_t kF5HeaderSize = 913u;
constexpr std::size_t kF5ExportEndOffset = 952u;
constexpr std::size_t kF5Export0ScriptEndOffset = 9u;
constexpr std::size_t kSavedHashOffset = 24u;
constexpr std::size_t kSavedHashSize = 20u;
constexpr std::size_t kEndTagSize = 4u;
constexpr std::size_t kOverlapExportSerialSize = 52u;
constexpr std::uint64_t kInsideHeaderOffset = 100u;
constexpr std::uint64_t kInsideExportPayloadOffset = 700u;
constexpr std::uint64_t kOutsideFileOvershoot = 100u;
constexpr std::uint64_t kAllOnes = 0xFFFFFFFFFFFFFFFFull;

void write_u8(std::vector<std::uint8_t>& data, std::size_t offset, std::uint8_t value) {
    if (offset < data.size()) {
        data[offset] = value;
    }
}

void write_u64(std::vector<std::uint8_t>& data, std::size_t offset, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64u; shift += 8u) {
        write_u8(data, offset + (shift / 8u), static_cast<std::uint8_t>((value >> shift) & 0xFFu));
    }
}

std::vector<std::uint8_t> slice(const std::vector<std::uint8_t>& bytes, std::size_t offset,
                                std::size_t size) {
    if (offset > bytes.size() || size > bytes.size() - offset) {
        return {};
    }
    return std::vector<std::uint8_t>(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                                     bytes.begin() + static_cast<std::ptrdiff_t>(offset + size));
}

std::vector<std::uint8_t> zero_hash_field(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::uint8_t> result = bytes;
    for (std::size_t index = kSavedHashOffset;
         index < kSavedHashOffset + kSavedHashSize && index < result.size(); ++index) {
        result[index] = 0u;
    }
    return result;
}

struct BulkFixture {
    std::vector<std::uint8_t> bytes;
    std::size_t bulk_start = 0;
    std::size_t end_tag = 0;
};

/**
 * Builds a fixture by inserting a pre-bulk gap and opaque bulk bytes at the
 * original end-of-export offset (where the base fixture's end tag starts) and
 * updating BulkDataStartOffset to point at the start of the bulk region.
 */
BulkFixture build_bulk_fixture(const std::vector<std::uint8_t>& base, std::size_t export_end,
                               const std::vector<std::uint8_t>& gap,
                               const std::vector<std::uint8_t>& bulk) {
    BulkFixture fixture;
    fixture.bulk_start = export_end + gap.size();
    fixture.end_tag = fixture.bulk_start + bulk.size();
    fixture.bytes.reserve(base.size() + gap.size() + bulk.size());
    fixture.bytes.insert(fixture.bytes.end(), base.begin(),
                         base.begin() + static_cast<std::ptrdiff_t>(export_end));
    fixture.bytes.insert(fixture.bytes.end(), gap.begin(), gap.end());
    fixture.bytes.insert(fixture.bytes.end(), bulk.begin(), bulk.end());
    fixture.bytes.insert(fixture.bytes.end(),
                         base.begin() + static_cast<std::ptrdiff_t>(export_end), base.end());
    write_u64(fixture.bytes, kBulkDataStartFieldOffset,
              static_cast<std::uint64_t>(fixture.bulk_start));
    return fixture;
}

void test_bulk_region_roundtrip() {
    const std::vector<std::uint8_t> gap = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u};
    const std::vector<std::uint8_t> bulk = {
        0xDEu, 0xADu, 0xBEu, 0xEFu, 0x00u, 0x01u, 0x02u, 0x03u, 0x7Fu, 0x80u,
        0x81u, 0xA5u, 0x5Au, 0x13u, 0x37u, 0x99u, 0x42u, 0x55u, 0xAAu, 0xCCu,
    };
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const BulkFixture fixture = build_bulk_fixture(base, kF6ExportEndOffset, gap, bulk);

    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(fixture.bytes, open_options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->summary.bulk_data_start_offset == static_cast<std::int64_t>(fixture.bulk_start));
    CHECK(loaded->end_tag_offset == fixture.end_tag);
    CHECK(fixture.bulk_start == kF6ExportEndOffset + gap.size());
    CHECK(fixture.bytes.size() == base.size() + gap.size() + bulk.size());
    CHECK(slice(loaded->original_bytes, fixture.bulk_start, fixture.end_tag - fixture.bulk_start) ==
          bulk);

    std::span<const std::uint8_t> payload;
    CHECK(loaded->get_export_payload(0, payload));
    const std::vector<std::uint8_t> expected_payload = test_fixtures::build_f6_payload_hi();
    CHECK(payload.size() == expected_payload.size());
    CHECK(std::equal(payload.begin(), payload.end(), expected_payload.begin()));

    libuasset::OpenOptions verify_options;
    verify_options.verify_saved_hash = true;
    libuasset::WriteOptions write_options;
    write_options.verify_after_write = true;
    write_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, write_options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->bytes.size() == fixture.bytes.size());
        CHECK(zero_hash_field(written->bytes) == fixture.bytes);
        CHECK(!written->byte_identical_to_source);

        libuasset::ValueResult<libuasset::Package> reopened =
            libuasset::load_package_from_memory(written->bytes, verify_options);
        CHECK(reopened.has_value());
        if (reopened) {
            CHECK(reopened->saved_hash_verified);
            CHECK(reopened->summary.bulk_data_start_offset ==
                  static_cast<std::int64_t>(fixture.bulk_start));
            CHECK(reopened->end_tag_offset == fixture.end_tag);
            libuasset::ValueResult<libuasset::WriteResult> rewritten =
                libuasset::serialize_package(*reopened, write_options);
            CHECK(rewritten.has_value());
            if (rewritten) {
                CHECK(rewritten->byte_identical_to_source);
                CHECK(rewritten->bytes == written->bytes);
            }
        }
    }

    libuasset::ValueResult<libuasset::Package> rejected =
        libuasset::load_package_from_memory(fixture.bytes, verify_options);
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::hash_mismatch);
    }
}

void test_bulk_region_at_export_boundary() {
    const std::vector<std::uint8_t> gap;
    const std::vector<std::uint8_t> bulk = {0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x07u,
                                            0x08u, 0x09u, 0x0Au, 0x0Bu, 0x0Cu, 0x0Du, 0x0Eu,
                                            0x0Fu, 0x10u, 0x11u, 0x12u, 0x13u, 0x14u};
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const BulkFixture fixture = build_bulk_fixture(base, kF6ExportEndOffset, gap, bulk);
    CHECK(fixture.bulk_start == kF6ExportEndOffset);

    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(fixture.bytes, open_options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->summary.bulk_data_start_offset == static_cast<std::int64_t>(kF6ExportEndOffset));
    CHECK(loaded->end_tag_offset == fixture.end_tag);
    CHECK(slice(loaded->original_bytes, fixture.bulk_start, fixture.end_tag - fixture.bulk_start) ==
          bulk);

    libuasset::WriteOptions write_options;
    write_options.verify_after_write = true;
    write_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, write_options);
    CHECK(written.has_value());
    if (written) {
        CHECK(written->bytes.size() == fixture.bytes.size());
        CHECK(zero_hash_field(written->bytes) == fixture.bytes);
    }
}

void test_bulk_region_relocation_on_export_growth() {
    const std::vector<std::uint8_t> gap = {0xA1u, 0xB2u, 0xC3u, 0xD4u, 0xE5u};
    const std::vector<std::uint8_t> bulk = {
        0x5Au, 0xA5u, 0x00u, 0xFFu, 0x12u, 0x34u, 0x56u, 0x78u, 0x9Au,
        0xBCu, 0xDEu, 0xF0u, 0x0Fu, 0x1Eu, 0x2Du, 0x3Cu, 0x4Bu, 0x5Au,
    };
    const std::vector<std::uint8_t> base = test_fixtures::build_f5_package();
    const BulkFixture fixture = build_bulk_fixture(base, kF5ExportEndOffset, gap, bulk);
    CHECK(fixture.bulk_start == kF5ExportEndOffset + gap.size());

    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(fixture.bytes, open_options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    CHECK(loaded->exports.entries().size() == 3);

    std::vector<std::uint8_t> original_export0;
    std::vector<std::uint8_t> original_export1;
    std::vector<std::uint8_t> original_export2;
    std::span<const std::uint8_t> span;
    CHECK(loaded->get_export_payload(0, span));
    original_export0.assign(span.begin(), span.end());
    CHECK(loaded->get_export_payload(1, span));
    original_export1.assign(span.begin(), span.end());
    CHECK(loaded->get_export_payload(2, span));
    original_export2.assign(span.begin(), span.end());
    CHECK(original_export0.size() == test_fixtures::kF5PayloadSize);

    std::vector<std::uint8_t> new_export0 = original_export0;
    const std::vector<std::uint8_t> extra = {0xE1u, 0xE2u, 0xE3u, 0xE4u, 0xE5u, 0xE6u, 0xE7u};
    new_export0.insert(new_export0.end(), extra.begin(), extra.end());
    const libuasset::Status modified =
        loaded->set_export_payload(0, new_export0, 0, kF5Export0ScriptEndOffset);
    CHECK(modified.has_value());

    libuasset::WriteOptions refused_options;
    refused_options.verify_after_write = true;
    refused_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::WriteResult> refused =
        libuasset::serialize_package(*loaded, refused_options);
    CHECK(!refused.has_value());
    if (!refused) {
        CHECK(refused.error().category == libuasset::ErrorCategory::preservation);
    }

    const std::size_t new_export0_offset = kF5HeaderSize;
    const std::size_t new_export1_offset = new_export0_offset + new_export0.size();
    const std::size_t new_export2_offset = new_export1_offset + original_export1.size();
    const std::size_t new_exports_end = new_export2_offset + original_export2.size();
    const std::size_t new_bulk_start = new_exports_end + gap.size();
    const std::size_t new_end_tag = new_bulk_start + bulk.size();

    libuasset::WriteOptions write_options;
    write_options.verify_after_write = true;
    write_options.verify_saved_hash = true;
    write_options.allow_opaque_export_relocation = true;
    libuasset::ValueResult<libuasset::WriteResult> written =
        libuasset::serialize_package(*loaded, write_options);
    CHECK(written.has_value());
    if (!written) {
        return;
    }
    CHECK(written->bytes.size() == new_end_tag + kEndTagSize);
    CHECK(written->bytes.size() == fixture.bytes.size() + extra.size());

    libuasset::OpenOptions verify_options;
    verify_options.verify_saved_hash = true;
    libuasset::ValueResult<libuasset::Package> reopened =
        libuasset::load_package_from_memory(written->bytes, verify_options);
    CHECK(reopened.has_value());
    if (!reopened) {
        return;
    }
    CHECK(reopened->saved_hash_verified);
    CHECK(reopened->summary.bulk_data_start_offset == static_cast<std::int64_t>(new_bulk_start));
    CHECK(reopened->end_tag_offset == new_end_tag);
    CHECK(reopened->exports.entries()[0].serial_offset ==
          static_cast<std::int64_t>(new_export0_offset));
    CHECK(reopened->exports.entries()[0].serial_size ==
          static_cast<std::int64_t>(new_export0.size()));
    CHECK(reopened->exports.entries()[1].serial_offset ==
          static_cast<std::int64_t>(new_export1_offset));
    CHECK(reopened->exports.entries()[1].serial_size ==
          static_cast<std::int64_t>(original_export1.size()));
    CHECK(reopened->exports.entries()[2].serial_offset ==
          static_cast<std::int64_t>(new_export2_offset));
    CHECK(reopened->exports.entries()[2].serial_size ==
          static_cast<std::int64_t>(original_export2.size()));
    CHECK(reopened->exports.entries()[0].script_serialization_end_offset ==
          static_cast<std::int64_t>(kF5Export0ScriptEndOffset));

    std::vector<std::uint8_t> reopened_export0;
    std::vector<std::uint8_t> reopened_export1;
    std::vector<std::uint8_t> reopened_export2;
    CHECK(reopened->get_export_payload(0, span));
    reopened_export0.assign(span.begin(), span.end());
    CHECK(reopened->get_export_payload(1, span));
    reopened_export1.assign(span.begin(), span.end());
    CHECK(reopened->get_export_payload(2, span));
    reopened_export2.assign(span.begin(), span.end());
    CHECK(reopened_export0 == new_export0);
    CHECK(reopened_export1 == original_export1);
    CHECK(reopened_export2 == original_export2);

    CHECK(slice(written->bytes, new_exports_end, gap.size()) == gap);
    CHECK(slice(written->bytes, new_bulk_start, bulk.size()) == bulk);
    CHECK(slice(written->bytes, new_exports_end, new_end_tag + kEndTagSize - new_exports_end) ==
          slice(fixture.bytes, kF5ExportEndOffset,
                fixture.end_tag + kEndTagSize - kF5ExportEndOffset));
}

void test_bulk_relocation_guard_without_export_relocation() {
    const std::vector<std::uint8_t> gap = {0x01u, 0x02u, 0x03u, 0x04u};
    const std::vector<std::uint8_t> bulk = {0xAAu, 0xBBu, 0xCCu, 0xDDu, 0xEEu, 0xFFu};
    const std::vector<std::uint8_t> base = test_fixtures::build_f5_package();
    const BulkFixture fixture = build_bulk_fixture(base, kF5ExportEndOffset, gap, bulk);

    libuasset::OpenOptions open_options;
    libuasset::ValueResult<libuasset::Package> loaded =
        libuasset::load_package_from_memory(fixture.bytes, open_options);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    std::span<const std::uint8_t> span;
    CHECK(loaded->get_export_payload(2U, span));
    std::vector<std::uint8_t> grown(span.begin(), span.end());
    grown.push_back(0x77u);
    grown.push_back(0x88u);
    CHECK(loaded->set_export_payload(2U, grown, 0, 0).has_value());

    libuasset::WriteOptions refused_options;
    refused_options.verify_after_write = true;
    libuasset::ValueResult<libuasset::WriteResult> refused =
        libuasset::serialize_package(*loaded, refused_options);
    CHECK(!refused.has_value());
    if (!refused) {
        CHECK(refused.error().category == libuasset::ErrorCategory::preservation);
    }

    libuasset::WriteOptions allowed_options;
    allowed_options.verify_after_write = true;
    allowed_options.allow_opaque_export_relocation = true;
    libuasset::ValueResult<libuasset::WriteResult> allowed =
        libuasset::serialize_package(*loaded, allowed_options);
    CHECK(allowed.has_value());
}

void test_bulk_start_offset_rejections() {
    const std::vector<std::uint8_t> gap = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u};
    const std::vector<std::uint8_t> bulk = {
        0xDEu, 0xADu, 0xBEu, 0xEFu, 0x00u, 0x01u, 0x02u, 0x03u, 0x7Fu,
        0x80u, 0x81u, 0xA5u, 0x5Au, 0x13u, 0x37u, 0x99u, 0x42u, 0x55u,
    };
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const BulkFixture fixture = build_bulk_fixture(base, kF6ExportEndOffset, gap, bulk);

    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> baseline =
        libuasset::load_package_from_memory(fixture.bytes, open_options);
    CHECK(baseline.has_value());

    struct Mutation {
        const char* label;
        std::uint64_t value;
        const char* message_fragment;
        const char* expected_path;
        const char* expected_limit;
    };
    const Mutation mutations[] = {
        {"inside header", kInsideHeaderOffset, "precedes TotalHeaderSize",
         "summary.BulkDataStartOffset", "minimum=TotalHeaderSize"},
        {"inside export payload", kInsideExportPayloadOffset, "overlaps the bulk data region",
         nullptr, nullptr},
        {"beyond end tag within file", static_cast<std::uint64_t>(fixture.end_tag + 1u),
         "BulkDataStartOffset is inconsistent", nullptr, nullptr},
        {"beyond file", static_cast<std::uint64_t>(fixture.bytes.size() + kOutsideFileOvershoot),
         "BulkDataStartOffset is outside file bounds", nullptr, nullptr},
        {"negative", kAllOnes, "BulkDataStartOffset is outside file bounds", nullptr, nullptr},
    };
    for (const Mutation& mutation : mutations) {
        std::vector<std::uint8_t> mutated = fixture.bytes;
        write_u64(mutated, kBulkDataStartFieldOffset, mutation.value);
        libuasset::ValueResult<libuasset::Package> result =
            libuasset::load_package_from_memory(mutated, open_options);
        CHECK(!result.has_value());
        if (!result) {
            CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
            const bool message_matches =
                result.error().message.find(mutation.message_fragment) != std::string::npos;
            if (!message_matches) {
                std::cerr << "mutation '" << mutation.label
                          << "' gave unexpected message: " << result.error().message << "\n";
            }
            CHECK(message_matches);
            if (mutation.expected_path != nullptr) {
                CHECK(result.error().path == mutation.expected_path);
            }
            if (mutation.expected_limit != nullptr) {
                CHECK(result.error().limit == mutation.expected_limit);
            }
            CHECK(result.error().no_output);
        }
    }
}

void test_export_overlapping_bulk_region_rejected() {
    const std::vector<std::uint8_t> gap = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u};
    const std::vector<std::uint8_t> bulk = {
        0xDEu, 0xADu, 0xBEu, 0xEFu, 0x00u, 0x01u, 0x02u, 0x03u, 0x7Fu,
        0x80u, 0x81u, 0xA5u, 0x5Au, 0x13u, 0x37u, 0x99u, 0x42u, 0x55u,
    };
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const BulkFixture fixture = build_bulk_fixture(base, kF6ExportEndOffset, gap, bulk);

    // Export starts at 680 and bulk starts at 731; a serial size of 52 makes
    // the export end at 732, inside the bulk region but before the end tag.
    std::vector<std::uint8_t> mutated = fixture.bytes;
    write_u64(mutated, kF6ExportSerialSizeFieldOffset, kOverlapExportSerialSize);
    libuasset::OpenOptions open_options;
    open_options.verify_saved_hash = false;
    libuasset::ValueResult<libuasset::Package> result =
        libuasset::load_package_from_memory(mutated, open_options);
    CHECK(!result.has_value());
    if (!result) {
        CHECK(result.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(result.error().message.find("overlaps the bulk data region") != std::string::npos);
    }
}

} // namespace

int main() {
    test_bulk_region_roundtrip();
    test_bulk_region_at_export_boundary();
    test_bulk_region_relocation_on_export_growth();
    test_bulk_relocation_guard_without_export_relocation();
    test_bulk_start_offset_rejections();
    test_export_overlapping_bulk_region_rejected();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.bulk_region\n";
        return 0;
    }
    std::cerr << GFailures << " bulk region check(s) failed\n";
    return 1;
}
