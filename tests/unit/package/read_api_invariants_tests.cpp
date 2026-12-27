// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/alignment_inspection.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/validation/validation_report.h>
#include <libuasset/advanced/world/world_composition.h>
#include <libuasset/advanced/world/world_ownership_validation.h>
#include <libuasset/libuasset.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"
#include "package/package_summary.h"
#include "support/package/metadata_fixture.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint8_t kStaleByte = 0xA5U;
constexpr std::uint64_t kSentinelU64 = 0x1122334455667788ULL;
constexpr std::uintptr_t kSentinelPointer = 0x1234U;
constexpr std::size_t kSourceSize = 4096U;
constexpr std::int32_t kTotalHeaderSize = 2048;
constexpr std::uint64_t kSavedHashOffset = 44U;
constexpr std::uint64_t kEndTagOffset = 4092U;
constexpr std::int32_t kInvalidOuterIndex = 99;
constexpr std::int32_t kOverlappingExportSize = 10;
constexpr std::uint32_t kPreloadGateUe4 = 522;
constexpr std::int32_t kObjectPayloadExportSize = 13;
constexpr std::int32_t kObjectPayloadScriptSize = 9;

void set_stale_error(uasset_error& error) {
    uasset_error_clear(&error);
    error.code = UASSET_ERROR_IO;
    error.severity = UASSET_SEVERITY_ERROR;
    std::strcpy(error.category, "stale-category");
    std::strcpy(error.message, "stale error");
    std::strcpy(error.section, "stale-section");
    std::strcpy(error.path, "stale.path");
    std::strcpy(error.limit, "stale-limit");
    error.no_output = 0U;
}

void check_error_cleared(const uasset_error& error) {
    CHECK(error.code == UASSET_OK && error.severity == UASSET_SEVERITY_INFO &&
          error.category[0] == '\0' && error.message[0] == '\0' && error.section[0] == '\0' &&
          error.path[0] == '\0' && error.limit[0] == '\0' && error.offset == 0U &&
          error.has_offset == 0U && error.no_output == 0U);
}

void check_structured_failure(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
}

/** Verifies name-table diagnostics invariant behavior on success and failure. */
void test_name_table_invariants() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_name_table_diagnostics_info diagnostics{};
    set_stale_error(error);
    CHECK(uasset_package_get_name_table_diagnostics(package.get(), &diagnostics, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(diagnostics.struct_size == sizeof(diagnostics));

    uasset_name_table_entry_diagnostics_info entry{};
    const std::uint32_t entry_count = diagnostics.entry_count;
    if (entry_count > 0U) {
        set_stale_error(error);
        CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), 0U, &entry, &error) ==
              UASSET_OK);
        check_error_cleared(error);
        CHECK(entry.struct_size == sizeof(entry));
    }
    std::memset(&entry, kStaleByte, sizeof(entry));
    const uasset_name_table_entry_diagnostics_info sentinel = entry;
    set_stale_error(error);
    CHECK(uasset_package_get_name_table_entry_diagnostics(package.get(), entry_count, &entry,
                                                          &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&entry, &sentinel, sizeof(entry)) == 0);

    set_stale_error(error);
    std::memset(&diagnostics, kStaleByte, sizeof(diagnostics));
    const uasset_name_table_diagnostics_info sentinel_diagnostics = diagnostics;
    CHECK(uasset_package_get_name_table_diagnostics(nullptr, &diagnostics, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&diagnostics, &sentinel_diagnostics, sizeof(diagnostics)) == 0);
}

/** Verifies alignment report/span invariant behavior using both kind of packages. */
void test_alignment_invariants() {
    PackageOwner empty_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(empty_package != nullptr);
    if (!empty_package) {
        return;
    }
    uasset_error error{};
    uasset_alignment_report_info report{};
    std::memset(&report, kStaleByte, sizeof(report));
    set_stale_error(error);
    CHECK(uasset_package_get_alignment_report(empty_package.get(), &report, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(report.struct_size == sizeof(report));
    CHECK(report.span_count == 0U);

    set_stale_error(error);
    CHECK(uasset_package_validate_alignment(empty_package.get(), &error) == UASSET_OK);
    check_error_cleared(error);

    uasset_alignment_span_info span{};
    std::memset(&span, kStaleByte, sizeof(span));
    const uasset_alignment_span_info sentinel = span;
    set_stale_error(error);
    CHECK(uasset_package_get_alignment_span(empty_package.get(), 0U, &span, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&span, &sentinel, sizeof(span)) == 0);

    const std::vector<std::uint8_t> fixture = test_fixtures::build_metadata_rich_package();
    PackageOwner source_package(
        uasset_package_open_memory(fixture.data(), fixture.size(), nullptr, &error),
        uasset_package_release);
    CHECK(source_package != nullptr);
    if (source_package) {
        const std::uint32_t span_count = uasset_package_alignment_span_count(source_package.get());
        CHECK(span_count > 0U);
        if (span_count > 0U) {
            set_stale_error(error);
            CHECK(uasset_package_get_alignment_span(source_package.get(), 0U, &span, &error) ==
                  UASSET_OK);
            check_error_cleared(error);
            CHECK(span.struct_size == sizeof(span));
        }
    }
}

/** Initializes a loaded-source package with an overlapping structural export error. */
void init_structural_error_package(uasset_package& handle) {
    handle = uasset_package{};
    handle.package.loaded_from_source = true;
    handle.package.original_bytes =
        libuasset::ByteStorage(std::vector<std::uint8_t>(kSourceSize, 0U));
    handle.package.summary = libuasset::make_default_summary();
    handle.package.summary.total_header_size = kTotalHeaderSize;
    handle.package.summary.saved_hash_offset = kSavedHashOffset;
    handle.package.end_tag_offset = kEndTagOffset;
    libuasset::ExportEntry entry;
    entry.class_index = 0;
    entry.outer_index = 0;
    entry.object_name = {0, 0};
    entry.serial_size = kOverlappingExportSize;
    entry.serial_offset = 0;
    entry.first_export_dependency = -1;
    handle.package.exports.entries().push_back(entry);
}

/** Verifies validation-report output and error invariants. */
void test_validation_report_invariants() {
    uasset_package handle{};
    init_structural_error_package(handle);
    uasset_error error{};
    uasset_validation_report* report = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_validate_layers(&handle, &report, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(report != nullptr);
    if (!report) {
        return;
    }
    CHECK(uasset_validation_report_count(report) > 0U);
    uasset_validation_finding_info finding{};
    uasset_string message{};
    set_stale_error(error);
    CHECK(uasset_validation_report_get(report, 0U, &finding, &message, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(finding.struct_size == sizeof(finding));
    CHECK(message.data != nullptr && message.length > 0U);
    uasset_string_release(&message);

    uasset_validation_layer_info layer{};
    set_stale_error(error);
    CHECK(uasset_validation_report_layer_info(report, UASSET_VALIDATION_LAYER_STRUCTURAL, &layer,
                                              &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(layer.struct_size == sizeof(layer));

    std::memset(&layer, kStaleByte, sizeof(layer));
    const uasset_validation_layer_info sentinel_layer = layer;
    set_stale_error(error);
    CHECK(uasset_validation_report_layer_info(report, 99U, &layer, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&layer, &sentinel_layer, sizeof(layer)) == 0);

    std::memset(&finding, kStaleByte, sizeof(finding));
    const uasset_validation_finding_info sentinel_finding = finding;
    uasset_string sentinel_message{reinterpret_cast<char*>(0x1234U), 7U};
    set_stale_error(error);
    CHECK(uasset_validation_report_get(report, UINT32_MAX, &finding, &sentinel_message, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&finding, &sentinel_finding, sizeof(finding)) == 0);
    CHECK(sentinel_message.data == reinterpret_cast<char*>(0x1234U) &&
          sentinel_message.length == 7U);
    uasset_validation_report_release(report);
}

/** Verifies world composition decode and accessor invariants. */
void test_world_composition_invariants() {
    uasset_error error{};
    const std::uint8_t empty_array[4] = {0U, 0U, 0U, 0U};
    uasset_world_composition_tiles* tiles = nullptr;
    size_t consumed = 0U;
    set_stale_error(error);
    CHECK(uasset_world_composition_tiles_decode(0U, empty_array, sizeof(empty_array), 0U, &tiles,
                                                &consumed, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(tiles != nullptr);
    CHECK(consumed == sizeof(empty_array));
    CHECK(uasset_world_composition_tiles_count(tiles) == 0U);

    uasset_world_composition_tile* sentinel_tile =
        reinterpret_cast<uasset_world_composition_tile*>(0x1234U);
    uasset_world_composition_tile* tile = sentinel_tile;
    set_stale_error(error);
    CHECK(uasset_world_composition_tiles_get_tile(tiles, 0U, &tile, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(tile == sentinel_tile);
    uasset_world_composition_tiles_release(tiles);

    const std::uint8_t truncated[4] = {1U, 0U, 0U, 0U};
    uasset_world_composition_tiles* rejected_tiles =
        reinterpret_cast<uasset_world_composition_tiles*>(kSentinelPointer);
    size_t rejected_consumed = kSentinelU64;
    set_stale_error(error);
    CHECK(uasset_world_composition_tiles_decode(0U, truncated, sizeof(truncated), 0U,
                                                &rejected_tiles, &rejected_consumed,
                                                &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    check_structured_failure(error, UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(rejected_tiles == reinterpret_cast<uasset_world_composition_tiles*>(kSentinelPointer) &&
          rejected_consumed == kSentinelU64);

    const std::uint8_t truncated_tile[12] = {};
    uasset_world_composition_tile* rejected_tile =
        reinterpret_cast<uasset_world_composition_tile*>(kSentinelPointer);
    size_t rejected_tile_consumed = kSentinelU64;
    set_stale_error(error);
    CHECK(uasset_world_composition_tile_decode(0U, truncated_tile, sizeof(truncated_tile), 3U,
                                               &rejected_tile, &rejected_tile_consumed,
                                               &error) == UASSET_ERROR_MALFORMED_STRUCTURE);
    check_structured_failure(error, UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(rejected_tile == reinterpret_cast<uasset_world_composition_tile*>(kSentinelPointer) &&
          rejected_tile_consumed == kSentinelU64);

    uasset_world_composition_tiles* invalid_flag_tiles =
        reinterpret_cast<uasset_world_composition_tiles*>(kSentinelPointer);
    size_t invalid_flag_consumed = kSentinelU64;
    set_stale_error(error);
    CHECK(uasset_world_composition_tiles_decode(0U, empty_array, sizeof(empty_array), 4U,
                                                &invalid_flag_tiles, &invalid_flag_consumed,
                                                &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(invalid_flag_tiles ==
              reinterpret_cast<uasset_world_composition_tiles*>(kSentinelPointer) &&
          invalid_flag_consumed == kSentinelU64);

    uasset_name_ref name{};
    std::memset(&name, kStaleByte, sizeof(name));
    const uasset_name_ref sentinel_name = name;
    set_stale_error(error);
    CHECK(uasset_world_composition_tile_package_name(nullptr, &name, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&name, &sentinel_name, sizeof(name)) == 0);

    uasset_string text{};
    set_stale_error(error);
    CHECK(uasset_world_composition_tile_layer_name(nullptr, &text, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);

    PackageOwner empty_package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(empty_package != nullptr);
    if (empty_package) {
        uasset_world_composition_tiles* package_tiles =
            reinterpret_cast<uasset_world_composition_tiles*>(0x1234U);
        set_stale_error(error);
        CHECK(uasset_package_decode_world_composition_tiles(empty_package.get(), &package_tiles,
                                                            &error) != UASSET_OK);
        CHECK(package_tiles == reinterpret_cast<uasset_world_composition_tiles*>(0x1234U));
        CHECK(error.code != UASSET_OK && error.severity == UASSET_SEVERITY_ERROR &&
              error.category[0] != '\0' && error.message[0] != '\0' && error.section[0] != '\0');
    }
}

/** Builds a simple package whose export has an invalid outer package index. */
PackageOwner make_invalid_outer_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    std::uint32_t name_index = 0U;
    CHECK(uasset_package_add_name(package.get(), "None", &name_index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = 0;
    entry.outer_index = kInvalidOuterIndex;
    entry.object_name.index = 0;
    entry.first_export_dependency = -1;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, nullptr, 0U, &export_index, nullptr) ==
          UASSET_OK);
    return package;
}

/** Verifies world ownership report summary/finding invariants. */
void test_world_ownership_invariants() {
    PackageOwner package = make_invalid_outer_package();
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_world_ownership_report* report = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_validate_world_ownership(package.get(), &report, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(report != nullptr);
    if (!report) {
        return;
    }
    CHECK(uasset_world_ownership_report_finding_count(report) > 0U);
    uasset_world_ownership_summary summary{};
    set_stale_error(error);
    CHECK(uasset_world_ownership_report_get_summary(report, &summary, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(summary.struct_size == sizeof(summary));
    CHECK(summary.finding_count > 0U);

    uasset_world_ownership_finding_info finding{};
    uasset_string detail{};
    set_stale_error(error);
    CHECK(uasset_world_ownership_report_get_finding(report, 0U, &finding, &detail, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(finding.struct_size == sizeof(finding));
    CHECK(detail.data != nullptr && detail.length > 0U);
    uasset_string_release(&detail);

    std::memset(&finding, kStaleByte, sizeof(finding));
    const uasset_world_ownership_finding_info sentinel_finding = finding;
    uasset_string sentinel_detail{reinterpret_cast<char*>(0x1234U), 5U};
    set_stale_error(error);
    CHECK(uasset_world_ownership_report_get_finding(report, UINT32_MAX, &finding, &sentinel_detail,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&finding, &sentinel_finding, sizeof(finding)) == 0);
    CHECK(sentinel_detail.data == reinterpret_cast<char*>(0x1234U) && sentinel_detail.length == 5U);

    std::memset(&finding, kStaleByte, sizeof(finding));
    const uasset_world_ownership_finding_info sentinel_finding_null_info = finding;
    set_stale_error(error);
    CHECK(uasset_world_ownership_report_get_finding(report, 0U, nullptr, &sentinel_detail,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_detail.data == reinterpret_cast<char*>(0x1234U) && sentinel_detail.length == 5U);

    uasset_string sentinel_detail_null_output{reinterpret_cast<char*>(0x5678U), 7U};
    const uasset_string sentinel_detail_before = sentinel_detail_null_output;
    set_stale_error(error);
    CHECK(uasset_world_ownership_report_get_finding(report, 0U, &finding, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::memcmp(&finding, &sentinel_finding_null_info, sizeof(finding)) == 0);
    CHECK(sentinel_detail_null_output.data == sentinel_detail_before.data &&
          sentinel_detail_null_output.length == sentinel_detail_before.length);
    uasset_world_ownership_report_release(report);

    uasset_world_ownership_report* sentinel_report =
        reinterpret_cast<uasset_world_ownership_report*>(0x1234U);
    set_stale_error(error);
    CHECK(uasset_package_validate_world_ownership(nullptr, &sentinel_report, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel_report == reinterpret_cast<uasset_world_ownership_report*>(0x1234U));
}

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    put_word(out, index);
    put_word(out, 0U);
}

std::uint32_t add_name(uasset_package* package, const char* text) {
    std::uint32_t index = 0U;
    if (uasset_package_add_name(package, text, &index, nullptr) != UASSET_OK) {
        return UINT32_MAX;
    }
    return index;
}

/** Builds a minimal ordinary-object export whose framing is valid. */
PackageOwner make_object_payload_package() {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kPreloadGateUe4;
    package->package.summary.versions.ue5 = 1018;
    const std::uint32_t core = add_name(package.get(), "/Script/CoreUObject");
    const std::uint32_t package_name = add_name(package.get(), "Package");
    const std::uint32_t class_name = add_name(package.get(), "Class");
    const std::uint32_t path_name = add_name(package.get(), "/Script/CoreUObject");
    const std::uint32_t object_class = add_name(package.get(), "Object");
    const std::uint32_t asset_name = add_name(package.get(), "Asset");
    if (core == UINT32_MAX || package_name == UINT32_MAX || class_name == UINT32_MAX ||
        path_name == UINT32_MAX || object_class == UINT32_MAX || asset_name == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info imported{};
    imported.class_package.index = static_cast<std::int32_t>(core);
    imported.class_name.index = static_cast<std::int32_t>(package_name);
    imported.object_name.index = static_cast<std::int32_t>(path_name);
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &imported, &import_index, nullptr) == UASSET_OK);
    imported.class_name.index = static_cast<std::int32_t>(object_class);
    imported.object_name.index = static_cast<std::int32_t>(object_class);
    imported.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &imported, &import_index, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_name(payload, 0U);
    put_word(payload, 0U);
    CHECK(static_cast<std::int32_t>(payload.size()) == kObjectPayloadExportSize);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(asset_name);
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = kObjectPayloadScriptSize;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return package;
}

/** Verifies object-payload boundary accessor invariants. */
void test_object_payload_invariants() {
    PackageOwner package = make_object_payload_package();
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_object_payload* payload = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &payload, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(payload != nullptr);
    if (!payload) {
        return;
    }
    uasset_object_payload_info info{};
    set_stale_error(error);
    CHECK(uasset_object_payload_get_info(payload, &info, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(info.struct_size == sizeof(info));
    CHECK(info.payload_size == static_cast<std::uint64_t>(kObjectPayloadExportSize));

    const std::uint8_t* data = nullptr;
    size_t size = 0U;
    set_stale_error(error);
    CHECK(uasset_object_payload_get_payload_bytes(payload, &data, &size, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(data != nullptr && size == static_cast<size_t>(kObjectPayloadExportSize));
    set_stale_error(error);
    CHECK(uasset_object_payload_get_script_bytes(payload, &data, &size, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(data != nullptr && size == static_cast<size_t>(kObjectPayloadScriptSize));
    uasset_string class_path{};
    set_stale_error(error);
    CHECK(uasset_object_payload_get_class_path(payload, &class_path, &error) == UASSET_OK);
    check_error_cleared(error);
    uasset_string_release(&class_path);

    const std::uint8_t* sentinel_data = reinterpret_cast<const std::uint8_t*>(0x1234U);
    const std::uint8_t* rejected_data = sentinel_data;
    size_t rejected_size = kSentinelU64;
    set_stale_error(error);
    CHECK(uasset_object_payload_get_prefix_bytes(nullptr, &rejected_data, &rejected_size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_structured_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(rejected_data == sentinel_data && rejected_size == kSentinelU64);

    uasset_object_payload* sentinel_payload = reinterpret_cast<uasset_object_payload*>(0x1234U);
    uasset_object_payload* rejected_payload = sentinel_payload;
    set_stale_error(error);
    CHECK(uasset_package_decode_object_payload(package.get(), UINT32_MAX, &rejected_payload,
                                               &error) != UASSET_OK);
    CHECK(rejected_payload == sentinel_payload);
    CHECK(error.code != UASSET_OK && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.section[0] != '\0' &&
          error.no_output == 1U);
    uasset_object_payload_release(payload);
}

} // namespace

int main() {
    test_name_table_invariants();
    test_alignment_invariants();
    test_validation_report_invariants();
    test_world_composition_invariants();
    test_world_ownership_invariants();
    test_object_payload_invariants();
    if (GFailures == 0) {
        std::printf("[PASS] unit.read_api_invariants\n");
        return 0;
    }
    std::fprintf(stderr, "%d read API invariant check(s) failed\n", GFailures);
    return 1;
}
