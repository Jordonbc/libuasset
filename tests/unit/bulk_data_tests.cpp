#include <libuasset/libuasset_bulk_data.h>
#include <libuasset/libuasset_bulk_editor.h>
#include <libuasset/libuasset_raw.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

#include "bulk_data.h"
#include "support/golden_packages.h"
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

constexpr std::size_t kBulkDataStartFieldOffset = 268U;
constexpr std::size_t kF6ExportEndOffset = 725U;
constexpr std::uint64_t kInsertedBulkSize = 8U;

/** Appends a little-endian 32-bit value. */
void append_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a little-endian 64-bit value. */
void append_le64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a big-endian 32-bit value. */
void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned int shift = 32U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

/** Appends a big-endian 64-bit value. */
void append_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned int shift = 64U; shift > 0U; shift -= 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> (shift - 8U)) & 0xFFU));
    }
}

/** Builds a minimal F6 package with an opaque bulk region before the end tag. */
std::vector<std::uint8_t> build_bulk_fixture() {
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    const std::vector<std::uint8_t> bulk = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U, 0x60U, 0x70U, 0x80U};
    std::vector<std::uint8_t> bytes;
    bytes.reserve(base.size() + bulk.size());
    bytes.insert(bytes.end(), base.begin(),
                 base.begin() + static_cast<std::ptrdiff_t>(kF6ExportEndOffset));
    bytes.insert(bytes.end(), bulk.begin(), bulk.end());
    bytes.insert(bytes.end(), base.begin() + static_cast<std::ptrdiff_t>(kF6ExportEndOffset),
                 base.end());
    for (unsigned int shift = 0U; shift < 64U; shift += 8U) {
        bytes[kBulkDataStartFieldOffset + shift / 8U] =
            static_cast<std::uint8_t>((kF6ExportEndOffset >> shift) & 0xFFU);
    }
    return bytes;
}

void test_decode_record(void) {
    std::vector<std::uint8_t> little;
    append_le32(little, 0U);
    append_le32(little, 2U);
    append_le32(little, 8U);
    append_le64(little, 4U);
    libuasset::BulkRecordInfo decoded;
    const libuasset::ValueResult<std::size_t> consumed =
        libuasset::decode_bulk_record(little, false, decoded);
    CHECK(consumed.has_value());
    if (consumed) {
        CHECK(*consumed == 20U);
    }
    CHECK(decoded.element_count == 2);
    CHECK(decoded.size_on_disk == 8);
    CHECK(decoded.offset == 4);
    CHECK(decoded.placement == libuasset::BulkPlacement::none);
    CHECK(!decoded.has_unknown_flags);

    std::vector<std::uint8_t> swapped;
    append_be32(swapped, 0U);
    append_be32(swapped, 2U);
    append_be32(swapped, 8U);
    append_be64(swapped, 4U);
    libuasset::BulkRecordInfo swapped_decoded;
    const libuasset::ValueResult<std::size_t> swapped_consumed =
        libuasset::decode_bulk_record(swapped, true, swapped_decoded);
    CHECK(swapped_consumed.has_value() && *swapped_consumed == 20U);
    CHECK(swapped_decoded.element_count == 2);
    CHECK(swapped_decoded.size_on_disk == 8);
    CHECK(swapped_decoded.offset == 4);

    std::vector<std::uint8_t> zero_size;
    append_le32(zero_size, libuasset::bulk_flags::kPayloadAtEndOfFile);
    append_le32(zero_size, 0U);
    append_le32(zero_size, 0U);
    append_le64(zero_size, 16U);
    libuasset::BulkRecordInfo zero_decoded;
    CHECK(libuasset::decode_bulk_record(zero_size, false, zero_decoded).has_value());
    CHECK(zero_decoded.element_count == 0);
    CHECK(zero_decoded.size_on_disk == 0);
    CHECK(zero_decoded.placement == libuasset::BulkPlacement::end_of_package);

    const std::uint32_t extended_flags = libuasset::bulk_flags::kPayloadAtEndOfFile |
                                         libuasset::bulk_flags::kSerializeCompressedZLIB |
                                         libuasset::bulk_flags::kMemoryMappedPayload |
                                         libuasset::bulk_flags::kSize64Bit |
                                         libuasset::bulk_flags::kDuplicateNonOptionalPayload |
                                         libuasset::bulk_flags::kBadDataVersion | 0x80000000U;
    std::vector<std::uint8_t> extended;
    append_le32(extended, extended_flags);
    append_le64(extended, 5U);
    append_le64(extended, 9U);
    append_le64(extended, 10U);
    extended.push_back(0x34U);
    extended.push_back(0x12U);
    append_le32(extended, 3U);
    append_le32(extended, 2U);
    append_le64(extended, 32U);
    libuasset::BulkRecordInfo extended_decoded;
    const libuasset::ValueResult<std::size_t> extended_consumed =
        libuasset::decode_bulk_record(extended, false, extended_decoded);
    CHECK(extended_consumed.has_value() && *extended_consumed == extended.size());
    CHECK(extended_decoded.element_count == 5);
    CHECK(extended_decoded.size_on_disk == 9);
    CHECK(extended_decoded.offset == 10);
    CHECK(extended_decoded.has_bad_data_version);
    CHECK(extended_decoded.bad_data_version == 0x1234U);
    CHECK(extended_decoded.has_duplicate);
    CHECK(extended_decoded.duplicate_flags == 3U);
    CHECK(extended_decoded.duplicate_size_on_disk == 2);
    CHECK(extended_decoded.duplicate_offset == 32);
    CHECK(extended_decoded.is_compressed);
    CHECK(extended_decoded.has_unknown_flags);
}

void test_decode_editor_bulk(void) {
    std::vector<std::uint8_t> cooked;
    append_le32(cooked, libuasset::editor_bulk_flags::kIsCooked);
    append_le32(cooked, 1U);
    append_le32(cooked, 2U);
    append_le32(cooked, 3U);
    append_le32(cooked, 4U);
    for (std::uint8_t index = 0U; index < 20U; ++index) {
        cooked.push_back(index);
    }
    append_le64(cooked, 12U);
    libuasset::EditorBulkDataInfo decoded;
    const libuasset::ValueResult<std::size_t> consumed =
        libuasset::decode_editor_bulk_data(cooked, false, decoded);
    CHECK(consumed.has_value() && *consumed == 48U);
    CHECK(decoded.payload_size == 12);
    CHECK(!decoded.has_offset_in_file);
    CHECK(decoded.bulk_data_id_words[0] == 1U);
    CHECK(decoded.bulk_data_id_words[3] == 4U);
    CHECK(decoded.payload_content_id[19] == 19U);
    CHECK(!decoded.is_transient_flags_present);

    std::vector<std::uint8_t> transient = cooked;
    transient[0] = 0xC0U;
    transient[1] = 0x0AU;
    transient[2] = 0x00U;
    transient[3] = 0x00U;
    libuasset::EditorBulkDataInfo transient_decoded;
    CHECK(libuasset::decode_editor_bulk_data(transient, false, transient_decoded).has_value());
    CHECK(transient_decoded.is_transient_flags_present);
    CHECK(!transient_decoded.has_unknown_flags);
    CHECK(!transient_decoded.has_offset_in_file);

    std::vector<std::uint8_t> offset_record;
    append_le32(offset_record, 0U);
    append_le32(offset_record, 1U);
    append_le32(offset_record, 2U);
    append_le32(offset_record, 3U);
    append_le32(offset_record, 4U);
    for (std::uint8_t index = 0U; index < 20U; ++index) {
        offset_record.push_back(index);
    }
    append_le64(offset_record, 12U);
    append_le64(offset_record, 16U);
    libuasset::EditorBulkDataInfo offset_decoded;
    const libuasset::ValueResult<std::size_t> offset_consumed =
        libuasset::decode_editor_bulk_data(offset_record, false, offset_decoded);
    CHECK(offset_consumed.has_value() && *offset_consumed == 56U);
    CHECK(offset_decoded.has_offset_in_file);
    CHECK(offset_decoded.offset_in_file == 16);

    std::vector<std::uint8_t> swapped;
    append_be32(swapped, libuasset::editor_bulk_flags::kStoredInPackageTrailer);
    append_be32(swapped, 7U);
    append_be32(swapped, 0U);
    append_be32(swapped, 0U);
    append_be32(swapped, 0U);
    for (std::uint8_t index = 0U; index < 20U; ++index) {
        swapped.push_back(index);
    }
    append_be64(swapped, 9U);
    libuasset::EditorBulkDataInfo swapped_decoded;
    const libuasset::ValueResult<std::size_t> swapped_consumed =
        libuasset::decode_editor_bulk_data(swapped, true, swapped_decoded);
    CHECK(swapped_consumed.has_value() && *swapped_consumed == 48U);
    CHECK(swapped_decoded.bulk_data_id_words[0] == 7U);
    CHECK(swapped_decoded.payload_size == 9);
    CHECK(!swapped_decoded.has_offset_in_file);
}

void test_resolve_payload_offset(void) {
    libuasset::BulkRecordInfo end_record;
    end_record.flags = libuasset::bulk_flags::kPayloadAtEndOfFile;
    end_record.size_on_disk = 0;
    end_record.offset = 20;
    libuasset::ValueResult<std::uint64_t> resolved =
        libuasset::resolve_bulk_payload_offset(end_record, 100, 1000);
    CHECK(resolved.has_value() && *resolved == 120U);

    end_record.flags =
        libuasset::bulk_flags::kPayloadAtEndOfFile | libuasset::bulk_flags::kNoOffsetFixUp;
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 100, 1008);
    CHECK(resolved.has_value() && *resolved == 20U);
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 100, 1009);
    CHECK(resolved.has_value() && *resolved == 120U);

    end_record.offset = 0;
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 0, 1009);
    CHECK(!resolved.has_value());
    if (!resolved) {
        CHECK(resolved.error().category == libuasset::ErrorCategory::malformed_structure);
    }

    end_record.flags = libuasset::bulk_flags::kPayloadAtEndOfFile;
    end_record.offset = 0x7FFFFFFFFFFFFFFFLL;
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 1, 1000);
    CHECK(!resolved.has_value());
    if (!resolved) {
        CHECK(resolved.error().category == libuasset::ErrorCategory::malformed_structure);
    }

    end_record.offset = -1;
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 100, 1000);
    CHECK(!resolved.has_value());

    end_record.offset = 5;
    const std::uint32_t unsupported_flags[] = {libuasset::bulk_flags::kForceInlinePayload,
                                               libuasset::bulk_flags::kPayloadInSeparateFile,
                                               libuasset::bulk_flags::kWorkspaceDomainPayload, 0U};
    for (std::uint32_t flags : unsupported_flags) {
        end_record.flags = flags;
        resolved = libuasset::resolve_bulk_payload_offset(end_record, 100, 1000);
        CHECK(!resolved.has_value());
        if (!resolved) {
            CHECK(resolved.error().category == libuasset::ErrorCategory::unsupported_operation);
        }
    }
}

void test_public_c_api_with_package(void) {
    const std::vector<std::uint8_t> bytes = build_bulk_fixture();
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.size_on_disk = 0;
    record.offset = static_cast<int64_t>(kInsertedBulkSize);
    record.placement = LU_BULK_PLACEMENT_END_OF_PACKAGE;
    uint64_t file_offset = 0U;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) == LU_OK);
    CHECK(file_offset == kF6ExportEndOffset + kInsertedBulkSize);

    record.flags |= LU_BULK_FLAG_NO_OFFSET_FIX_UP;
    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize);
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) == LU_OK);
    CHECK(file_offset == kF6ExportEndOffset + kInsertedBulkSize);

    record.flags = LU_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_bulk_record_validate_payload_support(&record, nullptr) == LU_OK);
    lu_package_release(package);
}

} // namespace

void test_public_bulk_payload_view() {
    const std::vector<std::uint8_t> bytes = build_bulk_fixture();
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    lu_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize);
    record.offset = 0;
    record.placement = LU_BULK_PLACEMENT_END_OF_PACKAGE;
    const std::uint8_t* view = nullptr;
    size_t view_size = 0U;
    CHECK(lu_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
          LU_OK);
    const std::uint8_t expected[8] = {0x10U, 0x20U, 0x30U, 0x40U,
                                      0x50U, 0x60U, 0x70U, 0x80U};
    CHECK(view != nullptr && view_size == sizeof(expected));
    CHECK(view != nullptr && std::memcmp(view, expected, sizeof(expected)) == 0);
    const std::uint8_t* original = nullptr;
    size_t original_size = 0U;
    CHECK(lu_package_get_original_bytes(package, &original, &original_size, nullptr) == LU_OK);
    CHECK(original != nullptr && view == original + kF6ExportEndOffset);

    record.size_on_disk = 0;
    const std::uint8_t* const sentinel = expected;
    view = sentinel;
    view_size = 77U;
    CHECK(lu_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
          LU_OK);
    CHECK(view == nullptr && view_size == 0U);

    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize + 1U);
    view = sentinel;
    view_size = 77U;
    CHECK(lu_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
              LU_ERROR_MALFORMED_STRUCTURE &&
          view == sentinel && view_size == 77U);
    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize);
    record.flags = LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | LU_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(lu_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
              LU_ERROR_UNSUPPORTED_COMPRESSION &&
          view == sentinel && view_size == 77U);
    record.flags = LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    CHECK(lu_package_get_bulk_payload(package, 0U, &record, 0U, nullptr, &view_size, nullptr) ==
          LU_ERROR_INVALID_ARGUMENT);
    lu_package_release(package);
}

int main() {
    test_decode_record();
    test_decode_editor_bulk();
    test_resolve_payload_offset();
    test_public_c_api_with_package();
    test_public_bulk_payload_view();
    return GFailures == 0 ? 0 : 1;
}
