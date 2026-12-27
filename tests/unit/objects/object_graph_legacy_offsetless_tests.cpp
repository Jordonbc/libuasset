// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/objects/object_payload.h>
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

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::int32_t kUe4Version = 522;
constexpr std::int32_t kUe5VersionStart = 1000;
constexpr std::int32_t kUe5VersionEnd = 1009;
constexpr std::int32_t kUe5VersionOffsetBearing = 1018;
constexpr std::uint32_t kWordCount = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kZeroWord = 0U;
constexpr std::int32_t kLegacyReferenceSize = 4;
constexpr std::int32_t kClassFlagsValue = 0xABCD;
constexpr std::int32_t kInterfacePointerOffset = 8;
constexpr std::uint32_t kCdoObjectFlag = 0x00000010U;
constexpr std::uint32_t kNativePropertyOrdinal = UINT32_MAX;
constexpr std::uint32_t kGuidWord0 = 0x11223344U;
constexpr std::uint32_t kGuidWord1 = 0x55667788U;
constexpr std::uint32_t kGuidWord2 = 0x99AABBCCU;
constexpr std::uint32_t kGuidWord3 = 0xDDEEFF00U;
constexpr std::uint32_t kAbsentMarkerSize = 4U;
constexpr std::uint32_t kPresentMarkerSize = 20U;
constexpr std::int32_t kObjectImportRef = -2;
constexpr std::int32_t kFunctionImportRef = -3;
constexpr std::int32_t kSelfExportRef = 1;

enum NameIndex : std::uint32_t {
    N_NONE = 0U,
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
    N_ROOT,
    N_PROP_OBJECT,
    N_PROP_CLASS,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",           "/Script/CoreUObject",
                                          "Package",        "Class",
                                          "Object",         "Asset",
                                          "ScriptStruct",   "Function",
                                          "Field",          "RepNotify",
                                          "FuncName",       "ConfigName",
                                          "ObjectProperty", "ClassProperty",
                                          "FieldA",         "CDO",
                                          "Root",           "PropObject",
                                          "PropClass"};

struct ExportSpec {
    std::int32_t class_index = 0;
    std::uint32_t object_name = N_ASSET;
    std::int32_t outer_index = 0;
    std::uint32_t object_flags = 0U;
    std::int64_t script_start = 0;
    std::int64_t script_end = 0;
    Bytes payload;
};

/** Appends one 32-bit word in the selected package byte order. */
void put_word(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kWordCount; ++index) {
        const std::uint32_t shift = (swapped ? kWordCount - 1U - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

/** Appends one signed 32-bit word in the selected package byte order. */
void put_i32(Bytes& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

/** Appends one FName reference with number zero. */
void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, kZeroWord, swapped);
}

/** Appends one legacy tagged property carrying a four-byte package reference. */
void put_legacy_reference_tag(Bytes& out, std::uint32_t property_name, std::uint32_t property_type,
                              std::int32_t target, bool swapped) {
    put_name(out, property_name, swapped);
    put_name(out, property_type, swapped);
    put_i32(out, kLegacyReferenceSize, swapped);
    put_i32(out, 0, swapped); /* ArrayIndex */
    out.push_back(0U);        /* HasPropertyGuid */
    put_i32(out, target, swapped);
}

/** Appends one modern tagged property carrying a four-byte package reference. */
void put_modern_reference_tag(Bytes& out, std::uint32_t property_name, std::uint32_t property_type,
                              std::int32_t target, bool swapped) {
    put_name(out, property_name, swapped);
    put_name(out, property_type, swapped);
    put_i32(out, 0, swapped); /* Type tree inner count */
    put_i32(out, kLegacyReferenceSize, swapped);
    out.push_back(0U); /* Flags */
    put_i32(out, target, swapped);
}

/** Appends a lazy-object GUID marker in the selected byte order. */
void put_marker(Bytes& out, bool with_guid, bool swapped) {
    put_i32(out, with_guid ? 1 : 0, swapped);
    if (!with_guid) {
        return;
    }
    put_word(out, kGuidWord0, swapped);
    put_word(out, kGuidWord1, swapped);
    put_word(out, kGuidWord2, swapped);
    put_word(out, kGuidWord3, swapped);
}

/** Serializes a package and reopens it through the public loader. */
bool save_and_reopen(uasset_package* source, PackageOwner& out_package) {
    uasset_error error{};
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    if (uasset_package_write_memory(source, nullptr, &data, &size, &error) != UASSET_OK) {
        std::fprintf(stderr, "write: %s\n", error.message);
        return false;
    }
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> holder(
        data, uasset_buffer_release);
    uasset_error open_error{};
    uasset_package* opened = uasset_package_open_memory(data, size, nullptr, &open_error);
    if (opened == nullptr) {
        std::fprintf(stderr, "open: %s\n", open_error.message);
        return false;
    }
    out_package.reset(opened);
    return true;
}

/** Builds a package with fixed imports and caller-supplied exports. */
PackageOwner make_test_package(std::int32_t ue5, bool swapped,
                               const std::vector<ExportSpec>& exports) {
    PackageOwner source(uasset_package_create(nullptr), uasset_package_release);
    CHECK(source != nullptr);
    if (!source) {
        return source;
    }
    source->package.summary.versions.ue4 = kUe4Version;
    source->package.summary.versions.ue5 = ue5;
    source->package.summary.byte_swapped = swapped;
    source->package.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_NAME_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(source.get(), GNames[index], &added, nullptr) == UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package.index = static_cast<std::int32_t>(N_CORE);
    import.class_name.index = static_cast<std::int32_t>(N_PACKAGE);
    import.object_name.index = static_cast<std::int32_t>(N_CORE);
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(source.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 0U);
    import.class_name.index = static_cast<std::int32_t>(N_CLASS);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(N_OBJECT);
    CHECK(uasset_package_add_import(source.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 1U);
    import.object_name.index = static_cast<std::int32_t>(N_FUNCTION);
    CHECK(uasset_package_add_import(source.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 2U);
    for (std::size_t index = 0U; index < exports.size(); ++index) {
        const ExportSpec& spec = exports[index];
        uasset_export_info entry{};
        entry.class_index = spec.class_index;
        entry.outer_index = spec.outer_index;
        entry.object_name.index = static_cast<std::int32_t>(spec.object_name);
        entry.first_export_dependency = -1;
        entry.object_flags = spec.object_flags;
        entry.script_serialization_start_offset = spec.script_start;
        entry.script_serialization_end_offset = spec.script_end;
        std::uint32_t export_index = 0U;
        CHECK(uasset_package_add_export(source.get(), &entry, spec.payload.data(),
                                        spec.payload.size(), &export_index, nullptr) == UASSET_OK &&
              export_index == index);
    }
    PackageOwner package(nullptr, uasset_package_release);
    if (!save_and_reopen(source.get(), package)) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

/** Counts native edges matching field, target and entry index. */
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

/** Verifies extracted edges for the proven legacy exact Object whole-payload stream. */
void test_legacy_object_edges(std::int32_t ue5, bool swapped) {
    Bytes payload;
    put_legacy_reference_tag(payload, N_PROP_OBJECT, N_OBJECT_PROPERTY, kObjectImportRef, swapped);
    put_legacy_reference_tag(payload, N_PROP_CLASS, N_CLASS_PROPERTY, kFunctionImportRef, swapped);
    put_name(payload, N_NONE, swapped);
    const std::size_t script_size = payload.size();
    const bool with_guid = swapped;
    put_marker(payload, with_guid, swapped);
    const std::size_t payload_size = payload.size();

    ExportSpec spec;
    spec.class_index = kObjectImportRef;
    spec.object_name = N_ROOT;
    spec.payload = payload;
    std::vector<ExportSpec> exports;
    exports.push_back(spec);
    PackageOwner package = make_test_package(ue5, swapped, exports);
    if (!package) {
        return;
    }

    uasset_object_payload* decoded = nullptr;
    uasset_error error{};
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &decoded, &error) == UASSET_OK &&
          decoded != nullptr);
    if (decoded != nullptr) {
        uasset_object_payload_info info{};
        CHECK(uasset_object_payload_get_info(decoded, &info, &error) == UASSET_OK);
        CHECK(info.family == UASSET_OBJECT_PAYLOAD_OBJECT && info.has_script_block == 1U &&
              info.script_offset == 0U && info.script_size == script_size &&
              info.prefix_size == 0U && info.marker_offset == script_size &&
              info.marker_size == (with_guid ? kPresentMarkerSize : kAbsentMarkerSize) &&
              info.native_tail_offset == payload_size && info.native_tail_size == 0U);
        uasset_object_payload_release(decoded);
    }

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
          graph != nullptr);
    if (graph == nullptr) {
        return;
    }
    CHECK(uasset_object_graph_export_count(graph) == 1U);
    CHECK(uasset_object_graph_import_count(graph) == 3U);
    CHECK(uasset_object_graph_edge_count(graph) == 2U);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == 2U);

    uasset_object_graph_node_info node{};
    CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
    CHECK(node.script_scanned == 1U);
    CHECK(node.lazy_guid_state ==
          (with_guid ? static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_PRESENT)
                     : static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_ABSENT)));
    CHECK(node.has_lazy_guid_marker == 1U);
    CHECK(node.has_lazy_guid == (with_guid ? 1U : 0U));
    CHECK(node.lazy_guid_marker_offset == script_size);
    CHECK(node.lazy_guid_marker_size == (with_guid ? kPresentMarkerSize : kAbsentMarkerSize));
    if (with_guid) {
        CHECK(node.lazy_guid_words[0] == kGuidWord0 && node.lazy_guid_words[1] == kGuidWord1 &&
              node.lazy_guid_words[2] == kGuidWord2 && node.lazy_guid_words[3] == kGuidWord3);
    }

    uasset_object_graph_edge_info edge{};
    CHECK(uasset_object_graph_get_export_edge(graph, 0U, 0U, &edge, &error) == UASSET_OK);
    CHECK(edge.kind == UASSET_OBJECT_GRAPH_REF_OBJECT && edge.property_ordinal == 0U &&
          edge.value_node_index == 0U && edge.target_package_index == kObjectImportRef &&
          edge.target_is_valid == 1U &&
          edge.target_resolution ==
              static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT) &&
          edge.property_name.index == static_cast<std::int32_t>(N_PROP_OBJECT) &&
          edge.native_field == UASSET_OBJECT_GRAPH_NATIVE_FIELD_NONE);
    CHECK(uasset_object_graph_get_export_edge(graph, 0U, 1U, &edge, &error) == UASSET_OK);
    CHECK(edge.kind == UASSET_OBJECT_GRAPH_REF_CLASS && edge.property_ordinal == 1U &&
          edge.target_package_index == kFunctionImportRef && edge.target_is_valid == 1U &&
          edge.target_resolution ==
              static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_RESOLUTION_EXTERNAL_IMPORT) &&
          edge.property_name.index == static_cast<std::int32_t>(N_PROP_CLASS));

    uasset_object_payload_info boundaries{};
    std::uint8_t found = 0U;
    CHECK(uasset_object_graph_get_export_payload_boundaries(graph, 0U, &boundaries, &found,
                                                            &error) == UASSET_OK);
    CHECK(found == 1U && boundaries.family == UASSET_OBJECT_PAYLOAD_OBJECT &&
          boundaries.has_script_block == 1U && boundaries.script_offset == 0U &&
          boundaries.script_size == script_size && boundaries.marker_offset == script_size &&
          boundaries.native_tail_size == 0U);

    uasset_object_graph_build_options options{};
    options.struct_size = sizeof(options);
    options.duplicate_archive = 1U;
    uasset_object_graph* duplicate = nullptr;
    CHECK(uasset_package_build_object_graph_with_options(package.get(), &options, &duplicate,
                                                         &error) == UASSET_OK &&
          duplicate != nullptr);
    if (duplicate != nullptr) {
        CHECK(uasset_object_graph_edge_count(duplicate) == 2U);
        CHECK(uasset_object_graph_export_edge_count(duplicate, 0U) == 2U);
        uasset_object_graph_release(duplicate);
    }

    const std::uint8_t* after_data = nullptr;
    std::size_t after_size = 0U;
    CHECK(uasset_package_get_export_payload(package.get(), 0U, &after_data, &after_size, &error) ==
              UASSET_OK &&
          after_size == payload.size());
    if (after_data != nullptr && after_size == payload.size()) {
        CHECK(std::memcmp(after_data, payload.data(), payload.size()) == 0);
    }
    uasset_object_graph_release(graph);
}

/** Verifies native edges decoded from the proven legacy exact UClass marker frame. */
void test_legacy_exact_uclass(bool swapped) {
    Bytes payload;
    const bool with_guid = swapped;
    put_marker(payload, with_guid, swapped);
    const std::size_t marker_size = payload.size();
    put_i32(payload, kObjectImportRef, swapped); /* SuperStruct */
    put_i32(payload, 1, swapped);                /* Children count */
    put_i32(payload, kSelfExportRef, swapped);
    put_i32(payload, 0, swapped); /* Schema PropertyCount 0 */
    put_i32(payload, 0, swapped); /* ScriptBytecodeSize */
    put_i32(payload, 0, swapped); /* SerializedScriptSize */
    put_i32(payload, 1, swapped); /* FuncMap count */
    put_name(payload, N_FUNC_NAME, swapped);
    put_i32(payload, kSelfExportRef, swapped);
    put_i32(payload, kClassFlagsValue, swapped);
    put_i32(payload, kObjectImportRef, swapped); /* ClassWithin */
    put_name(payload, N_CONFIG_NAME, swapped);
    put_i32(payload, 1, swapped); /* Interfaces count */
    put_i32(payload, kObjectImportRef, swapped);
    put_i32(payload, kInterfacePointerOffset, swapped);
    put_i32(payload, 1, swapped);              /* bImplementedByK2 */
    put_i32(payload, kSelfExportRef, swapped); /* ClassGeneratedBy */
    put_i32(payload, 0, swapped);              /* bDeprecatedForceScriptOrder */
    put_name(payload, N_NONE, swapped);        /* dummy FName */
    put_i32(payload, 0, swapped);              /* bCooked */
    put_i32(payload, 0, swapped);              /* ClassDefaultObject */

    ExportSpec spec;
    spec.class_index = 0;
    spec.object_name = N_CLASS;
    spec.payload = payload;
    std::vector<ExportSpec> exports;
    exports.push_back(spec);
    PackageOwner package = make_test_package(kUe5VersionEnd, swapped, exports);
    if (!package) {
        return;
    }

    uasset_object_graph* graph = nullptr;
    uasset_error error{};
    CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
          graph != nullptr);
    if (graph == nullptr) {
        return;
    }
    uasset_object_graph_node_info node{};
    CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
    CHECK(node.script_scanned == 0U);
    CHECK(node.lazy_guid_state ==
          (with_guid ? static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_PRESENT)
                     : static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_ABSENT)));
    CHECK(node.lazy_guid_marker_offset == 0U);
    CHECK(node.lazy_guid_marker_size == marker_size);

    uasset_object_payload_info boundaries{};
    std::uint8_t found = 0U;
    CHECK(uasset_object_graph_get_export_payload_boundaries(graph, 0U, &boundaries, &found,
                                                            &error) == UASSET_OK);
    CHECK(found == 1U && boundaries.family == UASSET_OBJECT_PAYLOAD_EXACT_UCLASS &&
          boundaries.has_script_block == 0U && boundaries.marker_offset == 0U &&
          boundaries.marker_size == marker_size && boundaries.native_tail_offset == marker_size);

    CHECK(uasset_object_graph_edge_count(graph) == 7U);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == 7U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT, kObjectImportRef,
                             0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CHILD, kSelfExportRef, 0U) ==
          1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_FUNC_MAP_FUNCTION,
                             kSelfExportRef, 0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_WITHIN, kObjectImportRef,
                             0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_INTERFACE_CLASS,
                             kObjectImportRef, 0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_GENERATED_BY,
                             kSelfExportRef, 0U) == 1U);
    CHECK(count_native_edges(graph, UASSET_OBJECT_GRAPH_NATIVE_FIELD_CLASS_DEFAULT_OBJECT, 0, 0U) ==
          1U);

    uasset_object_graph_edge_info edge{};
    CHECK(uasset_object_graph_get_export_edge(graph, 0U, 0U, &edge, &error) == UASSET_OK);
    CHECK(edge.property_ordinal == kNativePropertyOrdinal);
    CHECK(edge.native_field == UASSET_OBJECT_GRAPH_NATIVE_FIELD_SUPER_STRUCT);
    uasset_object_graph_release(graph);
}

/** Verifies malformed legacy frames produce structured errors and no graph edges. */
void test_legacy_malformed_frames(bool swapped) {
    std::vector<Bytes> object_payloads;
    {
        Bytes payload;
        put_name(payload, N_NONE, swapped);
        put_marker(payload, false, swapped);
        payload.push_back(0xEEU); /* Unexpected trailing byte after marker. */
        object_payloads.push_back(payload);
    }
    {
        Bytes payload;
        put_name(payload, N_NONE, swapped);
        put_i32(payload, 2, swapped); /* Invalid archive boolean marker. */
        object_payloads.push_back(payload);
    }
    {
        Bytes payload;
        put_name(payload, N_NONE, swapped); /* Missing marker. */
        object_payloads.push_back(payload);
    }
    {
        Bytes payload;
        put_name(payload, N_NONE, swapped);
        put_i32(payload, 1, swapped); /* Truncated GUID after boolean marker. */
        put_word(payload, kGuidWord0, swapped);
        object_payloads.push_back(payload);
    }
    {
        Bytes payload;
        put_name(payload, N_PROP_OBJECT, swapped);
        put_name(payload, N_OBJECT_PROPERTY, swapped);
        put_i32(payload, -1, swapped); /* Negative tag size. */
        object_payloads.push_back(payload);
    }
    for (std::size_t index = 0U; index < object_payloads.size(); ++index) {
        ExportSpec spec;
        spec.class_index = kObjectImportRef;
        spec.object_name = N_ROOT;
        spec.payload = object_payloads[index];
        std::vector<ExportSpec> exports;
        exports.push_back(spec);
        PackageOwner package = make_test_package(kUe5VersionStart, swapped, exports);
        if (!package) {
            continue;
        }
        uasset_object_payload* decoded =
            reinterpret_cast<uasset_object_payload*>(static_cast<uintptr_t>(0x1234U));
        uasset_error error{};
        CHECK(uasset_package_decode_object_payload(package.get(), 0U, &decoded, &error) ==
                  UASSET_ERROR_MALFORMED_PROPERTY &&
              decoded == reinterpret_cast<uasset_object_payload*>(static_cast<uintptr_t>(0x1234U)));
        CHECK(error.section[0] != '\0');
        CHECK(error.message[0] != '\0');

        uasset_object_graph* graph = nullptr;
        CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
              graph != nullptr);
        if (graph == nullptr) {
            continue;
        }
        uasset_object_graph_node_info node{};
        CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
        CHECK(node.script_scanned == 0U);
        CHECK(node.lazy_guid_state ==
              static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE));
        CHECK(uasset_object_graph_edge_count(graph) == 0U);
        uasset_object_payload_info boundaries{};
        std::uint8_t found = 0U;
        CHECK(uasset_object_graph_get_export_payload_boundaries(graph, 0U, &boundaries, &found,
                                                                &error) == UASSET_OK);
        CHECK(found == 0U);
        uasset_object_graph_release(graph);
    }
    {
        Bytes payload;
        put_i32(payload, 2, swapped); /* Invalid exact UClass marker boolean. */
        ExportSpec spec;
        spec.class_index = 0;
        spec.object_name = N_CLASS;
        spec.payload = payload;
        std::vector<ExportSpec> exports;
        exports.push_back(spec);
        PackageOwner package = make_test_package(kUe5VersionStart, swapped, exports);
        if (package) {
            uasset_object_payload* decoded = nullptr;
            uasset_error error{};
            CHECK(uasset_package_decode_object_payload(package.get(), 0U, &decoded, &error) ==
                  UASSET_ERROR_MALFORMED_PROPERTY);
            CHECK(std::strcmp(error.section, "object-payload") == 0);
            uasset_object_graph* graph = nullptr;
            CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
                  graph != nullptr);
            if (graph != nullptr) {
                uasset_object_graph_node_info node{};
                CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
                CHECK(node.script_scanned == 0U);
                CHECK(node.lazy_guid_state ==
                      static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE));
                CHECK(uasset_object_graph_edge_count(graph) == 0U);
                uasset_object_graph_release(graph);
            }
        }
    }
}

/** Verifies arbitrary offsetless native layouts remain unsupported with no edges. */
void test_legacy_unsupported_layouts(bool swapped) {
    {
        Bytes payload;
        put_name(payload, N_NONE, swapped);
        ExportSpec spec;
        spec.class_index = kFunctionImportRef;
        spec.object_name = N_ASSET;
        spec.payload = payload;
        std::vector<ExportSpec> exports;
        exports.push_back(spec);
        PackageOwner package = make_test_package(kUe5VersionStart, swapped, exports);
        if (package) {
            uasset_object_payload* decoded = nullptr;
            uasset_error error{};
            CHECK(uasset_package_decode_object_payload(package.get(), 0U, &decoded, &error) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::strcmp(error.section, "object-payload") == 0);
            CHECK(error.message[0] != '\0');
            uasset_object_graph* graph = nullptr;
            CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
                  graph != nullptr);
            if (graph != nullptr) {
                uasset_object_graph_node_info node{};
                CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
                CHECK(node.script_scanned == 0U);
                CHECK(node.lazy_guid_state ==
                      static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE));
                CHECK(uasset_object_graph_edge_count(graph) == 0U);
                uasset_object_graph_release(graph);
            }
        }
    }
    {
        Bytes payload;
        put_name(payload, N_NONE, swapped);
        put_marker(payload, false, swapped);
        ExportSpec spec;
        spec.class_index = kObjectImportRef;
        spec.object_name = N_CDO;
        spec.object_flags = kCdoObjectFlag;
        spec.payload = payload;
        std::vector<ExportSpec> exports;
        exports.push_back(spec);
        PackageOwner package = make_test_package(kUe5VersionStart, swapped, exports);
        if (package) {
            uasset_object_payload* decoded = nullptr;
            uasset_error error{};
            CHECK(uasset_package_decode_object_payload(package.get(), 0U, &decoded, &error) ==
                  UASSET_ERROR_UNSUPPORTED_OPERATION);
            CHECK(std::strcmp(error.section, "object-payload") == 0);
            uasset_object_graph* graph = nullptr;
            CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
                  graph != nullptr);
            if (graph != nullptr) {
                uasset_object_graph_node_info node{};
                CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
                CHECK(node.script_scanned == 0U);
                CHECK(node.lazy_guid_state ==
                      static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE));
                CHECK(uasset_object_graph_edge_count(graph) == 0U);
                uasset_object_graph_release(graph);
            }
        }
    }
}

/** Verifies forged nonempty offsets on an exact UClass cannot bypass framing validation. */
void test_forged_exact_uclass_script_offsets(bool swapped) {
    Bytes payload;
    payload.push_back(0U); /* Root class-control mask. */
    put_modern_reference_tag(payload, N_PROP_OBJECT, N_OBJECT_PROPERTY, kObjectImportRef, swapped);
    put_name(payload, N_NONE, swapped);
    const std::int64_t forged_script_end = static_cast<std::int64_t>(payload.size());
    put_marker(payload, false, swapped);

    ExportSpec spec;
    spec.class_index = 0;
    spec.object_name = N_CLASS;
    spec.script_start = 0;
    spec.script_end = forged_script_end;
    spec.payload = payload;
    std::vector<ExportSpec> exports;
    exports.push_back(spec);
    PackageOwner package = make_test_package(kUe5VersionOffsetBearing, swapped, exports);
    if (!package) {
        return;
    }
    uasset_object_payload* decoded = nullptr;
    uasset_error error{};
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &decoded, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(std::strcmp(error.section, "object-payload") == 0);
    CHECK(error.message[0] != '\0');

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, &error) == UASSET_OK &&
          graph != nullptr);
    if (graph == nullptr) {
        return;
    }
    uasset_object_graph_node_info node{};
    CHECK(uasset_object_graph_get_export_node(graph, 0U, &node, &error) == UASSET_OK);
    CHECK(node.script_scanned == 0U);
    CHECK(node.lazy_guid_state ==
          static_cast<std::uint32_t>(UASSET_OBJECT_GRAPH_LAZY_GUID_UNAVAILABLE));
    CHECK(uasset_object_graph_edge_count(graph) == 0U);
    CHECK(uasset_object_graph_export_edge_count(graph, 0U) == 0U);
    uasset_object_payload_info boundaries{};
    std::uint8_t found = 0U;
    CHECK(uasset_object_graph_get_export_payload_boundaries(graph, 0U, &boundaries, &found,
                                                            &error) == UASSET_OK);
    CHECK(found == 0U);
    uasset_object_graph_release(graph);
}

} // namespace

int main() {
    test_legacy_object_edges(kUe5VersionStart, false);
    test_legacy_object_edges(kUe5VersionEnd, false);
    test_legacy_object_edges(kUe5VersionStart, true);
    test_legacy_object_edges(kUe5VersionEnd, true);
    test_legacy_exact_uclass(false);
    test_legacy_exact_uclass(true);
    test_legacy_malformed_frames(false);
    test_legacy_malformed_frames(true);
    test_legacy_unsupported_layouts(false);
    test_legacy_unsupported_layouts(true);
    test_forged_exact_uclass_script_offsets(false);
    test_forged_exact_uclass_script_offsets(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.object_graph_legacy_offsetless\n");
        return 0;
    }
    std::fprintf(stderr, "%d legacy offsetless object graph check(s) failed\n", GFailures);
    return 1;
}
