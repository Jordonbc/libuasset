#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/schema/schema_registry.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace {

using Bytes = std::vector<std::uint8_t>;
using Package = std::unique_ptr<lu_package, decltype(&lu_package_release)>;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

void put32(Bytes& out, std::uint32_t value) {
    for (unsigned index = 0; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>((value >> (8U * index)) & 0xFFU));
    }
}
void put16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}
void put64(Bytes& out, std::uint64_t value) {
    put32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    put32(out, static_cast<std::uint32_t>(value >> 32U));
}
void putName(Bytes& out, std::uint32_t index, std::uint32_t number = 0U) {
    put32(out, index);
    put32(out, number);
}

bool test_registry_native_object() {
    enum {
        N_NONE = 0,
        N_CORE,
        N_PACKAGE,
        N_CLASS,
        N_OBJECT,
        N_ASSET,
        N_STRUCT,
        N_PLUGIN,
        N_FIELDA,
        N_NESTED_PLUGIN,
        N_INNER_FIELD,
        N_REP_NOTIFY,
        N_COUNT
    };
    const char* names[N_COUNT] = {"None",         "/Script/CoreUObject",
                                  "Package",      "Class",
                                  "Object",       "Asset",
                                  "ScriptStruct", "MyPluginProperty",
                                  "FieldA",       "NestedPluginProperty",
                                  "InnerField",   "RepNotify"};
    Package package(lu_package_create(nullptr), lu_package_release);
    CHECK(package != nullptr);
    std::uint32_t index = 0U;
    for (const char* name : names) {
        CHECK(lu_package_add_name(package.get(), name, &index, nullptr) == LU_OK);
    }
    lu_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    CHECK(lu_package_add_import(package.get(), &import, &index, nullptr) == LU_OK && index == 0U);
    import.class_name.index = N_CLASS;
    import.object_name.index = N_STRUCT;
    import.outer_index = -1;
    CHECK(lu_package_add_import(package.get(), &import, &index, nullptr) == LU_OK && index == 1U);

    Bytes payload;
    payload.push_back(0U); /* root class control */
    putName(payload, N_NONE, 0U);
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    put32(payload, 0U); /* lazy marker */
    put32(payload, 0U); /* SuperStruct */
    put32(payload, 0U); /* Children count */
    put32(payload, 1U); /* PropertyCount */
    putName(payload, N_PLUGIN, 0U);
    putName(payload, N_FIELDA, 0U);
    put32(payload, 0U);
    put32(payload, 0U);
    put32(payload, 1U);
    put32(payload, 4U);
    put64(payload, 0U);
    put16(payload, 0U);
    putName(payload, N_REP_NOTIFY, 0U);
    payload.push_back(0U);
    /* MyPluginProperty extras: uint32, uint8, nested field. */
    put32(payload, 0xCAFEBABEU);
    payload.push_back(5U);
    putName(payload, N_NESTED_PLUGIN, 0U);
    putName(payload, N_INNER_FIELD, 0U);
    put32(payload, 0U);
    put32(payload, 0U);
    put32(payload, 1U);
    put32(payload, 4U);
    put64(payload, 0U);
    put16(payload, 0U);
    putName(payload, N_NONE, 0U);
    payload.push_back(0U);
    put16(payload, static_cast<std::uint16_t>(-3));
    /* Script sizes and bytecode. */
    put32(payload, 0U);
    put32(payload, 0U);
    put32(payload, 0x12345678U); /* StructFlags */

    lu_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = script_end;
    CHECK(lu_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                nullptr) == LU_OK &&
          index == 0U);

    lu_native_object* object = nullptr;
    CHECK(lu_package_decode_native_object(package.get(), 0U, &object, nullptr) ==
          LU_ERROR_MALFORMED_PROPERTY);

    lu_error error{};
    lu_schema_registry* registry = lu_schema_registry_create(&error);
    CHECK(registry != nullptr);
    {
        const lu_schema_extra_descriptor plugin_extras[3] = {
            {LU_SCHEMA_EXTRA_UINT32, 0U, 0U},
            {LU_SCHEMA_EXTRA_UINT8, 0U, 0U},
            {LU_SCHEMA_EXTRA_NESTED_FIELD, 3U, 0U},
        };
        const lu_schema_extra_descriptor nested_extras[1] = {
            {LU_SCHEMA_EXTRA_INT16, 0U, 0U},
        };
        lu_schema_field_registration registration{};
        registration.struct_size = sizeof(registration);
        registration.field_type_name = "MyPluginProperty";
        registration.extras = plugin_extras;
        registration.extra_count = 3U;
        CHECK(lu_schema_registry_register_field(registry, &registration, &error) == LU_OK);
        registration.field_type_name = "NestedPluginProperty";
        registration.extras = nested_extras;
        registration.extra_count = 1U;
        CHECK(lu_schema_registry_register_field(registry, &registration, &error) == LU_OK);
    }
    CHECK(lu_package_decode_native_object_with_registry(package.get(), 0U, registry, &object,
                                                        &error) == LU_OK);
    lu_native_object_info info{};
    CHECK(lu_native_object_get_info(object, &info, nullptr) == LU_OK);
    CHECK(info.kind == LU_NATIVE_OBJECT_STRUCT && info.has_schema_list == 1U &&
          info.property_count == 1U && info.trailing_size == 0U &&
          info.struct_flags == 0x12345678U);
    CHECK(lu_native_object_schema_node_count(object) == 3U);
    lu_schema_node_info node{};
    CHECK(lu_native_object_get_schema_node(object, 1U, &node, nullptr) == LU_OK);
    CHECK(node.kind == LU_SCHEMA_FIELD && node.property_kind == LU_SCHEMA_PROPERTY_UNKNOWN &&
          node.name.index == N_FIELDA && node.type_name.index == N_PLUGIN &&
          lu_native_object_schema_node_extra_count(object, 1U) == 3U);
    lu_schema_extra_info extra{};
    CHECK(lu_native_object_get_schema_node_extra(object, 1U, 0U, &extra, nullptr) == LU_OK &&
          extra.unsigned_value == 0xCAFEBABEU);
    CHECK(lu_native_object_get_schema_node_extra(object, 1U, 1U, &extra, nullptr) == LU_OK &&
          extra.unsigned_value == 5U);
    CHECK(lu_native_object_get_schema_node_extra(object, 1U, 2U, &extra, nullptr) == LU_OK &&
          extra.child_node_index == 2U);
    CHECK(lu_native_object_get_schema_node(object, 2U, &node, nullptr) == LU_OK &&
          node.role == 3U && node.name.index == N_INNER_FIELD &&
          node.type_name.index == N_NESTED_PLUGIN &&
          lu_native_object_get_schema_node_extra(object, 2U, 0U, &extra, nullptr) == LU_OK &&
          extra.signed_value == -3);
    lu_schema_registry_release(registry);
    lu_native_object_release(object);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    return test_registry_native_object() ? 0 : 1;
}
