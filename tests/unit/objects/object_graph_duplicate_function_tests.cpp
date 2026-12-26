#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/name_table.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::uint32_t kUe4Version = 522;
constexpr std::uint32_t kUe5Version = 1018;
constexpr std::uint32_t kBytesPerWord = 4U;
constexpr std::uint32_t kBitsPerByte = 8U;
constexpr std::uint32_t kByteMask = 0xFFU;
constexpr std::uint32_t kWordsPerName = 2U;
constexpr std::int32_t kFirstPropertyToInit = -2;
constexpr std::int32_t kNumParms = 2;
constexpr std::int32_t kParmsSize = 16;
constexpr std::int32_t kReturnValueOffset = 8;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_FUNCTION,
    N_ASSET,
    N_COUNT
};

const char* const GNames[N_COUNT] = {"None", "/Script/CoreUObject", "Package", "Class", "Function",
                                     "Asset"};

void put_word(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < kBytesPerWord; ++index) {
        const std::uint32_t shift = (swapped ? kBytesPerWord - 1U - index : index) * kBitsPerByte;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & kByteMask));
    }
}

void put_i32(Bytes& out, std::int32_t value, bool swapped) {
    put_word(out, static_cast<std::uint32_t>(value), swapped);
}

void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    for (std::uint32_t word = 0U; word < kWordsPerName; ++word) {
        put_word(out, word == 0U ? index : 0U, swapped);
    }
}

PackageOwner make_package(bool swapped, bool include_duplicate_fields = true) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    package->package.summary.versions.ue4 = kUe4Version;
    package->package.summary.versions.ue5 = kUe5Version;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    for (std::uint32_t index = 0U; index < N_COUNT; ++index) {
        std::uint32_t added = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[index], &added, nullptr) == UASSET_OK &&
              added == index);
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    std::uint32_t import_index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.object_name.index = N_FUNCTION;
    import.outer_index = -1;
    CHECK(uasset_package_add_import(package.get(), &import, &import_index, nullptr) == UASSET_OK &&
          import_index == 1U);

    Bytes payload;
    payload.push_back(0U); /* Root class-control mask. */
    put_name(payload, N_NONE, swapped);
    const std::size_t script_end = payload.size();
    put_word(payload, 0U, swapped); /* Lazy marker absent. */
    put_i32(payload, 0, swapped);   /* SuperStruct. */
    put_i32(payload, 0, swapped);   /* Children count. */
    put_i32(payload, 0, swapped);   /* Schema property count. */
    put_i32(payload, 0, swapped);   /* ScriptBytecodeSize. */
    put_i32(payload, 0, swapped);   /* SerializedScriptSize. */
    put_i32(payload, 0, swapped);   /* FunctionFlags (no net). */
    put_i32(payload, 0, swapped);   /* EventGraphFunction. */
    put_i32(payload, 0, swapped);   /* EventGraphCallOffset. */
    if (include_duplicate_fields) {
        put_i32(payload, kNumParms, swapped);
        put_i32(payload, kParmsSize, swapped);
        put_i32(payload, kReturnValueOffset, swapped);
        put_i32(payload, kFirstPropertyToInit, swapped);
    }

    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                &export_index, nullptr) == UASSET_OK &&
          export_index == 0U);
    return package;
}

std::uint32_t count_field_edges(const uasset_object_graph* graph, std::uint32_t native_field,
                                std::int32_t target) {
    std::uint32_t count = 0U;
    const std::uint32_t total = uasset_object_graph_edge_count(graph);
    for (std::uint32_t index = 0U; index < total; ++index) {
        uasset_object_graph_edge_info edge{};
        if (uasset_object_graph_get_edge(graph, index, &edge, nullptr) != UASSET_OK) {
            continue;
        }
        if (edge.native_field == native_field && edge.target_package_index == target) {
            ++count;
        }
    }
    return count;
}

void test_endian(bool swapped) {
    PackageOwner package = make_package(swapped);
    if (!package) {
        return;
    }
    uasset_object_graph* ordinary = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &ordinary, nullptr) == UASSET_OK &&
          ordinary != nullptr);
    if (ordinary != nullptr) {
        CHECK(uasset_object_graph_edge_count(ordinary) == 2U);
        CHECK(count_field_edges(ordinary, UASSET_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT,
                                kFirstPropertyToInit) == 0U);
        uasset_object_graph_release(ordinary);
    }

    uasset_object_graph_build_options options{};
    options.struct_size = sizeof(options);
    options.duplicate_archive = 1U;
    uasset_object_graph* duplicate = nullptr;
    CHECK(uasset_package_build_object_graph_with_options(package.get(), &options, &duplicate,
                                                     nullptr) == UASSET_OK &&
          duplicate != nullptr);
    if (duplicate != nullptr) {
        CHECK(uasset_object_graph_edge_count(duplicate) == 3U);
        CHECK(count_field_edges(duplicate, UASSET_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT,
                                kFirstPropertyToInit) == 1U);
        const std::uint32_t total = uasset_object_graph_edge_count(duplicate);
        bool found_edge = false;
        for (std::uint32_t index = 0U; index < total; ++index) {
            uasset_object_graph_edge_info edge{};
            if (uasset_object_graph_get_edge(duplicate, index, &edge, nullptr) == UASSET_OK &&
                edge.native_field == UASSET_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT) {
                found_edge = true;
                CHECK(edge.source_export_index == 0U &&
                      edge.target_package_index == kFirstPropertyToInit &&
                      edge.target_is_valid == 1U && edge.native_entry_index == 0U &&
                      edge.kind == UASSET_OBJECT_GRAPH_REF_OBJECT);
            }
        }
        CHECK(found_edge);
        uasset_object_graph_release(duplicate);
    }

    uasset_object_graph* unchanged =
        reinterpret_cast<uasset_object_graph*>(static_cast<uintptr_t>(0x1234U));
    uasset_object_graph_build_options invalid = options;
    invalid.duplicate_archive = 2U;
    CHECK(uasset_package_build_object_graph_with_options(package.get(), &invalid, &unchanged,
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == reinterpret_cast<uasset_object_graph*>(static_cast<uintptr_t>(0x1234U)));
    invalid = options;
    invalid.struct_size = 1U;
    CHECK(uasset_package_build_object_graph_with_options(package.get(), &invalid, &unchanged,
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == reinterpret_cast<uasset_object_graph*>(static_cast<uintptr_t>(0x1234U)));
    invalid = options;
    invalid.reserved[2] = 1U;
    CHECK(uasset_package_build_object_graph_with_options(package.get(), &invalid, &unchanged,
                                                     nullptr) == UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == reinterpret_cast<uasset_object_graph*>(static_cast<uintptr_t>(0x1234U)));
    CHECK(uasset_package_build_object_graph_with_options(nullptr, &options, &unchanged, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == reinterpret_cast<uasset_object_graph*>(static_cast<uintptr_t>(0x1234U)));
}

void test_truncated_duplicate_fields(bool swapped) {
    PackageOwner package = make_package(swapped, false);
    if (!package) {
        return;
    }
    uasset_object_graph* ordinary = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &ordinary, nullptr) == UASSET_OK &&
          ordinary != nullptr);
    if (ordinary != nullptr) {
        CHECK(uasset_object_graph_edge_count(ordinary) == 2U);
        CHECK(count_field_edges(ordinary, UASSET_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT,
                                kFirstPropertyToInit) == 0U);
        uasset_object_graph_release(ordinary);
    }
    uasset_object_graph_build_options options{};
    options.struct_size = sizeof(options);
    options.duplicate_archive = 1U;
    uasset_object_graph* duplicate = nullptr;
    CHECK(uasset_package_build_object_graph_with_options(package.get(), &options, &duplicate,
                                                     nullptr) == UASSET_OK &&
          duplicate != nullptr);
    if (duplicate != nullptr) {
        CHECK(uasset_object_graph_edge_count(duplicate) == 0U);
        CHECK(count_field_edges(duplicate, UASSET_OBJECT_GRAPH_NATIVE_FIELD_FIRST_PROPERTY_TO_INIT,
                                kFirstPropertyToInit) == 0U);
        uasset_object_graph_release(duplicate);
    }
}

} // namespace

int main() {
    test_endian(false);
    test_endian(true);
    test_truncated_duplicate_fields(false);
    test_truncated_duplicate_fields(true);
    if (GFailures == 0) {
        std::printf("[PASS] unit.object_graph_duplicate_function\n");
        return 0;
    }
    std::fprintf(stderr, "%d duplicate-function graph check(s) failed\n", GFailures);
    return 1;
}
