#include <libuasset/libuasset_bulk_data.h>
#include <libuasset/libuasset_bulk_editor.h>
#include <libuasset/libuasset_raw.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "bulk_data.h"
#include "package.h"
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

/** Builds a minimal 20-byte bulk record with the given flags. */
void append_bulk_record_flags(std::vector<std::uint8_t>& out, std::uint32_t flags, bool swapped) {
    if (swapped) {
        append_be32(out, flags);
        append_be32(out, 2U);
        append_be32(out, 4U);
        append_be64(out, 20U);
        return;
    }
    append_le32(out, flags);
    append_le32(out, 2U);
    append_le32(out, 4U);
    append_le64(out, 20U);
}

void test_runtime_only_bulk_flags(void) {
    using libuasset::ErrorCategory;
    using namespace libuasset::bulk_flags;
    CHECK(kNone == 0U);
    CHECK(kUsesIoDispatcher == 0x80000000U);
    CHECK(kDataIsMemoryMapped == 0x40000000U);
    CHECK(kHasAsyncReadPending == 0x20000000U);
    CHECK(kAlwaysAllowDiscard == 0x10000000U);
    CHECK(kRuntimeOnlyMask ==
          (kUsesIoDispatcher | kDataIsMemoryMapped | kHasAsyncReadPending | kAlwaysAllowDiscard));
    CHECK((kKnownMask & kRuntimeOnlyMask) == 0U);

    struct RuntimeCase {
        std::uint32_t flags;
        const char* expected_name;
    };
    const RuntimeCase cases[] = {
        {kUsesIoDispatcher, "UsesIoDispatcher"},
        {kDataIsMemoryMapped, "DataIsMemoryMapped"},
        {kHasAsyncReadPending, "HasAsyncReadPending"},
        {kAlwaysAllowDiscard, "AlwaysAllowDiscard"},
        {kRuntimeOnlyMask, nullptr},
        {kPayloadAtEndOfFile | kForceInlinePayload | kUsesIoDispatcher | kAlwaysAllowDiscard,
         "AlwaysAllowDiscard"},
    };
    const bool endians[2] = {false, true};
    for (bool swapped : endians) {
        for (const RuntimeCase& runtime_case : cases) {
            std::vector<std::uint8_t> bytes;
            append_bulk_record_flags(bytes, runtime_case.flags, swapped);
            libuasset::BulkRecordInfo decoded;
            const libuasset::ValueResult<std::size_t> consumed =
                libuasset::decode_bulk_record(bytes, swapped, decoded);
            CHECK(consumed.has_value() && *consumed == bytes.size());
            CHECK(decoded.flags == runtime_case.flags);
            CHECK(!decoded.is_compressed);
            CHECK(decoded.has_unknown_flags);
            const libuasset::Status status = libuasset::validate_bulk_payload_support(decoded);
            CHECK(!status.has_value());
            if (!status) {
                const libuasset::Error& error = status.error();
                CHECK(error.category == ErrorCategory::malformed_structure);
                CHECK(error.section == "bulk-data");
                CHECK(error.path == "BulkRecord.Flags");
                CHECK(error.limit == "runtime-only=0");
                CHECK(error.message.find("runtime-only") != std::string::npos);
                if (runtime_case.expected_name != nullptr) {
                    CHECK(error.message.find(runtime_case.expected_name) != std::string::npos);
                }
            }
        }

        /* Unknown non-runtime bits remain accepted by payload support validation. */
        constexpr std::uint32_t kUnknownFlag = 0x00080000U;
        std::vector<std::uint8_t> unknown_bytes;
        append_bulk_record_flags(unknown_bytes, kUnknownFlag, swapped);
        libuasset::BulkRecordInfo unknown_decoded;
        CHECK(libuasset::decode_bulk_record(unknown_bytes, swapped, unknown_decoded).has_value());
        CHECK(unknown_decoded.has_unknown_flags);
        CHECK(libuasset::validate_bulk_payload_support(unknown_decoded).has_value());

        /* Compression rejection takes precedence when both forms are present. */
        std::vector<std::uint8_t> compressed_bytes;
        append_bulk_record_flags(compressed_bytes, kSerializeCompressedZLIB | kUsesIoDispatcher,
                                 swapped);
        libuasset::BulkRecordInfo compressed_decoded;
        CHECK(libuasset::decode_bulk_record(compressed_bytes, swapped, compressed_decoded)
                  .has_value());
        const libuasset::Status compressed_status =
            libuasset::validate_bulk_payload_support(compressed_decoded);
        CHECK(!compressed_status.has_value());
        if (!compressed_status) {
            CHECK(compressed_status.error().category == ErrorCategory::unsupported_compression);
        }

        /* Malformed records with runtime bits still fail during decode. */
        std::vector<std::uint8_t> truncated_bytes;
        if (swapped) {
            append_be32(truncated_bytes, kUsesIoDispatcher);
            append_be32(truncated_bytes, 2U);
            append_be32(truncated_bytes, 4U);
        } else {
            append_le32(truncated_bytes, kUsesIoDispatcher);
            append_le32(truncated_bytes, 2U);
            append_le32(truncated_bytes, 4U);
        }
        libuasset::BulkRecordInfo truncated_decoded;
        const libuasset::ValueResult<std::size_t> truncated =
            libuasset::decode_bulk_record(truncated_bytes, swapped, truncated_decoded);
        CHECK(!truncated.has_value());
        if (!truncated) {
            CHECK(truncated.error().category == ErrorCategory::malformed_structure);
        }
        std::vector<std::uint8_t> negative_bytes;
        if (swapped) {
            append_be32(negative_bytes, kUsesIoDispatcher);
            append_be32(negative_bytes, 0xFFFFFFFFU);
            append_be32(negative_bytes, 4U);
            append_be64(negative_bytes, 20U);
        } else {
            append_le32(negative_bytes, kUsesIoDispatcher);
            append_le32(negative_bytes, 0xFFFFFFFFU);
            append_le32(negative_bytes, 4U);
            append_le64(negative_bytes, 20U);
        }
        libuasset::BulkRecordInfo negative_decoded;
        const libuasset::ValueResult<std::size_t> negative =
            libuasset::decode_bulk_record(negative_bytes, swapped, negative_decoded);
        CHECK(!negative.has_value());
        if (!negative) {
            CHECK(negative.error().category == ErrorCategory::malformed_structure);
        }
    }

    /* Public C API surfaces the structured malformed_structure diagnostic. */
    lu_bulk_record_info record{};
    record.struct_size = sizeof(record);
    record.flags = kUsesIoDispatcher;
    lu_error error{};
    CHECK(lu_bulk_record_validate_payload_support(&record, &error) == LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "bulk-data");
    CHECK(std::string(error.path) == "BulkRecord.Flags");
    CHECK(std::string(error.limit) == "runtime-only=0");
    CHECK(std::string(error.message).find("UsesIoDispatcher") != std::string::npos);
    CHECK(error.no_output == 1U);

    error = lu_error{};
    CHECK(lu_bulk_record_validate_placement_support(&record, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "bulk-editor");
    CHECK(std::string(error.path) == "BulkRecord.Flags");
    CHECK(std::string(error.limit) == "runtime-only=0");
    CHECK(error.no_output == 1U);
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

    /* Pre-1009 absolute offsets still require a declared bulk region. */
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 0, 1008);
    CHECK(!resolved.has_value());
    if (!resolved) {
        CHECK(resolved.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(resolved.error().path == "Package.BulkDataStartOffset");
        CHECK(resolved.error().limit == "positive-required");
    }
    end_record.size_on_disk = 4;
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 0, 1008);
    CHECK(!resolved.has_value());
    end_record.size_on_disk = 0;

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

    end_record.flags = libuasset::bulk_flags::kPayloadAtEndOfFile;
    end_record.offset = 5;
    end_record.size_on_disk = -1;
    resolved = libuasset::resolve_bulk_payload_offset(end_record, 100, 1000);
    CHECK(!resolved.has_value());
    if (!resolved) {
        CHECK(resolved.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(resolved.error().path == "BulkRecord.SizeOnDisk");
        CHECK(resolved.error().limit == "minimum=0");
    }
    end_record.size_on_disk = 0;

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

void test_validate_payload_range(void) {
    constexpr std::uint64_t kFileSize = 1000U;
    constexpr std::uint64_t kEndTagOffset = 996U;
    constexpr std::uint64_t kRegionStart = 100U;
    constexpr std::uint64_t kPayloadSize = 8U;
    constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();
    constexpr std::uint64_t kUint64Max = std::numeric_limits<std::uint64_t>::max();
    libuasset::BulkRecordInfo record;
    record.flags = libuasset::bulk_flags::kPayloadAtEndOfFile;
    record.size_on_disk = static_cast<std::int64_t>(kPayloadSize);
    record.offset = 20;

    libuasset::BulkPayloadBounds bounds;
    bounds.file_size = kFileSize;
    bounds.end_tag_offset = kEndTagOffset;
    bounds.region_start = kRegionStart;

    libuasset::ValueResult<libuasset::BulkPayloadRange> range =
        libuasset::validate_bulk_payload_range(record, 120U, bounds);
    CHECK(range.has_value());
    if (range) {
        CHECK(range->file_offset == 120U);
        CHECK(range->size_on_disk == kPayloadSize);
    }

    /* A nonzero payload may end exactly at the end tag. */
    range = libuasset::validate_bulk_payload_range(record, kEndTagOffset - kPayloadSize, bounds);
    CHECK(range.has_value());

    /* A payload may end exactly at the physical file end when no end tag bounds it. */
    libuasset::BulkPayloadBounds no_end_tag = bounds;
    no_end_tag.end_tag_offset = 0U;
    range = libuasset::validate_bulk_payload_range(record, kFileSize - kPayloadSize, no_end_tag);
    CHECK(range.has_value());

    /* Zero-size payloads are valid at the region end. */
    record.size_on_disk = 0;
    range = libuasset::validate_bulk_payload_range(record, kEndTagOffset, bounds);
    CHECK(range.has_value());
    if (range) {
        CHECK(range->size_on_disk == 0U);
    }
    range = libuasset::validate_bulk_payload_range(record, kFileSize, no_end_tag);
    CHECK(range.has_value());

    /* Offset before the region start is rejected. */
    range = libuasset::validate_bulk_payload_range(record, kRegionStart - 1U, bounds);
    CHECK(!range.has_value());
    if (!range) {
        CHECK(range.error().category == libuasset::ErrorCategory::malformed_structure);
        CHECK(range.error().path == "BulkRecord.Offset");
        CHECK(range.error().limit == "Offset>=BulkDataStartOffset");
    }

    /* Offset past the end tag or physical file end is rejected, even when empty. */
    range = libuasset::validate_bulk_payload_range(record, kEndTagOffset + 1U, bounds);
    CHECK(!range.has_value());
    if (!range) {
        CHECK(range.error().path == "BulkRecord.Offset");
        CHECK(range.error().limit == "Offset<=region-end");
    }
    range = libuasset::validate_bulk_payload_range(record, kFileSize + 1U, no_end_tag);
    CHECK(!range.has_value());

    /* Nonzero payloads crossing the end tag or file end are rejected. */
    record.size_on_disk = static_cast<std::int64_t>(kPayloadSize);
    range = libuasset::validate_bulk_payload_range(record, kEndTagOffset - kPayloadSize + 1U,
                                                   bounds);
    CHECK(!range.has_value());
    if (!range) {
        CHECK(range.error().path == "BulkRecord.SizeOnDisk");
        CHECK(range.error().limit == "Offset+SizeOnDisk<=region-end");
    }
    range = libuasset::validate_bulk_payload_range(record, kFileSize - kPayloadSize + 1U,
                                                   no_end_tag);
    CHECK(!range.has_value());

    /* An end-tag offset beyond file_size falls back to the physical file size. */
    libuasset::BulkPayloadBounds trailing_end_tag = bounds;
    trailing_end_tag.end_tag_offset = kFileSize + 1U;
    range = libuasset::validate_bulk_payload_range(record, kFileSize - kPayloadSize,
                                                   trailing_end_tag);
    CHECK(range.has_value());

    /* Huge sizes near signed/unsigned limits fail without arithmetic wrap. */
    record.size_on_disk = kInt64Max;
    range = libuasset::validate_bulk_payload_range(record, kEndTagOffset, bounds);
    CHECK(!range.has_value());
    if (!range) {
        CHECK(range.error().path == "BulkRecord.SizeOnDisk");
    }
    libuasset::BulkPayloadBounds wide_bounds;
    wide_bounds.file_size = kUint64Max;
    wide_bounds.end_tag_offset = 0U;
    wide_bounds.region_start = 0U;
    record.size_on_disk = 2;
    range = libuasset::validate_bulk_payload_range(record, kUint64Max - 1U, wide_bounds);
    CHECK(!range.has_value());
    if (!range) {
        CHECK(range.error().limit == "Offset+SizeOnDisk<=uint64-max");
    }
    record.size_on_disk = 0;
    range = libuasset::validate_bulk_payload_range(record, kUint64Max, wide_bounds);
    CHECK(range.has_value());

    record.size_on_disk = -1;
    range = libuasset::validate_bulk_payload_range(record, kRegionStart, bounds);
    CHECK(!range.has_value());
    if (!range) {
        CHECK(range.error().path == "BulkRecord.SizeOnDisk");
        CHECK(range.error().limit == "minimum=0");
    }

    /* A tightened region_end excludes trailing sections before the end tag. */
    libuasset::BulkPayloadBounds tightened = bounds;
    tightened.region_end = 500U;
    record.size_on_disk = 0;
    range = libuasset::validate_bulk_payload_range(record, 500U, tightened);
    CHECK(range.has_value());
    range = libuasset::validate_bulk_payload_range(record, 501U, tightened);
    CHECK(!range.has_value());
    record.size_on_disk = 2;
    range = libuasset::validate_bulk_payload_range(record, 499U, tightened);
    CHECK(!range.has_value());
    range = libuasset::validate_bulk_payload_range(record, 498U, tightened);
    CHECK(range.has_value());
}

void test_package_payload_bounds(void) {
    std::vector<std::uint8_t> bytes(1200U, 0U);
    libuasset::Package package;
    package.loaded_from_source = true;
    package.original_bytes.assign(bytes.begin(), bytes.end());
    package.summary.total_header_size = 200;
    package.summary.bulk_data_start_offset = 600;
    package.end_tag_offset = 1000U;
    package.offset_table.present = true;
    libuasset::OffsetTableRow primary;
    primary.fourcc = {'b', 'u', 'l', 'k'};
    primary.offset = 600U;
    primary.size = 100U;
    libuasset::OffsetTableRow trailing;
    trailing.fourcc = {'t', 'e', 'x', 't'};
    trailing.offset = 850U;
    trailing.size = 20U;
    package.offset_table.rows = {primary, trailing};
    package.offset_table.table_ranges = {
        libuasset::OffsetTableRange{150U, 250U},
        libuasset::OffsetTableRange{900U, 980U},
    };

    const libuasset::BulkPayloadBounds bounds =
        libuasset::bulk_payload_bounds_for_package(package);
    CHECK(bounds.region_start == 600U);
    CHECK(bounds.region_end == 700U);

    libuasset::BulkRecordInfo record;
    record.flags = libuasset::bulk_flags::kPayloadAtEndOfFile;
    record.size_on_disk = 100;
    libuasset::ValueResult<libuasset::BulkPayloadRange> range =
        libuasset::validate_bulk_payload_range(record, 600U, bounds);
    CHECK(range.has_value());
    record.size_on_disk = 101;
    range = libuasset::validate_bulk_payload_range(record, 600U, bounds);
    CHECK(!range.has_value());
    record.size_on_disk = 0;
    range = libuasset::validate_bulk_payload_range(record, 700U, bounds);
    CHECK(range.has_value());
    range = libuasset::validate_bulk_payload_range(record, 701U, bounds);
    CHECK(!range.has_value());

    /* Without a bulk row, a non-bulk row or table block tightens the bound. */
    package.offset_table.rows = {trailing};
    package.offset_table.table_ranges = {libuasset::OffsetTableRange{900U, 980U}};
    const libuasset::BulkPayloadBounds row_bounds =
        libuasset::bulk_payload_bounds_for_package(package);
    CHECK(row_bounds.region_start == 600U);
    CHECK(row_bounds.region_end == 850U);

    package.offset_table.rows.clear();
    const libuasset::BulkPayloadBounds table_bounds =
        libuasset::bulk_payload_bounds_for_package(package);
    CHECK(table_bounds.region_end == 900U);

    libuasset::OffsetTableRow shifted = primary;
    shifted.offset = 620U;
    shifted.size = 50U;
    package.offset_table.rows = {shifted};
    const libuasset::BulkPayloadBounds shifted_bounds =
        libuasset::bulk_payload_bounds_for_package(package);
    CHECK(shifted_bounds.region_start == 620U);
    CHECK(shifted_bounds.region_end == 670U);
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
    record.offset = 0;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) == LU_OK);
    CHECK(file_offset == kF6ExportEndOffset);

    record.flags = LU_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          LU_ERROR_UNSUPPORTED_OPERATION);
    CHECK(lu_bulk_record_validate_payload_support(&record, nullptr) == LU_OK);
    lu_package_release(package);
}

void test_public_c_api_payload_range(void) {
    const std::vector<std::uint8_t> bytes = build_bulk_fixture();
    lu_package* package = lu_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();
    const std::uint64_t region_end = kF6ExportEndOffset + kInsertedBulkSize;
    lu_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.size_on_disk = static_cast<std::int64_t>(kInsertedBulkSize);
    record.offset = 0;
    record.placement = LU_BULK_PLACEMENT_END_OF_PACKAGE;

    uint64_t file_offset = 99U;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) == LU_OK);
    CHECK(file_offset == kF6ExportEndOffset);

    record.offset = static_cast<std::int64_t>(kInsertedBulkSize);
    record.size_on_disk = 0;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) == LU_OK);
    CHECK(file_offset == region_end);

    /* Nonzero payload crossing the end tag is rejected. */
    record.offset = 1;
    record.size_on_disk = static_cast<std::int64_t>(kInsertedBulkSize);
    file_offset = 99U;
    lu_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    CHECK(std::string(error.category) == "malformed-structure");
    CHECK(std::string(error.section) == "bulk-data");
    CHECK(std::string(error.path) == "BulkRecord.SizeOnDisk");
    CHECK(std::string(error.limit) == "Offset+SizeOnDisk<=region-end");
    CHECK(error.no_output == 1U);

    /* Start beyond the end tag is rejected even for a zero-size payload. */
    record.offset = static_cast<std::int64_t>(kInsertedBulkSize + 1U);
    record.size_on_disk = 0;
    std::memset(&error, 0, sizeof(error));
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    CHECK(std::string(error.path) == "BulkRecord.Offset");
    CHECK(std::string(error.limit) == "Offset<=region-end");

    /* Huge sizes and negative offsets/sizes are malformed without wrapping. */
    record.offset = 0;
    record.size_on_disk = kInt64Max;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    record.size_on_disk = -1;
    std::memset(&error, 0, sizeof(error));
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    CHECK(std::string(error.path) == "BulkRecord.SizeOnDisk");
    CHECK(std::string(error.limit) == "minimum=0");
    record.size_on_disk = 0;
    record.offset = -1;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    record.offset = kInt64Max;
    CHECK(lu_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          LU_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);

    /* Both wire byte orders decode to the same validated resolved span. */
    const bool endians[2] = {false, true};
    for (bool swapped : endians) {
        std::vector<std::uint8_t> wire;
        if (swapped) {
            append_be32(wire, LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE);
            append_be32(wire, 1U);
            append_be32(wire, static_cast<std::uint32_t>(kInsertedBulkSize));
            append_be64(wire, 0U);
        } else {
            append_le32(wire, LU_BULK_FLAG_PAYLOAD_AT_END_OF_FILE);
            append_le32(wire, 1U);
            append_le32(wire, static_cast<std::uint32_t>(kInsertedBulkSize));
            append_le64(wire, 0U);
        }
        lu_bulk_record_info decoded;
        std::memset(&decoded, 0, sizeof(decoded));
        size_t consumed = 0U;
        CHECK(lu_bulk_record_decode(swapped ? 1U : 0U, wire.data(), wire.size(), &decoded,
                                    &consumed, nullptr) == LU_OK);
        CHECK(consumed == wire.size());
        file_offset = 99U;
        CHECK(lu_package_resolve_bulk_payload_offset(package, &decoded, &file_offset, nullptr) ==
              LU_OK);
        CHECK(file_offset == kF6ExportEndOffset);
    }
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
    const std::uint8_t expected[8] = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U, 0x60U, 0x70U, 0x80U};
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
    test_runtime_only_bulk_flags();
    test_decode_editor_bulk();
    test_resolve_payload_offset();
    test_validate_payload_range();
    test_package_payload_bounds();
    test_public_c_api_with_package();
    test_public_c_api_payload_range();
    test_public_bulk_payload_view();
    return GFailures == 0 ? 0 : 1;
}
