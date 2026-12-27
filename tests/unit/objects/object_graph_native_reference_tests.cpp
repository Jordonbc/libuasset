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
constexpr std::int32_t kCoreFPropertiesVersion = 4;
constexpr std::uint32_t kWordCount = 4U;
constexpr std::uint32_t kDoubleWordCount = 8U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kZeroWord = 0U;
constexpr std::uint32_t kOneWord = 1U;
constexpr std::uint32_t kTwoWord = 2U;
constexpr std::uint32_t kBoolTrue = 1U;
constexpr std::uint32_t kClassFlagsValue = 0xABCDU;
constexpr std::uint32_t kStructFlagsValue = 0x12345678U;
constexpr std::uint32_t kInterfacePointerOffset = 8U;
constexpr std::uint32_t kEventGraphCallOffset = 5U;
constexpr std::uint32_t kCdoObjectFlag = 0x10U;
constexpr std::int32_t kImportObjectRef = -2;
constexpr std::int32_t kSelfExportRef = 1;
constexpr std::int32_t kCdoExportRef = 2;
constexpr std::uint32_t kNativePropertyOrdinal = UINT32_MAX;

const uasset_custom_version_key kCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_SCRIPT_STRUCT,
    N_FUNCTION,
    N_FIELD,
    N_REP_NOTIFY,
    N_FUNC_NAME,
    N_CONFIG_NAME,
    N_OBJECT_PROPERTY,
    N_CLASS_PROPERTY,
    N_FIELD_A,
    N_CDO,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {
    "None",     "/Script/CoreUObject", "Package",        "Class",         "Object",
    "Asset",    "ScriptStruct",        "Function",       "Field",         "RepNotify",
    "FuncName", "ConfigName",          "ObjectProperty", "ClassProperty", "FieldA",
    "CDO"};

void put_word(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kWordCount; ++index) {
        const std::uint32_t shift =
            (swapped ? kWordCount - kOneWord - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

void put_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> kBitsPerByte) & kByteMask));
        out.push_back(static_cast<std::uint8_t>(value & kByteMask));
    } else {
        out.push_back(static_cast<std::uint8_t>(value & kByteMask));
        out.push_back(static_cast<std::uint8_t>((value >> kBitsPerByte) & kByteMask));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kDoubleWordCount; ++index) {
        const std::uint32_t shift =
            (swapped ? kDoubleWordCount - kOneWord - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, kZeroWord, swapped);
}

void put_script_none(std::vector<std::uint8_t>& out, bool swapped) {
    out.push_back(0U);
    put_name(out, N_NONE, swapped);
}

void put_script_section(std::vector<std::uint8_t>& out, bool swapped, std::uint32_t buffer_size,
                        std::uint32_t serialized_size) {
    put_word(out, buffer_size, swapped);
    put_word(out, serialized_size, swapped);
}

void put_schema_class_field(std::vector<std::uint8_t>& out, bool swapped) {
    put_word(out, kOneWord, swapped); /* PropertyCount */
    put_name(out, N_CLASS_PROPERTY, swapped);
    put_name(out, N_FIELD_A, swapped);       /* NamePrivate */
    put_word(out, kZeroWord, swapped);       /* FlagsPrivateDummy */
    put_word(out, kZeroWord, swapped);       /* metadata presence */
    put_word(out, kOneWord, swapped);        /* ArrayDim */
    put_word(out, 4U, swapped);              /* ElementSize */
    put_u64(out, 0U, swapped);               /* PropertyFlags */
    put_u16(out, 0U, swapped);               /* DefaultRepIndex */
    put_name(out, N_REP_NOTIFY, swapped);    /* RepNotifyFunc */
    out.push_back(0U);                       /* BlueprintReplicationCondition */
    put_i32(out, kImportObjectRef, swapped); /* PropertyClass */
    put_i32(out, kSelfExportRef, swapped);   /* MetaClass */
}

PackageOwner make_package(const std::vector<std::uint8_t>& payload, std::uint32_t class_name,
                          std::int64_t script_end, bool exact_uclass, bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    CHECK(uasset_package_declare_custom_version(package.get(), kCoreKey, kCoreFPropertiesVersion,
                                                nullptr) == UASSET_OK);
    for (std::uint32_t index = 0U; index < N_NAME_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK);
        CHECK(added == index);
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 0U);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(class_name);
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 1U);

    uasset_export_info entry{};
    entry.class_index = exact_uclass ? 0 : kImportObjectRef;
    entry.object_name.index =
        exact_uclass ? static_cast<std::int32_t>(N_CLASS) : static_cast<std::int32_t>(N_ASSET);
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = exact_uclass ? 0 : script_end;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK &&
          export_index == 0U);
    return package;
}

void add_cdo_export(uasset_package* package, bool swapped) {
    std::vector<std::uint8_t> payload;
    put_script_none(payload, swapped);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    uasset_export_info entry{};
    entry.class_index = kSelfExportRef;
    entry.outer_index = 0;
    entry.object_name.index = static_cast<std::int32_t>(N_CDO);
    entry.first_export_dependency = -1;
    entry.object_flags = kCdoObjectFlag;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package, &entry, payload.data(), payload.size(), &export_index,
                                    nullptr) == UASSET_OK &&
          export_index == 1U);
}

std::uint32_t count_native_edges(const uasset_object_graph* graph, std::uint32_t native_field,
                                 std::int32_t target, std::uint32_t entry_index) {
    std::uint32_t count = 0U;
    const std::uint32_t total = uasset_object_graph_edge_count(graph);
    for (std::uint32_t index = 0U; index < total; ++index) {
        uasset_object_graph_edge_info edge{};
        if (uasset_object_graph_get_edge(graph, index, &edge, nullptr) != UASSET_OK) {
            continue;
        }
        if (edge.native_field == native_field && edge.target_package_index == target &&
            edge.native_entry_index == entry_index) {
            ++count;
        }
    }
    return count;
}

void check_native_edge_fields(const uasset_object_graph* graph) {
    const std::uint32_t total = uasset_object_graph_edge_count(graph);
    for (std::uint32_t index = 0U; index < total; ++index) {
        uasset_object_graph_edge_info edge{};
        CHECK(uasset_object_graph_get_edge(graph, index, &edge, nullptr) == UASSET_OK);
        CHECK(edge.struct_size == sizeof(edge));
        CHECK(edge.native_field != UASSET_OBJECT_GRAPH_NATIVE_FIELD_NONE);
        CHECK(edge.property_ordinal == kNativePropertyOrdinal);
        CHECK(edge.value_node_index == 0U);
        CHECK(edge.property_name.index == 0 && edge.property_name.number == 0);
        CHECK(edge.has_property_guid == 0U);
        CHECK(edge.soft_path_table_index == -1);
        CHECK(edge.target_is_valid == 1U);
    }
}

void test_native_struct(bool swapped) {
    std::vector<std::uint8_t> payload;
    put_script_none(payload, swapped);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_word(payload, kZeroWord, swapped);       /* lazy marker absent */
    put_i32(payload, kImportObjectRef, swapped); /* SuperStruct */
    put_word(payload, kTwoWord, swapped);        /* Children count */
    put_i32(payload, kImportObjectRef, swapped);
    put_i32(payload, kSelfExportRef, swapped);
    put_schema_class_field(payload, swapped);
    put_script_section(payload, swapped, 0U, 0U);
    put_word(payload, kStructFlagsValue, swapped);
    PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, script_end, false, swapped);
    if (!package) {
        return;
    }
    const std::uint8_t* before_data = nullptr;
    std::size_t before_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &before_data, &before_size,
                                            nullptr) == UASSET_OK);
    const std::vector<std::uint8_t> before(before_data, before_data + before_size);
    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK &&
          graph != nullptr);
    if (!graph) {
        return;
    }
    CHECK(uasset_object_graph_edge_count(graph) == 5U);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == 5U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT, kImportObjectRef,
                             0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CHILD, kImportObjectRef, 0U) ==
          1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CHILD, kSelfExportRef, 1U) ==
          1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_SCHEMA_OBJECT,
                             kImportObjectRef, 1U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_SCHEMA_SECONDARY_OBJECT,
                             kSelfExportRef, 1U) == 1U);
    check_native_edge_fields(graph);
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

void test_native_class(bool swapped) {
    std::vector<std::uint8_t> payload;
    put_word(payload, kZeroWord, swapped);       /* lazy marker absent */
    put_i32(payload, kImportObjectRef, swapped); /* SuperStruct */
    put_word(payload, kOneWord, swapped);        /* Children count */
    put_i32(payload, kSelfExportRef, swapped);
    put_word(payload, kZeroWord, swapped); /* schema PropertyCount 0 */
    put_script_section(payload, swapped, 0U, 0U);
    put_word(payload, kOneWord, swapped); /* FuncMap count */
    put_name(payload, N_FUNC_NAME, swapped);
    put_i32(payload, kSelfExportRef, swapped);
    put_word(payload, kClassFlagsValue, swapped);
    put_i32(payload, kImportObjectRef, swapped); /* ClassWithin */
    put_name(payload, N_CONFIG_NAME, swapped);
    put_word(payload, kOneWord, swapped); /* Interfaces count */
    put_i32(payload, kImportObjectRef, swapped);
    put_i32(payload, static_cast<std::int32_t>(kInterfacePointerOffset), swapped);
    put_word(payload, kBoolTrue, swapped);
    put_i32(payload, kSelfExportRef, swapped); /* ClassGeneratedBy */
    put_word(payload, kZeroWord, swapped);     /* bDeprecatedForceScriptOrder */
    put_name(payload, N_NONE, swapped);
    put_word(payload, kZeroWord, swapped); /* bCooked */
    put_i32(payload, kCdoExportRef, swapped);
    PackageOwner package = make_package(payload, N_OBJECT, 0, true, swapped);
    if (!package) {
        return;
    }
    add_cdo_export(package.get(), swapped);
    const std::uint8_t* before_data = nullptr;
    std::size_t before_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &before_data, &before_size,
                                            nullptr) == UASSET_OK);
    const std::vector<std::uint8_t> before(before_data, before_data + before_size);
    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK &&
          graph != nullptr);
    if (!graph) {
        return;
    }
    CHECK(uasset_object_graph_edge_count(graph) == 7U);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == 7U);
    CHECK(uasset_object_graph_export_edge_count(graph, 1U) == 0U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT, kImportObjectRef,
                             0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CHILD, kSelfExportRef, 0U) ==
          1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_FUNC_MAP_FUNCTION,
                             kSelfExportRef, 0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_WITHIN, kImportObjectRef,
                             0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_INTERFACE_CLASS,
                             kImportObjectRef, 0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_GENERATED_BY,
                             kSelfExportRef, 0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_DEFAULT_OBJECT,
                             kCdoExportRef, 0U) == 1U);
    check_native_edge_fields(graph);
    std::uint32_t cdo_index = 0U;
    std::uint8_t found = 0U;
    CHECK(uasset_object_graph_find_class_default_object(graph, kSelfExportRef, &cdo_index, &found,
                                                        nullptr) == UASSET_OK &&
          found == 1U && cdo_index == 1U);
    std::int32_t cdo_class = 0;
    found = 0U;
    CHECK(uasset_object_graph_get_default_object_class(graph, 1U, &cdo_class, &found, nullptr) ==
              UASSET_OK &&
          found == 1U && cdo_class == kSelfExportRef);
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

void test_native_function(bool swapped) {
    std::vector<std::uint8_t> payload;
    put_script_none(payload, swapped);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put_word(payload, kZeroWord, swapped);       /* lazy marker absent */
    put_i32(payload, kImportObjectRef, swapped); /* SuperStruct */
    put_word(payload, kZeroWord, swapped);       /* Children count */
    put_word(payload, kZeroWord, swapped);       /* schema PropertyCount 0 */
    put_script_section(payload, swapped, 0U, 0U);
    put_word(payload, kZeroWord, swapped);       /* FunctionFlags */
    put_i32(payload, kImportObjectRef, swapped); /* EventGraphFunction */
    put_i32(payload, static_cast<std::int32_t>(kEventGraphCallOffset), swapped);
    PackageOwner package = make_package(payload, N_FUNCTION, script_end, false, swapped);
    if (!package) {
        return;
    }
    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK &&
          graph != nullptr);
    if (!graph) {
        return;
    }
    CHECK(uasset_object_graph_edge_count(graph) == 2U);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == 2U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT, kImportObjectRef,
                             0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_EVENT_GRAPH_FUNCTION,
                             kImportObjectRef, 0U) == 1U);
    check_native_edge_fields(graph);
    uasset_object_graph_release(graph);
}

} // namespace

int main() {
    test_native_struct(false);
    test_native_struct(true);
    test_native_class(false);
    test_native_class(true);
    test_native_function(false);
    test_native_function(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.object_graph_native_reference\n");
        return 0;
    }
    std::fprintf(stderr, "%d object graph native reference check(s) failed\n", GFailures);
    return 1;
}
