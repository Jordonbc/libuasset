// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uintptr_t kSentinelPointer = 0x1234U;
constexpr std::size_t kSentinelLength = 7U;
constexpr std::uint32_t kInvalidEdgeIndex = 99U;
constexpr std::uint32_t kInvalidOrdinal = 2U;
constexpr std::uint32_t kExpectedEdgeCount = 2U;
constexpr std::uint32_t kUe5Version = 1018;
constexpr std::int32_t kNoExportDependency = -1;
constexpr char kExpectedSoftObjectPath[] = "/Game/TablePkg.TableAsset:Sub";
constexpr char kExpectedLegacyPath[] = "LegacyPath:LegacySub";

enum NameIndex : std::uint32_t {
    N_NONE = 0U,
    N_CORE = 1U,
    N_PACKAGE = 2U,
    N_CLASS = 3U,
    N_OBJECT = 4U,
    N_ASSET = 5U,
    N_SOFT_OBJECT_PROPERTY = 6U,
    N_SOFT_CLASS_PROPERTY = 7U,
    N_SOFT_OBJECT_TYPE = 8U,
    N_SOFT_CLASS_TYPE = 9U,
    N_TABLE_PACKAGE = 10U,
    N_TABLE_ASSET = 11U,
    N_LEGACY_PATH = 12U,
    N_COUNT = 13U
};

const char* const GNames[N_COUNT] = {"None",
                                     "/Script/CoreUObject",
                                     "Package",
                                     "Class",
                                     "Object",
                                     "Asset",
                                     "SoftObjProp",
                                     "SoftClassProp",
                                     "SoftObjectProperty",
                                     "SoftClassProperty",
                                     "/Game/TablePkg",
                                     "TableAsset",
                                     "LegacyPath"};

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

void check_failure(const uasset_error& error, uasset_status expected) {
    CHECK(error.code == expected && error.severity == UASSET_SEVERITY_ERROR &&
          error.category[0] != '\0' && error.message[0] != '\0' && error.no_output == 1U);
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

void put_value_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                   std::uint32_t type_name, std::uint32_t value) {
    put_name(out, property_name);
    put_name(out, type_name);
    put_word(out, 0U);
    put_word(out, 4U);
    out.push_back(0U);
    put_word(out, value);
}

/** Builds a synthetic package whose export carries modern soft-property edges. */
Owner make_soft_path_package() {
    Owner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.summary.byte_swapped = false;
    package->package.byte_swapped = false;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK);
        CHECK(added == index);
    }

    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);

    libuasset::SoftObjectPath modern;
    modern.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    modern.package_name = {static_cast<std::int32_t>(N_TABLE_PACKAGE), 0};
    modern.asset_name = {static_cast<std::int32_t>(N_TABLE_ASSET), 0};
    modern.sub_path.bytes = "Sub";
    libuasset::SoftObjectPath legacy;
    legacy.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
    legacy.legacy_asset_path = {static_cast<std::int32_t>(N_LEGACY_PATH), 0};
    legacy.legacy_sub_path = libuasset::FString::from_ascii("LegacySub");
    package->package.soft_object_paths.entries.push_back(modern);
    package->package.soft_object_paths.entries.push_back(legacy);
    package->package.summary.soft_object_paths_count = 2;

    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    put_value_tag(payload, N_SOFT_OBJECT_PROPERTY, N_SOFT_OBJECT_TYPE, 0U);
    put_value_tag(payload, N_SOFT_CLASS_PROPERTY, N_SOFT_CLASS_TYPE, 1U);
    put_name(payload, N_NONE);
    const std::size_t script_end = payload.size();
    put_word(payload, 0U);
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = kNoExportDependency;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    CHECK(export_index == 0U);
    return package;
}

/** Verifies edge reference-path success, stale-error clearing and failure outputs. */
void test_edge_reference_path_invariants() {
    Owner package = make_soft_path_package();
    if (!package) {
        return;
    }
    uasset_error error{};
    uasset_object_graph* graph = nullptr;
    set_stale_error(error);
    CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
          graph != nullptr);
    check_error_cleared(error);
    if (graph == nullptr) {
        return;
    }
    CHECK(uasset_object_graph_edge_count(graph) == kExpectedEdgeCount);

    uasset_string path{};
    set_stale_error(error);
    CHECK(uasset_object_graph_get_edge_reference_path(graph, 0U, &path, &error) == UASSET_OK);
    check_error_cleared(error);
    CHECK(path.data != nullptr && path.length == std::strlen(kExpectedSoftObjectPath) &&
          std::memcmp(path.data, kExpectedSoftObjectPath, path.length) == 0);
    uasset_string_release(&path);

    set_stale_error(error);
    CHECK(uasset_object_graph_get_export_edge_reference_path(graph, 0U, 1U, &path, &error) ==
          UASSET_OK);
    check_error_cleared(error);
    CHECK(path.data != nullptr && path.length == std::strlen(kExpectedLegacyPath) &&
          std::memcmp(path.data, kExpectedLegacyPath, path.length) == 0);
    uasset_string_release(&path);

    uasset_string sentinel{reinterpret_cast<char*>(kSentinelPointer), kSentinelLength};
    set_stale_error(error);
    CHECK(uasset_object_graph_get_edge_reference_path(graph, kInvalidEdgeIndex, &sentinel,
                                                      &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
          sentinel.length == kSentinelLength);

    set_stale_error(error);
    CHECK(uasset_object_graph_get_export_edge_reference_path(
              graph, 0U, kInvalidOrdinal, &sentinel, &error) == UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
          sentinel.length == kSentinelLength);

    set_stale_error(error);
    CHECK(uasset_object_graph_get_edge_reference_path(nullptr, 0U, &sentinel, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(sentinel.data == reinterpret_cast<char*>(kSentinelPointer) &&
          sentinel.length == kSentinelLength);

    set_stale_error(error);
    CHECK(uasset_object_graph_get_export_edge_reference_path(graph, 0U, 0U, nullptr, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    check_failure(error, UASSET_ERROR_INVALID_ARGUMENT);
    uasset_object_graph_release(graph);
}

} // namespace

int main() {
    test_edge_reference_path_invariants();
    if (GFailures == 0) {
        std::printf("[PASS] unit.read_api_invariants_object_graph\n");
        return 0;
    }
    std::fprintf(stderr, "%d object graph read invariant check(s) failed\n", GFailures);
    return 1;
}
