// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/native_object.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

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

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

constexpr std::int32_t GUe4 = 522;

enum TestName : std::uint32_t {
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

const char* const GNames[N_COUNT] = {"None",         "/Script/CoreUObject",
                                     "Package",      "Class",
                                     "Object",       "Asset",
                                     "ScriptStruct", "Function",
                                     "IntProperty",  "FieldA",
                                     "RepNotify",    "FuncName",
                                     "ConfigName",   "Field"};

void put_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void put_u16(std::vector<std::uint8_t>& out, std::uint16_t value, bool swapped) {
    if (swapped) {
        put_u8(out, static_cast<std::uint8_t>(value >> 8U));
        put_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    } else {
        put_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
        put_u8(out, static_cast<std::uint8_t>(value >> 8U));
    }
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t byte = swapped ? 3U - index : index;
        put_u8(out, static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void put_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t byte = swapped ? 7U - index : index;
        put_u8(out, static_cast<std::uint8_t>(value >> (8U * byte)));
    }
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, bool swapped,
              std::int32_t number = 0) {
    put_u32(out, index, swapped);
    put_u32(out, static_cast<std::uint32_t>(number), swapped);
}

std::vector<std::uint8_t> script_none(bool swapped) {
    std::vector<std::uint8_t> out;
    put_u8(out, 0U); /* root class control */
    put_name(out, N_NONE, swapped);
    return out;
}

void append_lazy_marker(std::vector<std::uint8_t>& out, bool swapped) {
    put_u32(out, 0U, swapped);
}

void append_lazy_marker_guid(std::vector<std::uint8_t>& out, const std::uint32_t words[4],
                             bool swapped) {
    put_u32(out, 1U, swapped);
    for (std::uint32_t index = 0U; index < 4U; ++index)
        put_u32(out, words[index], swapped);
}

void append_schema_int(std::vector<std::uint8_t>& out, bool swapped) {
    put_u32(out, 1U, swapped);
    put_name(out, N_INT_PROPERTY, swapped);
    put_name(out, N_FIELD_A, swapped);
    put_u32(out, 0U, swapped); /* FlagsPrivateDummy */
    put_u32(out, 0U, swapped); /* metadata presence */
    put_u32(out, 1U, swapped); /* ArrayDim */
    put_u32(out, 4U, swapped); /* ElementSize */
    put_u64(out, 0U, swapped);
    put_u16(out, 0U, swapped);
    put_name(out, N_REP_NOTIFY, swapped);
    put_u8(out, 0U);
}

void append_script_section(std::vector<std::uint8_t>& out, std::uint32_t buffer_size,
                           const std::vector<std::uint8_t>& bytes, bool swapped) {
    put_u32(out, buffer_size, swapped);
    put_u32(out, static_cast<std::uint32_t>(bytes.size()), swapped);
    out.insert(out.end(), bytes.begin(), bytes.end());
}

PackageOwner make_package(const std::vector<std::uint8_t>& payload, std::uint32_t class_name,
                          std::int64_t script_start, std::int64_t script_end, bool swapped,
                          bool exact_uclass = false) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    if (package == nullptr)
        return package;
    package->package.summary.versions.ue4 = GUe4;
    for (std::uint32_t name = N_CORE; name < N_COUNT; ++name) {
        std::uint32_t index = 0U;
        CHECK(uasset_package_add_name(package.get(), GNames[name], &index, nullptr) == UASSET_OK &&
              index == name);
    }
    uasset_import_info import{};
    import.class_package.index = N_CORE;
    import.class_name.index = N_PACKAGE;
    import.object_name.index = N_CORE;
    std::uint32_t index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = N_CLASS;
    import.outer_index = -1;
    import.object_name.index = class_name;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info entry{};
    entry.class_index = exact_uclass ? 0 : -2;
    entry.object_name.index = exact_uclass ? N_CLASS : N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = script_start;
    entry.script_serialization_end_offset = script_end;
    CHECK(uasset_package_add_export(package.get(), &entry, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    package->package.byte_swapped = swapped;
    return package;
}

std::vector<std::uint8_t> encode_ok(const uasset_package* package,
                                    const uasset_native_object* object,
                                    const std::uint8_t* script = nullptr,
                                    std::size_t script_size = 0U) {
    std::uint8_t* data = nullptr;
    std::size_t size = 0U;
    uasset_error error{};
    CHECK(uasset_package_encode_native_object_payload(package, object, script, script_size, &data,
                                                      &size, &error) == UASSET_OK);
    std::vector<std::uint8_t> result;
    if (data != nullptr)
        result.assign(data, data + size);
    uasset_buffer_release(data);
    return result;
}

bool decode_ok(uasset_package* package, uasset_native_object** out) {
    *out = nullptr;
    return uasset_package_decode_native_object(package, 0U, out, nullptr) == UASSET_OK &&
           *out != nullptr;
}

void test_struct_roundtrip(bool swapped) {
    const std::vector<std::uint8_t> script = script_none(swapped);
    std::vector<std::uint8_t> payload = script;
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append_lazy_marker(payload, swapped);
    put_u32(payload, 0U, swapped); /* SuperStruct */
    put_u32(payload, 1U, swapped); /* Children count */
    put_u32(payload, 1U, swapped); /* Child reference */
    append_schema_int(payload, swapped);
    const std::vector<std::uint8_t> code = {'A', 'B', 'C'};
    append_script_section(payload, 5U, code, swapped);
    put_u32(payload, 0x12345678U, swapped); /* StructFlags */
    PackageOwner package = make_package(payload, N_SCRIPT_STRUCT, 0, script_end, swapped);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(decode_ok(package.get(), &object));
    if (object == nullptr)
        return;
    const std::uint8_t* stored_script = nullptr;
    std::size_t stored_size = 0U;
    CHECK(uasset_native_object_get_script_stream(object, &stored_script, &stored_size, nullptr) ==
          UASSET_OK);
    CHECK(stored_size == script.size() &&
          std::memcmp(stored_script, script.data(), script.size()) == 0);
    CHECK(encode_ok(package.get(), object) == payload);
    CHECK(encode_ok(package.get(), object, script.data(), script.size()) == payload);
    uasset_error error{};
    std::uint8_t* unchanged_data = nullptr;
    std::size_t unchanged_size = 77U;
    const std::uint8_t bad_script[1] = {0xFFU};
    CHECK(uasset_package_encode_native_object_payload(package.get(), object, bad_script, 1U,
                                                      &unchanged_data, &unchanged_size,
                                                      &error) == UASSET_ERROR_MALFORMED_PROPERTY);
    CHECK(unchanged_data == nullptr && unchanged_size == 77U);
    uasset_native_object_release(object);
}

void test_function_roundtrip(bool swapped) {
    const std::vector<std::uint8_t> script = script_none(swapped);
    std::vector<std::uint8_t> payload = script;
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append_lazy_marker(payload, swapped);
    put_u32(payload, 0U, swapped); /* SuperStruct */
    put_u32(payload, 0U, swapped); /* Children count */
    put_u32(payload, 0U, swapped); /* Schema count */
    append_script_section(payload, 0U, {}, swapped);
    put_u32(payload, 0x40U, swapped);                          /* FunctionFlags FUNC_Net */
    put_u16(payload, static_cast<std::uint16_t>(-2), swapped); /* RepOffset */
    put_u32(payload, 1U, swapped);                             /* EventGraphFunction */
    put_u32(payload, 3U, swapped);                             /* EventGraphCallOffset */
    PackageOwner package = make_package(payload, N_FUNCTION, 0, script_end, swapped);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(decode_ok(package.get(), &object));
    if (object == nullptr)
        return;
    CHECK(encode_ok(package.get(), object) == payload);
    uasset_native_object_release(object);
}

void test_field_roundtrip(bool swapped) {
    const std::vector<std::uint8_t> script = script_none(swapped);
    std::vector<std::uint8_t> payload = script;
    const std::int64_t script_end = static_cast<std::int64_t>(payload.size());
    append_lazy_marker(payload, swapped);
    put_u8(payload, 0xAAU);
    put_u8(payload, 0xBBU);
    PackageOwner package = make_package(payload, N_FIELD, 0, script_end, swapped);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(decode_ok(package.get(), &object));
    if (object == nullptr)
        return;
    CHECK(encode_ok(package.get(), object) == payload);
    uasset_native_object_release(object);
}

/** Independent manual big-endian exact-UClass payload vector. */
/* Independent manual big-endian exact-UClass payload vector. */
const std::uint8_t GExactUClassSwappedPayload[] = {
    0x00, 0x00, 0x00, 0x01,                         /* bHasGuid */
    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, /* Guid A, B */
    0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x00, /* Guid C, D */
    0x00, 0x00, 0x00, 0x00,                         /* SuperStruct */
    0x00, 0x00, 0x00, 0x00,                         /* Children count */
    0x00, 0x00, 0x00, 0x00,                         /* schema PropertyCount */
    0x00, 0x00, 0x00, 0x00,                         /* ScriptBytecodeSize */
    0x00, 0x00, 0x00, 0x00,                         /* SerializedScriptSize */
    0x00, 0x00, 0x00, 0x01,                         /* FuncMap count */
    0x00, 0x00, 0x00, 0x0B, 0x00, 0x00, 0x00, 0x00, /* FuncMap FName */
    0x00, 0x00, 0x00, 0x01,                         /* Function ref */
    0x00, 0x00, 0xAB, 0xCD,                         /* ClassFlags */
    0x00, 0x00, 0x00, 0x00,                         /* ClassWithin */
    0x00, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00, 0x00, /* ClassConfigName */
    0x00, 0x00, 0x00, 0x01,                         /* Interfaces count */
    0x00, 0x00, 0x00, 0x01,                         /* Interface class */
    0x00, 0x00, 0x00, 0x08,                         /* PointerOffset */
    0x00, 0x00, 0x00, 0x01,                         /* bImplementedByK2 */
    0x00, 0x00, 0x00, 0x00,                         /* ClassGeneratedBy */
    0x00, 0x00, 0x00, 0x01,                         /* bDeprecatedForceScriptOrder */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* dummy FName */
    0x00, 0x00, 0x00, 0x01,                         /* bCooked */
    0x00, 0x00, 0x00, 0x01,                         /* CDO ref */
    0x11, 0x22                                      /* opaque trailing */
};

/** Independent manual big-endian UFunction payload vector. */
const std::uint8_t GFunctionSwappedPayload[] = {
    0x00,                                           /* root class control */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* script None FName */
    0x00, 0x00, 0x00, 0x00,                         /* lazy marker */
    0x00, 0x00, 0x00, 0x00,                         /* SuperStruct */
    0x00, 0x00, 0x00, 0x00,                         /* Children count */
    0x00, 0x00, 0x00, 0x00,                         /* schema PropertyCount */
    0x00, 0x00, 0x00, 0x00,                         /* ScriptBytecodeSize */
    0x00, 0x00, 0x00, 0x00,                         /* SerializedScriptSize */
    0x00, 0x00, 0x00, 0x40,                         /* FunctionFlags FUNC_Net */
    0xFF, 0xFE,                                     /* RepOffset -2 */
    0x00, 0x00, 0x00, 0x01,                         /* EventGraphFunction */
    0x00, 0x00, 0x00, 0x03                          /* EventGraphCallOffset */
};

void test_independent_big_endian_vectors() {
    CHECK(sizeof(GExactUClassSwappedPayload) == 114U);
    CHECK(sizeof(GFunctionSwappedPayload) == 47U);
    const std::vector<std::uint8_t> expected_uclass(std::begin(GExactUClassSwappedPayload),
                                                    std::end(GExactUClassSwappedPayload));
    {
        const std::uint32_t guid[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
        std::vector<std::uint8_t> payload;
        append_lazy_marker_guid(payload, guid, true);
        put_u32(payload, 0U, true);
        put_u32(payload, 0U, true);
        put_u32(payload, 0U, true);
        append_script_section(payload, 0U, {}, true);
        put_u32(payload, 1U, true);
        put_name(payload, N_FUNC_NAME, true);
        put_u32(payload, 1U, true);
        put_u32(payload, 0xABCDU, true);
        put_u32(payload, 0U, true);
        put_name(payload, N_CONFIG_NAME, true);
        put_u32(payload, 1U, true);
        put_u32(payload, 1U, true);
        put_u32(payload, 8U, true);
        put_u32(payload, 1U, true);
        put_u32(payload, 0U, true);
        put_u32(payload, 1U, true);
        put_name(payload, N_NONE, true);
        put_u32(payload, 1U, true);
        put_u32(payload, 1U, true);
        put_u8(payload, 0x11U);
        put_u8(payload, 0x22U);
        CHECK(payload == expected_uclass);
        PackageOwner package = make_package(payload, N_CLASS, 0, 0, true, true);
        CHECK(package != nullptr);
        uasset_native_object* object = nullptr;
        CHECK(decode_ok(package.get(), &object));
        if (object != nullptr) {
            CHECK(encode_ok(package.get(), object) == expected_uclass);
            uasset_native_object_release(object);
        }
    }
    const std::vector<std::uint8_t> expected_function(std::begin(GFunctionSwappedPayload),
                                                      std::end(GFunctionSwappedPayload));
    {
        std::vector<std::uint8_t> payload;
        payload.push_back(0U);
        put_name(payload, N_NONE, true);
        append_lazy_marker(payload, true);
        put_u32(payload, 0U, true);
        put_u32(payload, 0U, true);
        put_u32(payload, 0U, true);
        append_script_section(payload, 0U, {}, true);
        put_u32(payload, 0x40U, true);
        put_u16(payload, static_cast<std::uint16_t>(-2), true);
        put_u32(payload, 1U, true);
        put_u32(payload, 3U, true);
        CHECK(payload == expected_function);
        PackageOwner package = make_package(payload, N_FUNCTION, 0, 9, true);
        CHECK(package != nullptr);
        uasset_native_object* object = nullptr;
        CHECK(decode_ok(package.get(), &object));
        if (object != nullptr) {
            CHECK(encode_ok(package.get(), object) == expected_function);
            uasset_native_object_release(object);
        }
    }
}

void test_exact_uclass_roundtrip(bool swapped) {
    const std::uint32_t guid[4] = {0x11223344U, 0x55667788U, 0x99AABBCCU, 0xDDEEFF00U};
    std::vector<std::uint8_t> payload;
    append_lazy_marker_guid(payload, guid, swapped);
    put_u32(payload, 0U, swapped); /* SuperStruct */
    put_u32(payload, 0U, swapped); /* Children */
    put_u32(payload, 0U, swapped); /* Schema count */
    append_script_section(payload, 0U, {}, swapped);
    put_u32(payload, 1U, swapped); /* FuncMap count */
    put_name(payload, N_FUNC_NAME, swapped);
    put_u32(payload, 1U, swapped);      /* Function ref */
    put_u32(payload, 0xABCDU, swapped); /* ClassFlags */
    put_u32(payload, 0U, swapped);      /* ClassWithin */
    put_name(payload, N_CONFIG_NAME, swapped);
    put_u32(payload, 1U, swapped);      /* Interfaces count */
    put_u32(payload, 1U, swapped);      /* Interface class */
    put_u32(payload, 8U, swapped);      /* PointerOffset */
    put_u32(payload, 1U, swapped);      /* bImplementedByK2 */
    put_u32(payload, 0U, swapped);      /* ClassGeneratedBy */
    put_u32(payload, 1U, swapped);      /* bDeprecatedForceScriptOrder */
    put_name(payload, N_NONE, swapped); /* dummy FName */
    put_u32(payload, 1U, swapped);      /* bCooked */
    put_u32(payload, 1U, swapped);      /* CDO ref */
    put_u8(payload, 0x11U);
    put_u8(payload, 0x22U);
    CHECK(swapped ? payload == std::vector<std::uint8_t>(std::begin(GExactUClassSwappedPayload),
                                                         std::end(GExactUClassSwappedPayload))
                  : payload.size() == 114U);
    PackageOwner package = make_package(payload, N_CLASS, 0, 0, swapped, true);
    CHECK(package != nullptr);
    uasset_native_object* object = nullptr;
    CHECK(decode_ok(package.get(), &object));
    if (object == nullptr)
        return;
    const std::uint8_t* stored = nullptr;
    std::size_t stored_size = 99U;
    CHECK(uasset_native_object_get_script_stream(object, &stored, &stored_size, nullptr) ==
          UASSET_OK);
    CHECK(stored == nullptr && stored_size == 0U);
    CHECK(encode_ok(package.get(), object) == payload);
    uasset_native_object_release(object);
}

} // namespace

int main() {
    test_independent_big_endian_vectors();
    for (int swapped = 0; swapped <= 1; ++swapped) {
        const bool sw = swapped != 0;
        test_struct_roundtrip(sw);
        test_function_roundtrip(sw);
        test_field_roundtrip(sw);
        test_exact_uclass_roundtrip(sw);
    }
    return GFailures != 0 ? 1 : 0;
}
