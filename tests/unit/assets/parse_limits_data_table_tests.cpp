// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/package/limits.h>

#include <cstdint>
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
constexpr std::uint32_t kSecondRowName = 12U;
constexpr std::uint32_t kSchemaFieldCount = 2U;
constexpr std::uint32_t kSchemaNodeCount = 3U;
constexpr std::uint32_t kSchemaArrayDim = 1U;
constexpr std::uint32_t kIntElementSize = 4U;
constexpr std::uint32_t kVariableElementSize = 0U;
constexpr std::uint32_t kShortRowTailBytes = 4U;
constexpr std::int32_t kRowIntValue = 42;

std::vector<std::string> table_names() {
    return {"RowStruct",   "ObjectProperty", "Row1",        "FieldInt",
            "IntProperty", "FieldStr",       "StrProperty", "Row2"};
}

void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_schema_field(std::vector<std::uint8_t>& out, std::uint32_t type_name,
                         std::uint32_t field_name, std::uint32_t element_size) {
    put_name(out, static_cast<std::int32_t>(type_name), 0);
    put_name(out, static_cast<std::int32_t>(field_name), 0);
    put32(out, 0U);
    put32(out, 0U);
    put32(out, kSchemaArrayDim);
    put32(out, element_size);
    put64(out, 0U);
    put16(out, 0U);
    put_name(out, 0, 0);
    out.push_back(0U);
}

std::vector<std::uint8_t> make_row_stream() {
    std::vector<std::uint8_t> stream;
    tag_int(stream, kFieldIntName, kIntPropertyType, kRowIntValue);
    std::vector<std::uint8_t> string_value;
    put_fstring(string_value, "hello");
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
    put32(tail, 1U);
    put_name(tail, static_cast<std::int32_t>(kRowName), 0);
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());
    return build_payload(tags, tail, out_script_end);
}

std::vector<std::uint8_t> make_two_row_table_payload(const std::vector<std::uint8_t>& row_stream,
                                                     std::size_t* out_script_end) {
    std::vector<std::uint8_t> tags;
    tag_object(tags, kRowStructName, kObjectPropertyName, -1);
    std::vector<std::uint8_t> tail;
    put32(tail, 2U);
    put_name(tail, static_cast<std::int32_t>(kRowName), 0);
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());
    put_name(tail, static_cast<std::int32_t>(kSecondRowName), 0);
    tail.insert(tail.end(), row_stream.begin(), row_stream.end());
    return build_payload(tags, tail, out_script_end);
}

std::vector<std::uint8_t> make_short_row_table_payload(std::size_t* out_script_end) {
    std::vector<std::uint8_t> tags;
    tag_object(tags, kRowStructName, kObjectPropertyName, -1);
    std::vector<std::uint8_t> tail;
    put32(tail, 1U);
    put_name(tail, static_cast<std::int32_t>(kRowName), 0);
    for (std::uint32_t index = 0U; index < kShortRowTailBytes; ++index) {
        tail.push_back(0U);
    }
    return build_payload(tags, tail, out_script_end);
}

std::vector<std::uint8_t> write_package_bytes(uasset_package* package) {
    uasset_write_options options{};
    uasset_write_options_init(&options);
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory(package, &options, &bytes, &size, nullptr);
    CHECK(status == UASSET_OK && bytes != nullptr && size != 0U);
    if (status != UASSET_OK || bytes == nullptr) {
        return {};
    }
    std::vector<std::uint8_t> result(bytes, bytes + size);
    uasset_buffer_release(bytes);
    return result;
}

uasset_package* reopen(const std::vector<std::uint8_t>& bytes, const uasset_parse_limits* limits,
                       uasset_error* error) {
    return uasset_package_open_memory_with_limits(bytes.data(), bytes.size(), nullptr, limits,
                                                  error);
}

std::vector<std::uint8_t> make_schema_bytes() {
    std::vector<std::uint8_t> schema;
    put32(schema, kSchemaFieldCount);
    append_schema_field(schema, kIntPropertyType, kFieldIntName, kIntElementSize);
    append_schema_field(schema, kStrPropertyType, kFieldStrName, kVariableElementSize);
    return schema;
}

void test_data_table_default_and_limits(const std::vector<std::uint8_t>& bytes,
                                        const std::vector<std::uint8_t>& schema_bytes) {
    uasset_package* package = reopen(bytes, nullptr, nullptr);
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    uasset_data_table_rows* rows = nullptr;
    CHECK(uasset_package_decode_data_table_rows(package, 0U, &rows, nullptr) == UASSET_OK);
    CHECK(rows != nullptr && uasset_data_table_rows_count(rows) == 1U);
    if (rows != nullptr) {
        uasset_schema_list* schema = nullptr;
        std::size_t consumed = 0U;
        CHECK(uasset_package_decode_schema_list(package, schema_bytes.data(), schema_bytes.size(),
                                                1U, &schema, &consumed, nullptr) == UASSET_OK);
        CHECK(schema != nullptr && consumed == schema_bytes.size() &&
              uasset_schema_list_node_count(schema) == kSchemaNodeCount);
        if (schema != nullptr) {
            uasset_data_table_row_values* values = nullptr;
            CHECK(uasset_package_decode_data_table_row_values(package, rows, 0U, schema, &values,
                                                              nullptr) == UASSET_OK);
            CHECK(values != nullptr && uasset_data_table_row_values_count(values) == 2U);
            uasset_data_table_row_values_release(values);
            uasset_schema_list_release(schema);
        }
        uasset_data_table_rows_release(rows);
    }
    uasset_package_release(package);

    uasset_parse_limits limits;
    uasset_parse_limits_init(&limits);
    limits.max_property_tags = 1U;
    package = reopen(bytes, &limits, nullptr);
    CHECK(package != nullptr);
    if (package != nullptr) {
        rows = nullptr;
        uasset_error error{};
        const uasset_status status =
            uasset_package_decode_data_table_rows(package, 0U, &rows, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_PROPERTY && rows == nullptr);
        CHECK(std::strcmp(error.category, "malformed-property") == 0);
        uasset_package_release(package);
    }
}

void test_data_table_row_count_and_pretruncation_limits() {
    const std::vector<std::uint8_t> row_stream = make_row_stream();
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = make_two_row_table_payload(row_stream, &script_end);
    PackageOwner package = make_class_package("/Script/Engine", "DataTable", payload,
                                              static_cast<std::int64_t>(script_end), table_names());
    CHECK(package != nullptr);
    if (package == nullptr) {
        return;
    }
    const std::vector<std::uint8_t> bytes = write_package_bytes(package.get());
    CHECK(!bytes.empty());
    if (!bytes.empty()) {
        uasset_parse_limits limits;
        uasset_parse_limits_init(&limits);
        limits.max_container_elements = 1U;
        uasset_package* loaded = reopen(bytes, &limits, nullptr);
        CHECK(loaded != nullptr);
        if (loaded != nullptr) {
            uasset_data_table_rows* rows = nullptr;
            uasset_error error{};
            const uasset_status status =
                uasset_package_decode_data_table_rows(loaded, 0U, &rows, &error);
            CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE && rows == nullptr);
            CHECK(std::strcmp(error.category, "malformed-structure") == 0);
            uasset_package_release(loaded);
        }
    }

    const std::vector<std::uint8_t> short_payload = make_short_row_table_payload(&script_end);
    PackageOwner short_package =
        make_class_package("/Script/Engine", "DataTable", short_payload,
                           static_cast<std::int64_t>(script_end), table_names());
    CHECK(short_package != nullptr);
    if (short_package != nullptr) {
        uasset_data_table_rows* rows = nullptr;
        uasset_error error{};
        const uasset_status status =
            uasset_package_decode_data_table_rows(short_package.get(), 0U, &rows, &error);
        CHECK(status == UASSET_ERROR_MALFORMED_STRUCTURE && rows == nullptr);
        CHECK(std::strcmp(error.category, "malformed-structure") == 0);
    }
}

} // namespace

int main() {
    const std::vector<std::uint8_t> row_stream = make_row_stream();
    std::size_t script_end = 0U;
    const std::vector<std::uint8_t> payload = make_table_payload(row_stream, &script_end);
    PackageOwner package = make_class_package("/Script/Engine", "DataTable", payload,
                                              static_cast<std::int64_t>(script_end), table_names());
    CHECK(package != nullptr);
    if (package != nullptr) {
        const std::vector<std::uint8_t> bytes = write_package_bytes(package.get());
        CHECK(!bytes.empty());
        if (!bytes.empty()) {
            const std::vector<std::uint8_t> schema_bytes = make_schema_bytes();
            test_data_table_default_and_limits(bytes, schema_bytes);
        }
    }
    test_data_table_row_count_and_pretruncation_limits();
    return GFailures == 0 ? 0 : 1;
}
