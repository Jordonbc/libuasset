// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
unsigned Failures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++Failures;                                                                            \
        }                                                                                          \
    } while (false)

void word(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::size_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

void name(std::vector<std::uint8_t>& out, std::uint32_t index) {
    word(out, index);
    word(out, 0U);
}

void tag(std::vector<std::uint8_t>& out, std::uint32_t prop, std::uint32_t type,
         std::uint32_t value) {
    name(out, prop);
    name(out, type);
    word(out, 0U);
    word(out, 4U);
    out.push_back(0U);
    word(out, value);
}

void test_table_indexed_soft_edges() {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (!p)
        return;
    p->package.summary.versions.ue5 = 1018;
    p->package.summary.byte_swapped = false;
    p->package.byte_swapped = false;
    const char* names[] = {"None",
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
    std::uint32_t index = 0U;
    for (const char* text : names) {
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    }
    constexpr std::uint32_t N_OBJ_PROP = 6U;
    constexpr std::uint32_t N_CLASS_PROP = 7U;
    constexpr std::uint32_t N_OBJ_TYPE = 8U;
    constexpr std::uint32_t N_CLASS_TYPE = 9U;
    constexpr std::uint32_t N_TABLE_PKG = 10U;
    constexpr std::uint32_t N_TABLE_ASSET = 11U;
    constexpr std::uint32_t N_LEGACY_PATH = 12U;

    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    CHECK(uasset_package_add_import(p.get(), &import, &index, nullptr) == UASSET_OK);

    libuasset::SoftObjectPath modern;
    modern.variant = libuasset::SoftObjectPath::Variant::modern_direct;
    modern.package_name = {static_cast<std::int32_t>(N_TABLE_PKG), 0};
    modern.asset_name = {static_cast<std::int32_t>(N_TABLE_ASSET), 0};
    modern.sub_path.bytes = "Sub";
    libuasset::SoftObjectPath legacy;
    legacy.variant = libuasset::SoftObjectPath::Variant::legacy_fname_fstring;
    legacy.legacy_asset_path = {static_cast<std::int32_t>(N_LEGACY_PATH), 0};
    legacy.legacy_sub_path = libuasset::FString::from_ascii("LegacySub");
    p->package.soft_object_paths.entries.push_back(modern);
    p->package.soft_object_paths.entries.push_back(legacy);
    p->package.summary.soft_object_paths_count = 2;

    std::vector<std::uint8_t> payload{0U};
    tag(payload, N_OBJ_PROP, N_OBJ_TYPE, 0U);
    tag(payload, N_CLASS_PROP, N_CLASS_TYPE, 1U);
    name(payload, 0U);
    const std::size_t script_end = payload.size();
    word(payload, 0U); /* lazy marker absent */
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    CHECK(uasset_package_add_export(p.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK &&
          index == 0U);

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(p.get(), &graph, nullptr) == UASSET_OK &&
          graph != nullptr);
    if (!graph)
        return;
    CHECK(uasset_object_graph_edge_count(graph) == 2U);
    uasset_object_graph_edge_info edge{};
    CHECK(uasset_object_graph_get_edge(graph, 0U, &edge, nullptr) == UASSET_OK &&
          edge.kind == UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT && edge.target_package_index == 0 &&
          edge.target_is_valid == 1U && edge.soft_path_table_index == 0 &&
          edge.has_soft_path_table_index == 1U && edge.has_soft_path_names == 1U &&
          edge.soft_package_name.index == static_cast<std::int32_t>(N_TABLE_PKG) &&
          edge.soft_asset_name.index == static_cast<std::int32_t>(N_TABLE_ASSET));
    uasset_string text{};
    CHECK(uasset_object_graph_get_edge_reference_path(graph, 0U, &text, nullptr) == UASSET_OK &&
          text.length == std::strlen("/Game/TablePkg.TableAsset:Sub") &&
          std::memcmp(text.data, "/Game/TablePkg.TableAsset:Sub", text.length) == 0);
    uasset_string_release(&text);
    edge = {};
    CHECK(uasset_object_graph_get_export_edge(graph, 0U, 1U, &edge, nullptr) == UASSET_OK &&
          edge.kind == UASSET_OBJECT_GRAPH_REF_SOFT_CLASS && edge.target_package_index == 0 &&
          edge.target_is_valid == 1U && edge.soft_path_table_index == 1 &&
          edge.has_soft_path_table_index == 1U && edge.has_soft_path_names == 0U);
    text = {};
    CHECK(uasset_object_graph_get_export_edge_reference_path(graph, 0U, 1U, &text, nullptr) ==
              UASSET_OK &&
          text.length == std::strlen("LegacyPath:LegacySub") &&
          std::memcmp(text.data, "LegacyPath:LegacySub", text.length) == 0);
    uasset_string_release(&text);
    uasset_object_graph_release(graph);
}
} // namespace

int main() {
    test_table_indexed_soft_edges();
    return Failures == 0U ? 0 : 1;
}
