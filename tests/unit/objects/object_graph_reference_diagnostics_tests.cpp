#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/objects/object_graph.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

unsigned GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kUe5Version = 1018;
constexpr std::int32_t kInvalidPackageRef = 9999;
constexpr std::int32_t kExternalObjectRef = -2;
constexpr std::int32_t kLocalChildRef = -3;
constexpr std::int32_t kNullPackageRef = 0;
constexpr std::int32_t kNoExportDependency = -1;
constexpr std::uint32_t kSoftSubPathLength = 3U;
constexpr std::uint32_t kExpectedExportCount = 4U;
constexpr std::uint32_t kExpectedImportCount = 4U;
constexpr std::uint32_t kExpectedEdgeCount = 5U;
constexpr std::uint32_t kExpectedLazyMarkerSize = 20U;
constexpr std::uint32_t kAbsentMarkerSize = 4U;
constexpr std::uint8_t kTrailingByteA = 0xAAU;
constexpr std::uint8_t kTrailingByteB = 0xBBU;
constexpr std::uint32_t kGuidWord0 = 0x11223344U;
constexpr std::uint32_t kGuidWord1 = 0x55667788U;
constexpr std::uint32_t kGuidWord2 = 0x99AABBCCU;
constexpr std::uint32_t kGuidWord3 = 0xDDEEFF00U;

enum NameIndex : std::uint32_t {
    N_NONE = 0U,
    N_CORE = 1U,
    N_PACKAGE = 2U,
    N_CLASS = 3U,
    N_OBJECT = 4U,
    N_ASSET = 5U,
    N_ROOT = 6U,
    N_SUB = 7U,
    N_LOCAL_CHILD = 8U,
    N_EXT_CHILD = 9U,
    N_EXT_REF = 10U,
    N_LOCAL_REF = 11U,
    N_INVALID_REF = 12U,
    N_NULL_REF = 13U,
    N_SOFT_PROP = 14U,
    N_OBJECT_PROPERTY = 15U,
    N_SOFT_OBJECT_PROPERTY = 16U,
    N_SOFT_PACKAGE = 17U,
    N_SOFT_ASSET = 18U,
    N_NAME_COUNT = 19U
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "Root",
                                          "Sub",
                                          "LocalChild",
                                          "ExtChild",
                                          "ExtRef",
                                          "LocalRef",
                                          "InvalidRef",
                                          "NullRef",
                                          "SoftProp",
                                          "ObjectProperty",
                                          "SoftObjectProperty",
                                          "/Game/Test",
                                          "SoftAsset"};

/** Appends a 32-bit word in the selected package byte order. */
void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? 8U * (3U - index) : 8U * index;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

/** Appends a signed 32-bit package reference in the selected byte order. */
void put_ref(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends an FName reference with number zero. */
void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

/** Appends one modern tagged property with a plain value payload. */
void put_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name, std::uint32_t type_name,
             const std::vector<std::uint8_t>& value, bool swapped) {
    put_name(out, property_name, swapped);
    put_name(out, type_name, swapped);
    put_word(out, 0U, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

/** Appends one ObjectProperty tag carrying a signed package reference. */
void put_object_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
                    std::int32_t target, bool swapped) {
    std::vector<std::uint8_t> value;
    put_ref(value, target, swapped);
    put_tag(out, property_name, N_OBJECT_PROPERTY, value, swapped);
}

/** Appends one inline modern SoftObjectProperty tag. */
void put_soft_object_tag(std::vector<std::uint8_t>& out, bool swapped) {
    std::vector<std::uint8_t> value;
    put_name(value, N_SOFT_PACKAGE, swapped);
    put_name(value, N_SOFT_ASSET, swapped);
    put_word(value, kSoftSubPathLength, swapped);
    value.push_back('S');
    value.push_back('u');
    value.push_back('b');
    put_tag(out, N_SOFT_PROP, N_SOFT_OBJECT_PROPERTY, value, swapped);
}

/** Appends the class-control byte and None terminator, returning the script end. */
std::size_t put_script_none(std::vector<std::uint8_t>& out, bool swapped) {
    out.push_back(0U);
    put_name(out, N_NONE, swapped);
    return out.size();
}

/** Adds one import record and verifies its expected index. */
void add_import(Owner& package, std::int32_t outer, std::uint32_t object_name,
                std::uint32_t expected_index) {
    uasset_import_info info{};
    info.class_package.index = static_cast<std::int32_t>(N_CORE);
    info.class_name.index = static_cast<std::int32_t>(N_CLASS);
    info.outer_index = outer;
    info.object_name.index = static_cast<std::int32_t>(object_name);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(package.get(), &info, &index, nullptr) == UASSET_OK);
    CHECK(index == expected_index);
}

/** Adds one export record with authoritative script offsets. */
void add_export(Owner& package, std::int32_t class_ref, std::int32_t outer,
                std::uint32_t object_name, const std::vector<std::uint8_t>& payload,
                std::size_t script_end, std::uint32_t expected_index, std::int32_t super_ref = 0) {
    uasset_export_info info{};
    info.class_index = class_ref;
    info.super_index = super_ref;
    info.outer_index = outer;
    info.object_name.index = static_cast<std::int32_t>(object_name);
    info.first_export_dependency = kNoExportDependency;
    info.script_serialization_start_offset = 0;
    info.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_export(package.get(), &info, payload.data(), payload.size(), &index,
                                nullptr) == UASSET_OK);
    CHECK(index == expected_index);
}

/** Builds expected raw marker bytes in the selected byte order. */
std::vector<std::uint8_t> expected_present_marker(bool swapped) {
    std::vector<std::uint8_t> marker;
    put_word(marker, 1U, swapped);
    put_word(marker, kGuidWord0, swapped);
    put_word(marker, kGuidWord1, swapped);
    put_word(marker, kGuidWord2, swapped);
    put_word(marker, kGuidWord3, swapped);
    return marker;
}

/** Constructs the synthetic package with external, local, invalid and lazy edges. */
Owner make_package(bool swapped) {
    Owner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_NAME_COUNT; ++index) {
        std::uint32_t actual = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &actual, nullptr) == UASSET_OK);
        CHECK(actual == index);
    }

    /* Import 0: top-level package import (external). */
    add_import(package, 0, N_CORE, 0U);
    /* Import 1: object under import 0 (external). */
    add_import(package, -1, N_OBJECT, 1U);
    /* Import 2: import nested under export 0 (locally resolved). */
    add_import(package, 1, N_LOCAL_CHILD, 2U);
    /* Import 3: import under external import 1. */
    add_import(package, kExternalObjectRef, N_EXT_CHILD, 3U);

    std::vector<std::uint8_t> root_payload;
    root_payload.push_back(0U);
    put_object_tag(root_payload, N_EXT_REF, kExternalObjectRef, swapped);
    put_object_tag(root_payload, N_LOCAL_REF, kLocalChildRef, swapped);
    put_object_tag(root_payload, N_INVALID_REF, kInvalidPackageRef, swapped);
    put_object_tag(root_payload, N_NULL_REF, kNullPackageRef, swapped);
    put_soft_object_tag(root_payload, swapped);
    put_name(root_payload, N_NONE, swapped);
    const std::size_t root_script_end = root_payload.size();
    const std::vector<std::uint8_t> present_marker = expected_present_marker(swapped);
    root_payload.insert(root_payload.end(), present_marker.begin(), present_marker.end());
    root_payload.push_back(kTrailingByteA);
    root_payload.push_back(kTrailingByteB);
    add_export(package, kExternalObjectRef, 0, N_ROOT, root_payload, root_script_end, 0U);

    std::vector<std::uint8_t> absent_payload;
    const std::size_t absent_script_end = put_script_none(absent_payload, swapped);
    put_word(absent_payload, 0U, swapped); /* validated marker without GUID */
    add_export(package, kExternalObjectRef, 0, N_SUB, absent_payload, absent_script_end, 1U,
               kInvalidPackageRef);

    std::vector<std::uint8_t> broken_payload;
    const std::size_t broken_script_end = put_script_none(broken_payload, swapped);
    put_word(broken_payload, 2U, swapped); /* invalid archive boolean */
    add_export(package, kExternalObjectRef, 0, N_ASSET, broken_payload, broken_script_end, 2U);

    std::vector<std::uint8_t> invalid_payload;
    const std::size_t invalid_script_end = put_script_none(invalid_payload, swapped);
    put_word(invalid_payload, 0U, swapped);
    add_export(package, kInvalidPackageRef, kInvalidPackageRef, N_EXT_CHILD, invalid_payload,
               invalid_script_end, 3U);
    return package;
}

/** Verifies node, edge and lazy annotation diagnostics for one byte order. */
void test_diagnostics(bool swapped) {
    Owner package = make_package(swapped);
    if (!package) {
        return;
    }
    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK &&
          graph != nullptr);
    if (!graph) {
        return;
    }
    CHECK(uasset_object_graph_export_count(graph) == kExpectedExportCount);
    CHECK(uasset_object_graph_import_count(graph) == kExpectedImportCount);
    CHECK(uasset_object_graph_edge_count(graph) == kExpectedEdgeCount);

    uasset_object_graph_node_info node{};
    CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, nullptr) == UASSET_OK);
    CHECK(node.class_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);
    CHECK(node.super_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_NULL);
    CHECK(node.template_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_NULL);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_NULL);
    CHECK(node.object_path_resolved == 1U);
    CHECK(node.lazy_guid_state == UASSET_OBJECT_GRAPH_LAZY_GUID_PRESENT);
    CHECK(node.has_lazy_guid_marker == 1U && node.has_lazy_guid == 1U);
    CHECK(node.lazy_guid_marker_size == kExpectedLazyMarkerSize);
    CHECK(node.lazy_guid_words[0] == kGuidWord0 && node.lazy_guid_words[1] == kGuidWord1 &&
          node.lazy_guid_words[2] == kGuidWord2 && node.lazy_guid_words[3] == kGuidWord3);

    const std::uint8_t* marker_data = nullptr;
    std::size_t marker_size = 0U;
    CHECK(uasset_object_graph_get_export_lazy_guid_annotation(graph, 0U, &marker_data, &marker_size,
                                                          nullptr) == UASSET_OK);
    const std::vector<std::uint8_t> expected_marker = expected_present_marker(swapped);
    CHECK(marker_size == expected_marker.size() && marker_data != nullptr);
    if (marker_data != nullptr && marker_size == expected_marker.size()) {
        CHECK(std::memcmp(marker_data, expected_marker.data(), marker_size) == 0);
    }
    CHECK(node.lazy_guid_marker_offset + node.lazy_guid_marker_size == node.payload_size - 2U);

    CHECK(uasset_object_graph_get_export_node(graph, 1U, &node, nullptr) == UASSET_OK);
    CHECK(node.class_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);
    CHECK(node.super_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_NULL);
    CHECK(node.object_path_resolved == 1U);
    CHECK(node.lazy_guid_state == UASSET_OBJECT_GRAPH_LAZY_GUID_ABSENT);
    CHECK(node.has_lazy_guid_marker == 1U && node.has_lazy_guid == 0U);
    CHECK(node.lazy_guid_marker_size == kAbsentMarkerSize);
    marker_data = reinterpret_cast<const std::uint8_t*>(0x1234U);
    marker_size = 77U;
    CHECK(uasset_object_graph_get_export_lazy_guid_annotation(graph, 1U, &marker_data, &marker_size,
                                                          nullptr) == UASSET_OK);
    CHECK(marker_size == kAbsentMarkerSize && marker_data != nullptr);
    if (marker_data != nullptr && marker_size == kAbsentMarkerSize) {
        const std::uint8_t zeros[kAbsentMarkerSize] = {0U, 0U, 0U, 0U};
        CHECK(std::memcmp(marker_data, zeros, kAbsentMarkerSize) == 0);
    }

    CHECK(uasset_object_graph_get_export_node(graph, 2U, &node, nullptr) == UASSET_OK);
    CHECK(node.object_path_resolved == 1U);
    CHECK(node.class_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);
    CHECK(node.lazy_guid_state == UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE);
    CHECK(node.has_lazy_guid_marker == 0U && node.has_lazy_guid == 0U);
    CHECK(node.lazy_guid_marker_size == 0U && node.lazy_guid_marker_offset == 0U);
    marker_data = reinterpret_cast<const std::uint8_t*>(0x1234U);
    marker_size = 77U;
    CHECK(uasset_object_graph_get_export_lazy_guid_annotation(graph, 2U, &marker_data, &marker_size,
                                                          nullptr) == UASSET_OK);
    CHECK(marker_size == 0U && marker_data == nullptr);

    CHECK(uasset_object_graph_get_export_node(graph, 3U, &node, nullptr) == UASSET_OK);
    CHECK(node.class_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_INVALID);
    CHECK(node.outer_chain_cycle == 1U);
    CHECK(node.object_path_resolved == 0U);
    CHECK(node.lazy_guid_state == UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE);
    uasset_string path{};
    CHECK(uasset_object_graph_get_object_path(graph, 4, &path, nullptr) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    CHECK(path.data == nullptr);

    CHECK(uasset_object_graph_get_import_node(graph, 0U, &node, nullptr) == UASSET_OK);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_NULL);
    CHECK(node.object_path_resolved == 1U);
    CHECK(uasset_object_graph_get_import_node(graph, 1U, &node, nullptr) == UASSET_OK);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);
    CHECK(uasset_object_graph_get_import_node(graph, 2U, &node, nullptr) == UASSET_OK);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_LOCAL_EXPORT);
    CHECK(node.object_path_resolved == 1U);
    CHECK(uasset_object_graph_get_import_node(graph, 3U, &node, nullptr) == UASSET_OK);
    CHECK(node.outer_ref_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT);

    uasset_object_graph_edge_info edge{};
    CHECK(uasset_object_graph_get_edge(graph, 0U, &edge, nullptr) == UASSET_OK);
    CHECK(edge.kind == UASSET_OBJECT_GRAPH_REF_OBJECT &&
          edge.target_package_index == kExternalObjectRef &&
          edge.target_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT &&
          edge.target_is_valid == 1U);
    CHECK(uasset_object_graph_get_edge(graph, 1U, &edge, nullptr) == UASSET_OK);
    CHECK(edge.target_package_index == kLocalChildRef &&
          edge.target_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_LOCAL_IMPORT &&
          edge.target_is_valid == 1U);
    CHECK(uasset_object_graph_get_edge(graph, 2U, &edge, nullptr) == UASSET_OK);
    CHECK(edge.target_package_index == kInvalidPackageRef &&
          edge.target_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_INVALID &&
          edge.target_is_valid == 0U);
    CHECK(uasset_object_graph_get_edge(graph, 3U, &edge, nullptr) == UASSET_OK);
    CHECK(edge.target_package_index == 0 &&
          edge.target_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_NULL && edge.target_is_valid == 1U);
    CHECK(uasset_object_graph_get_edge(graph, 4U, &edge, nullptr) == UASSET_OK);
    CHECK(edge.kind == UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT && edge.target_package_index == 0 &&
          edge.target_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_SOFT_PATH &&
          edge.target_is_valid == 1U && edge.has_soft_path_table_index == 0U &&
          edge.has_soft_path_names == 1U &&
          edge.soft_package_name.index == static_cast<std::int32_t>(N_SOFT_PACKAGE) &&
          edge.soft_asset_name.index == static_cast<std::int32_t>(N_SOFT_ASSET));

    CHECK(uasset_object_graph_get_export_lazy_guid_annotation(graph, 99U, &marker_data, &marker_size,
                                                          nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_object_graph_get_export_lazy_guid_annotation(graph, 0U, nullptr, &marker_size,
                                                          nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_object_graph_release(graph);
}

} // namespace

int main() {
    test_diagnostics(false);
    test_diagnostics(true);
    return GFailures == 0U ? 0 : 1;
}
