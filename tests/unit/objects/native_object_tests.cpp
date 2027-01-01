// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/summary_metadata.h>
#include <libuasset/advanced/world/world.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr std::int32_t GDefaultUe4Version = 522;
constexpr std::int32_t GAtUclassInterfacesGate = 361;
constexpr std::int32_t GUe5CurrentVersion = 1018;
constexpr std::int32_t GPreUe5Version = 0;
constexpr std::int32_t GFieldClassReference = -2;
constexpr std::int32_t GFieldClassImportIndex = 1;
constexpr std::size_t GUclassInterfaceVersionCount = 2U;
constexpr std::uint32_t GInterfaceRef = 1U;
constexpr std::uint32_t GInterfacePointerOffset = 8U;

enum NameIndex {
    N_NONE = 0,
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_ASSET = 5,
    N_SCRIPT_STRUCT = 6,
    N_FUNCTION = 7,
    N_INT_PROPERTY = 8,
    N_FIELD_A = 9,
    N_REP_NOTIFY = 10,
    N_FUNC_NAME = 11,
    N_CONFIG_NAME = 12,
    N_ENGINE = 13,
    N_BLUEPRINT_GENERATED_CLASS = 14,
    N_FIELD = 15,
    N_NAME_COUNT = 16
};

void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (std::uint32_t index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    put32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    put32(out, static_cast<std::uint32_t>(value >> 32U));
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::int32_t number = 0) {
    put32(out, index);
    put32(out, static_cast<std::uint32_t>(number));
}

void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

std::vector<std::uint8_t> script_none(bool with_root_control) {
    std::vector<std::uint8_t> out;
    if (with_root_control) {
        out.push_back(0U);
    }
    put_name(out, N_NONE);
    return out;
}

std::vector<std::uint8_t> lazy_marker() {
    std::vector<std::uint8_t> out;
    put32(out, 0U);
    return out;
}

void append_lazy_marker_guid(std::vector<std::uint8_t>& out, const std::uint32_t words[4]) {
    put32(out, 1U);
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        put32(out, words[index]);
    }
}

std::vector<std::uint8_t> schema_int_field() {
    std::vector<std::uint8_t> out;
    put32(out, 1U); /* PropertyCount */
    put_name(out, N_INT_PROPERTY);
    put_name(out, N_FIELD_A);
    put32(out, 0U); /* FlagsPrivateDummy */
    put32(out, 0U); /* metadata presence */
    put32(out, 1U); /* ArrayDim */
    put32(out, 4U); /* ElementSize */
    put64(out, 0U); /* PropertyFlags */
    put16(out, 0U); /* DefaultRepIndex */
    put_name(out, N_REP_NOTIFY);
    out.push_back(0U); /* BlueprintReplicationCondition */
    return out;
}

void append_script_section(std::vector<std::uint8_t>& out, std::uint32_t buffer_size,
                           const std::vector<std::uint8_t>& bytes) {
    put32(out, buffer_size);
    put32(out, static_cast<std::uint32_t>(bytes.size()));
    append(out, bytes);
}

PackageOwner make_package(const std::vector<std::uint8_t>& payload, std::uint32_t class_name,
                          std::int64_t script_start, std::int64_t script_end,
                          bool exact_uclass = false, std::int32_t ue4_version = GDefaultUe4Version,
                          std::uint32_t declared_class_name = N_CLASS,
                          std::uint32_t package_segment = N_CORE) {
    const char* const names[N_NAME_COUNT] = {"None",
                                             "/Script/CoreUObject",
                                             "Package",
                                             "Class",
                                             "Object",
                                             "Asset",
                                             "ScriptStruct",
                                             "Function",
                                             "IntProperty",
                                             "FieldA",
                                             "RepNotify",
                                             "FuncName",
                                             "ConfigName",
                                             "/Script/Engine",
                                             "BlueprintGeneratedClass",
                                             "Field"};
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = ue4_version;
    if (uasset_package_declare_custom_version(package.get(), GCoreKey, 4, nullptr) != UASSET_OK) {
        return package;
    }
    std::uint32_t index = 0U;
    for (std::uint32_t name = N_CORE; name < N_NAME_COUNT; ++name) {
        if (uasset_package_add_name(package.get(), names[name], &index, nullptr) != UASSET_OK ||
            index != name) {
            return package;
        }
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = static_cast<std::int32_t>(package_segment);
    if (uasset_package_add_import(package.get(), &import, &index, nullptr) != UASSET_OK) {
        return package;
    }
    import.class_name.index = static_cast<std::int32_t>(declared_class_name);
    import.outer_index = -1;
    import.object_name.index = static_cast<std::int32_t>(class_name);
    if (uasset_package_add_import(package.get(), &import, &index, nullptr) != UASSET_OK) {
        return package;
    }
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = exact_uclass ? 0 : -2;
    entry.object_name.index = exact_uclass ? N_CLASS : N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                  nullptr) != UASSET_OK) {
        return package;
    }
    return package;
}

bool test_struct_export() {
    std::vector<std::uint8_t> payload = script_none(true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append(payload, lazy_marker());
    put32(payload, 0U); /* SuperStruct */
    put32(payload, 1U); /* Children count */
    put32(payload, 1U); /* Child ref +1 */
    append(payload, schema_int_field());
    const std::vector<std::uint8_t> code = {'A', 'B', 'C'};
    append_script_section(payload, 5U, code);
    put32(payload, 0x12345678U); /* StructFlags */
    PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, script_end);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.kind == UASSET_NATIVE_OBJECT_STRUCT);
    CHECK(info.native_tail_offset == 13U && info.trailing_offset == payload.size() &&
          info.trailing_size == 0U);
    CHECK(info.has_lazy_guid == 0U && info.lazy_guid_words[0] == 0U &&
          info.lazy_guid_words[3] == 0U);
    CHECK(info.super_struct == 0 && info.child_count == 1U && info.property_count == 1U);
    CHECK(info.has_schema_list == 1U && info.has_struct_flags == 1U &&
          info.struct_flags == 0x12345678U);
    CHECK(info.has_script_bytecode == 1U && info.script_bytecode_size == 5U &&
          info.serialized_script_size == 3U);
    std::int32_t child = 0;
    CHECK(uasset_native_object_get_child(object, 0U, &child, nullptr) == UASSET_OK && child == 1);
    const std::uint8_t* bytecode = nullptr;
    size_t bytecode_size = 0U;
    CHECK(uasset_native_object_get_bytecode(object, &bytecode, &bytecode_size, nullptr) ==
          UASSET_OK);
    CHECK(bytecode_size == 3U && bytecode != nullptr && bytecode[0] == 'A' && bytecode[2] == 'C');
    CHECK(uasset_native_object_schema_node_count(object) == 2U);
    uasset_schema_node_info node;
    std::memset(&node, 0, sizeof(node));
    CHECK(uasset_native_object_get_schema_node(object, 0U, &node, nullptr) == UASSET_OK &&
          node.kind == UASSET_SCHEMA_ROOT && node.property_count == 1U);
    CHECK(uasset_native_object_get_schema_node(object, 1U, &node, nullptr) == UASSET_OK &&
          node.property_kind == UASSET_SCHEMA_PROPERTY_INT32 && node.name.index == N_FIELD_A);
    uasset_string text;
    std::memset(&text, 0, sizeof(text));
    CHECK(uasset_native_object_get_schema_metadata_value(object, 1U, &text, nullptr) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    uasset_native_object_release(object);

    uasset_native_object* unchanged = reinterpret_cast<uasset_native_object*>(1);
    CHECK(uasset_package_decode_native_object(package.get(), 5U, &unchanged, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          unchanged == reinterpret_cast<uasset_native_object*>(1));
    return true;
}

bool test_function_export() {
    std::vector<std::uint8_t> payload = script_none(true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append(payload, lazy_marker());
    put32(payload, 0U); /* SuperStruct */
    put32(payload, 0U); /* Children count */
    put32(payload, 0U); /* schema count */
    append_script_section(payload, 0U, {});
    put32(payload, 0x40U); /* FunctionFlags with FUNC_Net */
    put16(payload, static_cast<std::uint16_t>(-2));
    put32(payload, 1U); /* EventGraphFunction */
    put32(payload, 3U); /* EventGraphCallOffset */
    PackageOwner package = make_package(payload, N_FUNCTION, 0, script_end);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_FUNCTION && info.has_function_flags == 1U &&
          info.function_flags == 0x40U && info.has_rep_offset == 1U && info.rep_offset == -2);
    CHECK(info.has_event_graph == 1U && info.event_graph_function == 1 &&
          info.event_graph_call_offset == 3 && info.trailing_size == 0U);
    CHECK(info.has_schema_list == 1U && info.property_count == 0U);
    uasset_native_object_release(object);
    return true;
}

bool test_exact_uclass_export() {
    const std::uint32_t guid_words[4] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
    std::vector<std::uint8_t> payload;
    append_lazy_marker_guid(payload, guid_words);
    put32(payload, 0U); /* SuperStruct */
    put32(payload, 0U); /* Children */
    put32(payload, 0U); /* schema count */
    append_script_section(payload, 0U, {});
    put32(payload, 1U); /* FuncMap count */
    put_name(payload, N_FUNC_NAME);
    put32(payload, 1U);      /* function ref */
    put32(payload, 0xABCDU); /* ClassFlags */
    put32(payload, 0U);      /* ClassWithin */
    put_name(payload, N_CONFIG_NAME);
    put32(payload, 1U); /* Interfaces count */
    put32(payload, 1U); /* interface class ref */
    put32(payload, 8U); /* pointer offset */
    put32(payload, 1U); /* bImplementedByK2 */
    put32(payload, 0U); /* ClassGeneratedBy */
    put32(payload, 1U); /* bDeprecatedForceScriptOrder */
    put_name(payload, N_NONE);
    put32(payload, 1U); /* bCooked */
    put32(payload, 1U); /* CDO ref */
    payload.push_back(0xAAU);
    payload.push_back(0xBBU);
    payload.push_back(0xCCU);
    PackageOwner package = make_package(payload, N_OBJECT, 0, 0, true);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_CLASS && info.native_tail_offset == 20U);
    CHECK(info.has_lazy_guid == 1U && info.lazy_guid_words[0] == guid_words[0] &&
          info.lazy_guid_words[3] == guid_words[3]);
    CHECK(info.func_map_count == 1U && info.class_flags == 0xABCDU &&
          info.class_config_name.index == N_CONFIG_NAME && info.interface_count == 1U);
    CHECK(info.has_class_generated_by == 1U && info.class_generated_by == 0);
    CHECK(info.has_deprecated_force_script_order == 1U &&
          info.deprecated_force_script_order == 1U && info.has_is_cooked == 1U &&
          info.is_cooked == 1U && info.has_class_default_object == 1U &&
          info.class_default_object == 1 && info.has_cdo_body == 1U);
    CHECK(info.trailing_size == 3U && info.trailing_offset + 3U == payload.size());
    uasset_native_object_func_map_entry entry;
    std::memset(&entry, 0, sizeof(entry));
    CHECK(uasset_native_object_get_func_map_entry(object, 0U, &entry, nullptr) == UASSET_OK &&
          entry.name.index == N_FUNC_NAME && entry.function_ref == 1);
    uasset_native_object_interface_entry interface_entry;
    std::memset(&interface_entry, 0, sizeof(interface_entry));
    CHECK(uasset_native_object_get_interface_entry(object, 0U, &interface_entry, nullptr) ==
              UASSET_OK &&
          interface_entry.interface_class_ref == 1 && interface_entry.pointer_offset == 8 &&
          interface_entry.implemented_by_k2 == 1U);
    uasset_native_object_release(object);
    return true;
}

bool test_uclass_interfaces_from_version_gate() {
    std::vector<std::uint8_t> payload = lazy_marker();
    put32(payload, 0U); /* SuperStruct */
    put32(payload, 0U); /* Children */
    put32(payload, 0U); /* schema count */
    append_script_section(payload, 0U, {});
    put32(payload, 0U);    /* FuncMap count */
    put32(payload, 0x40U); /* ClassFlags */
    put32(payload, 0U);    /* ClassWithin */
    put_name(payload, N_CONFIG_NAME);
    put32(payload, 1U); /* Interfaces count */
    put32(payload, GInterfaceRef);
    put32(payload, GInterfacePointerOffset);
    put32(payload, 1U); /* bImplementedByK2 */
    put32(payload, 0U); /* ClassGeneratedBy */
    put32(payload, 0U); /* bDeprecatedForceScriptOrder */
    put_name(payload, N_NONE);
    put32(payload, 0U); /* bCooked */
    put32(payload, 0U); /* CDO ref, no body bytes */
    const std::int32_t versions[] = {GAtUclassInterfacesGate, GDefaultUe4Version};
    for (std::size_t version_index = 0U; version_index < GUclassInterfaceVersionCount;
         ++version_index) {
        PackageOwner package = make_package(payload, N_OBJECT, 0, 0, true, versions[version_index]);
        CHECK(package != nullptr);
        uasset_native_object* object = nullptr;
        CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) ==
              UASSET_OK);
        CHECK(object != nullptr);
        uasset_native_object_info info;
        std::memset(&info, 0, sizeof(info));
        CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_NATIVE_OBJECT_CLASS && info.interface_count == 1U);
        CHECK(info.has_cdo_body == 0U && info.trailing_size == 0U);
        uasset_native_object_interface_entry entry;
        std::memset(&entry, 0, sizeof(entry));
        CHECK(uasset_native_object_get_interface_entry(object, 0U, &entry, nullptr) == UASSET_OK);
        CHECK(entry.interface_class_ref == static_cast<std::int32_t>(GInterfaceRef) &&
              entry.pointer_offset == static_cast<std::int32_t>(GInterfacePointerOffset) &&
              entry.implemented_by_k2 == 1U);
        uasset_native_object_release(object);
    }
    return true;
}

bool test_native_class_identity_dispatch() {
    std::vector<std::uint8_t> payload = lazy_marker();
    put32(payload, 0U); /* SuperStruct */
    put32(payload, 0U); /* Children */
    put32(payload, 0U); /* schema count */
    append_script_section(payload, 0U, {});
    put32(payload, 0U);        /* FuncMap count */
    put32(payload, 0U);        /* ClassFlags */
    put32(payload, 0U);        /* ClassWithin */
    put_name(payload, N_NONE); /* ClassConfigName */
    put32(payload, 0U);        /* Interfaces count */
    put32(payload, 0U);        /* ClassGeneratedBy */
    put32(payload, 0U);        /* bDeprecatedForceScriptOrder */
    put_name(payload, N_NONE); /* dummy FName */
    put32(payload, 0U);        /* bCooked */
    put32(payload, 0U);        /* CDO ref */
    PackageOwner valid = make_package(payload, N_CLASS, 0, 0, false);
    CHECK(valid != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(valid.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_CLASS && info.interface_count == 0U);
    uasset_native_object_release(object);

    struct InvalidDispatchCase {
        std::uint32_t imported_object_name;
        std::uint32_t declared_class_name;
        std::uint32_t package_segment;
    };
    const InvalidDispatchCase cases[] = {{N_CLASS, N_FUNCTION, N_CORE},
                                         {N_SCRIPT_STRUCT, N_PACKAGE, N_CORE},
                                         {N_FUNCTION, N_PACKAGE, N_CORE},
                                         {N_BLUEPRINT_GENERATED_CLASS, N_PACKAGE, N_ENGINE}};
    const std::size_t case_count = sizeof(cases) / sizeof(cases[0]);
    for (std::size_t case_index = 0U; case_index < case_count; ++case_index) {
        PackageOwner invalid = make_package(
            payload, cases[case_index].imported_object_name, 0, 0, false, GDefaultUe4Version,
            cases[case_index].declared_class_name, cases[case_index].package_segment);
        CHECK(invalid != nullptr);
        uasset_native_object* unchanged = reinterpret_cast<uasset_native_object*>(1);
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_decode_native_object(invalid.get(), 0U, &unchanged, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(unchanged == reinterpret_cast<uasset_native_object*>(1));
        CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
    return true;
}

bool test_world_prefix() {
    const char* const names[] = {"None",  "/Script/CoreUObject", "Package", "Class", "Object",
                                 "Asset", "/Script/Engine",      "World"};
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    for (std::uint32_t name = 1U; name < 8U; ++name) {
        CHECK(uasset_package_add_name(package.get(), names[name], &index, nullptr) == UASSET_OK &&
              index == name);
    }
    uasset_import_info import;
    std::memset(&import, 0, sizeof(import));
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 6;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 7;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    std::vector<std::uint8_t> payload;
    put32(payload, 0U);
    append(payload, script_none(true));
    append(payload, lazy_marker());
    put32(payload, 0U); /* PersistentLevel */
    put32(payload, 0U); /* ExtraReferencedObjects count */
    put32(payload, 0U); /* StreamingLevels count */
    uasset_export_info entry;
    std::memset(&entry, 0, sizeof(entry));
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.has_script_offsets = 1U;
    entry.script_serialization_start_offset = 4;
    entry.script_serialization_end_offset = 13;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    uasset_world_prefix_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_package_decode_world_prefix(package.get(), 0U, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.has_persistent_level == 1U &&
          info.persistent_level == 0 && info.script_start_offset == 4U &&
          info.script_end_offset == 13U);
    return true;
}

bool test_field_export() {
    std::vector<std::uint8_t> payload = script_none(true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append(payload, lazy_marker());
    PackageOwner package = make_package(payload, N_FIELD, 0, script_end);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.struct_size == sizeof(info) && info.kind == UASSET_NATIVE_OBJECT_FIELD);
    CHECK(info.native_tail_offset == payload.size() && info.trailing_offset == payload.size() &&
          info.trailing_size == 0U);
    CHECK(info.has_schema_list == 0U && info.child_count == 0U && info.property_count == 0U);
    CHECK(info.has_script_bytecode == 0U && info.has_struct_flags == 0U &&
          info.has_function_flags == 0U && info.has_lazy_guid == 0U);
    CHECK(uasset_native_object_schema_node_count(object) == 0U);
    std::int32_t child = 0;
    CHECK(uasset_native_object_get_child(object, 0U, &child, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    const std::uint8_t* bytecode = nullptr;
    size_t bytecode_size = 1U;
    CHECK(uasset_native_object_get_bytecode(object, &bytecode, &bytecode_size, nullptr) ==
          UASSET_OK);
    CHECK(bytecode == nullptr && bytecode_size == 0U);
    uasset_native_object_release(object);

    std::vector<std::uint8_t> trailing = payload;
    trailing.push_back(0x5AU);
    PackageOwner with_trailing = make_package(trailing, N_FIELD, 0, script_end);
    CHECK(with_trailing != nullptr);
    object = nullptr;
    CHECK(uasset_package_decode_native_object(with_trailing.get(), 0U, &object, nullptr) ==
          UASSET_OK);
    CHECK(object != nullptr);
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_FIELD && info.trailing_offset == payload.size() &&
          info.trailing_size == 1U);
    uasset_native_object_release(object);
    return true;
}

bool test_field_versions() {
    std::vector<std::uint8_t> current_payload = script_none(true);
    const std::int64_t current_script_end = static_cast<std::int64_t>(current_payload.size());
    append(current_payload, lazy_marker());
    PackageOwner current_package = make_package(current_payload, N_FIELD, 0, current_script_end);
    CHECK(current_package != nullptr);
    current_package->package.summary.versions.ue5 = GUe5CurrentVersion;
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(current_package.get(), 0U, &object, nullptr) ==
          UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_FIELD &&
          info.native_tail_offset == current_payload.size() && info.trailing_size == 0U);
    uasset_native_object_release(object);

    PackageOwner pre_ue5 = make_package(current_payload, N_FIELD, 0, current_script_end);
    CHECK(pre_ue5 != nullptr);
    pre_ue5->package.summary.versions.ue5 = GPreUe5Version;
    object = nullptr;
    CHECK(uasset_package_decode_native_object(pre_ue5.get(), 0U, &object, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          object == nullptr);
    return true;
}

bool test_field_wrong_identity() {
    constexpr const char* GFieldPath = "/Script/CoreUObject.Field";
    std::vector<std::uint8_t> payload = script_none(true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append(payload, lazy_marker());
    PackageOwner package =
        make_package(payload, N_FIELD, 0, script_end, false, GDefaultUe4Version, N_PACKAGE);
    CHECK(package != nullptr);

    uasset_string class_path = {nullptr, 0U};
    CHECK(uasset_package_resolve_reference(package.get(), GFieldClassReference, &class_path,
                                           nullptr) == UASSET_OK);
    CHECK(class_path.length == std::strlen(GFieldPath) &&
          std::memcmp(class_path.data, GFieldPath, class_path.length) == 0);
    uasset_string_release(&class_path);

    uasset_error error;
    std::memset(&error, 0, sizeof(error));
    uasset_native_object* unchanged =
        reinterpret_cast<uasset_native_object*>(static_cast<std::uintptr_t>(1U));
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &unchanged, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(unchanged == reinterpret_cast<uasset_native_object*>(static_cast<std::uintptr_t>(1U)));
    CHECK(error.code == UASSET_ERROR_UNSUPPORTED_OPERATION);
    return true;
}

bool test_field_package_integration() {
    constexpr std::uint8_t GOpaqueTail[] = {0xA5U, 0x5AU};
    constexpr std::size_t GOpaqueTailSize = sizeof(GOpaqueTail) / sizeof(GOpaqueTail[0]);
    constexpr const char* GFieldPath = "/Script/CoreUObject.Field";
    std::vector<std::uint8_t> payload = script_none(true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    const std::vector<std::uint8_t> marker = lazy_marker();
    append(payload, marker);
    for (const std::uint8_t byte : GOpaqueTail) {
        payload.push_back(byte);
    }
    PackageOwner authored = make_package(payload, N_FIELD, 0, script_end);
    CHECK(authored != nullptr);

    std::uint8_t* encoded = nullptr;
    std::size_t encoded_size = 0U;
    CHECK(uasset_package_write_memory(authored.get(), nullptr, &encoded, &encoded_size, nullptr) ==
          UASSET_OK);
    CHECK(encoded != nullptr && encoded_size > 0U);
    PackageOwner reopened(uasset_package_open_memory(encoded, encoded_size, nullptr, nullptr),
                          uasset_package_release);
    uasset_buffer_release(encoded);
    CHECK(reopened != nullptr);

    uasset_package_info package_info;
    std::memset(&package_info, 0, sizeof(package_info));
    CHECK(uasset_package_get_info(reopened.get(), &package_info, nullptr) == UASSET_OK);
    CHECK(package_info.file_version_ue4 == GDefaultUe4Version &&
          package_info.file_version_ue5 == GUe5CurrentVersion);

    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(reopened.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    uasset_native_object_info info;
    std::memset(&info, 0, sizeof(info));
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_FIELD &&
          info.native_tail_offset == static_cast<std::uint64_t>(script_end) + marker.size() &&
          info.trailing_offset == info.native_tail_offset && info.trailing_size == GOpaqueTailSize);
    uasset_native_object_release(object);

    uasset_export_info export_info;
    std::memset(&export_info, 0, sizeof(export_info));
    CHECK(uasset_package_get_export(reopened.get(), 0U, &export_info, nullptr) == UASSET_OK);
    CHECK(export_info.class_index == GFieldClassReference);
    uasset_reference_kind reference_kind = UASSET_REFERENCE_INVALID;
    std::int32_t resolved_index = -1;
    CHECK(uasset_package_classify_reference(reopened.get(), export_info.class_index,
                                            &reference_kind, &resolved_index,
                                            nullptr) == UASSET_OK);
    CHECK(reference_kind == UASSET_REFERENCE_IMPORT && resolved_index == GFieldClassImportIndex);

    uasset_string package_class_path = {nullptr, 0U};
    CHECK(uasset_package_resolve_reference(reopened.get(), export_info.class_index,
                                           &package_class_path, nullptr) == UASSET_OK);
    CHECK(package_class_path.length == std::strlen(GFieldPath) &&
          std::memcmp(package_class_path.data, GFieldPath, package_class_path.length) == 0);
    uasset_string_release(&package_class_path);

    uasset_object_graph* graph = nullptr;
    CHECK(uasset_package_build_object_graph(reopened.get(), &graph, nullptr) == UASSET_OK);
    CHECK(graph != nullptr);
    CHECK(uasset_object_graph_export_count(graph) == 1U &&
          uasset_object_graph_import_count(graph) == 2U);
    uasset_object_graph_node_info graph_node;
    std::memset(&graph_node, 0, sizeof(graph_node));
    CHECK(uasset_object_graph_get_export_node(graph, 0U, &graph_node, nullptr) == UASSET_OK);
    CHECK(graph_node.class_ref == export_info.class_index &&
          graph_node.payload_size == payload.size());
    uasset_string graph_class_path = {nullptr, 0U};
    CHECK(uasset_object_graph_get_object_path(graph, graph_node.class_ref, &graph_class_path,
                                              nullptr) == UASSET_OK);
    CHECK(graph_class_path.length == std::strlen(GFieldPath) &&
          std::memcmp(graph_class_path.data, GFieldPath, graph_class_path.length) == 0);
    uasset_string_release(&graph_class_path);
    uasset_object_graph_release(graph);
    return true;
}

bool test_unsupported_and_malformed() {
    std::vector<std::uint8_t> payload = script_none(true);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append(payload, lazy_marker());
    PackageOwner package = make_package(payload, N_OBJECT, 0, script_end);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION &&
          object == nullptr);

    std::vector<std::uint8_t> truncated = script_none(true);
    const std::int64_t truncated_end = static_cast<std::int64_t>(truncated.size());
    append(truncated, lazy_marker());
    put32(truncated, 0U);
    put32(truncated, 0U);
    put32(truncated, 0U);
    append_script_section(truncated, 0U, {});
    PackageOwner broken = make_package(truncated, N_SCRIPT_STRUCT, 0, truncated_end);
    CHECK(broken != nullptr);
    object = nullptr;
    CHECK(uasset_package_decode_native_object(broken.get(), 0U, &object, nullptr) ==
              UASSET_ERROR_MALFORMED_PROPERTY &&
          object == nullptr);
    CHECK(uasset_package_decode_native_object(nullptr, 0U, &object, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    return true;
}

} // namespace

int main() {
    if (!test_struct_export()) {
        return 1;
    }
    if (!test_function_export()) {
        return 1;
    }
    if (!test_exact_uclass_export()) {
        return 1;
    }
    if (!test_field_export()) {
        return 1;
    }
    if (!test_field_versions()) {
        return 1;
    }
    if (!test_field_wrong_identity()) {
        return 1;
    }
    if (!test_field_package_integration()) {
        return 1;
    }
    if (!test_uclass_interfaces_from_version_gate()) {
        return 1;
    }
    if (!test_native_class_identity_dispatch()) {
        return 1;
    }
    if (!test_world_prefix()) {
        return 1;
    }
    if (!test_unsupported_and_malformed()) {
        return 1;
    }
    return 0;
}
