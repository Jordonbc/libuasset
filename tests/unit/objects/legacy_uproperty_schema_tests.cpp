// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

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
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

using Bytes = std::vector<std::uint8_t>;
using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
const uasset_custom_version_key GFrameworkKey{0xCFFC743FU, 0x43B04480U, 0x939114DFU, 0x171D2073U};
const uasset_custom_version_key GReleaseKey{0x9C54D522U, 0xA8264FBEU, 0x94210746U, 0x61B482D0U};
constexpr std::int32_t GUe4 = 522;
constexpr std::int32_t GUe5 = 1018;
constexpr std::uint32_t N_NONE = 0U;

void put32(Bytes& out, std::uint32_t value) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        out.push_back(static_cast<std::uint8_t>(value >> (8U * index)));
    }
}

void put64(Bytes& out, std::uint64_t value) {
    put32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
    put32(out, static_cast<std::uint32_t>(value >> 32U));
}

void putName(Bytes& out, std::uint32_t index) {
    put32(out, index);
    put32(out, 0U);
}

Bytes script_none() {
    Bytes out;
    out.push_back(0U); /* root class-control mask */
    putName(out, N_NONE);
    return out;
}

struct Fixture {
    PackageOwner owner{nullptr, uasset_package_release};
};

/** Adds a name when absent and returns its index. */
std::uint32_t add_name(Fixture& fixture, const char* text) {
    for (std::uint32_t index = 0U; index < uasset_package_name_count(fixture.owner.get());
         ++index) {
        uasset_string value{};
        if (uasset_package_get_name(fixture.owner.get(), index, &value, nullptr) == UASSET_OK) {
            const bool equal = value.length == std::strlen(text) &&
                               std::memcmp(value.data, text, value.length) == 0;
            uasset_string_release(&value);
            if (equal) {
                return index;
            }
        }
    }
    std::uint32_t added = 0U;
    CHECK(uasset_package_add_name(fixture.owner.get(), text, &added, nullptr) == UASSET_OK);
    return added;
}

/** Adds the CoreUObject package import and one native class import; returns its package index. */
std::int32_t add_class_import(Fixture& fixture, const char* class_name) {
    const std::uint32_t core = add_name(fixture, "/Script/CoreUObject");
    const std::uint32_t package_name = add_name(fixture, "Package");
    const std::uint32_t class_object = add_name(fixture, "Class");
    uasset_import_info outer{};
    outer.class_package.index = core;
    outer.class_name.index = package_name;
    outer.object_name.index = core;
    std::uint32_t import_index = 0U;
    const std::uint32_t import_count = uasset_package_import_count(fixture.owner.get());
    if (import_count == 0U ||
        uasset_package_get_import(fixture.owner.get(), 0U, &outer, nullptr) != UASSET_OK) {
        outer = {};
        outer.class_package.index = core;
        outer.class_name.index = package_name;
        outer.object_name.index = core;
        CHECK(uasset_package_add_import(fixture.owner.get(), &outer, &import_index, nullptr) ==
              UASSET_OK);
    }
    uasset_import_info type{};
    type.class_package.index = core;
    type.class_name.index = class_object;
    type.outer_index = -1;
    type.object_name.index = add_name(fixture, class_name);
    CHECK(uasset_package_add_import(fixture.owner.get(), &type, &import_index, nullptr) ==
          UASSET_OK);
    return -static_cast<std::int32_t>(import_index + 1U);
}

std::uint32_t add_export(Fixture& fixture, std::int32_t class_index, std::uint32_t object_name,
                         const Bytes& payload, std::size_t script_size) {
    uasset_export_info entry{};
    entry.class_index = class_index;
    entry.object_name.index = object_name;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(script_size);
    std::uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(fixture.owner.get(), &entry, payload.data(), payload.size(),
                                    &export_index, nullptr) == UASSET_OK);
    return export_index;
}

Fixture make_fixture(std::int32_t core, std::int32_t framework, std::int32_t release) {
    Fixture fixture;
    fixture.owner.reset(uasset_package_create(nullptr));
    CHECK(fixture.owner != nullptr);
    if (fixture.owner == nullptr) {
        return fixture;
    }
    fixture.owner->package.summary.versions.ue4 = GUe4;
    fixture.owner->package.summary.versions.ue5 = GUe5;
    fixture.owner->package.summary.byte_swapped = false;
    fixture.owner->package.byte_swapped = false;
    add_name(fixture, "None");
    add_name(fixture, "/Script/CoreUObject");
    add_name(fixture, "Package");
    add_name(fixture, "Class");
    add_name(fixture, "Object");
    add_name(fixture, "Asset");
    add_name(fixture, "FieldA");
    add_name(fixture, "FieldB");
    add_name(fixture, "RepNotify");
    add_name(fixture, "IntProperty");
    add_name(fixture, "ScriptStruct");
    CHECK(uasset_package_declare_custom_version(fixture.owner.get(), GCoreKey, core, nullptr) ==
          UASSET_OK);
    if (framework >= 0) {
        CHECK(uasset_package_declare_custom_version(fixture.owner.get(), GFrameworkKey, framework,
                                                    nullptr) == UASSET_OK);
    }
    if (release >= 0) {
        CHECK(uasset_package_declare_custom_version(fixture.owner.get(), GReleaseKey, release,
                                                    nullptr) == UASSET_OK);
    }
    return fixture;
}

/** Builds one legacy UProperty export payload with shared base and extras. */
Bytes make_property_payload(std::int32_t next_ref, std::int32_t array_dim,
                            std::uint64_t property_flags, std::uint32_t rep_name,
                            std::uint8_t condition, std::uint8_t bool_size,
                            std::uint8_t native_bool, std::int32_t primary_ref,
                            std::int32_t secondary_ref, int extra_refs, bool framework_next,
                            bool with_condition) {
    Bytes payload = script_none();
    const std::size_t script_size = payload.size();
    (void)script_size;
    put32(payload, 0U); /* lazy marker */
    if (framework_next) {
        put32(payload, static_cast<std::uint32_t>(next_ref));
    }
    put32(payload, static_cast<std::uint32_t>(array_dim));
    put64(payload, property_flags);
    putName(payload, rep_name);
    if (with_condition) {
        payload.push_back(condition);
    }
    if (bool_size != 0xFFU) {
        payload.push_back(bool_size);
        payload.push_back(native_bool);
    } else {
        for (int index = 0; index < extra_refs; ++index) {
            const std::int32_t value = index == 0 ? primary_ref : secondary_ref;
            put32(payload, static_cast<std::uint32_t>(value));
        }
    }
    return payload;
}

struct Decoded {
    uasset_native_object* object = nullptr;
};

Decoded decode_export(Fixture& fixture, std::uint32_t index) {
    Decoded decoded;
    uasset_error error{};
    const uasset_status status =
        uasset_package_decode_native_object(fixture.owner.get(), index, &decoded.object, &error);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "decode export %u failed: %s (%s)\n", index, error.message,
                     error.section);
    }
    CHECK(status == UASSET_OK && decoded.object != nullptr);
    return decoded;
}

Bytes encode_export(Fixture& fixture, const uasset_native_object* object) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    const uasset_status status = uasset_package_encode_native_object_payload(
        fixture.owner.get(), object, nullptr, 0U, &data, &size, &error);
    if (status != UASSET_OK) {
        std::fprintf(stderr, "encode failed: %s (%s)\n", error.message, error.section);
    }
    CHECK(status == UASSET_OK);
    Bytes result;
    if (data != nullptr) {
        result.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return result;
}

void test_all_legacy_property_classes() {
    struct ClassCase {
        const char* class_name;
        int extra_refs;
        bool is_bool;
    };
    const ClassCase cases[] = {
        {"UInt8Property", 0, false},
        {"UInt16Property", 0, false},
        {"UIntProperty", 0, false},
        {"UInt64Property", 0, false},
        {"UUInt16Property", 0, false},
        {"UUInt32Property", 0, false},
        {"UUInt64Property", 0, false},
        {"UFloatProperty", 0, false},
        {"UDoubleProperty", 0, false},
        {"UNameProperty", 0, false},
        {"UStrProperty", 0, false},
        {"UTextProperty", 0, false},
        {"UNumericProperty", 0, false},
        {"UObjectPropertyBase", 1, false},
        {"UObjectProperty", 1, false},
        {"UWeakObjectProperty", 1, false},
        {"ULazyObjectProperty", 1, false},
        {"USoftObjectProperty", 1, false},
        {"UClassProperty", 2, false},
        {"USoftClassProperty", 2, false},
        {"UInterfaceProperty", 1, false},
        {"UStructProperty", 1, false},
        {"UArrayProperty", 1, false},
        {"USetProperty", 1, false},
        {"UMapProperty", 2, false},
        {"UDelegateProperty", 1, false},
        {"UMulticastDelegateProperty", 1, false},
        {"UMulticastInlineDelegateProperty", 1, false},
        {"UMulticastSparseDelegateProperty", 1, false},
        {"UByteProperty", 1, false},
        {"UEnumProperty", 2, false},
        {"UBoolProperty", 0, true},
    };
    for (const ClassCase& item : cases) {
        Fixture fixture = make_fixture(3, 29, 21);
        const std::int32_t class_ref = add_class_import(fixture, item.class_name);
        const std::uint32_t field_name = add_name(fixture, "FieldA");
        const std::uint32_t rep_name = add_name(fixture, "RepNotify");
        const bool nested = std::strcmp(item.class_name, "UEnumProperty") == 0 ||
                            std::strcmp(item.class_name, "UArrayProperty") == 0 ||
                            std::strcmp(item.class_name, "USetProperty") == 0 ||
                            std::strcmp(item.class_name, "UMapProperty") == 0;
        const std::int32_t primary = nested ? 0 : -1;
        const std::int32_t secondary = nested ? 0 : -2;
        const Bytes payload = make_property_payload(0, 3, 0x1122334455667788ULL, rep_name, 7U,
                                                    item.is_bool ? 4U : 0xFFU, 0U, primary,
                                                    secondary, item.extra_refs, false, true);
        const std::uint32_t export_index =
            add_export(fixture, class_ref, field_name, payload, script_none().size());
        Decoded decoded = decode_export(fixture, export_index);
        if (decoded.object == nullptr) {
            continue;
        }
        uasset_native_object_info info{};
        CHECK(uasset_native_object_get_info(decoded.object, &info, nullptr) == UASSET_OK);
        CHECK(info.kind == UASSET_NATIVE_OBJECT_PROPERTY && info.has_schema_list == 1U &&
              info.property_count == 1U);
        CHECK(uasset_native_object_schema_node_count(decoded.object) >= 2U);
        uasset_schema_node_info root{};
        CHECK(uasset_native_object_get_schema_node(decoded.object, 0U, &root, nullptr) ==
                  UASSET_OK &&
              root.kind == 0U && root.property_count == 1U);
        uasset_schema_node_info field{};
        CHECK(uasset_native_object_get_schema_node(decoded.object, 1U, &field, nullptr) ==
                  UASSET_OK &&
              field.kind == 1U && field.array_dim == 3 &&
              field.property_flags == 0x1122334455667788ULL &&
              field.rep_notify_func.index == static_cast<int32_t>(rep_name) &&
              field.blueprint_replication_condition == 7U);
        if (item.is_bool) {
            CHECK(field.has_bool_layout == 1U && field.bool_bool_size == 4U &&
                  field.bool_native_bool == 0U && field.bool_field_size == 4U &&
                  field.bool_byte_offset == 0U && field.bool_byte_mask == 1U &&
                  field.bool_field_mask == 1U);
        }
        if (item.extra_refs == 1) {
            CHECK(field.has_object_ref == 1U && field.object_ref == primary);
        } else if (item.extra_refs == 2) {
            CHECK(field.has_object_ref == 1U && field.object_ref == primary &&
                  field.has_secondary_object_ref == 1U && field.secondary_object_ref == secondary);
        }
        CHECK(encode_export(fixture, decoded.object) == payload);
        uasset_native_object_release(decoded.object);
    }
}

void test_legacy_enum_and_core_gates() {
    {
        Fixture fixture = make_fixture(1, 29, 21);
        const std::int32_t class_ref = add_class_import(fixture, "UEnumProperty");
        const Bytes payload = make_property_payload(0, 1, 0U, add_name(fixture, "RepNotify"), 0U,
                                                    0xFFU, 0U, -1, -2, 2, false, true);
        const std::uint32_t index =
            add_export(fixture, class_ref, add_name(fixture, "FieldA"), payload, 9U);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(fixture.owner.get(), index, &object, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(object == nullptr);
    }
    {
        Fixture fixture = make_fixture(4, 29, 21);
        const std::int32_t class_ref = add_class_import(fixture, "UIntProperty");
        const Bytes payload = make_property_payload(0, 1, 0U, add_name(fixture, "RepNotify"), 0U,
                                                    0xFFU, 0U, 0, 0, 0, false, true);
        const std::uint32_t index =
            add_export(fixture, class_ref, add_name(fixture, "FieldA"), payload, 9U);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(fixture.owner.get(), index, &object, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(object == nullptr);
    }
    {
        Fixture fixture = make_fixture(3, 29, 21);
        const std::int32_t class_ref = add_class_import(fixture, "URemovedProperty");
        const Bytes payload = make_property_payload(0, 1, 0U, add_name(fixture, "RepNotify"), 0U,
                                                    0xFFU, 0U, 0, 0, 0, false, true);
        const std::uint32_t index =
            add_export(fixture, class_ref, add_name(fixture, "FieldA"), payload, 9U);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(fixture.owner.get(), index, &object, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(object == nullptr);
    }
}

void test_legacy_struct_single_children_chain() {
    Fixture fixture = make_fixture(3, 28, 21);
    const std::int32_t class_ref = add_class_import(fixture, "UIntProperty");
    const std::uint32_t rep = add_name(fixture, "RepNotify");
    /* Export 0: first field, Next -> export 1. */
    Bytes first = make_property_payload(2, 1, 0xAAULL, rep, 0U, 0xFFU, 0U, 0, 0, 0, true, true);
    const std::uint32_t first_index =
        add_export(fixture, class_ref, add_name(fixture, "FieldA"), first, 9U);
    /* Export 1: second field, Next -> null. */
    Bytes second = make_property_payload(0, 1, 0xBBULL, rep, 0U, 0xFFU, 0U, 0, 0, 0, true, true);
    const std::uint32_t second_index =
        add_export(fixture, class_ref, add_name(fixture, "FieldB"), second, 9U);
    /* Export 2: legacy ScriptStruct with UField Next, SuperStruct, single Children head. */
    Bytes struct_payload = script_none();
    put32(struct_payload, 0U);               /* lazy marker */
    put32(struct_payload, 0U);               /* UField Next */
    put32(struct_payload, 0U);               /* SuperStruct */
    put32(struct_payload, first_index + 1U); /* Children head */
    put32(struct_payload, 0U);               /* ScriptBytecodeSize */
    put32(struct_payload, 0U);               /* SerializedScriptSize */
    put32(struct_payload, 0x12345678U);      /* StructFlags */
    const std::int32_t struct_class = add_class_import(fixture, "ScriptStruct");
    const std::uint32_t struct_index =
        add_export(fixture, struct_class, add_name(fixture, "ScriptStruct"), struct_payload, 9U);
    Decoded decoded = decode_export(fixture, struct_index);
    if (decoded.object == nullptr) {
        return;
    }
    uasset_native_object_info info{};
    CHECK(uasset_native_object_get_info(decoded.object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_STRUCT && info.has_schema_list == 1U &&
          info.property_count == 2U && info.child_count == 2U && info.struct_flags == 0x12345678U);
    CHECK(uasset_native_object_schema_node_count(decoded.object) == 3U);
    uasset_schema_node_info node{};
    CHECK(uasset_native_object_get_schema_node(decoded.object, 1U, &node, nullptr) == UASSET_OK &&
          node.property_kind == 3U && node.array_dim == 1);
    CHECK(uasset_native_object_get_schema_node(decoded.object, 2U, &node, nullptr) == UASSET_OK &&
          node.property_kind == 3U);
    CHECK(encode_export(fixture, decoded.object) == struct_payload);
    uasset_native_object_release(decoded.object);
    (void)second_index;
}

void test_legacy_struct_array_children_and_nested_refs() {
    Fixture fixture = make_fixture(3, 29, 21);
    const std::uint32_t rep = add_name(fixture, "RepNotify");
    /* Export 0/1: two IntProperty fields. */
    const std::int32_t int_class = add_class_import(fixture, "UIntProperty");
    Bytes int_payload = make_property_payload(0, 1, 0ULL, rep, 0U, 0xFFU, 0U, 0, 0, 0, false, true);
    const std::uint32_t field0 =
        add_export(fixture, int_class, add_name(fixture, "FieldA"), int_payload, 9U);
    const std::uint32_t field1 =
        add_export(fixture, int_class, add_name(fixture, "FieldB"), int_payload, 9U);
    /* Export 2: ScriptStruct with array Children [0, field1, null, field0]. */
    Bytes struct_payload = script_none();
    put32(struct_payload, 0U); /* lazy marker */
    put32(struct_payload, 0U); /* SuperStruct */
    put32(struct_payload, 3U); /* Children count */
    put32(struct_payload, field1 + 1U);
    put32(struct_payload, field0 + 1U);
    put32(struct_payload, 0U);
    put32(struct_payload, 0U); /* ScriptBytecodeSize */
    put32(struct_payload, 0U); /* SerializedScriptSize */
    put32(struct_payload, 0x11112222U);
    const std::int32_t struct_class = add_class_import(fixture, "ScriptStruct");
    const std::uint32_t struct_index =
        add_export(fixture, struct_class, add_name(fixture, "ScriptStruct"), struct_payload, 9U);
    Decoded decoded = decode_export(fixture, struct_index);
    if (decoded.object == nullptr) {
        return;
    }
    uasset_native_object_info info{};
    CHECK(uasset_native_object_get_info(decoded.object, &info, nullptr) == UASSET_OK);
    CHECK(info.property_count == 2U && info.child_count == 3U);
    CHECK(uasset_native_object_schema_node_count(decoded.object) == 3U);
    CHECK(encode_export(fixture, decoded.object) == struct_payload);
    uasset_native_object_release(decoded.object);

    /* Nested legacy child property reference: UArrayProperty Inner -> export 0. */
    {
        Fixture nested = make_fixture(3, 29, 21);
        const std::uint32_t rep_name = add_name(nested, "RepNotify");
        const std::int32_t child_class = add_class_import(nested, "UIntProperty");
        Bytes child_payload =
            make_property_payload(0, 1, 0ULL, rep_name, 0U, 0xFFU, 0U, 0, 0, 0, false, true);
        const std::uint32_t child_index =
            add_export(nested, child_class, add_name(nested, "FieldB"), child_payload, 9U);
        const std::int32_t array_class = add_class_import(nested, "UArrayProperty");
        Bytes array_payload =
            make_property_payload(0, 1, 0ULL, rep_name, 0U, 0xFFU, 0U,
                                  static_cast<std::int32_t>(child_index + 1U), 0, 1, false, true);
        const std::uint32_t array_index =
            add_export(nested, array_class, add_name(nested, "FieldA"), array_payload, 9U);
        Decoded parent = decode_export(nested, array_index);
        if (parent.object == nullptr) {
            return;
        }
        CHECK(uasset_native_object_schema_node_count(parent.object) == 3U);
        uasset_schema_node_info node{};
        CHECK(uasset_native_object_get_schema_node(parent.object, 2U, &node, nullptr) ==
                  UASSET_OK &&
              node.role == 3U && node.property_kind == 3U);
        CHECK(encode_export(nested, parent.object) == array_payload);
        uasset_native_object_release(parent.object);
    }
}

void test_legacy_blueprint_condition_gate() {
    Fixture fixture = make_fixture(3, 29, 0);
    const std::int32_t class_ref = add_class_import(fixture, "UIntProperty");
    const std::uint32_t rep = add_name(fixture, "RepNotify");
    Bytes payload = make_property_payload(0, 1, 0ULL, rep, 0U, 0xFFU, 0U, 0, 0, 0, false, false);
    const std::uint32_t index =
        add_export(fixture, class_ref, add_name(fixture, "FieldA"), payload, 9U);
    Decoded decoded = decode_export(fixture, index);
    if (decoded.object != nullptr) {
        uasset_schema_node_info node{};
        CHECK(uasset_native_object_get_schema_node(decoded.object, 1U, &node, nullptr) ==
                  UASSET_OK &&
              node.blueprint_replication_condition == 0U);
        const Bytes encoded = encode_export(fixture, decoded.object);
        CHECK(encoded.size() == payload.size() + 1U);
        uasset_native_object_release(decoded.object);
    }
}

} // namespace

int main() {
    test_all_legacy_property_classes();
    test_legacy_enum_and_core_gates();
    test_legacy_struct_single_children_chain();
    test_legacy_struct_array_children_and_nested_refs();
    test_legacy_blueprint_condition_gate();
    if (GFailures != 0) {
        std::fprintf(stderr, "%d legacy schema check(s) failed\n", GFailures);
        return 1;
    }
    std::printf("[PASS] unit.legacy_uproperty_schema\n");
    return 0;
}
