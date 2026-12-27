// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/property/struct_decode.h>
#include <libuasset/advanced/schema/schema.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "api/common/c_api_internal.h"

namespace {

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using PackageOwner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

enum TestName : uint32_t {
    N_NONE = 0,
    N_INT_PROPERTY,
    N_STR_PROPERTY,
    N_BOOL_PROPERTY,
    N_STRUCT_PROPERTY,
    N_NAME_A,
    N_NAME_B,
    N_NAME_PROPERTY,
    N_COUNT
};
const char* const GNames[N_COUNT] = {"None",         "IntProperty",    "StrProperty",
                                     "BoolProperty", "StructProperty", "FieldA",
                                     "FieldB",       "NameProperty"};

PackageOwner make_package(bool swapped) {
    PackageOwner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (!package) {
        return package;
    }
    for (uint32_t i = 1U; i < N_COUNT; ++i) {
        uint32_t index = UINT32_MAX;
        CHECK(uasset_package_add_name(package.get(), GNames[i], &index, nullptr) == UASSET_OK &&
              index == i);
    }
    package->package.byte_swapped = swapped;
    return package;
}

uasset_value_type_desc leaf(const char* name) {
    uasset_value_type_desc descriptor{};
    descriptor.struct_size = sizeof(descriptor);
    descriptor.type_name = name;
    return descriptor;
}

uasset_struct_field_desc field(const char* name, const uasset_value_type_desc* type,
                               uint32_t dim = 1U, const uasset_struct_field_desc* nested = nullptr,
                               uint32_t nested_count = 0U) {
    uasset_struct_field_desc descriptor{};
    descriptor.struct_size = sizeof(descriptor);
    descriptor.field_name = name;
    descriptor.type = type;
    descriptor.array_dim = dim;
    descriptor.nested_fields = nested;
    descriptor.nested_field_count = nested_count;
    return descriptor;
}

struct ExtendedFieldDesc {
    uasset_struct_field_desc base;
    std::uint64_t future_padding;
};

struct ExtendedFieldValue {
    uasset_struct_field_value base;
    std::uint64_t future_padding;
};

struct ExtendedTypeDesc {
    uasset_value_type_desc base;
    std::uint64_t future_padding;
};

static_assert(sizeof(ExtendedFieldDesc) > sizeof(uasset_struct_field_desc));
static_assert(sizeof(ExtendedFieldValue) > sizeof(uasset_struct_field_value));
static_assert(sizeof(ExtendedTypeDesc) > sizeof(uasset_value_type_desc));

std::vector<uint8_t> encode(const uasset_package* package, const uasset_struct_field_desc* fields,
                            uint32_t field_count, const uasset_struct_field_value* values,
                            uint32_t value_count, uasset_status* status_out = nullptr) {
    uint8_t* data = nullptr;
    size_t size = 0U;
    uasset_error error{};
    const uasset_status status = uasset_package_encode_immutable_struct_value(
        package, fields, field_count, values, value_count, &data, &size, &error);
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

std::vector<uint8_t> encode_from_schema(const uasset_package* package,
                                        const uasset_schema_list* schema,
                                        const uasset_struct_field_value* values,
                                        uint32_t value_count, uasset_status* status_out = nullptr) {
    uint8_t* data = nullptr;
    size_t size = 0U;
    uasset_error error{};
    const uasset_status status = uasset_package_encode_immutable_struct_value_from_schema(
        package, schema, 0U, values, value_count, &data, &size, &error);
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

void put_word(std::vector<uint8_t>& wire, uint32_t value) {
    for (uint32_t i = 0U; i < 4U; ++i) {
        wire.push_back(static_cast<uint8_t>((value >> (i * 8U)) & 0xFFU));
    }
}

void put_name(std::vector<uint8_t>& wire, uint32_t index) {
    put_word(wire, index);
    put_word(wire, 0U);
}

void simple_and_nested(bool swapped) {
    PackageOwner package = make_package(swapped);
    const uasset_value_type_desc int_type = leaf("IntProperty");
    const uasset_value_type_desc str_type = leaf("StrProperty");
    const uasset_value_type_desc bool_type = leaf("BoolProperty");
    const uasset_value_type_desc struct_identity_children[1] = {leaf("MyGame")};
    uasset_value_type_desc struct_identity = leaf("MyStruct");
    struct_identity.child_count = 1U;
    struct_identity.children = struct_identity_children;
    uasset_value_type_desc struct_type = leaf("StructProperty");
    struct_type.child_count = 1U;
    struct_type.children = &struct_identity;

    const std::array<uint8_t, 4> int_value =
        swapped ? std::array<uint8_t, 4>{0U, 0U, 0U, 5U} : std::array<uint8_t, 4>{5U, 0U, 0U, 0U};
    const uint8_t bool_value = 1U;
    const char* text = "Hi";
    const uasset_struct_field_value values[3] = {
        {sizeof(uasset_struct_field_value), 0U, int_value.data(), int_value.size()},
        {0U, 0U, &bool_value, 1U},
        {0U, 0U, reinterpret_cast<const uint8_t*>(text), 2U},
    };
    const uasset_struct_field_desc flat[3] = {
        field("FieldA", &int_type),
        field("FieldB", &bool_type, 1U),
        field("FieldA", &str_type),
    };
    const std::vector<uint8_t> encoded = encode(package.get(), flat, 3U, values, 3U);
    std::vector<uint8_t> expected = {5U, 0U, 0U, 0U, 1U, 3U, 0U, 0U, 0U, 'H', 'i', 0U};
    if (swapped) {
        expected = {0U, 0U, 0U, 5U, 1U, 0U, 0U, 0U, 3U, 'H', 'i', 0U};
    }
    CHECK(encoded == expected);

    // Nested immutable struct uses the exact same untyped concatenation.
    const uasset_struct_field_desc nested_list[2] = {
        field("FieldB", &int_type),
        field("FieldA", &str_type),
    };
    const uasset_struct_field_desc top[1] = {field("FieldA", &struct_type, 1U, nested_list, 2U)};
    const std::array<uint8_t, 4> nested_int =
        swapped ? std::array<uint8_t, 4>{0U, 0U, 0U, 9U} : std::array<uint8_t, 4>{9U, 0U, 0U, 0U};
    const char* nested_text = "Yo";
    const uasset_struct_field_value nested_values[2] = {
        {sizeof(uasset_struct_field_value), 0U, nested_int.data(), nested_int.size()},
        {0U, 0U, reinterpret_cast<const uint8_t*>(nested_text), 2U},
    };
    std::vector<uint8_t> nested = encode(package.get(), top, 1U, nested_values, 2U);
    std::vector<uint8_t> nested_expected = {9U, 0U, 0U, 0U, 3U, 0U, 0U, 0U, 'Y', 'o', 0U};
    if (swapped) {
        nested_expected = {0U, 0U, 0U, 9U, 0U, 0U, 0U, 3U, 'Y', 'o', 0U};
    }
    CHECK(nested == nested_expected);
}

void rejections() {
    PackageOwner package = make_package(false);
    const uasset_value_type_desc int_type = leaf("IntProperty");
    const uasset_value_type_desc text_type = leaf("TextProperty");
    const std::array<uint32_t, 1> value = {7U};
    const uasset_struct_field_value good[1] = {{sizeof(uasset_struct_field_value), 0U,
                                                reinterpret_cast<const uint8_t*>(value.data()),
                                                4U}};

    const uasset_struct_field_desc wrong_count[2] = {field("FieldA", &int_type, 2U),
                                                     field("FieldB", &int_type)};
    uasset_status status = UASSET_OK;
    CHECK(encode(package.get(), wrong_count, 2U, good, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    const uasset_struct_field_desc wrong_width[1] = {field("FieldA", &int_type)};
    const uasset_struct_field_value short_value[1] = {
        {0U, 0U, reinterpret_cast<const uint8_t*>(value.data()), 2U}};
    CHECK(encode(package.get(), wrong_width, 1U, short_value, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    const uasset_struct_field_desc unsupported[1] = {field("FieldA", &text_type)};
    CHECK(encode(package.get(), unsupported, 1U, good, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_SCHEMA_UNRESOLVED);

    uint8_t* data = nullptr;
    size_t size = 99U;
    uasset_error error{};
    CHECK(uasset_package_encode_immutable_struct_value(package.get(), wrong_width, 1U, good, 2U,
                                                       &data, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 99U);
    const uint8_t bad_bool = 2U;
    const uasset_value_type_desc bool_type = leaf("BoolProperty");
    const uasset_struct_field_desc bool_field[1] = {field("FieldA", &bool_type)};
    const uasset_struct_field_value bad_bool_value[1] = {{0U, 0U, &bad_bool, 1U}};
    CHECK(encode(package.get(), bool_field, 1U, bad_bool_value, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
}

void extended_abi_record_layouts() {
    PackageOwner package = make_package(false);
    const uasset_value_type_desc int_type = leaf("IntProperty");
    const uasset_value_type_desc bool_type = leaf("BoolProperty");
    ExtendedFieldDesc fields[2] = {};
    fields[0].base = field("FieldA", &int_type);
    fields[0].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldDesc));
    fields[1].base = field("FieldB", &bool_type);
    fields[1].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldDesc));
    const std::array<uint8_t, 4> int_value = {9U, 0U, 0U, 0U};
    const uint8_t bool_value = 1U;
    ExtendedFieldValue values[2] = {};
    values[0].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldValue));
    values[0].base.data = int_value.data();
    values[0].base.size = int_value.size();
    values[1].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldValue));
    values[1].base.data = &bool_value;
    values[1].base.size = 1U;
    uasset_status status = UASSET_OK;
    const std::vector<uint8_t> expected = {9U, 0U, 0U, 0U, 1U};
    CHECK(encode(package.get(), &fields[0].base, 2U, &values[0].base, 2U, &status) == expected);
    CHECK(status == UASSET_OK);

    // Extended type descriptor child arrays use their declared stride too.
    ExtendedTypeDesc type_children[2] = {};
    type_children[0].base = leaf("MyStruct");
    type_children[0].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedTypeDesc));
    type_children[1].base = leaf("/Script/CoreUObject");
    type_children[1].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedTypeDesc));
    ExtendedTypeDesc struct_type = {};
    struct_type.base = leaf("StructProperty");
    struct_type.base.struct_size = static_cast<uint32_t>(sizeof(ExtendedTypeDesc));
    struct_type.base.children = &type_children[0].base;
    struct_type.base.child_count = 2U;
    ExtendedFieldDesc nested_fields[1] = {};
    nested_fields[0].base = field("Inner", &int_type);
    nested_fields[0].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldDesc));
    ExtendedFieldDesc struct_fields[1] = {};
    struct_fields[0].base = field("Outer", &struct_type.base, 1U, &nested_fields[0].base, 1U);
    struct_fields[0].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldDesc));
    ExtendedFieldValue struct_values[1] = {};
    struct_values[0].base.struct_size = static_cast<uint32_t>(sizeof(ExtendedFieldValue));
    struct_values[0].base.data = int_value.data();
    struct_values[0].base.size = int_value.size();
    CHECK(encode(package.get(), &struct_fields[0].base, 1U, &struct_values[0].base, 1U, &status) ==
          std::vector<uint8_t>(int_value.begin(), int_value.end()));
    CHECK(status == UASSET_OK);

    // Older/smaller layouts are rejected before any trailing fields are read.
    uasset_struct_field_desc small_field = field("FieldA", &int_type);
    small_field.struct_size = static_cast<uint32_t>(sizeof(uasset_struct_field_desc) - 1U);
    uasset_struct_field_value good_value = {};
    good_value.struct_size = static_cast<uint32_t>(sizeof(uasset_struct_field_value));
    good_value.data = int_value.data();
    good_value.size = int_value.size();
    CHECK(encode(package.get(), &small_field, 1U, &good_value, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    uasset_struct_field_value small_value = good_value;
    small_value.struct_size = static_cast<uint32_t>(sizeof(uasset_struct_field_value) - 1U);
    const uasset_struct_field_desc one_field[1] = {field("FieldA", &int_type)};
    CHECK(encode(package.get(), one_field, 1U, &small_value, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    // Mixed layouts in one array are rejected instead of using a wrong stride.
    ExtendedFieldValue mixed_values[2] = {values[0], values[1]};
    mixed_values[1].base.struct_size = static_cast<uint32_t>(sizeof(uasset_struct_field_value));
    CHECK(encode(package.get(), &fields[0].base, 2U, &mixed_values[0].base, 2U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    // Reserved padding remains required to be zero.
    uasset_struct_field_desc reserved_field = field("FieldA", &int_type);
    reserved_field.reserved = 1U;
    CHECK(encode(package.get(), &reserved_field, 1U, &good_value, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_struct_field_value reserved_value = good_value;
    reserved_value.reserved = 1U;
    CHECK(encode(package.get(), one_field, 1U, &reserved_value, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
}

void big_endian_name_and_numeric() {
    // Raw package-order bytes are copied verbatim: the big-endian fixture for
    // IntProperty 0x01020304 and NameProperty (index 5, number 1).
    PackageOwner package = make_package(true);
    const uasset_value_type_desc int_type = leaf("IntProperty");
    const uasset_value_type_desc name_type = leaf("NameProperty");
    const uint8_t int_bytes[4] = {0x01U, 0x02U, 0x03U, 0x04U};
    const uint8_t name_bytes[8] = {0x00U, 0x00U, 0x00U, 0x05U, 0x00U, 0x00U, 0x00U, 0x01U};
    const uasset_struct_field_value values[2] = {
        {sizeof(uasset_struct_field_value), 0U, int_bytes, sizeof(int_bytes)},
        {0U, 0U, name_bytes, sizeof(name_bytes)},
    };
    const uasset_struct_field_desc fields[2] = {
        field("FieldA", &int_type),
        field("FieldB", &name_type),
    };
    uasset_status status = UASSET_OK;
    std::vector<uint8_t> expected;
    expected.insert(expected.end(), int_bytes, int_bytes + sizeof(int_bytes));
    expected.insert(expected.end(), name_bytes, name_bytes + sizeof(name_bytes));
    CHECK(encode(package.get(), fields, 2U, values, 2U, &status) == expected);
    CHECK(status == UASSET_OK);

    // Little-endian package keeps the same raw convention.
    PackageOwner little = make_package(false);
    const uint8_t little_int[4] = {0x04U, 0x03U, 0x02U, 0x01U};
    const uint8_t little_name[8] = {0x05U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U};
    const uasset_struct_field_value little_values[2] = {
        {sizeof(uasset_struct_field_value), 0U, little_int, sizeof(little_int)},
        {0U, 0U, little_name, sizeof(little_name)},
    };
    std::vector<uint8_t> little_expected;
    little_expected.insert(little_expected.end(), little_int, little_int + sizeof(little_int));
    little_expected.insert(little_expected.end(), little_name, little_name + sizeof(little_name));
    CHECK(encode(little.get(), fields, 2U, little_values, 2U, &status) == little_expected);
    CHECK(status == UASSET_OK);

    // A wrongly ordered FName index is out of range in the package byte order.
    const uint8_t bad_name[8] = {0x05U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U};
    const uasset_struct_field_value bad_values[2] = {
        {sizeof(uasset_struct_field_value), 0U, int_bytes, sizeof(int_bytes)},
        {0U, 0U, bad_name, sizeof(bad_name)},
    };
    uint8_t* data = nullptr;
    size_t size = 77U;
    uasset_error error{};
    CHECK(uasset_package_encode_immutable_struct_value(package.get(), fields, 2U, bad_values, 2U,
                                                       &data, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 77U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);

    // Short and oversized name/numeric payloads are rejected atomically.
    const uasset_struct_field_value short_name[2] = {
        {sizeof(uasset_struct_field_value), 0U, int_bytes, sizeof(int_bytes)},
        {0U, 0U, name_bytes, 4U},
    };
    CHECK(uasset_package_encode_immutable_struct_value(package.get(), fields, 2U, short_name, 2U,
                                                       &data, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 77U);

    const uasset_struct_field_value oversized_numeric[2] = {
        {sizeof(uasset_struct_field_value), 0U, name_bytes, sizeof(name_bytes)},
        {0U, 0U, name_bytes, sizeof(name_bytes)},
    };
    CHECK(uasset_package_encode_immutable_struct_value(package.get(), fields, 2U, oversized_numeric,
                                                       2U, &data, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 77U);
}

void nested_struct_arrays() {
    // A nested struct with two leaf fields and array_dim=2 expands to four
    // values and must be accepted; the old counter assumed one value per
    // nested element.
    PackageOwner package = make_package(false);
    const uasset_value_type_desc int_type = leaf("IntProperty");
    const uasset_value_type_desc bool_type = leaf("BoolProperty");
    const uasset_value_type_desc struct_identity_children[1] = {leaf("MyGame")};
    uasset_value_type_desc struct_identity = leaf("MyStruct");
    struct_identity.child_count = 1U;
    struct_identity.children = struct_identity_children;
    uasset_value_type_desc struct_type = leaf("StructProperty");
    struct_type.child_count = 1U;
    struct_type.children = &struct_identity;

    const uasset_struct_field_desc nested[2] = {
        field("FieldA", &int_type),
        field("FieldB", &bool_type),
    };
    const uasset_struct_field_desc top[1] = {field("FieldA", &struct_type, 2U, nested, 2U)};

    const std::array<uint8_t, 4> first = {1U, 0U, 0U, 0U};
    const std::array<uint8_t, 4> second = {2U, 0U, 0U, 0U};
    const uint8_t bool_one = 1U;
    const uint8_t bool_zero = 0U;
    const uasset_struct_field_value values[4] = {
        {sizeof(uasset_struct_field_value), 0U, first.data(), first.size()},
        {0U, 0U, &bool_one, 1U},
        {0U, 0U, second.data(), second.size()},
        {0U, 0U, &bool_zero, 1U},
    };
    const std::vector<uint8_t> expected = {1U, 0U, 0U, 0U, 1U, 2U, 0U, 0U, 0U, 0U};
    uasset_status status = UASSET_OK;
    CHECK(encode(package.get(), top, 1U, values, 4U, &status) == expected);
    CHECK(status == UASSET_OK);

    // Omitting values for the repeated nested struct must be refused.
    CHECK(encode(package.get(), top, 1U, values, 2U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);

    // A nested struct with array_dim=4096 and a two-field body expands to 8192
    // values; wrapping it in nine elements exceeds the 65536-node budget.
    const uasset_struct_field_desc huge[1] = {field("FieldA", &struct_type, 4096U, nested, 2U)};
    const uasset_struct_field_desc outer[1] = {field("FieldA", &struct_type, 9U, huge, 1U)};
    uint8_t* data = nullptr;
    size_t size = 33U;
    uasset_error error{};
    CHECK(uasset_package_encode_immutable_struct_value(package.get(), outer, 1U, values, 4U, &data,
                                                       &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 33U);
    CHECK(std::strstr(error.message, "node budget") != nullptr);
}

void schema_list_array_dim() {
    PackageOwner package = make_package(false);
    // Decoded schema list: one IntProperty field with ArrayDim=2.
    std::vector<uint8_t> wire;
    put_word(wire, 1U);
    put_name(wire, N_INT_PROPERTY);
    put_name(wire, N_NAME_A);
    put_word(wire, 0U);
    put_word(wire, 0U);
    put_word(wire, 2U);
    put_word(wire, 4U);
    put_word(wire, 0U);
    put_word(wire, 0U);
    wire.push_back(0U);
    wire.push_back(0U);
    put_name(wire, N_NONE);
    wire.push_back(0U);

    uasset_schema_list* schema = nullptr;
    size_t consumed = 0U;
    uasset_error error{};
    const uasset_status decoded = uasset_package_decode_schema_list(
        package.get(), wire.data(), wire.size(), 1U, &schema, &consumed, &error);
    CHECK(decoded == UASSET_OK && schema != nullptr && consumed == wire.size());
    if (schema == nullptr) {
        return;
    }

    const uint8_t first[4] = {1U, 0U, 0U, 0U};
    const uint8_t second[4] = {2U, 0U, 0U, 0U};
    const uasset_struct_field_value values[2] = {
        {sizeof(uasset_struct_field_value), 0U, first, sizeof(first)},
        {0U, 0U, second, sizeof(second)},
    };
    const std::vector<uint8_t> expected = {1U, 0U, 0U, 0U, 2U, 0U, 0U, 0U};
    uasset_status status = UASSET_OK;
    CHECK(encode_from_schema(package.get(), schema, values, 2U, &status) == expected);
    CHECK(status == UASSET_OK);
    // Supplying only one value for a two-element static array is refused.
    CHECK(encode_from_schema(package.get(), schema, values, 1U, &status).empty());
    CHECK(status == UASSET_ERROR_INVALID_ARGUMENT);
    uasset_schema_list_release(schema);
}

void rejects_exponential_expansion() {
    // 32 nested levels of array_dim=4096 expand to 2^384 values; the schema
    // must be rejected from bottom-up multiplication without enumerating them.
    PackageOwner package = make_package(false);
    const uasset_value_type_desc int_type = leaf("IntProperty");
    const uasset_value_type_desc struct_identity_children[1] = {leaf("MyGame")};
    uasset_value_type_desc struct_identity = leaf("MyStruct");
    struct_identity.child_count = 1U;
    struct_identity.children = struct_identity_children;
    uasset_value_type_desc struct_type = leaf("StructProperty");
    struct_type.child_count = 1U;
    struct_type.children = &struct_identity;

    constexpr uint32_t GDepth = 32U;
    uasset_struct_field_desc level[GDepth] = {};
    uasset_struct_field_desc innermost = field("FieldA", &int_type, 4096U);
    level[0] = field("FieldA", &struct_type, 4096U, &innermost, 1U);
    for (uint32_t i = 1U; i < GDepth; ++i) {
        level[i] = field("FieldA", &struct_type, 4096U, &level[i - 1U], 1U);
    }
    const uint8_t byte = 0U;
    const uasset_struct_field_value value = {sizeof(uasset_struct_field_value), 0U, &byte, 1U};
    uasset_error error{};
    uint8_t* data = nullptr;
    size_t size = 55U;
    CHECK(uasset_package_encode_immutable_struct_value(package.get(), &level[GDepth - 1U], 1U,
                                                       &value, 1U, &data, &size,
                                                       &error) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(data == nullptr && size == 55U);
    CHECK(error.code == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(std::strstr(error.message, "node budget") != nullptr);
}

} // namespace

int main() {
    simple_and_nested(false);
    simple_and_nested(true);
    nested_struct_arrays();
    schema_list_array_dim();
    big_endian_name_and_numeric();
    rejections();
    extended_abi_record_layouts();
    rejects_exponential_expansion();
    return GFailures != 0 ? 1 : 0;
}
