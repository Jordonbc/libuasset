// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/package/bulk_data.h>
#include <libuasset/advanced/package/bulk_editor.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/trailer.h>
#include <libuasset/advanced/world/world_levels.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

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

constexpr std::size_t kBulkDataStartFieldOffset = 268U;
constexpr std::size_t kF6ExportEndOffset = 725U;

void append_le32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned shift = 0U; shift < 32U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_le64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Programmatic package helper with one class import and one export. */
struct OneExportPackage {
    uasset_package* package = nullptr;
    std::uint32_t export_index = 0U;
};

OneExportPackage make_package(const std::string& package_path, const std::string& class_name,
                              const std::string& object_name,
                              const std::vector<std::uint8_t>& payload, std::int64_t script_start,
                              std::int64_t script_end) {
    OneExportPackage result;
    result.package = uasset_package_create(nullptr);
    if (result.package == nullptr) {
        return result;
    }
    std::uint32_t none = 0U;
    std::uint32_t core = 0U;
    std::uint32_t package_name = 0U;
    std::uint32_t class_word = 0U;
    std::uint32_t object_word = 0U;
    std::uint32_t engine_package = 0U;
    std::uint32_t class_object = 0U;
    if (uasset_package_add_name(result.package, "None", &none, nullptr) != UASSET_OK ||
        uasset_package_add_name(result.package, "/Script/CoreUObject", &core, nullptr) !=
            UASSET_OK ||
        uasset_package_add_name(result.package, "Package", &package_name, nullptr) != UASSET_OK ||
        uasset_package_add_name(result.package, "Class", &class_word, nullptr) != UASSET_OK ||
        uasset_package_add_name(result.package, object_name.c_str(), &object_word, nullptr) !=
            UASSET_OK ||
        uasset_package_add_name(result.package, package_path.c_str(), &engine_package, nullptr) !=
            UASSET_OK ||
        uasset_package_add_name(result.package, class_name.c_str(), &class_object, nullptr) !=
            UASSET_OK) {
        uasset_package_release(result.package);
        result.package = nullptr;
        return result;
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = static_cast<std::int32_t>(core);
    import.class_name.index = static_cast<std::int32_t>(class_word);
    import.object_name.index = static_cast<std::int32_t>(class_object);
    import.package_name.index = static_cast<std::int32_t>(engine_package);
    import.has_package_name = 1U;
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(result.package, &import, &import_index, nullptr) != UASSET_OK) {
        uasset_package_release(result.package);
        result.package = nullptr;
        return result;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -static_cast<std::int32_t>(import_index) - 1;
    entry.object_name.index = static_cast<std::int32_t>(object_word);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(result.package, &entry, payload.data(), payload.size(),
                                  &result.export_index, nullptr) != UASSET_OK) {
        uasset_package_release(result.package);
        result.package = nullptr;
        return result;
    }
    return result;
}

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
    for (unsigned shift = 0U; shift < 64U; shift += 8U) {
        bytes[kBulkDataStartFieldOffset + shift / 8U] =
            static_cast<std::uint8_t>((kF6ExportEndOffset >> shift) & 0xFFU);
    }
    return bytes;
}

void test_bulk_record_validation() {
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
    record.size_on_disk = 8;
    record.offset = 0;
    record.placement = UASSET_BULK_PLACEMENT_END_OF_PACKAGE;
    std::uint64_t offset = 99U;
    std::uint64_t size = 99U;
    CHECK(uasset_package_validate_bulk_record(package, 0U, &record, 0U, &offset, &size, nullptr) ==
          UASSET_OK);
    CHECK(offset == kF6ExportEndOffset && size == 8U);

    record.size_on_disk = 9;
    CHECK(uasset_package_validate_bulk_record(package, 0U, &record, 0U, &offset, &size, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    record.size_on_disk = 8;
    record.flags =
        UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | UASSET_BULK_FLAG_SERIALIZE_COMPRESSED_ZLIB;
    CHECK(uasset_package_validate_bulk_record(package, 0U, &record, 0U, &offset, &size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COMPRESSION);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_AT_END_OF_FILE | UASSET_BULK_FLAG_MEMORY_MAPPED_PAYLOAD;
    CHECK(uasset_package_validate_bulk_record(package, 0U, &record, 0U, &offset, &size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_COOKED);
    record.flags = UASSET_BULK_FLAG_PAYLOAD_IN_SEPARATE_FILE;
    CHECK(uasset_package_validate_bulk_record(package, 0U, &record, 0U, &offset, &size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_SEGMENT);
    record.flags = UASSET_BULK_FLAG_WORKSPACE_DOMAIN_PAYLOAD;
    CHECK(uasset_package_validate_bulk_record(package, 0U, &record, 0U, &offset, &size, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_package_release(package);

    /* Inline placement inside an export payload: record is 20 bytes + 4 payload bytes. */
    std::vector<std::uint8_t> inline_payload;
    append_le32(inline_payload, UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD);
    append_le32(inline_payload, 2U);
    append_le32(inline_payload, 4U);
    append_le64(inline_payload, 20U);
    inline_payload.insert(inline_payload.end(), {0xAAU, 0xBBU, 0xCCU, 0xDDU});
    OneExportPackage created =
        make_package("/Script/Engine", "Object", "BulkAsset", inline_payload, 0, 0);
    CHECK(created.package != nullptr);
    if (created.package != nullptr) {
        uasset_bulk_record_info inline_record;
        std::memset(&inline_record, 0, sizeof(inline_record));
        inline_record.struct_size = sizeof(inline_record);
        inline_record.flags = UASSET_BULK_FLAG_FORCE_INLINE_PAYLOAD;
        inline_record.size_on_disk = 4;
        inline_record.offset = 20;
        inline_record.placement = UASSET_BULK_PLACEMENT_INLINE;
        CHECK(uasset_package_validate_bulk_record(created.package, created.export_index,
                                                  &inline_record, 0U, &offset, &size,
                                                  nullptr) == UASSET_OK);
        CHECK(offset == 20U && size == 4U);
        inline_record.size_on_disk = 5;
        CHECK(uasset_package_validate_bulk_record(created.package, created.export_index,
                                                  &inline_record, 0U, &offset, &size,
                                                  nullptr) == UASSET_ERROR_MALFORMED_STRUCTURE);
        uasset_package_release(created.package);
    }
}

void test_world_native() {
    /* Loading/saving mode: Super script placeholder, absent lazy-GUID marker,
     * PersistentLevel = -1 (first import), then empty normal arrays. */
    std::vector<std::uint8_t> loading_payload;
    append_le32(loading_payload, 0U);          /* script placeholder */
    append_le32(loading_payload, 0U);          /* absent lazy-GUID marker */
    append_le32(loading_payload, 0xFFFFFFFFU); /* -1 is import index 0 */
    append_le32(loading_payload, 0U);          /* ExtraReferencedObjects count */
    append_le32(loading_payload, 0U);          /* StreamingLevels count */
    OneExportPackage loading =
        make_package("/Script/Engine", "World", "World", loading_payload, 0, 4);
    CHECK(loading.package != nullptr);
    if (loading.package != nullptr) {
        uasset_world_native* native = nullptr;
        CHECK(uasset_package_decode_world_native(loading.package, loading.export_index,
                                                 UASSET_WORLD_ARCHIVE_LOADING_SAVING, &native,
                                                 nullptr) == UASSET_OK);
        CHECK(native != nullptr);
        if (native != nullptr) {
            CHECK(uasset_world_native_level_count(native) == 0U);
            CHECK(uasset_world_native_native_end_offset(native) == 20U);
            uasset_string url = {nullptr, 0U};
            CHECK(uasset_world_native_get_url(native, &url, nullptr) == UASSET_OK &&
                  url.length == 0U);
            uasset_string_release(&url);
            uasset_world_native_release(native);
        }
        uasset_world_native* legacy = nullptr;
        CHECK(uasset_package_decode_world_native(loading.package, loading.export_index,
                                                 UASSET_WORLD_ARCHIVE_LEGACY_EDITOR_VIEWS, &legacy,
                                                 nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        uasset_package_release(loading.package);
    }

    /* Non-loading mode: Super script + lazy marker, then PersistentLevel 0,
     * Levels [0, 0], CurrentLevel 0, URL FString and transient/normal tails. */
    std::vector<std::uint8_t> non_loading;
    append_le32(non_loading, 0U); /* script placeholder */
    append_le32(non_loading, 0U); /* absent lazy-GUID marker */
    append_le32(non_loading, 0U);
    append_le32(non_loading, 2U);
    append_le32(non_loading, 0U);
    append_le32(non_loading, 0U);
    append_le32(non_loading, 0U);
    const char* url = "Game/Maps/Map";
    append_le32(non_loading, static_cast<std::uint32_t>(std::strlen(url) + 1U));
    non_loading.insert(non_loading.end(), url, url + std::strlen(url));
    non_loading.push_back(0U);
    for (unsigned index = 0U; index < 8U; ++index) {
        append_le32(non_loading, 0U); /* NetDriver, LineBatchers and transient refs */
    }
    append_le32(non_loading, 0U); /* ExtraReferencedObjects count */
    append_le32(non_loading, 0U); /* StreamingLevels count */
    const std::int64_t native_end = 28;
    OneExportPackage world = make_package("/Script/Engine", "World", "World", non_loading, 0, 4);
    CHECK(world.package != nullptr);
    if (world.package != nullptr) {
        uasset_world_native* native = nullptr;
        CHECK(uasset_package_decode_world_native(world.package, world.export_index,
                                                 UASSET_WORLD_ARCHIVE_NON_LOADING, &native,
                                                 nullptr) == UASSET_OK);
        CHECK(native != nullptr);
        if (native != nullptr) {
            CHECK(uasset_world_native_level_count(native) == 2U);
            std::int32_t ref = -5;
            CHECK(uasset_world_native_get_level_ref(native, 1U, &ref, nullptr) == UASSET_OK &&
                  ref == 0);
            uasset_string decoded_url = {nullptr, 0U};
            CHECK(uasset_world_native_get_url(native, &decoded_url, nullptr) == UASSET_OK);
            CHECK(decoded_url.data != nullptr && decoded_url.length == 0U);
            uasset_string_release(&decoded_url);
            CHECK(uasset_world_native_native_end_offset(native) ==
                  static_cast<std::uint64_t>(native_end));
            uasset_world_native_release(native);
        }
        uasset_package_release(world.package);
    }
}

void test_world_settings_version_and_data_table() {
    uasset_package* package = uasset_package_create(nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_custom_version_key key = {0x1ED048F4U, 0x2F2E4C68U, 0x89D053A4U, 0xF18F102DU};
    CHECK(uasset_package_declare_custom_version(package, key, 1, nullptr) == UASSET_OK);
    std::uint8_t found = 0U;
    std::int32_t version = -1;
    CHECK(uasset_package_get_world_setting_custom_version(package, &found, &version, nullptr) ==
          UASSET_OK);
    CHECK(found == 1U && version == 1);
    uasset_package_release(package);

    /* DataTable payload: root control 0, None tag (8 zero bytes), lazy marker bool32 0,
       then int32 NumRows = 2. */
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    for (std::size_t index = 0U; index < 8U; ++index) {
        payload.push_back(0U);
    }
    append_le32(payload, 0U); /* lazy GUID marker absent */
    append_le32(payload, 2U); /* NumRows */
    OneExportPackage table = make_package("/Script/Engine", "DataTable", "Table", payload, 0, 9);
    CHECK(table.package != nullptr);
    if (table.package != nullptr) {
        std::int32_t rows = 0;
        std::uint64_t data_offset = 0U;
        std::uint64_t data_size = 0U;
        std::uint8_t opaque = 0U;
        CHECK(uasset_package_decode_data_table_header(table.package, table.export_index, &rows,
                                                      &data_offset, &data_size, &opaque,
                                                      nullptr) == UASSET_OK);
        CHECK(rows == 2 && data_offset == 13U && data_size == 4U && opaque == 1U);
        uasset_package_release(table.package);
    }
}

void test_trailer_validation() {
    using test_fixtures::trailer::attach_trailer;
    using test_fixtures::trailer::build_trailer;
    using test_fixtures::trailer::build_uncompressed_buffer;
    using test_fixtures::trailer::make_identifier;
    using test_fixtures::trailer::make_local_entry;
    using test_fixtures::trailer::TrailerEntry;

    const std::vector<std::uint8_t> raw = {'H', 'i'};
    const std::vector<std::uint8_t> buffer = build_uncompressed_buffer(raw);
    TrailerEntry local = make_local_entry(0x10U, static_cast<std::uint64_t>(buffer.size()),
                                          static_cast<std::uint64_t>(raw.size()));
    TrailerEntry virtualized;
    virtualized.identifier = make_identifier(0x30U);
    virtualized.offset_in_file = -1;
    virtualized.compressed_size = std::numeric_limits<std::uint64_t>::max();
    virtualized.raw_size = 7U;
    virtualized.access_mode = 2U;
    const std::vector<std::uint8_t> bytes = attach_trailer(
        test_fixtures::build_f1_package(), build_trailer(2, {local, virtualized}, buffer));
    uasset_package* package =
        uasset_package_open_memory(bytes.data(), bytes.size(), nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    std::uint32_t entry_count = 0U;
    std::uint32_t local_count = 0U;
    std::uint32_t referenced_count = 0U;
    std::uint32_t virtualized_count = 0U;
    CHECK(uasset_package_validate_trailer_payloads(package, &entry_count, &local_count,
                                                   &referenced_count, &virtualized_count,
                                                   nullptr) == UASSET_OK);
    CHECK(entry_count == 2U && local_count == 1U && referenced_count == 0U &&
          virtualized_count == 1U);

    uasset_trailer_payload_entry_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_get_trailer_payload_entry(package, 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.is_local == 1U && info.is_virtualized == 0U &&
          info.offset_in_file == 0 && info.compressed_size == buffer.size() &&
          info.raw_size == raw.size());
    std::uint8_t found = 0U;
    std::uint32_t index = 99U;
    CHECK(uasset_package_find_trailer_payload_by_id(package, local.identifier.data(), &found,
                                                    &index, nullptr) == UASSET_OK);
    CHECK(found == 1U && index == 0U);
    CHECK(uasset_package_find_trailer_payload_by_id(package, virtualized.identifier.data(), &found,
                                                    &index, nullptr) == UASSET_OK);
    CHECK(found == 1U && index == 1U);
    const std::uint8_t missing_id[20] = {0};
    CHECK(uasset_package_find_trailer_payload_by_id(package, missing_id, &found, &index, nullptr) ==
          UASSET_OK);
    CHECK(found == 0U);
    uasset_package_release(package);
}

} // namespace

int main() {
    test_bulk_record_validation();
    test_world_native();
    test_world_settings_version_and_data_table();
    test_trailer_validation();
    return GFailures == 0 ? 0 : 1;
}
