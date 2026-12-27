// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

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

void expect_malformed(const uasset_package* package, const std::vector<std::uint8_t>& record,
                      bool swapped, std::uint64_t stream_position, const char* expected_path) {
    uasset_editor_bulk_validation_info out;
    std::memset(&out, 0x5A, sizeof(out));
    const uasset_editor_bulk_validation_info sentinel = out;
    std::size_t consumed = 77U;
    uasset_error error;
    CHECK(uasset_package_validate_editor_bulk_data(package, swapped ? 1U : 0U, record.data(),
                                                   record.size(), stream_position, &out, &consumed,
                                                   &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
    if (expected_path != nullptr) {
        CHECK(std::string(error.path) == expected_path);
    }
}

struct InlineExportPackage {
    std::vector<std::uint8_t> bytes;
    std::uint64_t serial_offset = 0U;
    std::uint64_t serial_size = 0U;
};

InlineExportPackage build_inline_export_package(const std::vector<std::uint8_t>& buffer) {
    InlineExportPackage result;
    uasset_package* created = uasset_package_create(nullptr);
    CHECK(created != nullptr);
    if (created == nullptr) {
        return result;
    }
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(created, "InlineBulkAsset", &name_index, nullptr) == UASSET_OK);
    std::int32_t class_index = 0;
    CHECK(uasset_test_add_object_class_import(created, &class_index, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> export_payload(kEditorPrefixOffsetBytes, 0U);
    export_payload.insert(export_payload.end(), buffer.begin(), buffer.end());
    uasset_export_info export_info;
    std::memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = class_index;
    export_info.object_name.index = static_cast<std::int32_t>(name_index);
    export_info.first_export_dependency = -1;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(created, &export_info, export_payload.data(),
                                    export_payload.size(), &export_index, nullptr) == UASSET_OK);
    std::uint8_t* written = nullptr;
    std::size_t written_size = 0U;
    CHECK(uasset_package_write_memory(created, nullptr, &written, &written_size, nullptr) ==
          UASSET_OK);
    uasset_package_release(created);
    if (written == nullptr) {
        return result;
    }
    result.bytes.assign(written, written + written_size);
    uasset_buffer_release(written);
    uasset_package* opened = open_memory_package(result.bytes);
    CHECK(opened != nullptr);
    if (opened != nullptr) {
        uasset_export_info loaded_export;
        std::memset(&loaded_export, 0, sizeof(loaded_export));
        CHECK(uasset_package_get_export(opened, export_index, &loaded_export, nullptr) ==
              UASSET_OK);
        result.serial_offset = static_cast<std::uint64_t>(loaded_export.serial_offset);
        result.serial_size = static_cast<std::uint64_t>(loaded_export.serial_size);
        uasset_package_release(opened);
    }
    return result;
}

void test_zero_and_huge_sizes() {
    const std::vector<std::uint8_t> raw;
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::array<std::uint8_t, 20> empty_id =
        libuasset::blake3_20(std::span<const std::uint8_t>());
    test_fixtures::trailer::TrailerEntry entry = test_fixtures::trailer::make_local_entry(
        0x60U, static_cast<std::uint64_t>(buffer.size()), 0U);
    entry.identifier = empty_id;
    std::vector<std::uint8_t> package_bytes = build_trailer_package({entry}, buffer);
    uasset_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> record =
            build_editor_prefix(kTrailerFlags, false, empty_id, 0, 0);
        uasset_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(uasset_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                       kEditorPrefixBytes, &out, &consumed,
                                                       nullptr) == UASSET_OK);
        CHECK(out.resolution == UASSET_EDITOR_BULK_RESOLUTION_RESOLVED);
        CHECK(out.payload_content_id_verified == 1U);
        CHECK(out.payload_size == 0 && out.stored_payload_size == kCompressedHeaderSize);
        CHECK(out.payload_file_offset <= package_bytes.size());
        uasset_package_release(package);
    }

    package_bytes = test_fixtures::build_f1_package();
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> huge_size =
            build_editor_prefix(UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE, false, empty_id,
                                std::numeric_limits<std::int64_t>::max(), 0);
        expect_malformed(package, huge_size, false, kEditorPrefixOffsetBytes,
                         "EditorBulkData.OffsetInFile");

        const std::vector<std::uint8_t> huge_offset =
            build_editor_prefix(UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE, false, empty_id, 1,
                                std::numeric_limits<std::int64_t>::max());
        expect_malformed(package, huge_offset, false, kEditorPrefixOffsetBytes,
                         "EditorBulkData.OffsetInFile");
        uasset_package_release(package);
    }

    const std::vector<std::uint8_t> valid_raw = {'H', 'i'};
    const std::vector<std::uint8_t> valid_buffer =
        test_fixtures::trailer::build_uncompressed_buffer(valid_raw);
    const std::array<std::uint8_t, 20> valid_id =
        libuasset::blake3_20(std::span<const std::uint8_t>(valid_raw.data(), valid_raw.size()));
    entry.identifier = valid_id;
    entry.compressed_size = static_cast<std::uint64_t>(valid_buffer.size());
    entry.raw_size = static_cast<std::uint64_t>(valid_raw.size());
    package_bytes = build_trailer_package({entry}, valid_buffer);
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> huge_payload = build_editor_prefix(
            kTrailerFlags, false, valid_id, std::numeric_limits<std::int64_t>::max(), 0);
        expect_malformed(package, huge_payload, false, kEditorPrefixBytes,
                         "EditorBulkData.PayloadSize");
        uasset_package_release(package);
    }
}

void test_file_offset_layouts() {
    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = test_fixtures::trailer::build_uncompressed_buffer(raw);
    const std::array<std::uint8_t, 20> content_id =
        libuasset::blake3_20(std::span<const std::uint8_t>(raw.data(), raw.size()));
    const std::int64_t payload_offset = static_cast<std::int64_t>(test_fixtures::kF1EndTagOffset);
    const std::vector<std::uint8_t> base = test_fixtures::build_f1_package();

    std::vector<std::uint8_t> package_bytes = insert_before_end_tag(base, buffer);
    uasset_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> additional = build_editor_prefix(
            0U, false, content_id, static_cast<std::int64_t>(raw.size()), payload_offset);
        CHECK(additional.size() == kEditorPrefixOffsetBytes);
        uasset_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(uasset_package_validate_editor_bulk_data(package, 0U, additional.data(),
                                                       additional.size(), kEditorPrefixOffsetBytes,
                                                       &out, &consumed, nullptr) == UASSET_OK);
        CHECK(out.branch == UASSET_EDITOR_BULK_BRANCH_ADDITIONAL_DATA);
        CHECK(out.resolution == UASSET_EDITOR_BULK_RESOLUTION_RESOLVED);
        CHECK(out.payload_content_id_verified == 1U);
        CHECK(out.payload_file_offset ==
              static_cast<std::uint64_t>(payload_offset) + kCompressedHeaderSize);
        CHECK(out.stored_payload_offset == static_cast<std::uint64_t>(payload_offset));
        CHECK(out.stored_payload_size == buffer.size());
        CHECK(out.stored_payload_offset + out.stored_payload_size <= package_bytes.size());
        CHECK(out.payload_file_offset + raw.size() ==
              out.stored_payload_offset + out.stored_payload_size);
        uasset_package_release(package);
    }

    const InlineExportPackage inline_package = build_inline_export_package(buffer);
    CHECK(!inline_package.bytes.empty());
    package = open_memory_package(inline_package.bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::int64_t inline_offset = static_cast<std::int64_t>(inline_package.serial_offset) +
                                           static_cast<std::int64_t>(kEditorPrefixOffsetBytes);
        const std::vector<std::uint8_t> inline_record = build_editor_prefix(
            0U, false, content_id, static_cast<std::int64_t>(raw.size()), inline_offset);
        uasset_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(uasset_package_validate_editor_bulk_data(package, 0U, inline_record.data(),
                                                       inline_record.size(),
                                                       static_cast<std::uint64_t>(inline_offset),
                                                       &out, &consumed, nullptr) == UASSET_OK);
        CHECK(out.branch == UASSET_EDITOR_BULK_BRANCH_SELF_CONTAINED_INLINE);
        CHECK(out.resolution == UASSET_EDITOR_BULK_RESOLUTION_RESOLVED);
        CHECK(out.payload_content_id_verified == 1U);
        CHECK(out.stored_payload_offset == static_cast<std::uint64_t>(inline_offset));
        CHECK(out.payload_file_offset ==
              static_cast<std::uint64_t>(inline_offset) + kCompressedHeaderSize);
        CHECK(out.payload_file_offset + raw.size() ==
              out.stored_payload_offset + out.stored_payload_size);
        uasset_package_release(package);
    }

    package_bytes = base;
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> out_of_bounds =
            build_editor_prefix(0U, false, content_id, static_cast<std::int64_t>(raw.size()),
                                payload_offset + static_cast<std::int64_t>(raw.size()) + 10);
        expect_malformed(package, out_of_bounds, false, kEditorPrefixOffsetBytes,
                         "EditorBulkData.OffsetInFile");

        const std::vector<std::uint8_t> outside_export = build_editor_prefix(
            0U, false, content_id, static_cast<std::int64_t>(raw.size()), payload_offset);
        expect_malformed(package, outside_export, false, static_cast<std::uint64_t>(payload_offset),
                         "EditorBulkData.StreamPosition");
        uasset_package_release(package);
    }

    const std::vector<std::uint8_t> tiny_payload = {'H'};
    package_bytes = insert_before_end_tag(base, tiny_payload);
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> truncated_payload = build_editor_prefix(
            0U, false, content_id, static_cast<std::int64_t>(raw.size()), payload_offset);
        expect_malformed(package, truncated_payload, false, kEditorPrefixOffsetBytes,
                         "CompressedBuffer.Header");
        uasset_package_release(package);
    }

    package_bytes = insert_before_end_tag(base, raw);
    package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> legacy =
            build_editor_prefix(UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE, false, content_id,
                                static_cast<std::int64_t>(raw.size()), payload_offset);
        uasset_editor_bulk_validation_info out;
        std::memset(&out, 0, sizeof(out));
        std::size_t consumed = 0U;
        CHECK(uasset_package_validate_editor_bulk_data(package, 0U, legacy.data(), legacy.size(),
                                                       kEditorPrefixOffsetBytes, &out, &consumed,
                                                       nullptr) == UASSET_OK);
        CHECK(out.branch == UASSET_EDITOR_BULK_BRANCH_LEGACY_REFERENCE);
        CHECK(out.resolution == UASSET_EDITOR_BULK_RESOLUTION_RESOLVED);
        CHECK(out.payload_content_id_verified == 1U);
        CHECK(out.payload_file_offset == static_cast<std::uint64_t>(payload_offset));
        CHECK(out.stored_payload_offset == static_cast<std::uint64_t>(payload_offset));
        CHECK(out.stored_payload_size == raw.size());

        const std::vector<std::uint8_t> legacy_wrong_id =
            build_editor_prefix(UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE, false,
                                test_fixtures::trailer::make_identifier(0x70U),
                                static_cast<std::int64_t>(raw.size()), payload_offset);
        uasset_error error;
        CHECK(uasset_package_validate_editor_bulk_data(
                  package, 0U, legacy_wrong_id.data(), legacy_wrong_id.size(),
                  kEditorPrefixOffsetBytes, &out, &consumed, &error) == UASSET_ERROR_HASH_MISMATCH);
        uasset_package_release(package);
    }
}

void test_public_api_argument_contract() {
    const std::array<std::uint8_t, 20> id = test_fixtures::trailer::make_identifier(0x80U);
    const std::vector<std::uint8_t> record = build_editor_prefix(0U, false, id, 2, 10);
    const std::vector<std::uint8_t> package_bytes = test_fixtures::build_f1_package();
    uasset_package* package = open_memory_package(package_bytes);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_editor_bulk_validation_info out;
    std::memset(&out, 0x5A, sizeof(out));
    const uasset_editor_bulk_validation_info sentinel = out;
    std::size_t consumed = 77U;
    uasset_error error;
    CHECK(uasset_package_validate_editor_bulk_data(nullptr, 0U, record.data(), record.size(),
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
    CHECK(uasset_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixOffsetBytes, nullptr, &consumed,
                                                   &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(consumed == 77U);
    CHECK(uasset_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixOffsetBytes, &out, nullptr,
                                                   &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0);
    CHECK(uasset_package_validate_editor_bulk_data(package, 0U, nullptr, record.size(),
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);
    CHECK(uasset_package_validate_editor_bulk_data(package, 0U, nullptr, 0U,
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);

    std::vector<std::uint8_t> truncated = record;
    truncated.resize(truncated.size() - 1U);
    CHECK(uasset_package_validate_editor_bulk_data(package, 0U, truncated.data(), truncated.size(),
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(std::memcmp(&out, &sentinel, sizeof(out)) == 0 && consumed == 77U);

    CHECK(uasset_package_validate_editor_bulk_data(package, 0U, record.data(), record.size(),
                                                   kEditorPrefixOffsetBytes, &out, &consumed,
                                                   nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
    uasset_package_release(package);
}

} // namespace

int main() {
    test_zero_and_huge_sizes();
    test_file_offset_layouts();
    test_public_api_argument_contract();
    return GFailures == 0 ? 0 : 1;
}
