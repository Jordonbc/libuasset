// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

#include "package/bulk_data.h"

namespace {

int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using libuasset::BulkRecordInfo;
using libuasset::bulk_flags::kBadDataVersion;
using libuasset::bulk_flags::kDuplicateNonOptionalPayload;
using libuasset::bulk_flags::kPayloadAtEndOfFile;
using libuasset::bulk_flags::kSize64Bit;

constexpr std::uint32_t kUnknownFlag = 0x00100000U;
constexpr std::int64_t kLargeDuplicateSize = 0x123456789LL;

template <std::size_t N>
void append_bytes(std::vector<std::uint8_t>& out, const std::array<std::uint8_t, N>& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}
void append_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    std::array<std::uint8_t, 4> bytes{};
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        bytes[index] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
    append_bytes(out, bytes);
}
void append_le64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    std::array<std::uint8_t, 8> bytes{};
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        bytes[index] = static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU);
    }
    append_bytes(out, bytes);
}
void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    std::array<std::uint8_t, 4> bytes{};
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        bytes[index] = static_cast<std::uint8_t>((value >> (24U - 8U * index)) & 0xFFU);
    }
    append_bytes(out, bytes);
}
void append_be64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    std::array<std::uint8_t, 8> bytes{};
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        bytes[index] = static_cast<std::uint8_t>((value >> (56U - 8U * index)) & 0xFFU);
    }
    append_bytes(out, bytes);
}

std::vector<std::uint8_t> duplicate32(bool swapped) {
    std::vector<std::uint8_t> out;
    const auto put32 = [&](std::uint32_t value) {
        if (swapped) {
            append_be32(out, value);
        } else {
            append_le32(out, value);
        }
    };
    const auto put64 = [&](std::uint64_t value) {
        if (swapped) {
            append_be64(out, value);
        } else {
            append_le64(out, value);
        }
    };
    put32(kPayloadAtEndOfFile | kDuplicateNonOptionalPayload | kUnknownFlag);
    put32(2U);
    put32(9U);
    put64(10U);
    put32(0x1234U);
    put32(42U);
    put64(77U);
    return out;
}

std::vector<std::uint8_t> duplicate64(std::uint64_t duplicate_size, bool with_bad_version = false) {
    std::vector<std::uint8_t> out;
    std::uint32_t flags =
        kSize64Bit | kDuplicateNonOptionalPayload | kPayloadAtEndOfFile | kUnknownFlag;
    if (with_bad_version) {
        flags |= kBadDataVersion;
    }
    append_le32(out, flags);
    append_le64(out, 3U);
    append_le64(out, 11U);
    append_le64(out, 12U);
    if (with_bad_version) {
        out.push_back(0x34U);
        out.push_back(0x12U);
    }
    append_le32(out, 0x55AAU);
    append_le64(out, duplicate_size);
    append_le64(out, 0x100000000ULL);
    return out;
}

void test_32bit_duplicate_layout_and_round_trip() {
    for (const bool swapped : {false, true}) {
        const std::vector<std::uint8_t> bytes = duplicate32(swapped);
        CHECK(bytes.size() == 36U);
        BulkRecordInfo decoded;
        const libuasset::ValueResult<std::size_t> consumed =
            libuasset::decode_bulk_record(bytes, swapped, decoded);
        CHECK(consumed.has_value());
        if (consumed) {
            CHECK(*consumed == 36U);
        }
        CHECK(decoded.has_duplicate);
        CHECK(decoded.duplicate_flags == 0x1234U);
        CHECK(decoded.duplicate_size_on_disk == 42);
        CHECK(decoded.duplicate_offset == 77);
        CHECK(decoded.has_unknown_flags);
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_bulk_record(decoded, swapped);
        CHECK(encoded.has_value());
        if (encoded) {
            CHECK(*encoded == bytes);
        }
    }

    uasset_bulk_record_info info{};
    std::size_t consumed = 0U;
    const std::vector<std::uint8_t> bytes = duplicate32(false);
    CHECK(uasset_bulk_record_decode(0U, bytes.data(), bytes.size(), &info, &consumed, nullptr) ==
          UASSET_OK);
    CHECK(consumed == 36U && info.has_duplicate == 1U && info.duplicate_size_on_disk == 42 &&
          info.duplicate_offset == 77);
    CHECK(info.has_unknown_flags == 1U);

    uasset_bulk_record_info_ext ext{};
    ext.base.struct_size = sizeof(ext.base);
    consumed = 0U;
    CHECK(uasset_bulk_record_decode_ext(0U, bytes.data(), bytes.size(), &ext, &consumed, nullptr) ==
          UASSET_OK);
    CHECK(consumed == 36U && ext.base.has_duplicate == 1U &&
          ext.base.duplicate_size_on_disk == 42 && ext.duplicate_size_on_disk_64 == 42 &&
          ext.reserved3 == 0U);
}

void test_64bit_duplicate_layout_and_round_trip() {
    const std::vector<std::uint8_t> bytes = duplicate64(kLargeDuplicateSize, true);
    CHECK(bytes.size() == 50U);
    BulkRecordInfo decoded;
    const libuasset::ValueResult<std::size_t> consumed =
        libuasset::decode_bulk_record(bytes, false, decoded);
    CHECK(consumed.has_value());
    if (consumed) {
        CHECK(*consumed == 50U);
    }
    CHECK(decoded.duplicate_size_on_disk == kLargeDuplicateSize);
    CHECK(decoded.duplicate_offset == 0x100000000LL);
    CHECK(decoded.bad_data_version == 0x1234U);
    CHECK(decoded.has_unknown_flags);
    const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
        libuasset::encode_bulk_record(decoded, false);
    CHECK(encoded.has_value());
    if (encoded) {
        CHECK(*encoded == bytes);
    }

    uasset_bulk_record_info info{};
    std::size_t public_consumed = 0U;
    CHECK(uasset_bulk_record_decode(0U, bytes.data(), bytes.size(), &info, &public_consumed,
                                    nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(public_consumed == 0U);

    uasset_bulk_record_info_ext ext{};
    ext.base.struct_size = sizeof(ext.base);
    CHECK(uasset_bulk_record_decode_ext(0U, bytes.data(), bytes.size(), &ext, &public_consumed,
                                        nullptr) == UASSET_OK);
    CHECK(public_consumed == 50U);
    CHECK(ext.base.duplicate_size_on_disk == 0);
    CHECK(ext.duplicate_size_on_disk_64 == kLargeDuplicateSize);
    CHECK(ext.reserved3 == UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY);
    // Re-encoding the extended decoded struct preserves the 64-bit value.
    std::array<std::uint8_t, 64> out{};
    std::size_t out_consumed = 0U;
    CHECK(uasset_bulk_record_encode_ext(&ext, 0U, out.data(), out.size(), &out_consumed, nullptr) ==
          UASSET_OK);
    CHECK(out_consumed == bytes.size() && std::memcmp(out.data(), bytes.data(), bytes.size()) == 0);

    // A legacy caller that only sets the int32 field still round-trips.
    ext.duplicate_size_on_disk_64 = 0;
    ext.base.duplicate_size_on_disk = 7;
    ext.reserved3 = 0U;
    CHECK(uasset_bulk_record_encode_ext(&ext, 0U, out.data(), out.size(), &out_consumed, nullptr) ==
          UASSET_OK);
    CHECK(out_consumed == 50U);
    uasset_bulk_record_info_ext decoded_ext{};
    decoded_ext.base.struct_size = sizeof(decoded_ext.base);
    CHECK(uasset_bulk_record_decode_ext(0U, out.data(), out_consumed, &decoded_ext,
                                        &public_consumed, nullptr) == UASSET_OK);
    CHECK(decoded_ext.duplicate_size_on_disk_64 == 7 &&
          decoded_ext.base.duplicate_size_on_disk == 7 && decoded_ext.reserved3 == 0U);
}

void test_auto_size64_for_large_duplicate() {
    uasset_bulk_record_info_ext record{};
    record.base.struct_size = sizeof(record.base);
    record.base.flags = kPayloadAtEndOfFile | kDuplicateNonOptionalPayload | kUnknownFlag;
    record.base.element_count = 1;
    record.base.size_on_disk = 2;
    record.base.offset = 3;
    record.base.has_duplicate = 1U;
    record.base.duplicate_flags = 7U;
    record.duplicate_size_on_disk_64 = kLargeDuplicateSize;
    record.base.duplicate_offset = 4;
    std::array<std::uint8_t, 64> out{};
    std::size_t consumed = 0U;
    CHECK(uasset_bulk_record_encode_ext(&record, 0U, out.data(), out.size(), &consumed, nullptr) ==
          UASSET_OK);
    CHECK(consumed == 48U);
    CHECK((static_cast<std::uint32_t>(out[1]) & 0x20U) != 0U);
    uasset_bulk_record_info decoded{};
    size_t decoded_consumed = 0U;
    CHECK(uasset_bulk_record_decode(0U, out.data(), consumed, &decoded, &decoded_consumed,
                                    nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_bulk_record_info_ext decoded_ext{};
    decoded_ext.base.struct_size = sizeof(decoded_ext.base);
    CHECK(uasset_bulk_record_decode_ext(0U, out.data(), consumed, &decoded_ext, &decoded_consumed,
                                        nullptr) == UASSET_OK);
    CHECK(decoded_consumed == consumed && decoded_ext.base.element_count == 1 &&
          decoded_ext.base.size_on_disk == 2 && decoded_ext.base.offset == 3 &&
          decoded_ext.duplicate_size_on_disk_64 == kLargeDuplicateSize &&
          decoded_ext.base.duplicate_size_on_disk == 0 && decoded_ext.base.duplicate_offset == 4 &&
          (decoded_ext.base.flags & kSize64Bit) != 0U && decoded_ext.base.has_unknown_flags != 0U &&
          decoded_ext.reserved3 == UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY);
}

void test_malformed_truncated_and_negative_duplicates() {
    const std::vector<std::uint8_t> bytes64 = duplicate64(0x100000001ULL);
    for (const std::size_t keep : {static_cast<std::size_t>(36U), static_cast<std::size_t>(40U),
                                   static_cast<std::size_t>(44U), static_cast<std::size_t>(47U)}) {
        std::vector<std::uint8_t> truncated(bytes64.begin(),
                                            bytes64.begin() + static_cast<std::ptrdiff_t>(keep));
        BulkRecordInfo decoded;
        const libuasset::ValueResult<std::size_t> consumed =
            libuasset::decode_bulk_record(truncated, false, decoded);
        CHECK(!consumed.has_value());
        if (!consumed) {
            CHECK(consumed.error().category == libuasset::ErrorCategory::malformed_structure);
        }
    }
    {
        const std::vector<std::uint8_t> bytes32 = duplicate32(false);
        std::vector<std::uint8_t> truncated(bytes32.begin(), bytes32.end() - 1);
        BulkRecordInfo decoded;
        const libuasset::ValueResult<std::size_t> consumed =
            libuasset::decode_bulk_record(truncated, false, decoded);
        CHECK(!consumed.has_value());
    }
    {
        std::vector<std::uint8_t> negative = duplicate32(false);
        // DuplicateSizeOnDisk starts at offset 24 in the 36-byte record.
        std::memset(negative.data() + 24U, 0xFF, 4U);
        BulkRecordInfo decoded;
        CHECK(!libuasset::decode_bulk_record(negative, false, decoded).has_value());
    }
    {
        std::vector<std::uint8_t> negative = duplicate64(kLargeDuplicateSize);
        // DuplicateSizeOnDisk starts at offset 32 in the 48-byte record.
        std::memset(negative.data() + 32U, 0xFF, 8U);
        BulkRecordInfo decoded;
        CHECK(!libuasset::decode_bulk_record(negative, false, decoded).has_value());
    }
    {
        uasset_bulk_record_info info{};
        const std::vector<std::uint8_t> truncated(bytes64.begin(), bytes64.end() - 1);
        std::memset(&info, 0x5A, sizeof(info));
        const uasset_bulk_record_info sentinel = info;
        std::size_t consumed = 99U;
        CHECK(uasset_bulk_record_decode(0U, truncated.data(), truncated.size(), &info, &consumed,
                                        nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
        CHECK(consumed == 99U && std::memcmp(&info, &sentinel, sizeof(info)) == 0);
    }
    {
        uasset_bulk_record_info_ext record{};
        record.base.struct_size = sizeof(record.base);
        record.base.flags = kPayloadAtEndOfFile | kDuplicateNonOptionalPayload;
        record.base.has_duplicate = 1U;
        record.duplicate_size_on_disk_64 = -1;
        record.base.duplicate_offset = 0;
        std::array<std::uint8_t, 64> out{};
        std::size_t consumed = 0U;
        CHECK(uasset_bulk_record_encode_ext(&record, 0U, out.data(), out.size(), &consumed,
                                            nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        record.duplicate_size_on_disk_64 = 1;
        record.base.duplicate_offset = -1;
        CHECK(uasset_bulk_record_encode_ext(&record, 0U, out.data(), out.size(), &consumed,
                                            nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        record.base.has_duplicate = 0U;
        CHECK(uasset_bulk_record_encode_ext(&record, 0U, out.data(), out.size(), &consumed,
                                            nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    }
}

void test_duplicate_size_boundaries() {
    const std::int64_t values[] = {
        std::numeric_limits<std::int32_t>::max(),
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()) + 1,
        std::numeric_limits<std::int64_t>::max()};
    for (const std::int64_t value : values) {
        uasset_bulk_record_info_ext record{};
        record.base.struct_size = sizeof(record.base);
        record.base.flags = kPayloadAtEndOfFile | kDuplicateNonOptionalPayload | kUnknownFlag;
        record.base.element_count = 1;
        record.base.size_on_disk = 2;
        record.base.offset = 3;
        record.base.has_duplicate = 1U;
        record.base.duplicate_flags = 0x77U;
        record.duplicate_size_on_disk_64 = value;
        record.base.duplicate_offset = 9;
        std::array<std::uint8_t, 64> out{};
        std::size_t consumed = 0U;
        CHECK(uasset_bulk_record_encode_ext(&record, 0U, out.data(), out.size(), &consumed,
                                            nullptr) == UASSET_OK);
        const bool fits = value <= std::numeric_limits<std::int32_t>::max();
        CHECK(consumed == (fits ? 36U : 48U));
        const bool size64 = (static_cast<std::uint32_t>(out[1]) & 0x20U) != 0U;
        CHECK(size64 == !fits);
        uasset_bulk_record_info_ext decoded{};
        decoded.base.struct_size = sizeof(decoded.base);
        std::size_t decoded_consumed = 0U;
        CHECK(uasset_bulk_record_decode_ext(0U, out.data(), consumed, &decoded, &decoded_consumed,
                                            nullptr) == UASSET_OK);
        CHECK(decoded_consumed == consumed && decoded.duplicate_size_on_disk_64 == value &&
              decoded.base.has_unknown_flags == 1U && (decoded.base.flags & kUnknownFlag) != 0U);
        if (fits) {
            CHECK(decoded.base.duplicate_size_on_disk == value && decoded.reserved3 == 0U);
            uasset_bulk_record_info legacy{};
            std::size_t legacy_consumed = 0U;
            CHECK(uasset_bulk_record_decode(0U, out.data(), consumed, &legacy, &legacy_consumed,
                                            nullptr) == UASSET_OK);
            CHECK(legacy_consumed == consumed && legacy.duplicate_size_on_disk == value);
        } else {
            CHECK(decoded.base.duplicate_size_on_disk == 0 &&
                  decoded.reserved3 == UASSET_BULK_DUPLICATE_SIZE_64BIT_ONLY);
            uasset_bulk_record_info legacy{};
            std::memset(&legacy, 0x5A, sizeof(legacy));
            const uasset_bulk_record_info sentinel = legacy;
            std::size_t legacy_consumed = 99U;
            CHECK(uasset_bulk_record_decode(0U, out.data(), consumed, &legacy, &legacy_consumed,
                                            nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(legacy_consumed == 99U && std::memcmp(&legacy, &sentinel, sizeof(legacy)) == 0);
        }
    }

    // Extended struct_size validation and failure containment.
    uasset_bulk_record_info_ext bad_ext{};
    bad_ext.base.struct_size = sizeof(bad_ext.base) - 1U;
    const std::vector<std::uint8_t> bytes = duplicate32(false);
    std::size_t consumed = 0U;
    CHECK(uasset_bulk_record_decode_ext(0U, bytes.data(), bytes.size(), &bad_ext, &consumed,
                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    bad_ext.base.struct_size = 0U;
    bad_ext.base.flags = kPayloadAtEndOfFile | kDuplicateNonOptionalPayload;
    bad_ext.base.has_duplicate = 1U;
    std::array<std::uint8_t, 64> out{};
    CHECK(uasset_bulk_record_encode_ext(&bad_ext, 0U, out.data(), out.size(), &consumed, nullptr) ==
          UASSET_OK);

    uasset_bulk_record_info_ext truncated_ext{};
    truncated_ext.base.struct_size = sizeof(truncated_ext.base);
    std::memset(&truncated_ext, 0x5A, sizeof(truncated_ext));
    truncated_ext.base.struct_size = sizeof(truncated_ext.base);
    const uasset_bulk_record_info_ext sentinel = truncated_ext;
    const std::vector<std::uint8_t> wide = duplicate64(0x123456789LL);
    std::size_t truncated_consumed = 77U;
    CHECK(uasset_bulk_record_decode_ext(0U, wide.data(), wide.size() - 1U, &truncated_ext,
                                        &truncated_consumed,
                                        nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(truncated_consumed == 77U &&
          std::memcmp(&truncated_ext, &sentinel, sizeof(truncated_ext)) == 0);
    CHECK(uasset_bulk_record_decode_ext(0U, wide.data(), wide.size(), nullptr, &consumed,
                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_bulk_record_decode_ext(0U, wide.data(), wide.size(), &truncated_ext, nullptr,
                                        nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_bulk_record_encode_ext(nullptr, 0U, out.data(), out.size(), &consumed, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    test_32bit_duplicate_layout_and_round_trip();
    test_64bit_duplicate_layout_and_round_trip();
    test_auto_size64_for_large_duplicate();
    test_malformed_truncated_and_negative_duplicates();
    test_duplicate_size_boundaries();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.bulk_duplicate_extension\n";
        return 0;
    }
    std::cerr << GFailures << " bulk duplicate extension check(s) failed\n";
    return 1;
}
