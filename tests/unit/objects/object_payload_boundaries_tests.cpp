// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::fprintf(stderr, "line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

void put_word(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void put_name(Bytes& out, std::uint32_t index, bool swapped) {
    put_word(out, index, swapped);
    put_word(out, 0U, swapped);
}

void append_script(Bytes& out, bool swapped) {
    out.push_back(0U);
    put_name(out, 0U, swapped);
}

void append_marker(Bytes& out, bool swapped, bool with_guid) {
    put_word(out, with_guid ? 1U : 0U, swapped);
    if (with_guid) {
        put_word(out, 0x11223344U, swapped);
        put_word(out, 0x55667788U, swapped);
        put_word(out, 0x99AABBCCU, swapped);
        put_word(out, 0xDDEEFF00U, swapped);
    }
}

std::uint32_t add_name(uasset_package* package, const char* text) {
    std::uint32_t index = 0U;
    if (uasset_package_add_name(package, text, &index, nullptr) != UASSET_OK) {
        return UINT32_MAX;
    }
    return index;
}

PackageOwner make_package(const char* package_path, const char* class_name,
                          const char* declared_class_name, int32_t class_index,
                          const Bytes& payload, int64_t script_start, int64_t script_end,
                          uint32_t object_flags, bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = 1018;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    const std::uint32_t core = add_name(package.get(), "/Script/CoreUObject");
    const std::uint32_t package_name = add_name(package.get(), "Package");
    const std::uint32_t class_name_index = add_name(package.get(), "Class");
    const std::uint32_t path_index = add_name(package.get(), package_path);
    const std::uint32_t object_class_index = add_name(package.get(), class_name);
    const std::uint32_t asset_index = add_name(package.get(), "Asset");
    const std::uint32_t declared_index = add_name(package.get(), declared_class_name);
    if (core == UINT32_MAX || package_name == UINT32_MAX || class_name_index == UINT32_MAX ||
        path_index == UINT32_MAX || object_class_index == UINT32_MAX || asset_index == UINT32_MAX ||
        declared_index == UINT32_MAX) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    std::uint32_t import_index = 0U;
    uasset_import_info imported;
    std::memset(&imported, 0, sizeof(imported));
    imported.class_package.index = static_cast<std::int32_t>(core);
    imported.class_name.index = static_cast<std::int32_t>(package_name);
    imported.object_name.index = static_cast<std::int32_t>(path_index);
    if (uasset_package_add_import(package.get(), &imported, &import_index, nullptr) != UASSET_OK ||
        import_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    imported.class_name.index = static_cast<std::int32_t>(declared_index);
    imported.object_name.index = static_cast<std::int32_t>(object_class_index);
    imported.outer_index = -1;
    if (uasset_package_add_import(package.get(), &imported, &import_index, nullptr) != UASSET_OK ||
        import_index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = class_index;
    entry.object_name.index = class_index == 0 ? static_cast<std::int32_t>(object_class_index)
                                               : static_cast<std::int32_t>(asset_index);
    entry.first_export_dependency = -1;
    entry.object_flags = object_flags;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(),
                                  &export_index, nullptr) != UASSET_OK ||
        export_index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

bool bytes_match(const std::uint8_t* data, size_t size, const Bytes& expected) {
    if (expected.empty()) {
        return data == nullptr && size == 0U;
    }
    return data != nullptr && size == expected.size() &&
           std::memcmp(data, expected.data(), size) == 0;
}

void check_region(const uasset_object_payload* object, const Bytes& payload, const Bytes& prefix,
                  const Bytes& script, const Bytes& marker, const Bytes& tail, bool swapped) {
    (void)swapped;
    const std::uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_object_payload_get_payload_bytes(object, &data, &size, nullptr) == UASSET_OK);
    CHECK(bytes_match(data, size, payload));
    CHECK(uasset_object_payload_get_prefix_bytes(object, &data, &size, nullptr) == UASSET_OK);
    CHECK(bytes_match(data, size, prefix));
    CHECK(uasset_object_payload_get_script_bytes(object, &data, &size, nullptr) == UASSET_OK);
    CHECK(bytes_match(data, size, script));
    CHECK(uasset_object_payload_get_marker_bytes(object, &data, &size, nullptr) == UASSET_OK);
    CHECK(bytes_match(data, size, marker));
    CHECK(uasset_object_payload_get_native_tail_bytes(object, &data, &size, nullptr) == UASSET_OK);
    CHECK(bytes_match(data, size, tail));
}

struct FrameCase {
    const char* package_path;
    const char* class_name;
    const char* declared_class_name;
    int32_t class_index;
    uint32_t family;
    bool has_script;
    bool has_marker;
    bool marker_guid;
    uint32_t object_flags;
    Bytes prefix;
    Bytes tail;
};

void test_frame(const FrameCase& frame, bool swapped) {
    Bytes payload = frame.prefix;
    const size_t script_start = payload.size();
    if (frame.has_script) {
        append_script(payload, swapped);
    }
    const size_t script_end = payload.size();
    if (frame.has_marker) {
        append_marker(payload, swapped, frame.marker_guid);
    }
    const size_t tail_start = payload.size();
    payload.insert(payload.end(), frame.tail.begin(), frame.tail.end());

    const Bytes prefix = frame.prefix;
    Bytes script;
    if (frame.has_script) {
        script.assign(payload.begin() + static_cast<std::ptrdiff_t>(script_start),
                      payload.begin() + static_cast<std::ptrdiff_t>(script_end));
    }
    Bytes marker;
    if (frame.has_marker) {
        marker.assign(payload.begin() + static_cast<std::ptrdiff_t>(script_end),
                      payload.begin() + static_cast<std::ptrdiff_t>(tail_start));
    }
    Bytes tail = frame.tail;

    const int64_t stored_start = frame.class_index == 0 ? 0 : static_cast<int64_t>(script_start);
    const int64_t stored_end = frame.class_index == 0 ? 0 : static_cast<int64_t>(script_end);
    PackageOwner package = make_package(frame.package_path, frame.class_name,
                                        frame.declared_class_name, frame.class_index, payload,
                                        stored_start, stored_end, frame.object_flags, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_object_payload* object = nullptr;
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    if (object != nullptr) {
        uasset_object_payload_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_object_payload_get_info(object, &info, nullptr) == UASSET_OK);
        CHECK(info.family == frame.family && info.payload_size == payload.size() &&
              info.prefix_offset == 0U && info.prefix_size == prefix.size() &&
              info.script_offset == script_start && info.script_size == script.size() &&
              info.marker_offset == (frame.has_marker ? script_end : 0U) &&
              info.marker_size == marker.size() && info.native_tail_offset == tail_start &&
              info.native_tail_size == tail.size());
        check_region(object, payload, prefix, script, marker, tail, swapped);

        uasset_string path{nullptr, 0U};
        CHECK(uasset_object_payload_get_class_path(object, &path, nullptr) == UASSET_OK);
        std::string expected_path;
        if (frame.class_index != 0) {
            expected_path = std::string(frame.package_path) + "." + frame.class_name;
        }
        CHECK(path.data != nullptr || expected_path.empty());
        CHECK(path.length == expected_path.size() &&
              (expected_path.empty() ||
               std::memcmp(path.data, expected_path.data(), expected_path.size()) == 0));
        uasset_string_release(&path);

        const std::uint8_t* data = reinterpret_cast<const std::uint8_t*>(1U);
        size_t size = 77U;
        CHECK(uasset_object_payload_get_prefix_bytes(object, nullptr, &size, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(size == 77U);
        CHECK(uasset_object_payload_get_prefix_bytes(object, &data, nullptr, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(data == reinterpret_cast<const std::uint8_t*>(1U));
        CHECK(uasset_object_payload_get_prefix_bytes(nullptr, &data, &size, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        uasset_object_payload_release(object);
    }

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK);
    CHECK(graph != nullptr);
    if (graph != nullptr) {
        uasset_object_payload_info boundary_info;
        std::memset(&boundary_info, 0x5A, sizeof(boundary_info));
        uint8_t found = 0U;
        CHECK(uasset_object_graph_get_export_payload_boundaries(graph, 0U, &boundary_info, &found,
                                                                nullptr) == UASSET_OK);
        CHECK(found == 1U && boundary_info.struct_size == sizeof(boundary_info) &&
              boundary_info.family == frame.family &&
              boundary_info.payload_size == payload.size() &&
              boundary_info.prefix_size == prefix.size() &&
              boundary_info.script_size == script.size() &&
              boundary_info.marker_size == marker.size() &&
              boundary_info.native_tail_offset == tail_start &&
              boundary_info.native_tail_size == tail.size());
        uasset_object_graph_release(graph);
    }
}

void test_all_frames(bool swapped) {
    FrameCase object_frame{"/Script/CoreUObject",
                           "Object",
                           "Class",
                           -2,
                           UASSET_OBJECT_PAYLOAD_OBJECT,
                           true,
                           true,
                           true,
                           0U,
                           {0xAAU, 0xBBU},
                           {0xCCU, 0xDDU, 0xEEU}};
    test_frame(object_frame, swapped);

    FrameCase blueprint_frame{"/Script/Engine",
                              "BlueprintGeneratedClass",
                              "Class",
                              -2,
                              UASSET_OBJECT_PAYLOAD_CLASS,
                              true,
                              true,
                              false,
                              0U,
                              {0x41U},
                              {0x42U, 0x43U}};
    test_frame(blueprint_frame, swapped);

    FrameCase struct_frame{"/Script/CoreUObject",
                           "ScriptStruct",
                           "Class",
                           -2,
                           UASSET_OBJECT_PAYLOAD_STRUCT,
                           true,
                           true,
                           true,
                           0U,
                           {0x11U},
                           {0x22U}};
    test_frame(struct_frame, swapped);

    FrameCase function_frame{"/Script/CoreUObject",
                             "Function",
                             "Class",
                             -2,
                             UASSET_OBJECT_PAYLOAD_FUNCTION,
                             true,
                             true,
                             false,
                             0U,
                             {0x51U, 0x52U},
                             {0x53U, 0x54U}};
    test_frame(function_frame, swapped);

    FrameCase exact_uclass_frame{"/Script/CoreUObject",
                                 "Class",
                                 "Class",
                                 0,
                                 UASSET_OBJECT_PAYLOAD_EXACT_UCLASS,
                                 false,
                                 true,
                                 true,
                                 0U,
                                 {},
                                 {0x31U, 0x32U}};
    test_frame(exact_uclass_frame, swapped);

    FrameCase cdo_frame{"/Script/CoreUObject",
                        "Object",
                        "Class",
                        -2,
                        UASSET_OBJECT_PAYLOAD_OBJECT,
                        true,
                        false,
                        false,
                        0x10U,
                        {0x61U},
                        {0x62U}};
    test_frame(cdo_frame, swapped);

    FrameCase unknown_frame{"/Script/Engine",
                            "StaticMesh",
                            "Class",
                            -2,
                            UASSET_OBJECT_PAYLOAD_UNKNOWN,
                            true,
                            true,
                            false,
                            0U,
                            {0x71U},
                            {0x72U, 0x73U}};
    test_frame(unknown_frame, swapped);
}

void test_malformed_boundaries(bool swapped) {
    Bytes payload;
    append_script(payload, swapped);
    const size_t script_end = payload.size();
    put_word(payload, 2U, swapped);
    PackageOwner package = make_package("/Script/CoreUObject", "Object", "Class", -2, payload, 0,
                                        static_cast<int64_t>(script_end), 0U, swapped);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_object_payload* object = reinterpret_cast<uasset_object_payload*>(1U);
    CHECK(uasset_package_decode_object_payload(package.get(), 0U, &object, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          object == reinterpret_cast<uasset_object_payload*>(1U));

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(package.get(), &graph, nullptr) == UASSET_OK);
    CHECK(graph != nullptr);
    if (graph != nullptr) {
        uasset_object_payload_info info;
        std::memset(&info, 0x5A, sizeof(info));
        uint8_t found = 1U;
        CHECK(uasset_object_graph_get_export_payload_boundaries(graph, 0U, &info, &found,
                                                                nullptr) == UASSET_OK);
        CHECK(found == 0U && info.struct_size == sizeof(info) && info.family == 0U &&
              info.payload_size == 0U);
        CHECK(uasset_object_graph_get_export_payload_boundaries(
                  graph, 1U, &info, &found, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_object_graph_get_export_payload_boundaries(
                  nullptr, 0U, &info, &found, nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_object_graph_release(graph);
    }
}

void test_argument_errors() {
    const std::uint8_t* data = nullptr;
    size_t size = 0U;
    CHECK(uasset_object_payload_get_prefix_bytes(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_object_payload_get_script_bytes(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_object_payload_get_marker_bytes(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_object_payload_get_native_tail_bytes(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(uasset_object_payload_get_payload_bytes(nullptr, &data, &size, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}

} // namespace

int main() {
    for (std::uint8_t swapped = 0U; swapped <= 1U; ++swapped) {
        const bool is_swapped = swapped != 0U;
        test_all_frames(is_swapped);
        test_malformed_boundaries(is_swapped);
    }
    test_argument_errors();
    return GFailures == 0 ? 0 : 1;
}
