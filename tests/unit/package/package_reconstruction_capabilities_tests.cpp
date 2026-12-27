// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/offset_table.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/package/trailer.h>
#include <libuasset/libuasset.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/blake3.h"
#include "package/package.h"
#include "support/property/tagged_reconstruction_fixture.h"

namespace {

using CPackage = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using CBuffer = std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)>;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t GFirst = 0U;
constexpr std::uint32_t GSecond = 1U;
constexpr std::uint32_t GThird = 2U;
constexpr std::size_t GBulkRecordBase = 20U;
constexpr std::size_t GBulkRecordSize64 = 28U;
constexpr std::size_t GBulkRecordMax = 64U;
constexpr std::size_t GEditorPrefixOffset = 56U;
constexpr std::size_t GTrailerMin = 48U;
int GFailures = 0;

void check(bool passed, const char* expression, int line) {
    if (!passed) {
        std::cerr << line << ": " << expression << '\n';
        ++GFailures;
    }
}
#define CHECK(condition) check(static_cast<bool>(condition), #condition, __LINE__)

Bytes to_bytes(const recon_bytes& recon) {
    return Bytes(recon.data, recon.data + recon.size);
}

recon_bytes make_export(const char* text, bool swapped) {
    const recon_bytes value = re_nested_value(text, swapped ? 1 : 0);
    return re_export(&value, swapped ? 1 : 0, 0, RE_INT, RE_FLAG_STANDARD, 0);
}

Bytes write_ok(uasset_package* package, uasset_error& error) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, nullptr, &data, &size, &error);
    const CBuffer guard(data, uasset_buffer_release);
    CHECK(status == UASSET_OK && data != nullptr);
    if (status != UASSET_OK || data == nullptr) {
        std::cerr << "write failed: status=" << status << " cat=" << error.category
                  << " section=" << error.section << " path=" << error.path
                  << " limit=" << error.limit << " off=" << int(error.has_offset) << ':'
                  << error.offset << " msg=" << error.message << '\n';
        return {};
    }
    return Bytes(data, data + size);
}

CPackage open_verify(const Bytes& bytes, uasset_error& error) {
    uasset_open_options options;
    uasset_open_options_init(&options);
    options.verify_saved_hash = 1;
    return CPackage(uasset_package_open_memory(bytes.data(), bytes.size(), &options, &error),
                    uasset_package_release);
}

CPackage build_package(std::size_t count, bool swapped, bool primary_spot = false) {
    CPackage package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    recon_bytes first = make_export("first reconstruction payload", swapped);
    recon_bytes second = make_export("second reconstruction payload", swapped);
    recon_bytes third = make_export("third reconstruction payload", swapped);
    std::uint8_t* rest = nullptr;
    std::size_t rest_size = 0U;
    if (count > 1U) {
        rest = second.data;
        rest_size = second.size;
    }
    CHECK(re_add_exports(package.get(), &first, rest, rest_size) == UASSET_OK);
    if (count > 1U) {
        CHECK(uasset_package_set_export_payload(package.get(), GSecond, second.data, second.size, 0,
                                                static_cast<std::int64_t>(second.script_end),
                                                nullptr) == UASSET_OK);
    }
    if (count > 2U) {
        std::uint32_t name_index = 0U;
        CHECK(uasset_package_add_name(package.get(), "ThirdExport", &name_index, nullptr) ==
              UASSET_OK);
        uasset_export_info info;
        std::memset(&info, 0, sizeof(info));
        info.class_index = -2;
        info.object_name.index = static_cast<std::int32_t>(name_index);
        info.first_export_dependency = -1;
        info.script_serialization_end_offset = static_cast<std::int64_t>(third.script_end);
        std::uint32_t export_index = 0U;
        CHECK(uasset_package_add_export(package.get(), &info, third.data, third.size, &export_index,
                                        nullptr) == UASSET_OK);
    }
    if (primary_spot) {
        CHECK(uasset_package_set_primary_offset_table(package.get(), 1, nullptr) == UASSET_OK);
    }
    return package;
}

Bytes payload_copy(const uasset_package* package, std::uint32_t index) {
    std::span<const std::uint8_t> payload;
    CHECK(package->package.get_export_payload(index, payload));
    return Bytes(payload.begin(), payload.end());
}

void test_trailer_construction(bool swapped) {
    uasset_error error;
    CPackage base = build_package(1U, swapped);
    const Bytes base_bytes = write_ok(base.get(), error);
    CHECK(!base_bytes.empty());
    if (base_bytes.empty()) {
        return;
    }
    CPackage opened = open_verify(base_bytes, error);
    CHECK(opened != nullptr);
    if (!opened) {
        return;
    }
    const std::array<std::uint8_t, 3> raw_first{'a', 'b', 'c'};
    const std::array<std::uint8_t, 5> raw_second{'h', 'e', 'l', 'l', 'o'};
    std::array<uasset_trailer_payload_input, 2> inputs{};
    for (std::size_t index = 0U; index < inputs.size(); ++index) {
        inputs[index].struct_size = sizeof(uasset_trailer_payload_input);
        inputs[index].access_mode = 0U;
    }
    inputs[0].payload = raw_first.data();
    inputs[0].payload_size = raw_first.size();
    inputs[1].payload = raw_second.data();
    inputs[1].payload_size = raw_second.size();
    for (const int32_t version : {int32_t{1}, int32_t{2}}) {
        inputs[0].filter_flags = version == 2 ? 1U : 0U;
        inputs[1].filter_flags = 0U;
        const uasset_status set_status = uasset_package_set_trailer_payloads(
            opened.get(), version, inputs.data(), static_cast<uint32_t>(inputs.size()), &error);
        CHECK(set_status == UASSET_OK);
        if (set_status != UASSET_OK) {
            std::cerr << error.message << '\n';
            return;
        }
        const Bytes written = write_ok(opened.get(), error);
        CHECK(!written.empty());
        if (written.empty()) {
            return;
        }
        CPackage reopened = open_verify(written, error);
        CHECK(reopened != nullptr);
        if (!reopened) {
            std::cerr << error.message << '\n';
            return;
        }
        CHECK(reopened->package.has_trailer);
        CHECK(reopened->package.summary.payload_toc_offset ==
              static_cast<std::int64_t>(reopened->package.end_tag_offset + 4U));
        CHECK(reopened->package.trailer.version == version);
        CHECK(reopened->package.trailer.entries.size() == 2U);
        if (reopened->package.trailer.entries.size() != 2U) {
            return;
        }
        const std::array<std::uint8_t, 20> id_first =
            libuasset::blake3_20(std::span<const std::uint8_t>(raw_first));
        const std::array<std::uint8_t, 20> id_second =
            libuasset::blake3_20(std::span<const std::uint8_t>(raw_second));
        CHECK(std::equal(reopened->package.trailer.entries[0].identifier.begin(),
                         reopened->package.trailer.entries[0].identifier.end(), id_first.begin()));
        CHECK(std::equal(reopened->package.trailer.entries[1].identifier.begin(),
                         reopened->package.trailer.entries[1].identifier.end(), id_second.begin()));
        CHECK(reopened->package.trailer.entries[0].raw_size == raw_first.size());
        CHECK(reopened->package.trailer.entries[1].raw_size == raw_second.size());
        const std::uint8_t* local = nullptr;
        std::size_t local_size = 0U;
        CHECK(uasset_package_get_trailer_local_payload(reopened.get(), 0U, &local, &local_size,
                                                       nullptr) == UASSET_OK);
        CHECK(local != nullptr && local_size == 64U + raw_first.size());
        if (local != nullptr && local_size == 64U + raw_first.size()) {
            CHECK(std::equal(local + 64U, local + local_size, raw_first.begin(), raw_first.end()));
        }
        CHECK(uasset_package_validate_trailer_local_uncompressed_header(reopened.get(), 1U,
                                                                        nullptr) == UASSET_OK);
        CHECK(written.size() >= GTrailerMin);
        const std::size_t trailer_start =
            static_cast<std::size_t>(reopened->package.summary.payload_toc_offset);
        CHECK(trailer_start + GTrailerMin <= written.size());
        CHECK(written.size() - trailer_start >= GTrailerMin);
        opened = std::move(reopened);
    }

    /* Referenced and virtualized entries encode without local payload bytes. */
    {
        std::array<uasset_trailer_payload_input, 2> remote{};
        for (uasset_trailer_payload_input& item : remote) {
            item.struct_size = sizeof(uasset_trailer_payload_input);
            item.has_identifier = 1U;
            for (std::size_t byte = 0U; byte < 20U; ++byte) {
                item.identifier[byte] = static_cast<std::uint8_t>(byte + 1U);
            }
        }
        remote[0].access_mode = 1U;
        remote[0].offset_in_file = 4096;
        remote[0].compressed_size = 80U;
        remote[0].raw_size = 16U;
        remote[1].access_mode = 2U;
        remote[1].raw_size = 32U;
        CHECK(uasset_package_set_trailer_payloads(opened.get(), 2, remote.data(), 2U, &error) ==
              UASSET_OK);
        const Bytes remote_written = write_ok(opened.get(), error);
        CHECK(!remote_written.empty());
        if (!remote_written.empty()) {
            CPackage remote_open = open_verify(remote_written, error);
            CHECK(remote_open != nullptr);
            if (remote_open && remote_open->package.trailer.entries.size() == 2U) {
                CHECK(remote_open->package.trailer.entries[0].access_mode == 1U);
                CHECK(remote_open->package.trailer.entries[0].offset_in_file == 4096);
                CHECK(remote_open->package.trailer.entries[0].compressed_size == 80U);
                CHECK(remote_open->package.trailer.entries[1].access_mode == 2U);
                CHECK(remote_open->package.trailer.entries[1].offset_in_file == -1);
                CHECK(remote_open->package.trailer.entries[1].compressed_size ==
                      std::numeric_limits<std::uint64_t>::max());
                opened = std::move(remote_open);
            }
        }
    }

    /* Version 0 is explicitly refused without changing the staged trailer. */
    const uasset_status zero_status =
        uasset_package_set_trailer_payloads(opened.get(), 0, inputs.data(), 1U, &error);
    CHECK(zero_status == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(std::string(error.message).find("version 0") != std::string::npos);

    /* Invalid struct_size and nonzero reserved padding are rejected atomically. */
    uasset_trailer_payload_input bad = inputs[0];
    bad.struct_size = sizeof(uasset_trailer_payload_input) - 1U;
    CHECK(uasset_package_set_trailer_payloads(opened.get(), 2, &bad, 1U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = inputs[0];
    bad.reserved = 7U;
    CHECK(uasset_package_set_trailer_payloads(opened.get(), 2, &bad, 1U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad = inputs[0];
    bad.flags = 1U;
    CHECK(uasset_package_set_trailer_payloads(opened.get(), 2, &bad, 1U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);

    /* Clear removes an existing authored trailer on the next write. */
    CHECK(uasset_package_clear_trailer(opened.get(), &error) == UASSET_OK);
    const Bytes cleared = write_ok(opened.get(), error);
    CHECK(!cleared.empty());
    if (!cleared.empty()) {
        CPackage no_trailer = open_verify(cleared, error);
        CHECK(no_trailer != nullptr);
        if (no_trailer) {
            CHECK(!no_trailer->package.has_trailer);
            CHECK(no_trailer->package.summary.payload_toc_offset <= 0);
            CHECK(cleared.size() < base_bytes.size() ||
                  no_trailer->package.end_tag_offset + 4U == cleared.size());
        }
    }
}

void test_bulk_encoders(bool swapped) {
    uasset_bulk_record_info record;
    std::memset(&record, 0, sizeof(record));
    record.flags = 0U;
    record.element_count = 3;
    record.size_on_disk = 8;
    record.offset = 12;
    std::array<std::uint8_t, GBulkRecordMax> buffer{};
    buffer.fill(0xA5U);
    size_t consumed = 99U;
    uasset_error error;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, &error) == UASSET_OK);
    CHECK(consumed == GBulkRecordBase);
    uasset_bulk_record_info decoded;
    std::memset(&decoded, 0, sizeof(decoded));
    size_t decode_consumed = 0U;
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, buffer.data(), consumed, &decoded,
                                    &decode_consumed, &error) == UASSET_OK);
    CHECK(decode_consumed == consumed && decoded.element_count == 3 && decoded.size_on_disk == 8 &&
          decoded.offset == 12);

    record.flags = UASSET_BULK_FLAG_SIZE_64BIT | UASSET_BULK_FLAG_BAD_DATA_VERSION |
                   UASSET_BULK_FLAG_DUPLICATE_NON_OPTIONAL_PAYLOAD;
    record.element_count = 7;
    record.size_on_disk = 3000000000LL;
    record.offset = 44;
    record.has_bad_data_version = 1U;
    record.bad_data_version = 0x1234U;
    record.has_duplicate = 1U;
    record.duplicate_flags = 2U;
    record.duplicate_size_on_disk = 5;
    record.duplicate_offset = 55;
    buffer.fill(0U);
    consumed = 0U;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, &error) == UASSET_OK);
    CHECK(consumed == GBulkRecordSize64 + 2U + 16U);
    std::memset(&decoded, 0, sizeof(decoded));
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, buffer.data(), consumed, &decoded,
                                    &decode_consumed, &error) == UASSET_OK);
    CHECK(decoded.element_count == 7 && decoded.size_on_disk == 3000000000LL &&
          decoded.offset == 44 && decoded.bad_data_version == 0x1234U &&
          decoded.duplicate_flags == 2U && decoded.duplicate_size_on_disk == 5 &&
          decoded.duplicate_offset == 55);

    /* Zero-size/zero-count records round-trip. */
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE;
    record.element_count = 0;
    record.size_on_disk = 0;
    record.offset = 0;
    record.has_bad_data_version = 0U;
    record.bad_data_version = 0U;
    record.has_duplicate = 0U;
    consumed = 0U;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, &error) == UASSET_OK);
    std::memset(&decoded, 0, sizeof(decoded));
    CHECK(uasset_bulk_record_decode(swapped ? 1U : 0U, buffer.data(), consumed, &decoded,
                                    &decode_consumed, &error) == UASSET_OK);
    CHECK(decoded.size_on_disk == 0 && decoded.element_count == 0);

    /* Compressed payloads and runtime-only persisted bits are refused. */
    record.flags = UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, &error) == UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    record.flags = 0x80000000U;
    CHECK(uasset_bulk_record_encode(&record, swapped ? 1U : 0U, buffer.data(), buffer.size(),
                                    &consumed, &error) == UASSET_ERROR_MALFORMED_STRUCTURE);

    /* Editor prefix encode clears transient flags and preserves offset presence. */
    uasset_editor_bulk_data_info editor;
    std::memset(&editor, 0, sizeof(editor));
    editor.flags = UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE |
                   UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED | UASSET_EDITOR_BULK_FLAG_IS_TORN_OFF;
    editor.bulk_data_id_words[0] = 1U;
    editor.payload_size = 4;
    editor.has_offset_in_file = 1U;
    editor.offset_in_file = 20;
    std::array<std::uint8_t, GEditorPrefixOffset> editor_buffer{};
    size_t editor_consumed = 0U;
    CHECK(uasset_editor_bulk_data_encode(&editor, swapped ? 1U : 0U, editor_buffer.data(),
                                         editor_buffer.size(), &editor_consumed,
                                         &error) == UASSET_OK);
    CHECK(editor_consumed == GEditorPrefixOffset);
    uasset_editor_bulk_data_info editor_decoded;
    std::memset(&editor_decoded, 0, sizeof(editor_decoded));
    size_t editor_read = 0U;
    CHECK(uasset_editor_bulk_data_decode(swapped ? 1U : 0U, editor_buffer.data(), editor_consumed,
                                         &editor_decoded, &editor_read, &error) == UASSET_OK);
    CHECK(editor_read == GEditorPrefixOffset);
    CHECK((editor_decoded.flags &
           (UASSET_EDITOR_BULK_FLAG_HAS_REGISTERED | UASSET_EDITOR_BULK_FLAG_IS_TORN_OFF)) == 0U);
    CHECK((editor_decoded.flags & UASSET_EDITOR_BULK_FLAG_REFERENCES_LEGACY_FILE) != 0U);
    CHECK(editor_decoded.offset_in_file == 20);
    editor.flags =
        UASSET_EDITOR_BULK_FLAG_STORED_IN_PACKAGE_TRAILER | UASSET_EDITOR_BULK_FLAG_IS_VIRTUALIZED;
    editor.has_offset_in_file = 0U;
    CHECK(uasset_editor_bulk_data_encode(&editor, 0U, editor_buffer.data(), editor_buffer.size(),
                                         &editor_consumed,
                                         &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
}

void test_offset_table_rebuild(bool swapped) {
    uasset_error error;
    CPackage package = build_package(3U, swapped, true);
    const Bytes baseline = write_ok(package.get(), error);
    CHECK(!baseline.empty());
    if (baseline.empty()) {
        return;
    }
    CPackage opened = open_verify(baseline, error);
    CHECK(opened != nullptr);
    if (!opened) {
        std::cerr << error.message << '\n';
        return;
    }
    CHECK(opened->package.offset_table.present);
    recon_bytes first = make_export("first payload expanded for table rebuild", swapped);
    recon_bytes third = make_export("third shrunk", swapped);
    CHECK(uasset_package_set_export_payload(opened.get(), GFirst, first.data, first.size, 0,
                                            static_cast<std::int64_t>(first.script_end),
                                            &error) == UASSET_OK);
    CHECK(uasset_package_set_export_payload(opened.get(), GThird, third.data, third.size, 0,
                                            static_cast<std::int64_t>(third.script_end),
                                            &error) == UASSET_OK);
    const Bytes rewritten = write_ok(opened.get(), error);
    CHECK(!rewritten.empty());
    if (rewritten.empty()) {
        return;
    }
    CPackage reopened = open_verify(rewritten, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        std::cerr << error.message << '\n';
        return;
    }
    CHECK(reopened->package.offset_table.present);
    const libuasset::Package& pkg = reopened->package;
    bool found_uexp = false;
    for (const libuasset::OffsetTableRow& row : pkg.offset_table.rows) {
        if (std::string(row.fourcc.data(), row.fourcc.size()) == "uexp") {
            found_uexp = true;
            CHECK(row.offset == static_cast<std::uint64_t>(pkg.summary.total_header_size));
            CHECK(row.size > 0U);
        }
    }
    CHECK(found_uexp);
    CHECK(payload_copy(reopened.get(), GFirst) == to_bytes(first));
    CHECK(payload_copy(reopened.get(), GThird) == to_bytes(third));

    /* Header layout change (name append) rebuilds table and relocated rows. */
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_name(reopened.get(), "AppendedWithSpot", &index, &error) == UASSET_OK);
    const Bytes named = write_ok(reopened.get(), error);
    CHECK(!named.empty());
    if (!named.empty()) {
        CPackage named_reopen = open_verify(named, error);
        CHECK(named_reopen != nullptr);
        if (named_reopen) {
            const libuasset::Package& changed = named_reopen->package;
            CHECK(changed.name_count() >= 4U);
            bool nmap_rebuilt = false;
            for (const libuasset::OffsetTableRow& row : changed.offset_table.rows) {
                if (std::string(row.fourcc.data(), row.fourcc.size()) == "nmap") {
                    nmap_rebuilt = true;
                    CHECK(row.offset == static_cast<std::uint64_t>(changed.summary.name_offset));
                    CHECK(row.size == changed.name_range.size());
                }
            }
            CHECK(nmap_rebuilt);
        }
    }
}

void test_optional_sections_relocate(bool swapped) {
    uasset_error error;
    CPackage package = build_package(2U, swapped);
    std::uint32_t meta_name = 0U;
    CHECK(uasset_package_add_name(package.get(), "MetaKey", &meta_name, nullptr) == UASSET_OK);
    libuasset::MetadataRootEntry root;
    root.key.index = static_cast<std::int32_t>(meta_name);
    root.value = libuasset::FString::from_ascii("MetaValue");
    package->package.metadata.present = true;
    package->package.metadata.root_entries.push_back(root);
    libuasset::RegistryObjectEntry object;
    object.object_path = libuasset::FString::from_ascii("/Game/Registry/Asset");
    object.object_class_name = libuasset::FString::from_ascii("Object");
    object.tags.push_back(libuasset::RegistryTag{libuasset::FString::from_ascii("Key"),
                                                 libuasset::FString::from_ascii("Value")});
    package->package.asset_registry.objects.push_back(object);
    libuasset::ThumbnailTableEntry thumbnail_entry;
    thumbnail_entry.object_class_name = libuasset::FString::from_ascii("Object");
    thumbnail_entry.object_path_without_package_name =
        libuasset::FString::from_ascii("/Game/Registry/Asset");
    thumbnail_entry.thumbnail.width = 2;
    thumbnail_entry.thumbnail.height = 2;
    thumbnail_entry.thumbnail.compressed_data = {1U, 2U, 3U, 4U};
    package->package.thumbnails.present = true;
    package->package.thumbnails.entries.push_back(thumbnail_entry);
    const Bytes baseline = write_ok(package.get(), error);
    CHECK(!baseline.empty());
    if (baseline.empty()) {
        return;
    }
    CPackage opened = open_verify(baseline, error);
    CHECK(opened != nullptr);
    if (!opened) {
        std::cerr << error.message << '\n';
        return;
    }
    CHECK(opened->package.metadata.root_entries.size() == 1U);
    CHECK(opened->package.asset_registry.objects.size() == 1U);
    CHECK(opened->package.thumbnails.entries.size() == 1U);
    std::uint32_t appended = 0U;
    CHECK(uasset_package_add_name(opened.get(), "RelocationExtraName", &appended, &error) ==
          UASSET_OK);
    recon_bytes grew = make_export("expanded payload forcing header section relocation", swapped);
    CHECK(uasset_package_set_export_payload(opened.get(), GFirst, grew.data, grew.size, 0,
                                            static_cast<std::int64_t>(grew.script_end),
                                            &error) == UASSET_OK);
    const Bytes rewritten = write_ok(opened.get(), error);
    CHECK(!rewritten.empty());
    if (rewritten.empty()) {
        return;
    }
    CPackage reopened = open_verify(rewritten, error);
    CHECK(reopened != nullptr);
    if (!reopened) {
        std::cerr << error.message << '\n';
        return;
    }
    CHECK(reopened->package.metadata.root_entries.size() == 1U);
    CHECK(reopened->package.metadata.root_entries[0].value.to_utf8() == "MetaValue");
    CHECK(reopened->package.asset_registry.objects.size() == 1U);
    CHECK(reopened->package.asset_registry.objects[0].object_path.to_utf8() ==
          "/Game/Registry/Asset");
    CHECK(reopened->package.thumbnails.entries.size() == 1U);
    CHECK(reopened->package.thumbnail_table_range.offset >
          opened->package.thumbnail_table_range.offset);
    CHECK(payload_copy(reopened.get(), GFirst) == to_bytes(grew));
}

void test_bulk_region_replacement(bool swapped) {
    for (const bool primary_spot : {false, true}) {
        uasset_error error;
        CPackage package = build_package(2U, swapped, primary_spot);
        const Bytes baseline = write_ok(package.get(), error);
        CHECK(!baseline.empty());
        if (baseline.empty()) {
            return;
        }
        CPackage opened = open_verify(baseline, error);
        CHECK(opened != nullptr);
        if (!opened) {
            return;
        }
        const std::array<std::uint8_t, 5> bulk{0xDEU, 0xADU, 0xBEU, 0xEFU, 0x00U};
        CHECK(uasset_package_replace_bulk_region(opened.get(), bulk.data(), bulk.size(), &error) ==
              UASSET_OK);
        const Bytes written = write_ok(opened.get(), error);
        CHECK(!written.empty());
        if (written.empty()) {
            continue;
        }
        CPackage reopened = open_verify(written, error);
        CHECK(reopened != nullptr);
        if (!reopened) {
            std::cerr << error.message << '\n';
            continue;
        }
        const libuasset::Package& loaded = reopened->package;
        CHECK(loaded.summary.bulk_data_start_offset >= 0);
        const std::size_t bulk_start =
            static_cast<std::size_t>(loaded.summary.bulk_data_start_offset);
        CHECK(bulk_start + bulk.size() == loaded.end_tag_offset);
        CHECK(bulk_start + bulk.size() <= written.size());
        if (bulk_start + bulk.size() <= written.size()) {
            CHECK(std::equal(bulk.begin(), bulk.end(),
                             written.begin() + static_cast<std::ptrdiff_t>(bulk_start)));
        }
        if (primary_spot) {
            bool found_bulk = false;
            for (const libuasset::OffsetTableRow& row : loaded.offset_table.rows) {
                if (std::string(row.fourcc.data(), row.fourcc.size()) == "bulk") {
                    found_bulk = true;
                    CHECK(row.offset == static_cast<std::uint64_t>(bulk_start));
                    CHECK(row.size == bulk.size());
                }
            }
            CHECK(found_bulk);
        }
        CHECK(payload_copy(reopened.get(), GFirst) == payload_copy(opened.get(), GFirst));
    }
}

void test_loaded_append_refusals(bool swapped) {
    uasset_error error;
    CPackage base = build_package(2U, swapped);
    const Bytes baseline = write_ok(base.get(), error);
    CHECK(!baseline.empty());
    if (baseline.empty()) {
        return;
    }
    CPackage loaded = open_verify(baseline, error);
    CHECK(loaded != nullptr);
    if (!loaded) {
        return;
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 0;
    import.class_name.index = 1;
    import.outer_index = -1;
    import.object_name.index = 2;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(loaded.get(), &import, &index, &error) == UASSET_OK);
    CHECK(index == 2U);
    CHECK(loaded->package.import_count() == 3U);
    uasset_export_info export_info;
    std::memset(&export_info, 0, sizeof(export_info));
    export_info.class_index = -2;
    export_info.object_name.index = 2;
    export_info.first_export_dependency = -1;
    const std::uint8_t payload[1] = {0U};
    CHECK(uasset_package_add_export(loaded.get(), &export_info, payload, 1U, &index, &error) ==
          UASSET_ERROR_PRESERVATION);
    CHECK(index == 2U);
    CHECK(loaded->package.export_count() == 2U);
    const Bytes unchanged = write_ok(loaded.get(), error);
    CHECK(unchanged != baseline);
    CHECK(unchanged.size() > baseline.size());
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        return 1;
    }
    const char* path = argv[1];
    (void)path;
    for (bool swapped : {false, true}) {
        test_trailer_construction(swapped);
        test_bulk_encoders(swapped);
        test_offset_table_rebuild(swapped);
        test_optional_sections_relocate(swapped);
        test_bulk_region_replacement(swapped);
        test_loaded_append_refusals(swapped);
    }
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return GFailures == 0 ? 0 : 1;
}
