// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/raw.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "support/package/bulk_data_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using namespace test_fixtures::bulk_data;

void test_public_c_api_with_package(void) {
    const std::vector<std::uint8_t> bytes = build_bulk_fixture();
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.size_on_disk = 0;
    record.offset = static_cast<int64_t>(kInsertedBulkSize);
    record.placement = UASSET_BULK_PLACEMENT_END_OF_PACKAGE;
    uint64_t file_offset = 0U;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          UASSET_OK);
    CHECK(file_offset == kF6ExportEndOffset + kInsertedBulkSize);

    record.flags |= UASSET_BULK_FLAG_NO_OFFSET_FIX_UP;
    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize);
    record.offset = 0;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          UASSET_OK);
    CHECK(file_offset == kF6ExportEndOffset);

    record.flags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(uasset_bulk_record_validate_payload_support(&record, nullptr) == UASSET_OK);
    uasset_package_release(package);
}

void test_public_c_api_payload_range(void) {
    const std::vector<std::uint8_t> bytes = build_bulk_fixture();
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();
    const std::uint64_t region_end = kF6ExportEndOffset + kInsertedBulkSize;
    uasset_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.size_on_disk = static_cast<std::int64_t>(kInsertedBulkSize);
    record.offset = 0;
    record.placement = UASSET_BULK_PLACEMENT_END_OF_PACKAGE;

    uint64_t file_offset = 99U;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          UASSET_OK);
    CHECK(file_offset == kF6ExportEndOffset);

    record.offset = static_cast<std::int64_t>(kInsertedBulkSize);
    record.size_on_disk = 0;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, nullptr) ==
          UASSET_OK);
    CHECK(file_offset == region_end);

    /* Nonzero payload crossing the end tag is rejected. */
    record.offset = 1;
    record.size_on_disk = static_cast<std::int64_t>(kInsertedBulkSize);
    file_offset = 99U;
    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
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
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    CHECK(std::string(error.path) == "BulkRecord.Offset");
    CHECK(std::string(error.limit) == "Offset<=region-end");

    /* Huge sizes and negative offsets/sizes are malformed without wrapping. */
    record.offset = 0;
    record.size_on_disk = kInt64Max;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    record.size_on_disk = -1;
    std::memset(&error, 0, sizeof(error));
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    CHECK(std::string(error.path) == "BulkRecord.SizeOnDisk");
    CHECK(std::string(error.limit) == "minimum=0");
    record.size_on_disk = 0;
    record.offset = -1;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);
    record.offset = kInt64Max;
    CHECK(uasset_package_resolve_bulk_payload_offset(package, &record, &file_offset, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(file_offset == 99U);

    /* Both wire byte orders decode to the same validated resolved span. */
    const bool endians[2] = {false, true};
    for (bool swapped : endians) {
        std::vector<std::uint8_t> wire;
        if (swapped) {
            append_be32(wire, UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE);
            append_be32(wire, 1U);
            append_be32(wire, static_cast<std::uint32_t>(kInsertedBulkSize));
            append_be64(wire, 0U);
        } else {
            append_le32(wire, UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE);
            append_le32(wire, 1U);
            append_le32(wire, static_cast<std::uint32_t>(kInsertedBulkSize));
            append_le64(wire, 0U);
        }
        uasset_bulk_record_info decoded;
        std::memset(&decoded, 0, sizeof(decoded));
        size_t consumed = 0U;
        CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, wire.data(), wire.size(), &decoded,
                                        &consumed, nullptr) == UASSET_OK);
        CHECK(consumed == wire.size());
        file_offset = 99U;
        CHECK(uasset_package_resolve_bulk_payload_offset(package, &decoded, &file_offset,
                                                         nullptr) == UASSET_OK);
        CHECK(file_offset == kF6ExportEndOffset);
    }
    uasset_package_release(package);
}

void test_public_bulk_payload_view() {
    const std::vector<std::uint8_t> bytes = build_bulk_fixture();
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.struct_size = sizeof(record);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize);
    record.offset = 0;
    record.placement = UASSET_BULK_PLACEMENT_END_OF_PACKAGE;
    const std::uint8_t* view = nullptr;
    size_t view_size = 0U;
    CHECK(uasset_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
          UASSET_OK);
    const std::uint8_t expected[8] = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U, 0x60U, 0x70U, 0x80U};
    CHECK(view != nullptr && view_size == sizeof(expected));
    CHECK(view != nullptr && std::memcmp(view, expected, sizeof(expected)) == 0);
    const std::uint8_t* original = nullptr;
    size_t original_size = 0U;
    CHECK(uasset_package_get_original_bytes(package, &original, &original_size, nullptr) ==
          UASSET_OK);
    CHECK(original != nullptr && view == original + kF6ExportEndOffset);

    record.size_on_disk = 0;
    const std::uint8_t* const sentinel = expected;
    view = sentinel;
    view_size = 77U;
    CHECK(uasset_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
          UASSET_OK);
    CHECK(view == nullptr && view_size == 0U);

    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize + 1U);
    view = sentinel;
    view_size = 77U;
    CHECK(uasset_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
              UASSET_ERROR_MALFORMED_STRUCTURE &&
          view == sentinel && view_size == 77U);
    record.size_on_disk = static_cast<int64_t>(kInsertedBulkSize);
    record.flags =
        UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(uasset_package_get_bulk_payload(package, 0U, &record, 0U, &view, &view_size, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_COMPRESSION &&
          view == sentinel && view_size == 77U);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    CHECK(uasset_package_get_bulk_payload(package, 0U, &record, 0U, nullptr, &view_size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_package_release(package);
}

} // namespace

int main() {
    test_public_c_api_with_package();
    test_public_c_api_payload_range();
    test_public_bulk_payload_view();
    return GFailures == 0 ? 0 : 1;
}
