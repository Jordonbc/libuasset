// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kUe5Version = 1018;
constexpr std::int32_t kFortniteMainVersion = 40;
constexpr std::uint32_t kWordCount = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kZeroWord = 0U;
constexpr std::uint32_t kOneWord = 1U;
constexpr std::uint32_t kTwoWord = 2U;

constexpr std::int32_t kImportObjectRef = -2;
constexpr std::int32_t kImportFieldRef = -3;
constexpr std::int32_t kSelfExportRef = 1;
constexpr std::uint32_t kExpectedEdgeCount = 13U;
constexpr std::uint32_t kDelegateEntryCount = 2U;
constexpr std::uint32_t kNoPropertyOrdinal = UINT32_MAX;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_FIELD,
    N_VALUE,
    N_INT_PROPERTY,
    N_OBJECT_PROPERTY,
    N_CLASS_PROPERTY,
    N_INTERFACE_PROPERTY,
    N_WEAK_OBJECT_PROPERTY,
    N_LAZY_OBJECT_PROPERTY,
    N_SOFT_OBJECT_PROPERTY,
    N_SOFT_CLASS_PROPERTY,
    N_ARRAY_PROPERTY,
    N_SET_PROPERTY,
    N_MAP_PROPERTY,
    N_OPTIONAL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_DELEGATE_PROPERTY,
    N_MULTICAST_INLINE_DELEGATE_PROPERTY,
    N_FIELDPATH_PROPERTY,
    N_NAME_PROPERTY,
    N_MYSTRUCT,
    N_MYGAME,
    N_SOFT_PACKAGE,
    N_SOFT_ASSET,
    N_FUNC_NAME,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",
                                          "/Script/CoreUObject",
                                          "Package",
                                          "Class",
                                          "Object",
                                          "Asset",
                                          "Field",
                                          "Value",
                                          "IntProperty",
                                          "ObjectProperty",
                                          "ClassProperty",
                                          "InterfaceProperty",
                                          "WeakObjectProperty",
                                          "LazyObjectProperty",
                                          "SoftObjectProperty",
                                          "SoftClassProperty",
                                          "ArrayProperty",
                                          "SetProperty",
                                          "MapProperty",
                                          "OptionalProperty",
                                          "StructProperty",
                                          "DelegateProperty",
                                          "MulticastInlineDelegateProperty",
                                          "FieldPathProperty",
                                          "NameProperty",
                                          "MyStruct",
                                          "MyGame",
                                          "SoftPkg",
                                          "SoftAsset",
                                          "FuncName"};

constexpr uasset_custom_version_key kFortniteMainKey{0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                     0x0DEAC7D6U};

struct TypeNode {
    std::uint32_t name = N_NONE;
    std::vector<TypeNode> children;
};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kWordCount; ++index) {
        const std::uint32_t shift =
            (swapped ? kWordCount - kOneWord - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

void put_ref(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, kZeroWord, swapped);
}

void put_type_node(std::vector<std::uint8_t>& out, const TypeNode& node, bool swapped) {
    put_name(out, node.name, swapped);
    put_word(out, static_cast<std::uint32_t>(node.children.size()), swapped);
    for (const TypeNode& child : node.children) {
        put_type_node(out, child, swapped);
    }
}

TypeNode leaf(std::uint32_t name) {
    TypeNode node;
    node.name = name;
    return node;
}

TypeNode unary(std::uint32_t name, std::uint32_t child) {
    TypeNode node;
    node.name = name;
    node.children.push_back(leaf(child));
    return node;
}

TypeNode map_type(std::uint32_t key, std::uint32_t value) {
    TypeNode node;
    node.name = N_MAP_PROPERTY;
    node.children.push_back(leaf(key));
    node.children.push_back(leaf(value));
    return node;
}

TypeNode struct_type() {
    TypeNode node;
    node.name = N_STRUCT_PROPERTY;
    TypeNode identity;
    identity.name = N_MYSTRUCT;
    identity.children.push_back(leaf(N_MYGAME));
    node.children.push_back(std::move(identity));
    return node;
}

void put_tag(std::vector<std::uint8_t>& out, bool swapped, std::uint32_t property_name,
             const TypeNode& type, const std::vector<std::uint8_t>& value) {
    put_name(out, property_name, swapped);
    put_type_node(out, type, swapped);
    put_word(out, static_cast<std::uint32_t>(value.size()), swapped);
    out.push_back(0U);
    out.insert(out.end(), value.begin(), value.end());
}

void put_terminator(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_NONE, swapped);
}

void put_inline_soft_path(std::vector<std::uint8_t>& out, bool swapped) {
    put_name(out, N_SOFT_PACKAGE, swapped);
    put_name(out, N_SOFT_ASSET, swapped);
    put_word(out, kZeroWord, swapped);
}

void put_delegate(std::vector<std::uint8_t>& out, bool swapped, std::int32_t object_ref) {
    put_ref(out, object_ref, swapped);
    put_name(out, N_FUNC_NAME, swapped);
}

PackageOwner make_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_NAME_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK);
        CHECK(added == index);
    }
    CHECK(uasset_package_declare_custom_version(package.get(), kFortniteMainKey,
                                                kFortniteMainVersion, nullptr) == UASSET_OK);

    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    import.outer_index = 0;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 0U);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 1U);
    import.object_name.index = static_cast<std::int32_t>(N_FIELD);
    import.outer_index = kImportObjectRef;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 2U);

    std::vector<std::uint8_t> payload;
    payload.push_back(0U);
    {
        std::vector<std::uint8_t> value;
        put_word(value, kTwoWord, swapped);
        put_ref(value, kImportObjectRef, swapped);
        put_ref(value, kSelfExportRef, swapped);
        put_tag(payload, swapped, N_FIELD, unary(N_ARRAY_PROPERTY, N_OBJECT_PROPERTY), value);
    }
    {
        std::vector<std::uint8_t> value;
        put_word(value, kZeroWord, swapped);
        put_word(value, kOneWord, swapped);
        put_ref(value, kImportFieldRef, swapped);
        put_tag(payload, swapped, N_FIELD, unary(N_SET_PROPERTY, N_INTERFACE_PROPERTY), value);
    }
    {
        std::vector<std::uint8_t> value;
        put_word(value, kZeroWord, swapped);
        put_word(value, kOneWord, swapped);
        put_name(value, N_FIELD, swapped);
        put_ref(value, kImportObjectRef, swapped);
        put_tag(payload, swapped, N_FIELD, map_type(N_NAME_PROPERTY, N_WEAK_OBJECT_PROPERTY),
                value);
    }
    {
        std::vector<std::uint8_t> value;
        put_word(value, kOneWord, swapped);
        put_ref(value, kSelfExportRef, swapped);
        put_tag(payload, swapped, N_FIELD, unary(N_OPTIONAL_PROPERTY, N_LAZY_OBJECT_PROPERTY),
                value);
    }
    {
        std::vector<std::uint8_t> value;
        {
            std::vector<std::uint8_t> field_value;
            put_ref(field_value, kImportFieldRef, swapped);
            put_tag(value, swapped, N_FIELD, leaf(N_CLASS_PROPERTY), field_value);
        }
        {
            std::vector<std::uint8_t> field_value;
            put_inline_soft_path(field_value, swapped);
            put_tag(value, swapped, N_FIELD, leaf(N_SOFT_OBJECT_PROPERTY), field_value);
        }
        {
            std::vector<std::uint8_t> field_value;
            put_inline_soft_path(field_value, swapped);
            put_tag(value, swapped, N_FIELD, leaf(N_SOFT_CLASS_PROPERTY), field_value);
        }
        {
            std::vector<std::uint8_t> field_value;
            put_delegate(field_value, swapped, kImportObjectRef);
            put_tag(value, swapped, N_FIELD, leaf(N_DELEGATE_PROPERTY), field_value);
        }
        {
            std::vector<std::uint8_t> field_value;
            put_word(field_value, kDelegateEntryCount, swapped);
            put_delegate(field_value, swapped, kImportObjectRef);
            put_delegate(field_value, swapped, kSelfExportRef);
            put_tag(value, swapped, N_FIELD, leaf(N_MULTICAST_INLINE_DELEGATE_PROPERTY),
                    field_value);
        }
        {
            std::vector<std::uint8_t> field_value;
            put_word(field_value, kOneWord, swapped);
            put_name(field_value, N_FIELD, swapped);
            put_ref(field_value, kImportObjectRef, swapped);
            put_tag(value, swapped, N_FIELD, leaf(N_FIELDPATH_PROPERTY), field_value);
        }
        {
            std::vector<std::uint8_t> field_value;
            put_word(field_value, kOneWord, swapped);
            put_ref(field_value, kImportFieldRef, swapped);
            put_tag(value, swapped, N_FIELD, unary(N_ARRAY_PROPERTY, N_CLASS_PROPERTY),
                    field_value);
        }
        put_terminator(value, swapped);
        put_tag(payload, swapped, N_FIELD, struct_type(), value);
    }
    put_terminator(payload, swapped);
    const std::size_t script_end = payload.size();
    put_word(payload, kZeroWord, swapped); /* lazy GUID marker absent */

    uasset_export_info entry{};
    entry.class_index = kImportObjectRef;
    entry.outer_index = 0;
    entry.object_name.index = static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK &&
          export_index == 0U);
    return package;
}

std::uint32_t count_edges(const uasset_object_graph* graph, std::uint32_t kind, std::int32_t target,
                          std::uint32_t property_ordinal) {
    std::uint32_t count = 0U;
    const std::uint32_t total = uasset_object_graph_edge_count(graph);
    for (std::uint32_t index = 0U; index < total; ++index) {
        uasset_object_graph_edge_info edge{};
        if (uasset_object_graph_get_edge(graph, index, &edge, nullptr) != UASSET_OK) {
            continue;
        }
        if (edge.kind == kind && edge.target_package_index == target &&
            edge.property_ordinal == property_ordinal) {
            ++count;
        }
    }
    return count;
}

void test_nested_references(bool swapped) {
    PackageOwner package = make_package(swapped);
    if (!package) {
        return;
    }
    const std::uint8_t* before_data = nullptr;
    std::size_t before_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &before_data, &before_size,
                                            nullptr) == UASSET_OK &&
          before_data != nullptr && before_size > 0U);
    const std::vector<std::uint8_t> before(before_data, before_data + before_size);

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK &&
          graph != nullptr);
    if (!graph) {
        return;
    }
    CHECK(uasset_object_graph_edge_count(graph) == kExpectedEdgeCount);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == kExpectedEdgeCount);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_OBJECT, kImportObjectRef, 0U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_OBJECT, kSelfExportRef, 0U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_INTERFACE, kImportFieldRef, 1U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_WEAK_OBJECT, kImportObjectRef, 2U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_LAZY_OBJECT, kSelfExportRef, 3U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_CLASS, kImportFieldRef, 4U) == 2U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT, 0, 4U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_SOFT_CLASS, 0, 4U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_DELEGATE, kImportObjectRef, 4U) == 2U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_DELEGATE, kSelfExportRef, 4U) == 1U);
    CHECK(count_edges(graph, UASSET_OBJECT_GRAPH_REF_FIELD_PATH_OWNER, kImportObjectRef, 4U) == 1U);

    std::uint32_t nested_edges = 0U;
    for (std::uint32_t index = 0U; index < uasset_object_graph_edge_count(graph); ++index) {
        uasset_object_graph_edge_info edge{};
        CHECK(uasset_object_graph_get_edge(graph, index, &edge, nullptr) == UASSET_OK);
        CHECK(edge.struct_size == sizeof(edge));
        CHECK(edge.source_export_index == 0U);
        CHECK(edge.native_field == UASSET_OBJECT_GRAPH_NATIVE_FIELD_NONE);
        CHECK(edge.native_entry_index == 0U);
        CHECK(edge.property_ordinal != kNoPropertyOrdinal);
        if (edge.value_node_index > 0U) {
            ++nested_edges;
        }
        if (edge.kind == UASSET_OBJECT_GRAPH_REF_SOFT_OBJECT ||
            edge.kind == UASSET_OBJECT_GRAPH_REF_SOFT_CLASS) {
            CHECK(edge.target_resolution == UASSET_OBJECT_GRAPH_RESOLUTION_SOFT_PATH &&
                  edge.target_is_valid == 1U && edge.has_soft_path_names == 1U &&
                  edge.soft_package_name.index == static_cast<std::int32_t>(N_SOFT_PACKAGE) &&
                  edge.soft_asset_name.index == static_cast<std::int32_t>(N_SOFT_ASSET));
            uasset_string path{};
            CHECK(uasset_object_graph_get_edge_reference_path(graph, index, &path, nullptr) ==
                  UASSET_OK);
            CHECK(path.data != nullptr &&
                  std::string(path.data, path.length) == "SoftPkg.SoftAsset");
            uasset_string_release(&path);
        }
    }
    CHECK(nested_edges == kExpectedEdgeCount);

    const std::uint8_t* after_data = nullptr;
    std::size_t after_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &after_data, &after_size, nullptr) ==
              UASSET_OK &&
          after_size == before.size());
    if (after_data != nullptr && after_size == before.size()) {
        CHECK(std::memcmp(after_data, before.data(), before.size()) == 0);
    }
    uasset_object_graph_release(graph);
}

} // namespace

int main() {
    test_nested_references(false);
    test_nested_references(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.object_graph_nested_reference\n");
        return 0;
    }
    std::fprintf(stderr, "%d object graph nested reference check(s) failed\n", GFailures);
    return 1;
}
