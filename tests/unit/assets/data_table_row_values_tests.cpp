// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "support/world/world_asset_fixture.h"

namespace {
using namespace world_asset_fixture;

int GFailures = 0;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

constexpr std::uint32_t kRowStructName = 5U;
constexpr std::uint32_t kObjectPropertyName = 6U;
constexpr std::uint32_t kRowName = 7U;
constexpr std::uint32_t kFieldIntName = 8U;
constexpr std::uint32_t kIntPropertyType = 9U;
constexpr std::uint32_t kFieldStrName = 10U;
constexpr std::uint32_t kStrPropertyType = 11U;
constexpr std::uint32_t kFieldMissingName = 12U;
constexpr std::uint32_t kSchemaFieldIntNode = 1U;
constexpr std::uint32_t kSchemaFieldStrNode = 2U;
constexpr std::uint32_t kSchemaNodeCount = 4U;
constexpr std::int32_t kRowIntValue = 42;
constexpr std::uint32_t kSchemaArrayDim = 1U;
constexpr std::uint32_t kIntElementSize = 4U;
constexpr std::uint32_t kVariableElementSize = 0U;
constexpr std::uint32_t kSchemaFieldCount = 3U;
constexpr std::uint32_t kSchemaWrongTypeFieldCount = 1U;

std::vector<std::string> data_table_names() {
    return {"RowStruct",   "ObjectProperty", "Row1",        "FieldInt",
            "IntProperty", "FieldStr",       "StrProperty", "FieldMissing"};
}

void put16(std::vector<std::uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_schema_field(std::vector<std::uint8_t>& out, std::uint32_t type_name,
                         std::uint32_t field_name, std::uint32_t array_dim,
                         std::uint32_t element_size) {
    put_name(out, static_cast<int32_t>(type_name), 0);
    put_name(out, static_cast<int32_t>(field_name), 0);
    put32(out, 0U); // FlagsPrivateDummy.
    put32(out, 0U); // Metadata presence.
    put32(out, array_dim);
    put32(out, element_size);
    put64(out, 0U);      // PropertyFlags.
    put16(out, 0U);      // DefaultRepIndex.
    put_name(out, 0, 0); // RepNotifyFunc None.
    out.push_back(0U);   // BlueprintReplicationCondition.
}

std::vector<std::uint8_t> make_row_stream(std::int32_t int_value, const std::string& text) {
    std::vector<std::uint8_t> stream;
    tag_int(stream, kFieldIntName, kIntPropertyType, int_value);
    std::vector<std::uint8_t> string_value;
    put_fstring(string_value, text);
    tag_leaf(stream, kFieldStrName, kStrPropertyType,
             static_cast<std::uint32_t>(string_value.size()), 0U);
    stream.insert(stream.end(), string_value.begin(), string_value.end());
    tag_terminator(stream);
    return stream;
}

std::vector<std::uint8_t> make_table_payload(const std::vector<std::uint8_t>& row_stream,
                                             std::size_t* out_script_end) {
    std::vector<std::uint8_t> tags;
    tag_object(tags, kRowStructName, kObjectPropertyName, -1);
    std::vector<std::uint8_t> tail;
    put32(tail, 1U); // NumRows.
    put_name(tail, static_cast<int32_t>(kRowName), 0);
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());
    return build_payload(tags, tail, out_script_end);
}

PackageOwner make_data_table_package(const std::vector<std::uint8_t>& payload,
                                     std::size_t script_end) {
    return make_class_package("/Script/Engine", "DataTable", payload,
                              static_cast<int64_t>(script_end), data_table_names());
}

bool text_equals(uasset_string* text, const char* expected) {
    const bool equal = text->data != nullptr && text->length == std::strlen(expected) &&
                       std::memcmp(text->data, expected, text->length) == 0;
    uasset_string_release(text);
    return equal;
}

void test_row_values_with_caller_schema() {
    const std::vector<std::uint8_t> row_stream = make_row_stream(kRowIntValue, "hello");
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = make_table_payload(row_stream, &script_end);
    PackageOwner package = make_data_table_package(payload, script_end);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }

    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package.get(), 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr && uasset_data_table_rows_count(rows) == 1U);
    if (rows == nullptr) {
        return;
    }

    std::vector<std::uint8_t> schema_bytes;
    put32(schema_bytes, kSchemaFieldCount);
    append_schema_field(schema_bytes, kIntPropertyType, kFieldIntName, kSchemaArrayDim,
                        kIntElementSize);
    append_schema_field(schema_bytes, kStrPropertyType, kFieldStrName, kSchemaArrayDim,
                        kVariableElementSize);
    append_schema_field(schema_bytes, kIntPropertyType, kFieldMissingName, kSchemaArrayDim,
                        kIntElementSize);
    uasset_schema_list* schema = nullptr;
    std::size_t consumed = 0U;
    CHECK(uasset_package_decode_schema_list(package.get(), schema_bytes.data(), schema_bytes.size(),
                                            1U, &schema, &consumed, nullptr) == UASSET_OK);
    CHECK(schema != nullptr && consumed == schema_bytes.size() &&
          uasset_schema_list_node_count(schema) == kSchemaNodeCount);
    if (schema == nullptr) {
        uasset_data_table_rows_release(rows);
        return;
    }

    uasset_data_table_row_values* values = nullptr;
    CHECK(uasset_package_decode_data_table_row_values(package.get(), rows, 0U, schema, &values,
                                                      nullptr) == UASSET_OK);
    CHECK(values != nullptr && uasset_data_table_row_values_count(values) == 2U);
    if (values != nullptr) {
        std::uint32_t schema_node = 0U;
        std::uint32_t tag_ordinal = 0U;
        uasset_property_value* value = nullptr;
        CHECK(uasset_data_table_row_values_get(values, 0U, &schema_node, &tag_ordinal, &value,
                                               nullptr) == UASSET_OK);
        CHECK(value != nullptr && schema_node == kSchemaFieldIntNode && tag_ordinal == 0U);
        if (value != nullptr) {
            uasset_value_node_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_INT32 && info.numeric.value.i32 == kRowIntValue &&
                  info.property_name.index == static_cast<std::int32_t>(kFieldIntName));
            uasset_string text = {nullptr, 0U};
            CHECK(uasset_property_value_get_property_name(value, 0U, &text, nullptr) == UASSET_OK &&
                  text_equals(&text, "FieldInt"));
            CHECK(uasset_property_value_get_type_name(value, 0U, &text, nullptr) == UASSET_OK &&
                  text_equals(&text, "IntProperty"));
            uasset_property_value_release(value);
        }

        schema_node = 0U;
        tag_ordinal = 0U;
        value = nullptr;
        CHECK(uasset_data_table_row_values_get(values, 1U, &schema_node, &tag_ordinal, &value,
                                               nullptr) == UASSET_OK);
        CHECK(value != nullptr && schema_node == kSchemaFieldStrNode && tag_ordinal == 1U);
        if (value != nullptr) {
            uasset_value_node_info info;
            std::memset(&info, 0, sizeof(info));
            CHECK(uasset_property_value_get_node(value, 0U, &info, nullptr) == UASSET_OK);
            CHECK(info.kind == UASSET_VALUE_FSTRING &&
                  info.property_name.index == static_cast<std::int32_t>(kFieldStrName));
            uasset_string text = {nullptr, 0U};
            CHECK(uasset_property_value_get_string(value, 0U, &text, nullptr) == UASSET_OK &&
                  text_equals(&text, "hello"));
            uasset_property_value_release(value);
        }

        uasset_string path_text = {nullptr, 0U};
        CHECK(uasset_property_value_get_type_name(nullptr, 0U, &path_text, nullptr) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        CHECK(uasset_data_table_row_values_get(values, 2U, &schema_node, &tag_ordinal, &value,
                                               nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_data_table_row_values_release(values);
    }

    uasset_data_table_row_values* unchanged =
        reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U));
    std::vector<std::uint8_t> wrong_schema_bytes;
    put32(wrong_schema_bytes, kSchemaWrongTypeFieldCount);
    append_schema_field(wrong_schema_bytes, kStrPropertyType, kFieldIntName, kSchemaArrayDim,
                        kVariableElementSize);
    uasset_schema_list* wrong_schema = nullptr;
    consumed = 0U;
    CHECK(uasset_package_decode_schema_list(package.get(), wrong_schema_bytes.data(),
                                            wrong_schema_bytes.size(), 1U, &wrong_schema, &consumed,
                                            nullptr) == UASSET_OK &&
          wrong_schema != nullptr);
    if (wrong_schema != nullptr) {
        uasset_error error;
        std::memset(&error, 0, sizeof(error));
        CHECK(uasset_package_decode_data_table_row_values(package.get(), rows, 0U, wrong_schema,
                                                          &unchanged, &error) ==
              UASSET_ERROR_SCHEMA_UNRESOLVED);
        CHECK(unchanged == reinterpret_cast<uasset_data_table_row_values*>(
                               static_cast<std::uintptr_t>(1U)) &&
              error.code == UASSET_ERROR_SCHEMA_UNRESOLVED);
        uasset_schema_list_release(wrong_schema);
    }

    uasset_name_ref row_name;
    std::uint64_t stream_offset = 0U;
    std::uint64_t stream_length = 0U;
    CHECK(uasset_data_table_rows_get(rows, 0U, &row_name, &stream_offset, &stream_length,
                                     nullptr) == UASSET_OK);
    CHECK(row_name.index == static_cast<std::int32_t>(kRowName) &&
          stream_length == row_stream.size());
    CHECK(uasset_data_table_row_values_count(nullptr) == 0U);
    CHECK(uasset_package_decode_data_table_row_values(package.get(), rows, 1U, schema, &unchanged,
                                                      nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(unchanged ==
          reinterpret_cast<uasset_data_table_row_values*>(static_cast<std::uintptr_t>(1U)));
    CHECK(uasset_data_table_row_values_get(nullptr, 0U, nullptr, nullptr, nullptr, nullptr) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    uasset_data_table_row_values_release(nullptr);

    uasset_schema_list_release(schema);
    uasset_data_table_rows_release(rows);
}

} // namespace

int main() {
    test_row_values_with_caller_schema();
    return GFailures == 0 ? 0 : 1;
}
