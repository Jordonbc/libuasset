#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/raw.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

#include "core/blake3.h"
#include "format/compressed_buffer.h"
#include "support/package/editor_bulk_fixture.h"
#include "support/package/golden_packages.h"
#include "support/package/trailer_fixtures.h"
#include "support/schema/class_import_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace test_fixtures::editor_bulk;

std::vector<std::uint8_t> build_compressed_method_buffer(std::uint8_t method,
                                                         const std::vector<std::uint8_t>& raw) {
    const std::size_t stored_block_size = raw.size();
    const std::size_t compressed_total =
        kCompressedHeaderSize + kBlockTableEntryBytes + stored_block_size;
    std::vector<std::uint8_t> buffer(kCompressedHeaderSize, 0U);
    put_be32(buffer.data(), 0xB7756362U);
    buffer[8U] = method;
    put_be32(buffer.data() + 12U, 1U);
    put_be64(buffer.data() + 16U, static_cast<std::uint64_t>(raw.size()));
    put_be64(buffer.data() + 24U, static_cast<std::uint64_t>(compressed_total));
    const std::array<std::uint8_t, 32> raw_hash =
        libuasset::blake3_32(std::span<const std::uint8_t>(raw.data(), raw.size()));
    for (std::size_t index = 0U; index < raw_hash.size(); ++index) {
        buffer[32U + index] = raw_hash[index];
    }
    std::array<std::uint8_t, kBlockTableEntryBytes> block_size_bytes{};
    put_be32(block_size_bytes.data(), static_cast<std::uint32_t>(stored_block_size));
    buffer.insert(buffer.end(), block_size_bytes.begin(), block_size_bytes.end());
    const std::uint32_t crc = libuasset::compute_crc32_fcompressed(
        std::span<const std::uint8_t>(buffer.data() + kCompressedHeaderCrcCoveredOffset,
                                      kCompressedHeaderCrcCoveredSize + kBlockTableEntryBytes),
        kCrcInitial);
    put_be32(buffer.data() + kCompressedHeaderCrcOffset, crc);
    for (const std::uint8_t byte : raw) {
        buffer.push_back(byte);
    }
    return buffer;
}

void test_local_payload_both_endians() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::array<std::uint8_t, 20> content_id =
        libuasset::blake3_20(std::span<const std::uint8_t>(raw.data(), raw.size()));
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        0x10U, static_cast<std::uint64_t>(buffer.size()), static_cast<std::uint64_t>(raw.size()));
    entry.identifier = content_id;
    const std::vector<std::uint8_t> package_bytes = build_trailer_package({entry}, buffer);
    lu_package* package = open_memory_package(package_bytes);
    // Content-id mismatch uses an arbitrary identifier that matches the trailer entry.
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::uint8_t* original = nullptr;
    std::size_t original_size = 0U;
    CHECK(lu_package_get_original_bytes(package, &original, &original_size, nullptr) == LU_OK);
    for (int endian = 0; endian < 2; ++endian) {
        const bool swapped = endian != 0;
        const std::vector<std::uint8_t> record = build_editor_prefix(
            kTrailerFlags, swapped, content_id, static_cast<std::int64_t>(raw.size()), 0);
        CHECK(record.size() == kEditorPrefixBytes);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, swapped ? 1U : 0U, record.data(),
                                                   record.size(), kEditorPrefixBytes, &out,
                                                   &consumed, &error) == LU_OK);
        CHECK(out.struct_size == sizeof(out));
        CHECK(out.branch == LU_EDITOR_BULK_BRANCH_TRAILER);
        CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_RESOLVED);
        CHECK(out.flags == kTrailerFlags);
        CHECK(out.has_offset_in_file == 0U);
        CHECK(out.payload_content_id_verified == 1U);
        CHECK(out.has_trailer_entry == 1U && out.trailer_entry_index == 0);
        CHECK(out.payload_size == static_cast<std::int64_t>(raw.size()));
        CHECK(out.stored_payload_size == static_cast<std::uint64_t>(buffer.size()));
        CHECK(out.stored_payload_offset == out.payload_file_offset - kCompressedHeaderSize);
        CHECK(out.stored_payload_offset + out.stored_payload_size <= original_size);
        CHECK(out.payload_file_offset + raw.size() ==
              out.stored_payload_offset + out.stored_payload_size);
        CHECK(out.payload_file_offset + raw.size() <= original_size);
        CHECK(original != nullptr &&
              std::equal(raw.begin(), raw.end(),
                         original + static_cast<std::ptrdiff_t>(out.payload_file_offset)));
        CHECK(consumed == kEditorPrefixBytes);
    }
    lu_package_release(package);
}

void test_content_id_and_size_mismatch() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::array<std::uint8_t, 20> digest =
        libuasset::blake3_20(std::span<const std::uint8_t>(raw.data(), raw.size()));

    const std::array<std::uint8_t, 20> wrong_id = test_fixtures::trailer::make_identifier(0x20U);
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        0x10U, static_cast<std::uint64_t>(buffer.size()), static_cast<std::uint64_t>(raw.size()));
    entry.identifier = wrong_id;
    std::vector<std::uint8_t> package_bytes = build_trailer_package({entry}, buffer);
    lu_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record = build_editor_prefix(
            kTrailerFlags, false, wrong_id, static_cast<std::int64_t>(raw.size()), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0x5A, sizeof(out));
        const lu_editor_bulk_validation_info sentinel = out;
        std::size_t consumed = 77U;
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   &error) == LU_ERROR_HASH_MISMATCH);
        CHECK(std::string(error.category) == "hash-mismatch");
        CHECK(std::string(error.path) == "EditorBulkData.PayloadContentId");
        CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
        lu_package_release(package);
    }

    entry.identifier = digest;
    package_bytes = build_trailer_package({entry}, buffer);
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record = build_editor_prefix(
            kTrailerFlags, false, digest, static_cast<std::int64_t>(raw.size() + 1U), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   &error) == LU_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.path) == "EditorBulkData.PayloadSize");
        lu_package_release(package);
    }

    entry.raw_size = static_cast<std::uint64_t>(raw.size() + 1U);
    package_bytes = build_trailer_package({entry}, buffer);
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record = build_editor_prefix(
            kTrailerFlags, false, digest, static_cast<std::int64_t>(raw.size() + 1U), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   &error) == LU_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.path) == "Trailer.PayloadData");
        lu_package_release(package);
    }
}

void expect_malformed(const lu_package* package, const std::vector<std::uint8_t>& record,
                      bool swapped, std::uint64_t stream_position, const char* expected_path) {
    lu_editor_bulk_validation_info out;
    std::memset(&out, 0x5A, sizeof(out));
    const lu_editor_bulk_validation_info sentinel = out;
    std::size_t consumed = 77U;
    lu_error error;
    CHECK(lu_package_validate_editor_bulk_data(package, swapped ? 1U : 0U, record.data(),
                                               record.size(), stream_position, &out, &consumed,
                                               &error) == LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
    if (expected_path != nullptr) {
        CHECK(std::string(error.path) == expected_path);
    }
}

void test_flag_combinations_and_prefix_bounds() {
    const std::vector<std::uint8_t> package_bytes = test_fixtures::build_f1_package();
    lu_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::array<std::uint8_t, 20> id = test_fixtures::trailer::make_identifier(0x30U);
    std::vector<std::uint8_t> record = build_editor_prefix(
        LU_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER | LU_EDITOR_BULK_FLAG_IS_VIRTUALIZED, false,
        id, 2, 0);
    expect_malformed(package, record, false, kEditorPrefixBytes, "EditorBulkData.Flags");

    record = build_editor_prefix(LU_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED, false, id, 2, 0);
    expect_malformed(package, record, false, kEditorPrefixOffsetBytes, "EditorBulkData.Flags");

    const std::uint32_t sidecar_bad_flags[] = {
        LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE |
            LU_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER,
        LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE | LU_EDITOR_BULK_FLAG_IS_VIRTUALIZED,
        LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE | LU_EDITOR_BULK_FLAG_IS_COOKED,
    };
    for (const std::uint32_t flags : sidecar_bad_flags) {
        record = build_editor_prefix(flags, false, id, 2, 0);
        expect_malformed(package, record, false, kEditorPrefixBytes, "EditorBulkData.Flags");
    }

    record = build_editor_prefix(0U, false, id, -1, 0);
    expect_malformed(package, record, false, kEditorPrefixOffsetBytes,
                     "EditorBulkData.PayloadSize");

    record = build_editor_prefix(0U, false, id, 0, -1);
    expect_malformed(package, record, false, kEditorPrefixOffsetBytes,
                     "EditorBulkData.OffsetInFile");

    record = build_editor_prefix(LU_EDITOR_BULK_FLAG_IS_COOKED, false, id, 0, 0);
    record.resize(kEditorPrefixBytes - 1U);
    expect_malformed(package, record, false, kEditorPrefixBytes, "BulkRecord.PayloadSize");

    record = build_editor_prefix(0U, false, id, 0, 10);
    record.resize(kEditorPrefixBytes);
    expect_malformed(package, record, false, kEditorPrefixOffsetBytes, "BulkRecord.OffsetInFile");

    record = build_editor_prefix(kTrailerFlags, false, id, 2, 0);
    expect_malformed(package, record, false, kEditorPrefixBytes - 1U,
                     "EditorBulkData.StreamPosition");

    const std::uint32_t transient_flags =
        LU_EDITOR_BULK_FLAG_IS_COOKED | LU_EDITOR_BULK_FLAG_HAS_REGISTERED |
        LU_EDITOR_BULK_FLAG_IS_TORN_OFF | LU_EDITOR_BULK_FLAG_WAS_DETACHED;
    record = build_editor_prefix(transient_flags, false, id, 0, 0);
    CHECK(record.size() == kEditorPrefixBytes);
    lu_editor_bulk_validation_info transient_out;
    std::memset(&transient_out, 0, sizeof(transient_out));
    std::size_t transient_consumed = 0U;
    CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                               kEditorPrefixBytes, &transient_out,
                                               &transient_consumed, nullptr) == LU_OK);
    CHECK(transient_out.resolution == LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_EXTERNAL);
    CHECK(transient_out.flags == transient_flags);
    CHECK(transient_consumed == kEditorPrefixBytes);
    lu_package_release(package);
}

void test_unresolvable_outcomes() {
    const std::array<std::uint8_t, 20> id = test_fixtures::trailer::make_identifier(0x40U);
    const std::vector<std::uint8_t> record = build_editor_prefix(kTrailerFlags, false, id, 2, 0);

    std::vector<std::uint8_t> package_bytes = test_fixtures::build_f1_package();
    lu_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   nullptr) == LU_OK);
        CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_TRAILER_ABSENT);
        CHECK(out.branch == LU_EDITOR_BULK_BRANCH_TRAILER);
        CHECK(out.has_trailer_entry == 0U && out.trailer_entry_index == -1);
        CHECK(out.payload_content_id_verified == 0U);
        lu_package_release(package);
    }

    test_fixtures::trailer::TrailerEntry other;
    other.identifier = test_fixtures::trailer::make_identifier(0x41U);
    other.offset_in_file = 0;
    other.compressed_size = 0U;
    other.raw_size = 0U;
    other.access_mode = 1U;
    package_bytes = build_trailer_package({other}, {});
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   nullptr) == LU_OK);
        CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_TRAILER_ENTRY_ABSENT);
        CHECK(out.has_trailer_entry == 0U);
        lu_package_release(package);
    }

    test_fixtures::trailer::TrailerEntry referenced;
    referenced.identifier = id;
    referenced.offset_in_file = 100;
    referenced.compressed_size = 10U;
    referenced.raw_size = 5U;
    referenced.access_mode = 1U;
    package_bytes = build_trailer_package({referenced}, {});
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> matching = build_editor_prefix(
            kTrailerFlags, false, id, static_cast<std::int64_t>(referenced.raw_size), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, matching.data(), matching.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   nullptr) == LU_OK);
        CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_REFERENCED);
        CHECK(out.has_trailer_entry == 1U && out.trailer_entry_index == 0);
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   &error) == LU_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.path) == "EditorBulkData.PayloadSize");
        lu_package_release(package);
    }

    test_fixtures::trailer::TrailerEntry virtualized;
    virtualized.identifier = id;
    virtualized.offset_in_file = -1;
    virtualized.compressed_size = std::numeric_limits<std::uint64_t>::max();
    virtualized.raw_size = 1234U;
    virtualized.access_mode = 2U;
    package_bytes = build_trailer_package({virtualized}, {});
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> matching = build_editor_prefix(
            kTrailerFlags, false, id, static_cast<std::int64_t>(virtualized.raw_size), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, matching.data(), matching.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   nullptr) == LU_OK);
        CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_VIRTUALIZED);
        lu_package_release(package);
    }

    package_bytes = test_fixtures::build_f1_package();
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        struct OutcomeCase {
            std::uint32_t flags;
            std::size_t type_size;
            std::uint32_t expected_resolution;
        };
        const OutcomeCase cases[] = {
            {LU_EDITOR_BULK_FLAG_IS_VIRTUALIZED, kEditorPrefixBytes,
             LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_VIRTUALIZED},
            {LU_EDITOR_BULK_FLAG_IS_COOKED, kEditorPrefixBytes,
             LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_EXTERNAL},
            {LU_EDITOR_BULK_FLAG_REFERENCES_WORKSPACE_DOMAIN, kEditorPrefixOffsetBytes,
             LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_WORKSPACE},
        };
        for (const OutcomeCase& outcome : cases) {
            const std::vector<std::uint8_t> outcome_record =
                build_editor_prefix(outcome.flags, false, id, 5, 100);
            CHECK(outcome_record.size() == outcome.type_size);
            lu_editor_bulk_validation_info out;
            std::memset(&out, 0, sizeof(out));
            std::size_t consumed = 0U;
            CHECK(lu_package_validate_editor_bulk_data(package, 0U, outcome_record.data(),
                                                       outcome_record.size(), outcome.type_size,
                                                       &out, &consumed, nullptr) == LU_OK);
            CHECK(out.resolution == outcome.expected_resolution);
            CHECK(out.payload_content_id_verified == 0U);
        }
        lu_package_release(package);
    }
}

void test_sidecar_local_copy() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::array<std::uint8_t, 20> content_id =
        libuasset::blake3_20(std::span<const std::uint8_t>(raw.data(), raw.size()));
    const std::int64_t payload_offset = static_cast<std::int64_t>(test_fixtures::kF1EndTagOffset);
    std::vector<std::uint8_t> package_bytes =
        insert_before_end_tag(test_fixtures::build_f1_package(), buffer);
    lu_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        for (int endian = 0; endian < 2; ++endian) {
            const bool swapped = endian != 0;
            const std::vector<std::uint8_t> record = build_editor_prefix(
                LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE, swapped, content_id,
                static_cast<std::int64_t>(raw.size()), payload_offset);
            CHECK(record.size() == kEditorPrefixOffsetBytes);
            lu_editor_bulk_validation_info out;
            std::memset(&out, 0, sizeof(out));
            std::size_t consumed = 0U;
            CHECK(lu_package_validate_editor_bulk_data(package, swapped ? 1U : 0U, record.data(),
                                                       record.size(), kEditorPrefixOffsetBytes,
                                                       &out, &consumed, nullptr) == LU_OK);
            CHECK(out.branch == LU_EDITOR_BULK_BRANCH_SIDECAR_LEGACY);
            CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_RESOLVED);
            CHECK(out.payload_content_id_verified == 1U);
            CHECK(out.stored_payload_offset == static_cast<std::uint64_t>(payload_offset));
            CHECK(out.payload_file_offset ==
                  static_cast<std::uint64_t>(payload_offset) + kCompressedHeaderSize);
            CHECK(out.stored_payload_offset + out.stored_payload_size <= package_bytes.size());
            CHECK(out.payload_file_offset + raw.size() ==
                  out.stored_payload_offset + out.stored_payload_size);
        }
        lu_package_release(package);
    }

    package_bytes = test_fixtures::build_f1_package();
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record =
            build_editor_prefix(LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE, false, content_id,
                                static_cast<std::int64_t>(raw.size()), payload_offset);
        expect_malformed(package, record, false, kEditorPrefixOffsetBytes,
                         "CompressedBuffer.Header");
        lu_package_release(package);
    }

    lu_package* created = lu_package_create(nullptr);
    CHECK(created != nullptr);
    if (created != nullptr) {
        const std::vector<std::uint8_t> record =
            build_editor_prefix(LU_EDITOR_BULK_FLAG_HAS_PAYLOAD_SIDECAR_FILE, false, content_id,
                                static_cast<std::int64_t>(raw.size()), payload_offset);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(lu_package_validate_editor_bulk_data(created, 0U, record.data(), record.size(),
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   nullptr) == LU_OK);
        CHECK(out.resolution == LU_EDITOR_BULK_RESOLUTION_UNRESOLVABLE_SIDECAR);
        CHECK(out.payload_content_id_verified == 0U);
        lu_package_release(created);
    }
}

void test_compressed_method_behavior() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> compressed = build_compressed_method_buffer(kMethodOodle, raw);
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        0x50U, static_cast<std::uint64_t>(compressed.size()),
        static_cast<std::uint64_t>(raw.size()));
    const std::array<std::uint8_t, 20> id = test_fixtures::trailer::make_identifier(0x51U);
    entry.identifier = id;
    std::vector<std::uint8_t> package_bytes = build_trailer_package({entry}, compressed);
    lu_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record =
            build_editor_prefix(kTrailerFlags, false, id, static_cast<std::int64_t>(raw.size()), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0x5A, sizeof(out));
        const lu_editor_bulk_validation_info sentinel = out;
        std::size_t consumed = 77U;
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   &error) == LU_ERROR_UNSUPPORTED_COMPRESSION);
        CHECK(std::string(error.category) == "unsupported-compression");
        CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
        lu_package_release(package);
    }

    std::vector<std::uint8_t> bad_crc_buffer = compressed;
    bad_crc_buffer[10U] ^= 0x01U;
    package_bytes = build_trailer_package({entry}, bad_crc_buffer);
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record =
            build_editor_prefix(kTrailerFlags, false, id, static_cast<std::int64_t>(raw.size()), 0);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        lu_error error;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixBytes, &out, &consumed,
                                                   &error) == LU_ERROR_MALFORMED_STRUCTURE);
        CHECK(std::string(error.path) == "CompressedBuffer.Crc32");
        lu_package_release(package);
    }

    package_bytes = test_fixtures::build_f1_package();
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> legacy_compressed =
            build_editor_prefix(LU_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                                    LU_EDITOR_BULK_FLAG_LEGACY_FILE_IS_COMPRESSED,
                                false, id, 4, 660);
        lu_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(lu_package_validate_editor_bulk_data(package, 0U, legacy_compressed.data(),
                                                   legacy_compressed.size(),
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   nullptr) == LU_ERROR_UNSUPPORTED_COMPRESSION);
        lu_package_release(package);
    }
}

} // namespace

int main() {
    test_local_payload_both_endians();
    test_content_id_and_size_mismatch();
    test_flag_combinations_and_prefix_bounds();
    test_unresolvable_outcomes();
    test_sidecar_local_copy();
    test_compressed_method_behavior();
    return GFailures == 0 ? 0 : 1;
}
