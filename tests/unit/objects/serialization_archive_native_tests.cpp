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
#include "objects/native_object.h"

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

const uasset_custom_version_key GCoreKey{0x375EC13CU, 0x06E448FBU, 0xB50084F0U, 0x262A717EU};
constexpr std::int32_t GCurrentUe5 = 1018;

enum NameIndex : std::uint32_t {
    N_NONE = 0,
    N_CORE,
    N_PACKAGE,
    N_CLASS,
    N_OBJECT,
    N_ASSET,
    N_SCRIPT_STRUCT,
    N_FUNCTION,
    N_INT_PROPERTY,
    N_FIELD_A,
    N_REP_NOTIFY,
    N_FUNC_NAME,
    N_CONFIG_NAME,
    N_FIELD,
    N_COUNT
};

const char* const GNames[N_COUNT] = {
    "None",         "/Script/CoreUObject",
    "Package",      "Class",
    "Object",       "Asset",
    "ScriptStruct", "Function",
    "IntProperty",  "FieldA",
    "RepNotify",    "FuncName",
    "ConfigName",   "Field",
};

void put16(Bytes& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        return;
    }
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void put32(Bytes& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        out.push_back(static_cast<std::uint8_t>((value >> (8U * byte)) & 0xFFU));
    }
}

void putName(Bytes& out, std::uint32_t index, bool swapped) {
    put32(out, index, swapped);
    put32(out, 0U, swapped);
}

Bytes script_none(bool swapped) {
    Bytes out;
    out.push_back(0U);
    putName(out, N_NONE, swapped);
    return out;
}

Bytes make_struct_payload(bool swapped) {
    Bytes payload = script_none(swapped);
    put32(payload, 0U, swapped);          /* lazy marker */
    put32(payload, 0U, swapped);          /* SuperStruct */
    put32(payload, 0U, swapped);          /* Children count */
    put32(payload, 0U, swapped);          /* Schema PropertyCount */
    put32(payload, 0U, swapped);          /* ScriptBytecodeSize */
    put32(payload, 0U, swapped);          /* SerializedScriptSize */
    put32(payload, 0x12345678U, swapped); /* StructFlags */
    return payload;
}

Bytes make_function_payload(bool swapped, bool net, bool event_graph, bool duplicate) {
    Bytes payload = script_none(swapped);
    put32(payload, 0U, swapped); /* lazy marker */
    put32(payload, 0U, swapped); /* SuperStruct */
    put32(payload, 0U, swapped); /* Children count */
    put32(payload, 0U, swapped); /* Schema PropertyCount */
    put32(payload, 0U, swapped); /* ScriptBytecodeSize */
    put32(payload, 0U, swapped); /* SerializedScriptSize */
    put32(payload, net ? 0x40U : 0U, swapped);
    if (net) {
        put16(payload, static_cast<std::uint16_t>(-2), swapped);
    }
    if (event_graph) {
        put32(payload, 1U, swapped); /* EventGraphFunction */
        put32(payload, 3U, swapped); /* EventGraphCallOffset */
    }
    if (duplicate) {
        put32(payload, static_cast<std::uint32_t>(2), swapped);
        put32(payload, static_cast<std::uint32_t>(16), swapped);
        put32(payload, static_cast<std::uint32_t>(8), swapped);
        put32(payload, static_cast<std::uint32_t>(-2), swapped);
    }
    return payload;
}

PackageOwner make_package(const Bytes& payload, std::uint32_t class_name, std::int64_t script_start,
                          std::int64_t script_end, bool swapped, bool exact_uclass,
                          std::int32_t ue4, std::int32_t core_version = -1) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr) {
        return package;
    }
    package->package.summary.versions.ue4 = ue4;
    package->package.summary.versions.ue5 = GCurrentUe5;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    for (std::uint32_t name = N_CORE; name < N_COUNT; ++name) {
        std::uint32_t index = 0U;
        if (uasset_package_add_name(package.get(), GNames[name], &index, nullptr) != UASSET_OK ||
            index != name) {
            return PackageOwner(nullptr, uasset_package_release);
        }
    }
    uasset_import_info outer{};
    outer.class_package.index = N_CORE;
    outer.class_name.index = N_PACKAGE;
    outer.object_name.index = N_CORE;
    std::uint32_t index = 0U;
    if (uasset_package_add_import(package.get(), &outer, &index, nullptr) != UASSET_OK ||
        index != 0U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_import_info type_import{};
    type_import.class_package.index = N_CORE;
    type_import.class_name.index = N_CLASS;
    type_import.outer_index = -1;
    type_import.object_name.index = class_name;
    if (uasset_package_add_import(package.get(), &type_import, &index, nullptr) != UASSET_OK ||
        index != 1U) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    if (core_version >= 0 && uasset_package_declare_custom_version(
                                 package.get(), GCoreKey, core_version, nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    uasset_export_info entry{};
    entry.class_index = exact_uclass ? 0 : -2;
    entry.object_name.index = exact_uclass ? N_CLASS : N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    if (uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                  nullptr) != UASSET_OK) {
        return PackageOwner(nullptr, uasset_package_release);
    }
    return package;
}

std::vector<std::uint8_t> encode_c_api(const uasset_package* package,
                                       const uasset_native_object* object) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    CHECK(uasset_package_encode_native_object_payload(package, object, nullptr, 0U, &data, &size,
                                                      &error) == UASSET_OK);
    std::vector<std::uint8_t> result;
    if (data != nullptr) {
        result.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return result;
}

void uclass_gate_and_lazy_guid(bool swapped) {
    Bytes payload;
    const std::uint32_t guid_words[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    put32(payload, 1U, swapped); /* lazy marker present */
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        put32(payload, guid_words[index], swapped);
    }
    put32(payload, 0U, swapped); /* SuperStruct */
    put32(payload, 0U, swapped); /* Children count */
    put32(payload, 0U, swapped); /* Schema PropertyCount */
    put32(payload, 0U, swapped); /* ScriptBytecodeSize */
    put32(payload, 0U, swapped); /* SerializedScriptSize */
    put32(payload, 1U, swapped); /* FuncMap count */
    putName(payload, N_FUNC_NAME, swapped);
    put32(payload, 1U, swapped);      /* Function ref */
    put32(payload, 0xABCDU, swapped); /* ClassFlags */
    put32(payload, 0U, swapped);      /* ClassWithin */
    putName(payload, N_CONFIG_NAME, swapped);
    /* Interfaces are absent before UE4=361. */
    put32(payload, 0U, swapped);       /* ClassGeneratedBy */
    put32(payload, 1U, swapped);       /* bDeprecatedForceScriptOrder */
    putName(payload, N_NONE, swapped); /* dummy FName */
    /* bCooked is absent before UE4=241. */
    put32(payload, 1U, swapped); /* ClassDefaultObject */
    payload.push_back(0x11U);
    payload.push_back(0x22U);

    PackageOwner package = make_package(payload, N_CLASS, 0, 0, swapped, true, 240);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_native_object* object = nullptr;
    CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) == UASSET_OK);
    CHECK(object != nullptr);
    if (object == nullptr) {
        return;
    }
    uasset_native_object_info info{};
    CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
    CHECK(info.kind == UASSET_NATIVE_OBJECT_CLASS && info.has_lazy_guid == 1U);
    CHECK(info.lazy_guid_words[0] == guid_words[0] && info.lazy_guid_words[3] == guid_words[3]);
    CHECK(info.func_map_count == 1U && info.interface_count == 0U && info.has_is_cooked == 0U);
    CHECK(info.class_generated_by == 0 && info.class_flags == 0xABCDU);
    CHECK(info.has_deprecated_force_script_order == 1U && info.deprecated_force_script_order == 1U);
    CHECK(info.trailing_size == 2U);
    CHECK(encode_c_api(package.get(), object) == payload);
    uasset_native_object_release(object);

    // bCooked is rejected before its version gate during encode.
    libuasset::ValueResult<libuasset::NativeObjectSnapshot> decoded =
        libuasset::decode_native_object(package->package, 0U, nullptr, false);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
        libuasset::NativeObjectSnapshot mutated = *decoded;
        mutated.info.has_is_cooked = true;
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_native_object_payload(package->package, mutated,
                                                    decoded->script_stream, false);
        CHECK(!encoded.has_value());
        if (!encoded.has_value()) {
            CHECK(encoded.error().category == libuasset::ErrorCategory::malformed_property);
            CHECK(std::strcmp(encoded.error().section.c_str(), "native-object-encode") == 0);
            CHECK(std::strcmp(encoded.error().path.c_str(), "UClass.bCooked") == 0);
            CHECK(std::strcmp(encoded.error().limit.c_str(), "absent") == 0);
            CHECK(std::strstr(encoded.error().message.c_str(),
                              "bCooked is absent before its version gate") != nullptr);
        }
    }
}

void function_event_graph_gate(bool swapped) {
    // Below UE4=451 the EventGraph fields are omitted.
    {
        Bytes payload = make_function_payload(swapped, false, false, false);
        PackageOwner package = make_package(payload, N_FUNCTION, 0, 9, swapped, false, 450);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_native_object* object = nullptr;
            CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) ==
                  UASSET_OK);
            CHECK(object != nullptr);
            if (object != nullptr) {
                uasset_native_object_info info{};
                CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
                CHECK(info.has_event_graph == 0U && info.trailing_size == 0U);
                CHECK(encode_c_api(package.get(), object) == payload);
                uasset_native_object_release(object);
            }
        }
    }
    // At UE4=451 and above EventGraphFunction/CallOffset are present.
    {
        Bytes payload = make_function_payload(swapped, true, true, false);
        PackageOwner package = make_package(payload, N_FUNCTION, 0, 9, swapped, false, 451);
        CHECK(package != nullptr);
        if (package != nullptr) {
            uasset_native_object* object = nullptr;
            CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, nullptr) ==
                  UASSET_OK);
            CHECK(object != nullptr);
            if (object != nullptr) {
                uasset_native_object_info info{};
                CHECK(uasset_native_object_get_info(object, &info, nullptr) == UASSET_OK);
                CHECK(info.has_rep_offset == 1U && info.rep_offset == -2);
                CHECK(info.has_event_graph == 1U && info.event_graph_function == 1 &&
                      info.event_graph_call_offset == 3);
                CHECK(encode_c_api(package.get(), object) == payload);
                uasset_native_object_release(object);
            }
        }
    }
    // Duplication-only UFunction fields round-trip through the shared layout.
    {
        Bytes payload = make_function_payload(swapped, true, true, true);
        PackageOwner package = make_package(payload, N_FUNCTION, 0, 9, swapped, false, 451);
        CHECK(package != nullptr);
        if (package != nullptr) {
            libuasset::ValueResult<libuasset::NativeObjectSnapshot> decoded =
                libuasset::decode_native_object(package->package, 0U, nullptr, true);
            CHECK(decoded.has_value());
            if (decoded.has_value()) {
                CHECK(decoded->info.has_duplicate_fields);
                const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                    libuasset::encode_native_object_payload(package->package, *decoded,
                                                            decoded->script_stream, true);
                CHECK(encoded.has_value() && *encoded == payload);
            }
        }
    }
}

void decode_error_mapping() {
    const bool swapped = false;
    // Invalid lazy marker boolean.
    {
        Bytes payload = script_none(swapped);
        put32(payload, 2U, swapped);
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(object == nullptr && std::strcmp(error.section, "native-object") == 0);
        CHECK(std::strstr(error.message, "Missing or malformed lazy GUID marker") != nullptr);
        CHECK(error.has_offset != 0U && error.offset == 9U);
    }
    // Zero lazy GUID annotation.
    {
        Bytes payload = script_none(swapped);
        put32(payload, 1U, swapped);
        for (std::uint32_t index = 0U; index < 4U; ++index) {
            put32(payload, 0U, swapped);
        }
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(object == nullptr && std::strcmp(error.section, "native-object") == 0);
        CHECK(std::strstr(error.message, "Lazy GUID annotation is zero") != nullptr);
        CHECK(error.has_offset != 0U && error.offset == 13U);
    }
    // Truncated lazy GUID annotation after a present marker bool32.
    {
        Bytes payload = script_none(swapped);
        put32(payload, 1U, swapped);
        for (std::uint32_t index = 0U; index < 2U; ++index) {
            put32(payload, 0U, swapped);
        }
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(object == nullptr && std::strcmp(error.section, "native-object") == 0);
        CHECK(std::strstr(error.message, "Truncated lazy GUID annotation") != nullptr);
        CHECK(error.has_offset != 0U && error.offset == 13U);
    }
    // Truncated UStruct Children count after SuperStruct.
    {
        Bytes payload = script_none(swapped);
        put32(payload, 0U, swapped); /* marker */
        put32(payload, 0U, swapped); /* SuperStruct */
        payload.push_back(0U);
        payload.push_back(0U);
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(object == nullptr && std::strcmp(error.section, "native-object") == 0);
        CHECK(std::strstr(error.message, "UStruct Children count is truncated") != nullptr);
        CHECK(error.has_offset != 0U && error.offset == 17U);
    }
    // Truncated UStruct script size fields after the schema list.
    {
        Bytes payload = script_none(swapped);
        put32(payload, 0U, swapped); /* marker */
        put32(payload, 0U, swapped); /* SuperStruct */
        put32(payload, 0U, swapped); /* Children count */
        put32(payload, 0U, swapped); /* Schema PropertyCount */
        payload.push_back(0U);
        payload.push_back(0U);
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
        uasset_native_object* object = nullptr;
        uasset_error error{};
        CHECK(uasset_package_decode_native_object(package.get(), 0U, &object, &error) ==
              UASSET_ERROR_MALFORMED_PROPERTY);
        CHECK(object == nullptr && std::strcmp(error.section, "native-object") == 0);
        CHECK(std::strstr(error.message, "Truncated UStruct script size fields") != nullptr);
        CHECK(error.has_offset != 0U && error.offset == 25U);
    }
    // Legacy pre-FProperties schema custom version omits the schema list and
    // decodes the documented legacy UStruct base.
    {
        Bytes payload = script_none(swapped);
        put32(payload, 0U, swapped);          /* lazy marker */
        put32(payload, 0U, swapped);          /* SuperStruct */
        put32(payload, 0U, swapped);          /* Children count */
        put32(payload, 0U, swapped);          /* ScriptBytecodeSize */
        put32(payload, 0U, swapped);          /* SerializedScriptSize */
        put32(payload, 0x12345678U, swapped); /* StructFlags */
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522, 3);
        CHECK(package != nullptr);
        libuasset::NativeDecodeFailure failure = libuasset::NativeDecodeFailure::none;
        const libuasset::ValueResult<libuasset::NativeObjectSnapshot> decoded =
            libuasset::decode_native_object_classified(package->package, 0U, failure, nullptr,
                                                       false);
        CHECK(decoded.has_value() && failure == libuasset::NativeDecodeFailure::none);
        if (decoded.has_value()) {
            CHECK(decoded->info.kind == libuasset::NativeObjectKind::struct_type);
            CHECK(decoded->info.has_schema_list && decoded->info.property_count == 0U);
            CHECK(decoded->info.struct_flags == 0x12345678U);
            CHECK(decoded->schema.nodes.size() == 1U);
            const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
                libuasset::encode_native_object_payload(package->package, *decoded,
                                                        decoded->script_stream, false);
            CHECK(encoded.has_value() && *encoded == payload);
        }
    }
    // Pre-UE5 packages are rejected with unsupported_version classification.
    {
        Bytes payload = make_struct_payload(swapped);
        PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
        package->package.summary.versions.ue5 = 999;
        libuasset::NativeDecodeFailure failure = libuasset::NativeDecodeFailure::none;
        const libuasset::ValueResult<libuasset::NativeObjectSnapshot> decoded =
            libuasset::decode_native_object_classified(package->package, 0U, failure, nullptr,
                                                       false);
        CHECK(!decoded.has_value());
        CHECK(failure == libuasset::NativeDecodeFailure::unsupported_version);
        if (!decoded.has_value()) {
            CHECK(decoded.error().category == libuasset::ErrorCategory::unsupported_operation);
            CHECK(std::strstr(decoded.error().message.c_str(),
                              "Native UStruct-family decoding requires a supported UE5 package") !=
                  nullptr);
        }
    }
}

void encode_validation_mapping() {
    const bool swapped = false;
    Bytes payload = make_struct_payload(swapped);
    PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, 9, swapped, false, 522);
    libuasset::ValueResult<libuasset::NativeObjectSnapshot> decoded =
        libuasset::decode_native_object(package->package, 0U, nullptr, false);
    CHECK(decoded.has_value());
    if (!decoded.has_value()) {
        return;
    }
    CHECK(decoded->info.has_schema_list && decoded->info.has_script_bytecode);
    // Baseline encode is byte-identical.
    {
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_native_object_payload(package->package, *decoded,
                                                    decoded->script_stream, false);
        CHECK(encoded.has_value() && *encoded == payload);
    }
    // Children count disagreement preserves path and limit fields.
    {
        libuasset::NativeObjectSnapshot mutated = *decoded;
        mutated.info.child_count = 1U;
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_native_object_payload(package->package, mutated,
                                                    decoded->script_stream, false);
        CHECK(!encoded.has_value());
        if (!encoded.has_value()) {
            CHECK(encoded.error().category == libuasset::ErrorCategory::invalid_argument);
            CHECK(std::strcmp(encoded.error().section.c_str(), "native-object-encode") == 0);
            CHECK(std::strcmp(encoded.error().path.c_str(), "UStruct.Children") == 0);
            CHECK(std::strcmp(encoded.error().limit.c_str(), "count-match") == 0);
        }
    }
    // Script bytecode presence is required.
    {
        libuasset::NativeObjectSnapshot mutated = *decoded;
        mutated.info.has_script_bytecode = false;
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_native_object_payload(package->package, mutated,
                                                    decoded->script_stream, false);
        CHECK(!encoded.has_value());
        if (!encoded.has_value()) {
            CHECK(encoded.error().category == libuasset::ErrorCategory::invalid_argument);
            CHECK(std::strcmp(encoded.error().path.c_str(), "UStruct.Script") == 0);
            CHECK(std::strcmp(encoded.error().limit.c_str(), "serialized-size=bytecode-size") == 0);
        }
    }
    // Zero lazy GUID is rejected with its original path and limit.
    {
        libuasset::NativeObjectSnapshot mutated = *decoded;
        mutated.info.has_lazy_guid = true;
        mutated.info.lazy_guid_words = {0U, 0U, 0U, 0U};
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_native_object_payload(package->package, mutated,
                                                    decoded->script_stream, false);
        CHECK(!encoded.has_value());
        if (!encoded.has_value()) {
            CHECK(encoded.error().category == libuasset::ErrorCategory::invalid_argument);
            CHECK(std::strcmp(encoded.error().path.c_str(), "NativeObject.LazyGuid") == 0);
            CHECK(std::strcmp(encoded.error().limit.c_str(), "nonzero") == 0);
        }
    }
}

} // namespace

int main() {
    for (const bool swapped : {false, true}) {
        uclass_gate_and_lazy_guid(swapped);
        function_event_graph_gate(swapped);
    }
    decode_error_mapping();
    encode_validation_mapping();
    return GFailures != 0 ? 1 : 0;
}
