// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "package/package.h"
#include "package/package_writer.h"
#include "support/package/golden_packages.h"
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

using test_fixtures::trailer::attach_trailer;
using test_fixtures::trailer::build_uncompressed_buffer;
using test_fixtures::trailer::make_identifier;

constexpr std::uint64_t kHeaderMagic = 0xD1C43B2E80A5F697ULL;
constexpr std::uint64_t kFooterMagic = 0x29BFCA045138DE76ULL;
constexpr std::uint32_t kPackageTag = 0x9E2A83C1U;
constexpr std::uint8_t kAccessLocal = 0U;
constexpr std::uint8_t kAccessReferenced = 1U;
constexpr std::uint8_t kAccessVirtualized = 2U;
constexpr std::uint64_t kSentinelSize = std::numeric_limits<std::uint64_t>::max();
constexpr std::int64_t kSentinelOffset = -1;
constexpr std::size_t kHeaderSizeV0 = 29U;
constexpr std::size_t kEntrySizeV0 = 44U;
constexpr std::size_t kHeaderSizeV1V2 = 28U;
constexpr std::size_t kEntrySizeV1 = 45U;
constexpr std::size_t kEntrySizeV2 = 49U;
constexpr std::size_t kFooterSize = 20U;
constexpr std::size_t kHeaderLengthFieldOffset = 12U;
constexpr std::size_t kHeaderNumPayloadsOffsetV0 = 25U;
constexpr std::size_t kHeaderLegacyAccessOffset = 24U;
constexpr std::size_t kHeaderNumPayloadsOffsetV1V2 = 24U;
constexpr std::size_t kEntryAccessOffsetV1 = 44U;
constexpr std::size_t kEntryAccessOffsetV2 = 48U;

struct Entry {
    std::array<std::uint8_t, 20> identifier{};
    std::int64_t offset = 0;
    std::uint64_t compressed_size = 0;
    std::uint64_t raw_size = 0;
    std::uint16_t flags = 0;
    std::uint16_t filter_flags = 0;
    std::uint8_t access_mode = 0;
};

void append_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}
void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}
void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    append_u32(out, static_cast<std::uint32_t>(value));
}
void append_i64(std::vector<std::uint8_t>& out, std::int64_t value) {
    append_u64(out, static_cast<std::uint64_t>(value));
}

void patch_u32(std::vector<std::uint8_t>& data, std::size_t offset, std::uint32_t value) {
    if (offset + 4U > data.size()) {
        return;
    }
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        data[offset + index] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
}

std::vector<std::uint8_t> build_trailer_with_layout(std::int32_t version,
                                                    std::uint8_t legacy_access_mode,
                                                    const std::vector<Entry>& entries,
                                                    const std::vector<std::uint8_t>& payload,
                                                    std::uint32_t header_length_override = 0U) {
    const std::size_t header_size = version == 0 ? kHeaderSizeV0 : kHeaderSizeV1V2;
    const std::size_t entry_size =
        version == 0 ? kEntrySizeV0 : (version == 1 ? kEntrySizeV1 : kEntrySizeV2);
    const std::uint32_t header_length =
        header_length_override != 0U
            ? header_length_override
            : static_cast<std::uint32_t>(header_size + entry_size * entries.size());
    std::vector<std::uint8_t> trailer;
    append_u64(trailer, kHeaderMagic);
    append_i32(trailer, version);
    append_u32(trailer, header_length);
    append_u64(trailer, static_cast<std::uint64_t>(payload.size()));
    if (version == 0) {
        append_u8(trailer, legacy_access_mode);
    }
    append_i32(trailer, static_cast<std::int32_t>(entries.size()));
    for (const Entry& entry : entries) {
        trailer.insert(trailer.end(), entry.identifier.begin(), entry.identifier.end());
        append_i64(trailer, entry.offset);
        append_u64(trailer, entry.compressed_size);
        append_u64(trailer, entry.raw_size);
        if (version == 2) {
            append_u8(trailer, static_cast<std::uint8_t>(entry.flags & 0xFFU));
            append_u8(trailer, static_cast<std::uint8_t>((entry.flags >> 8U) & 0xFFU));
            append_u8(trailer, static_cast<std::uint8_t>(entry.filter_flags & 0xFFU));
            append_u8(trailer, static_cast<std::uint8_t>((entry.filter_flags >> 8U) & 0xFFU));
        }
        if (version != 0) {
            append_u8(trailer, entry.access_mode);
        }
    }
    trailer.insert(trailer.end(), payload.begin(), payload.end());
    append_u64(trailer, kFooterMagic);
    append_u64(trailer, static_cast<std::uint64_t>(header_size + entry_size * entries.size() +
                                                   payload.size() + kFooterSize));
    append_u32(trailer, kPackageTag);
    return trailer;
}

libuasset::ValueResult<libuasset::Package>
load_with_trailer(const std::vector<std::uint8_t>& trailer) {
    const std::vector<std::uint8_t> bytes =
        attach_trailer(test_fixtures::build_f1_package(), trailer);
    libuasset::OpenOptions options;
    options.verify_saved_hash = true;
    return libuasset::load_package_from_memory(bytes, options);
}

Entry local_entry(const std::vector<std::uint8_t>& buffer) {
    Entry entry;
    entry.identifier = make_identifier(0x10U);
    entry.offset = 0;
    entry.compressed_size = buffer.size();
    entry.raw_size = buffer.size() - 64U;
    entry.access_mode = kAccessLocal;
    return entry;
}

Entry virtualized_entry(std::uint8_t seed) {
    Entry entry;
    entry.identifier = make_identifier(seed);
    entry.offset = kSentinelOffset;
    entry.compressed_size = kSentinelSize;
    entry.raw_size = 7U;
    entry.access_mode = kAccessVirtualized;
    return entry;
}

Entry referenced_entry(std::uint8_t seed) {
    Entry entry;
    entry.identifier = make_identifier(seed);
    entry.offset = 0x2000;
    entry.compressed_size = 64U;
    entry.raw_size = 1U;
    entry.access_mode = kAccessReferenced;
    return entry;
}

void expect_failure(const std::vector<std::uint8_t>& trailer, const char* label) {
    const libuasset::ValueResult<libuasset::Package> loaded = load_with_trailer(trailer);
    if (loaded.has_value()) {
        std::cerr << "expected failure: " << label << "\n";
        ++GFailures;
        return;
    }
    CHECK(loaded.error().category == libuasset::ErrorCategory::malformed_structure);
}

void test_valid_version_zero_and_versioned_layouts() {
    const std::vector<std::uint8_t> empty = build_trailer_with_layout(0, kAccessLocal, {}, {});
    const libuasset::ValueResult<libuasset::Package> empty_loaded = load_with_trailer(empty);
    CHECK(empty_loaded.has_value());
    if (empty_loaded) {
        CHECK(empty_loaded->trailer.present);
        CHECK(empty_loaded->trailer.version == 0);
        CHECK(empty_loaded->trailer.header_length == kHeaderSizeV0);
        CHECK(empty_loaded->trailer.payloads_data_length == 0U);
        CHECK(empty_loaded->trailer.entries.empty());
        libuasset::WriteOptions options;
        options.verify_after_write = true;
        options.verify_saved_hash = true;
        libuasset::ValueResult<libuasset::WriteResult> written =
            libuasset::serialize_package(*empty_loaded, options);
        CHECK(written.has_value());
        if (written) {
            CHECK(written->byte_identical_to_source);
        }
    }

    const std::vector<std::uint8_t> raw = {'O', 'K'};
    const std::vector<std::uint8_t> buffer = build_uncompressed_buffer(raw);
    const std::vector<std::uint8_t> v0_local =
        build_trailer_with_layout(0, kAccessLocal, {local_entry(buffer)}, buffer);
    const libuasset::ValueResult<libuasset::Package> local_loaded = load_with_trailer(v0_local);
    CHECK(local_loaded.has_value());
    if (local_loaded) {
        CHECK(local_loaded->trailer.version == 0);
        CHECK(local_loaded->trailer.entries.size() == 1U);
        if (!local_loaded->trailer.entries.empty()) {
            const libuasset::TrailerLookupEntry& entry = local_loaded->trailer.entries[0];
            CHECK(entry.access_mode == kAccessLocal);
            CHECK(entry.offset_in_file == 0);
            CHECK(entry.compressed_size == buffer.size());
            CHECK(entry.raw_size == raw.size());
            CHECK(entry.flags == 0U && entry.filter_flags == 0U);
        }
    }

    const std::vector<std::uint8_t> v0_referenced =
        build_trailer_with_layout(0, kAccessReferenced, {referenced_entry(0x20U)}, {});
    const libuasset::ValueResult<libuasset::Package> referenced_loaded =
        load_with_trailer(v0_referenced);
    CHECK(referenced_loaded.has_value());
    if (referenced_loaded && !referenced_loaded->trailer.entries.empty()) {
        CHECK(referenced_loaded->trailer.entries[0].access_mode == kAccessReferenced);
        CHECK(referenced_loaded->trailer.entries[0].offset_in_file == 0x2000);
    }

    // Version 0 maps an INDEX_NONE offset to Virtualized regardless of the legacy byte.
    const std::vector<std::uint8_t> v0_virtualized =
        build_trailer_with_layout(0, kAccessLocal, {virtualized_entry(0x30U)}, {});
    const libuasset::ValueResult<libuasset::Package> virtualized_loaded =
        load_with_trailer(v0_virtualized);
    CHECK(virtualized_loaded.has_value());
    if (virtualized_loaded && !virtualized_loaded->trailer.entries.empty()) {
        CHECK(virtualized_loaded->trailer.entries[0].access_mode == kAccessVirtualized);
        CHECK(virtualized_loaded->trailer.entries[0].offset_in_file == kSentinelOffset);
        CHECK(virtualized_loaded->trailer.entries[0].compressed_size == kSentinelSize);
    }

    const std::vector<std::uint8_t> v1_local =
        build_trailer_with_layout(1, kAccessLocal, {local_entry(buffer)}, buffer);
    CHECK(load_with_trailer(v1_local).has_value());

    Entry v2_local = local_entry(buffer);
    v2_local.filter_flags = 1U;
    const std::vector<std::uint8_t> v2_local_trailer =
        build_trailer_with_layout(2, kAccessLocal, {v2_local}, buffer);
    const libuasset::ValueResult<libuasset::Package> v2_loaded =
        load_with_trailer(v2_local_trailer);
    CHECK(v2_loaded.has_value());
    if (v2_loaded && !v2_loaded->trailer.entries.empty()) {
        CHECK(v2_loaded->trailer.entries[0].filter_flags == 1U);
    }
}

void test_bounds_overlap_truncation_and_access_mode() {
    const std::vector<std::uint8_t> raw = {'O', 'K'};
    const std::vector<std::uint8_t> buffer = build_uncompressed_buffer(raw);
    const Entry shorter = [&]() {
        Entry entry = local_entry(buffer);
        return entry;
    }();
    // Two locals overlapping at offset 0.
    const std::vector<std::uint8_t> second_payload = buffer;
    const std::vector<std::uint8_t> combined = [&]() {
        std::vector<std::uint8_t> bytes = buffer;
        bytes.insert(bytes.end(), second_payload.begin(), second_payload.end());
        return bytes;
    }();
    Entry overlapping = local_entry(second_payload);
    overlapping.identifier = make_identifier(0x40U);
    overlapping.offset = 0;
    overlapping.raw_size = raw.size();
    expect_failure(build_trailer_with_layout(0, kAccessLocal, {shorter, overlapping}, combined),
                   "version 0 overlapping local payloads");

    for (const std::int32_t version : {0, 1, 2}) {
        const std::uint8_t legacy = version == 0 ? kAccessLocal : 0U;
        expect_failure(
            build_trailer_with_layout(
                version, legacy, {local_entry(buffer)}, buffer,
                static_cast<std::uint32_t>((version == 0 ? kHeaderSizeV0 : kHeaderSizeV1V2) - 1U)),
            "header length below version minimum");
        const std::size_t exact_header =
            (version == 0 ? kHeaderSizeV0 : kHeaderSizeV1V2) +
            (version == 0 ? kEntrySizeV0 : (version == 1 ? kEntrySizeV1 : kEntrySizeV2));
        expect_failure(
            build_trailer_with_layout(version, legacy, {local_entry(buffer)}, buffer,
                                      static_cast<std::uint32_t>(exact_header + kEntrySizeV2)),
            "header length inconsistent with trailer length");
        Entry too_large = local_entry(buffer);
        too_large.compressed_size = buffer.size() + 1U;
        expect_failure(build_trailer_with_layout(version, legacy, {too_large}, buffer),
                       "local compressed size beyond payload region");
        Entry below_header = local_entry(buffer);
        below_header.compressed_size = 63U;
        below_header.raw_size = 0U;
        expect_failure(build_trailer_with_layout(version, legacy, {below_header}, buffer),
                       "local compressed size below compressed buffer header");
        Entry negative = local_entry(buffer);
        negative.offset = -5;
        expect_failure(build_trailer_with_layout(version, legacy, {negative}, buffer),
                       "nonvirtualized negative offset");
    }

    // Invalid version 0 legacy access mode and v1/v2 entry access modes.
    expect_failure(build_trailer_with_layout(0, 3U, {local_entry(buffer)}, buffer),
                   "invalid version 0 legacy access mode");
    const std::vector<std::uint8_t> v1_bad_access =
        build_trailer_with_layout(1, 0U, {local_entry(buffer)}, buffer);
    {
        std::vector<std::uint8_t> mutated = v1_bad_access;
        mutated[kHeaderSizeV1V2 + kEntryAccessOffsetV1] = 3U;
        expect_failure(mutated, "invalid version 1 entry access mode");
    }
    const std::vector<std::uint8_t> v2_bad_access =
        build_trailer_with_layout(2, 0U, {local_entry(buffer)}, buffer);
    {
        std::vector<std::uint8_t> mutated = v2_bad_access;
        mutated[kHeaderSizeV1V2 + kEntryAccessOffsetV2] = 3U;
        expect_failure(mutated, "invalid version 2 entry access mode");
    }

    // Truncated v0 entry/header/footer.
    {
        std::vector<std::uint8_t> truncated =
            build_trailer_with_layout(0, kAccessLocal, {local_entry(buffer)}, buffer);
        truncated.resize(truncated.size() - kFooterSize);
        expect_failure(truncated, "missing footer");
    }
    {
        std::vector<std::uint8_t> truncated = build_trailer_with_layout(0, kAccessLocal, {}, {});
        truncated.resize(kHeaderSizeV0 - 1U);
        expect_failure(truncated, "truncated version 0 header");
    }
}

void test_virtualized_sentinel_rules() {
    for (const std::int32_t version : {0, 1, 2}) {
        const std::uint8_t legacy = version == 0 ? kAccessVirtualized : 0U;
        Entry bad_offset = virtualized_entry(0x50U);
        bad_offset.offset = 0;
        if (version == 0) {
            // Legacy mapping sees a non-sentinel offset and applies LegacyAccessMode=Virtualized.
            bad_offset.compressed_size = kSentinelSize;
        }
        expect_failure(build_trailer_with_layout(version, legacy, {bad_offset}, {}),
                       "virtualized entry with non-sentinel offset");

        Entry bad_size = virtualized_entry(0x60U);
        bad_size.compressed_size = 64U;
        expect_failure(build_trailer_with_layout(version, legacy, {bad_size}, {}),
                       "virtualized entry with non-sentinel compressed size");
    }
}

void test_v0_truncated_legacy_byte_and_num_payloads_bounds() {
    {
        std::vector<std::uint8_t> trailer = build_trailer_with_layout(0, kAccessLocal, {}, {});
        // Remove the legacy access mode byte but keep footer framing by resizing header.
        trailer[kHeaderLegacyAccessOffset] = 0U;
        patch_u32(trailer, kHeaderLengthFieldOffset,
                  static_cast<std::uint32_t>(kHeaderSizeV0 - 1U));
        expect_failure(trailer, "version 0 header length too small");
    }
    {
        std::vector<std::uint8_t> trailer = build_trailer_with_layout(0, kAccessLocal, {}, {});
        patch_u32(trailer, kHeaderNumPayloadsOffsetV0, 1U);
        expect_failure(trailer, "version 0 num payloads without header capacity");
    }
    {
        std::vector<std::uint8_t> trailer = build_trailer_with_layout(1, 0U, {}, {});
        patch_u32(trailer, kHeaderNumPayloadsOffsetV1V2, static_cast<std::uint32_t>(-1));
        expect_failure(trailer, "version 1 negative num payloads");
    }
}

} // namespace

int main() {
    test_valid_version_zero_and_versioned_layouts();
    test_bounds_overlap_truncation_and_access_mode();
    test_virtualized_sentinel_rules();
    test_v0_truncated_legacy_byte_and_num_payloads_bounds();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.trailer_v0_validation\n";
        return 0;
    }
    std::cerr << GFailures << " trailer v0/structural validation check(s) failed\n";
    return 1;
}
