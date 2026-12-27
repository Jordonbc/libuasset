// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/tagged_struct_writer.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "api/common/c_api_internal.h"
#include "property/properties.h"

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum TestName : uint32_t {
    N_NONE = 0,
    N_INT,
    N_BYTE,
    N_OBJECT,
    N_STR,
    N_COMPACT,
    N_ENUM,
    N_ENUM_PATH,
    N_UNDERLYING,
    N_VALUE,
    N_NAME_COUNT
};

const char* const GNames[N_NAME_COUNT] = {"None",           "IntProperty", "ByteProperty",
                                          "ObjectProperty", "StrProperty", "Utf8StrProperty",
                                          "EnumProperty",   "EStatus",     "UnderlyingProp",
                                          "Value"};

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

PackageOwner make_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    for (uint32_t i = 1U; i < N_NAME_COUNT; ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(package.get(), GNames[i], &index, nullptr) == UASSET_OK &&
              index == i);
    }
    uasset_import_info import{};
    import.class_package.index = N_VALUE;
    import.class_name.index = N_VALUE;
    import.object_name.index = N_VALUE;
    import.outer_index = 0;
    uint32_t index = 0U;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info export_info{};
    export_info.class_index = -1;
    export_info.object_name.index = N_VALUE;
    export_info.first_export_dependency = -1;
    CHECK(uasset_package_add_export(package.get(), &export_info, nullptr, 0U, &index, nullptr) ==
          UASSET_OK);
    package->package.byte_swapped = swapped;
    package->package.summary.versions.ue5 = libuasset::ue5_version::kPropertyTagCompleteTypeName;
    return package;
}

std::vector<uint8_t> encode(const uasset_package* package, const uasset_tagged_struct_field* fields,
                            size_t count, uasset_status* status_out = nullptr) {
    uint8_t* data = nullptr;
    size_t size = 0U;
    uasset_error error{};
    const uasset_status status = uasset_package_encode_tagged_struct_value(
        package, {N_NONE, 0}, fields, count, &data, &size, &error);
    if (status_out != nullptr) {
        *status_out = status;
    }
    std::vector<uint8_t> result;
    if (data != nullptr) {
        result.assign(data, data + size);
    }
    uasset_buffer_release(data);
    return result;
}

/** Independent manual builder for expected tag bytes in package byte order. */
struct Expected {
    std::vector<uint8_t> bytes;
    bool swapped = false;
    void u8(uint8_t v) {
        bytes.push_back(v);
    }
    void u32(uint32_t v) {
        for (size_t i = 0; i < 4U; ++i) {
            const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
            bytes.push_back(static_cast<uint8_t>((v >> shift) & 0xFFU));
        }
    }
    void name(uint32_t index) {
        u32(index);
        u32(0U);
    }
    void type(uint32_t index, uint32_t children = 0U) {
        name(index);
        u32(children);
    }
    void tail(int32_t size, uint8_t flags, const std::vector<uint8_t>& value,
              int32_t array_index = 0, bool has_index = false) {
        u32(static_cast<uint32_t>(size));
        u8(flags);
        if (has_index) {
            u32(static_cast<uint32_t>(array_index));
        }
        bytes.insert(bytes.end(), value.begin(), value.end());
    }
};

void static_array_exact(bool swapped) {
    PackageOwner package = make_package(swapped);
    uasset_tagged_struct_field elements[2]{};
    for (size_t i = 0; i < 2U; ++i) {
        elements[i].name = {N_VALUE, 0};
        elements[i].type_name = {N_INT, 0};
        elements[i].kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
        elements[i].value.numeric.kind = UASSET_NUMERIC_INT32;
    }
    elements[0].value.numeric.value.i32 = 11;
    elements[1].value.numeric.value.i32 = -2;
    uasset_tagged_struct_static_array array{};
    array.elements = elements;
    array.element_count = 2U;
    array.first_array_index = 1;
    uasset_tagged_struct_field field{};
    field.name = {N_VALUE, 0};
    field.type_name = {N_INT, 0};
    field.kind = UASSET_TAGGED_STRUCT_FIELD_STATIC_ARRAY;
    field.value.static_array = &array;
    const std::vector<uint8_t> actual = encode(package.get(), &field, 1U);

    Expected expected;
    expected.swapped = swapped;
    const auto emit = [&](int32_t value, int32_t array_index) {
        expected.name(N_VALUE);
        expected.type(N_INT);
        std::vector<uint8_t> value_bytes;
        const uint32_t bits = static_cast<uint32_t>(value);
        for (size_t i = 0; i < 4U; ++i) {
            const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
            value_bytes.push_back(static_cast<uint8_t>((bits >> shift) & 0xFFU));
        }
        expected.tail(4, 0x01U, value_bytes, array_index, true);
    };
    emit(11, 1);
    emit(-2, 2);
    expected.name(N_NONE);
    CHECK(actual == expected.bytes);

    // Duplicate array indices are rejected even for static arrays.
    array.first_array_index = 0;
    elements[0].array_index = 5;
    const std::vector<uint8_t> rejected = encode(package.get(), &field, 1U);
    CHECK(rejected.empty());
    (void)elements;
}

void byte_string_and_object(bool swapped) {
    PackageOwner package = make_package(swapped);
    uasset_tagged_struct_field fields[4]{};
    fields[0].name = {N_VALUE, 0};
    fields[0].type_name = {N_BYTE, 0};
    fields[0].kind = UASSET_TAGGED_STRUCT_FIELD_BYTE;
    fields[0].value.boolean = 0x7FU;
    fields[0].array_index = 0;

    const char* text = "Hi";
    uasset_tagged_struct_bytes string_bytes{};
    string_bytes.data = reinterpret_cast<const uint8_t*>(text);
    string_bytes.size = 2U;
    fields[1].name = {N_VALUE, 0};
    fields[1].type_name = {N_STR, 0};
    fields[1].kind = UASSET_TAGGED_STRUCT_FIELD_STRING;
    fields[1].value.bytes = &string_bytes;
    fields[1].array_index = 1;

    uasset_tagged_struct_bytes compact_bytes{};
    compact_bytes.data = reinterpret_cast<const uint8_t*>(text);
    compact_bytes.size = 2U;
    fields[2].name = {N_VALUE, 0};
    fields[2].type_name = {N_COMPACT, 0};
    fields[2].kind = UASSET_TAGGED_STRUCT_FIELD_COMPACT_STRING;
    fields[2].value.bytes = &compact_bytes;
    fields[2].array_index = 2;

    const uint32_t ref = 1U;
    uint8_t ref_bytes[4] = {};
    for (size_t i = 0; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        ref_bytes[i] = static_cast<uint8_t>((ref >> shift) & 0xFFU);
    }
    uasset_tagged_struct_bytes object_bytes{};
    object_bytes.data = ref_bytes;
    object_bytes.size = 4U;
    fields[3].name = {N_VALUE, 0};
    fields[3].type_name = {N_OBJECT, 0};
    fields[3].kind = UASSET_TAGGED_STRUCT_FIELD_OBJECT_REF;
    fields[3].value.bytes = &object_bytes;
    fields[3].array_index = 3;

    const std::vector<uint8_t> actual = encode(package.get(), fields, 4U);
    Expected expected;
    expected.swapped = swapped;
    expected.name(N_VALUE);
    expected.type(N_BYTE);
    expected.tail(1, 0U, {0x7FU});
    expected.name(N_VALUE);
    expected.type(N_STR);
    std::vector<uint8_t> fstring;
    const uint32_t len = 3U;
    for (size_t i = 0; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        fstring.push_back(static_cast<uint8_t>((len >> shift) & 0xFFU));
    }
    fstring.push_back('H');
    fstring.push_back('i');
    fstring.push_back(0);
    expected.tail(7, 0x01U, fstring, 1, true);
    expected.name(N_VALUE);
    expected.type(N_COMPACT);
    std::vector<uint8_t> compact;
    const uint32_t compact_length = 2U;
    for (size_t i = 0; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        compact.push_back(static_cast<uint8_t>((compact_length >> shift) & 0xFFU));
    }
    compact.push_back('H');
    compact.push_back('i');
    expected.tail(6, 0x01U, compact, 2, true);
    expected.name(N_VALUE);
    expected.type(N_OBJECT);
    std::vector<uint8_t> object_value;
    for (size_t i = 0; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        object_value.push_back(static_cast<uint8_t>((ref >> shift) & 0xFFU));
    }
    expected.tail(4, 0x01U, object_value, 3, true);
    expected.name(N_NONE);
    CHECK(actual == expected.bytes);

    // Invalid object index is rejected atomically.
    const uint32_t bad_ref = 99U;
    uint8_t bad_ref_bytes[4] = {};
    for (size_t i = 0; i < 4U; ++i) {
        const size_t shift = swapped ? (3U - i) * 8U : i * 8U;
        bad_ref_bytes[i] = static_cast<uint8_t>((bad_ref >> shift) & 0xFFU);
    }
    object_bytes.data = bad_ref_bytes;
    uint8_t* out = nullptr;
    size_t size = 55U;
    uasset_error error{};
    CHECK(uasset_package_encode_tagged_struct_value(package.get(), {N_NONE, 0}, &fields[3], 1U,
                                                    &out, &size,
                                                    &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(out == nullptr && size == 55U);
}

void enum_exact() {
    PackageOwner package = make_package(false);
    uasset_tagged_struct_enum enum_desc{};
    enum_desc.entry_value = {N_VALUE, 0x12};
    enum_desc.enum_path = {N_ENUM_PATH, 0};
    enum_desc.underlying_type = {N_INT, 0};
    uasset_tagged_struct_field field{};
    field.name = {N_VALUE, 0};
    field.type_name = {N_ENUM, 0};
    field.kind = UASSET_TAGGED_STRUCT_FIELD_ENUM_NAME;
    field.value.enum_value = &enum_desc;
    const std::vector<uint8_t> actual = encode(package.get(), &field, 1U);
    Expected expected;
    expected.name(N_VALUE);
    expected.type(N_ENUM, 2U);
    expected.type(N_ENUM_PATH);
    expected.type(N_INT);
    expected.u32(8U);
    expected.u8(0U);
    expected.u32(N_VALUE);
    expected.u32(0x12U);
    expected.name(N_NONE);
    expected.bytes.resize(expected.bytes.size());
    CHECK(actual == expected.bytes);
}

} // namespace

int main() {
    static_array_exact(false);
    static_array_exact(true);
    byte_string_and_object(false);
    byte_string_and_object(true);
    enum_exact();
    return GFailures != 0 ? 1 : 0;
}
