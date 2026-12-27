// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/assets/data_asset.h>
#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/assets/material_asset_readers.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/strip_data_flags.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

#include "core/versioning.h"

namespace {
using Owner = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;
using Buffer = std::unique_ptr<uint8_t, decltype(&uasset_buffer_release)>;

unsigned GFailures = 0;
#define CHECK(e)                                                                                   \
    do {                                                                                           \
        if (!(e)) {                                                                                \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #e);                                   \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

enum NameIndex : uint32_t {
    N_NONE = 0,
    N_INT_PROPERTY = 1,
    N_STR_PROPERTY = 2,
    N_STRUCT_PROPERTY = 3,
    N_ROW_FIELD = 4,
    N_ROW_NAME = 5,
    N_TOP_FIELD = 6,
    N_NESTING = 7,
    N_ROW_STRUCT = 8,
    N_NESTED_FIELD = 9,
    N_PACKAGE_NAME = 10
};

const char* const GNames[] = {"None",        "IntProperty", "StrProperty", "StructProperty",
                              "RowField",    "RowName",     "TopValue",    "Nesting",
                              "MyRowStruct", "NestedValue", "MyAsset"};

Owner make_package(bool swapped, uint32_t ue5) {
    Owner package(uasset_package_create(nullptr), uasset_package_release);
    CHECK(package != nullptr);
    if (package == nullptr)
        return package;
    package->package.summary.versions.ue4 = 522;
    package->package.summary.versions.ue5 = ue5;
    package->package.summary.byte_swapped = swapped;
    package->package.byte_swapped = swapped;
    uint32_t index = 0U;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(package.get(), text, &index, nullptr) == UASSET_OK);
    return package;
}

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < 4U; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3U - i : i) * 8U)));
}

void name_ref(std::vector<uint8_t>& out, uint32_t index, uint32_t number, bool swapped) {
    word(out, index, swapped);
    word(out, number, swapped);
}

void i32(std::vector<uint8_t>& out, int32_t value, bool swapped) {
    word(out, static_cast<uint32_t>(value), swapped);
}

void append_ansi(std::vector<uint8_t>& out, const char* text, bool swapped) {
    const size_t length = std::strlen(text);
    i32(out, static_cast<int32_t>(length + 1U), swapped);
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

void append_none(std::vector<uint8_t>& out, bool swapped) {
    name_ref(out, N_NONE, 0U, swapped);
}

void append_root_control(std::vector<uint8_t>& out, bool swapped, uint32_t ue5) {
    (void)swapped;
    if (ue5 >= libuasset::ue5_version::kPropertyTagExtension)
        out.push_back(0U);
}

void append_marker(std::vector<uint8_t>& out, bool has_guid, const uint32_t words[4],
                   bool swapped) {
    i32(out, has_guid ? 1 : 0, swapped);
    if (has_guid) {
        for (size_t index = 0; index < 4U; ++index)
            word(out, words[index], swapped);
    }
}

void append_modern_int_field(std::vector<uint8_t>& out, uint32_t field_name, uint32_t type_name,
                             int32_t value, bool swapped) {
    name_ref(out, field_name, 0U, swapped);
    name_ref(out, type_name, 0U, swapped);
    i32(out, 0, swapped); /* InnerCount */
    i32(out, 4, swapped); /* Size */
    out.push_back(0U);    /* flags */
    i32(out, value, swapped);
}

bool equal_bytes(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected) {
    return actual.size() == expected.size() &&
           (actual.empty() || std::memcmp(actual.data(), expected.data(), actual.size()) == 0);
}

std::vector<uint8_t> take_bytes(uint8_t*& data, size_t& size) {
    Buffer owner(data, uasset_buffer_release);
    std::vector<uint8_t> result;
    if (data != nullptr)
        result.assign(data, data + size);
    data = nullptr;
    size = 0U;
    return result;
}

struct StreamFixture {
    uasset_property_type_node nodes[1]{};
    uasset_property_tag_desc tag{};
    uasset_property_stream_entry entry{};
    uasset_property_stream_desc stream{};
    std::vector<uint8_t> value;

    StreamFixture(int32_t field_name, int32_t number, bool swapped) {
        value.clear();
        i32(value, number, swapped);
        nodes[0].name = {N_INT_PROPERTY, 0};
        nodes[0].inner_count = 0;
        tag.struct_size = sizeof(tag);
        tag.name = {field_name, 0};
        tag.type_nodes = nodes;
        tag.type_node_count = 1U;
        entry.tag = &tag;
        entry.value = value.data();
        entry.value_size = value.size();
        stream.struct_size = sizeof(stream);
        stream.class_stream = 0U;
        stream.entries = &entry;
        stream.entry_count = 1U;
    }
};

void test_data_asset_payload() {
    const uint32_t guid_words[4]{0x11223344U, 0x55667788U, 0x99aabbccU, 0xddeeff00U};
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        // Empty reflected property stream, non-CDO, absent lazy GUID.
        uasset_data_asset_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_root_control(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, guid_words, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // One reflected integer property with an explicit lazy GUID marker.
        StreamFixture stream(N_TOP_FIELD, 42, swapped);
        desc.stream = &stream.stream;
        desc.has_lazy_guid = 1U;
        for (size_t i = 0; i < 4U; ++i)
            desc.lazy_guid_words[i] = guid_words[i];
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root_control(expected, swapped, 1018U);
        append_modern_int_field(expected, N_TOP_FIELD, N_INT_PROPERTY, 42, swapped);
        append_none(expected, swapped);
        append_marker(expected, true, guid_words, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // CDO body omits the lazy marker and requires no GUID words.
        desc.stream = nullptr;
        desc.is_class_default_object = 1U;
        desc.has_lazy_guid = 0U;
        for (uint32_t& word_value : desc.lazy_guid_words)
            word_value = 0U;
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root_control(expected, swapped, 1018U);
        append_none(expected, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    // Version gate: UE5 1010 omits top-level class control.
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1010U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        uasset_data_asset_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    Owner p = make_package(false, 1018U);
    if (p) {
        uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
        size_t size = 77U;
        uasset_error error{};
        uasset_data_asset_payload_desc desc{};
        desc.struct_size = 1U;
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, &error) ==
                  UASSET_ERROR_INVALID_ARGUMENT &&
              raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
        desc.struct_size = sizeof(desc);
        const uint32_t words[4]{1U, 0U, 0U, 0U};
        desc.is_class_default_object = 1U;
        desc.has_lazy_guid = 1U;
        desc.lazy_guid_words[0] = 1U;
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        desc.is_class_default_object = 0U;
        desc.has_lazy_guid = 0U;
        std::memcpy(desc.lazy_guid_words, words, sizeof(words));
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT);
        p->package.summary.package_flags |= libuasset::package_flags::kCooked;
        for (uint32_t& word_value : desc.lazy_guid_words)
            word_value = 0U;
        CHECK(uasset_package_encode_data_asset_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_UNSUPPORTED_OPERATION);
    }
}

void test_data_table_payload() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        // Empty stream, no rows, non-CDO.
        uasset_data_table_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        uint8_t* raw = nullptr;
        size_t size = 0;
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_root_control(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        i32(expected, 0, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // One generated scalar row, with a top-level reflected property.
        StreamFixture stream(N_TOP_FIELD, 9, swapped);
        uasset_tagged_struct_field field{};
        field.name = {N_ROW_FIELD, 0};
        field.type_name = {N_INT_PROPERTY, 0};
        field.kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
        field.value.numeric.kind = UASSET_NUMERIC_INT32;
        field.value.numeric.value.i32 = -12345;
        uasset_data_table_row_write_desc row{};
        row.struct_size = sizeof(row);
        row.row_name = {N_ROW_NAME, 0};
        row.fields = &field;
        row.field_count = 1U;
        desc.stream = &stream.stream;
        desc.rows = &row;
        desc.row_count = 1U;
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        expected.clear();
        append_root_control(expected, swapped, 1018U);
        append_modern_int_field(expected, N_TOP_FIELD, N_INT_PROPERTY, 9, swapped);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        i32(expected, 1, swapped);
        name_ref(expected, N_ROW_NAME, 0U, swapped);
        append_modern_int_field(expected, N_ROW_FIELD, N_INT_PROPERTY, -12345, swapped);
        append_none(expected, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));

        // Pre-encoded row stream and empty generated row produce the same bytes.
        std::vector<uint8_t> row_wire;
        append_modern_int_field(row_wire, N_ROW_FIELD, N_INT_PROPERTY, -12345, swapped);
        append_none(row_wire, swapped);
        uasset_data_table_row_write_desc raw_row{};
        raw_row.struct_size = sizeof(raw_row);
        raw_row.row_name = {N_ROW_NAME, 0};
        raw_row.encoded_value = row_wire.data();
        raw_row.encoded_size = row_wire.size();
        raw_row.has_encoded_value = 1U;
        desc.rows = &raw_row;
        desc.stream = nullptr;
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> raw_expected;
        append_root_control(raw_expected, swapped, 1018U);
        append_none(raw_expected, swapped);
        append_marker(raw_expected, false, nullptr, swapped);
        i32(raw_expected, 1, swapped);
        name_ref(raw_expected, N_ROW_NAME, 0U, swapped);
        raw_expected.insert(raw_expected.end(), row_wire.begin(), row_wire.end());
        CHECK(equal_bytes(take_bytes(raw, size), raw_expected));

        uasset_data_table_row_write_desc empty_row{};
        empty_row.struct_size = sizeof(empty_row);
        empty_row.row_name = {N_ROW_NAME, 0};
        desc.rows = &empty_row;
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        raw_expected.clear();
        append_root_control(raw_expected, swapped, 1018U);
        append_none(raw_expected, swapped);
        append_marker(raw_expected, false, nullptr, swapped);
        i32(raw_expected, 1, swapped);
        name_ref(raw_expected, N_ROW_NAME, 0U, swapped);
        append_none(raw_expected, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), raw_expected));
    }
}

void append_nested_row_stream(std::vector<uint8_t>& out, bool swapped) {
    name_ref(out, N_NESTING, 0U, swapped);
    name_ref(out, N_STRUCT_PROPERTY, 0U, swapped);
    i32(out, 1, swapped); /* StructProperty has one child (struct identity) */
    name_ref(out, N_ROW_STRUCT, 0U, swapped);
    i32(out, 1, swapped); /* struct identity has one outer */
    name_ref(out, N_PACKAGE_NAME, 0U, swapped);
    i32(out, 0, swapped);
    i32(out, 37, swapped); /* nested tagged stream byte length */
    out.push_back(0U);
    append_modern_int_field(out, N_NESTED_FIELD, N_INT_PROPERTY, 77, swapped);
    append_none(out, swapped);
    append_none(out, swapped);
}

void test_data_table_nested_row() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        uasset_tagged_struct_field child{};
        child.name = {N_NESTED_FIELD, 0};
        child.type_name = {N_INT_PROPERTY, 0};
        child.kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
        child.value.numeric.kind = UASSET_NUMERIC_INT32;
        child.value.numeric.value.i32 = 77;
        const uasset_name_ref outers[]{{N_PACKAGE_NAME, 0}};
        uasset_tagged_struct_field nesting{};
        nesting.name = {N_NESTING, 0};
        nesting.type_name = {N_STRUCT_PROPERTY, 0};
        nesting.kind = UASSET_TAGGED_STRUCT_FIELD_STRUCT;
        nesting.value.children.struct_name = {N_ROW_STRUCT, 0};
        nesting.value.children.outers = outers;
        nesting.value.children.outer_count = 1U;
        nesting.value.children.fields = &child;
        nesting.value.children.field_count = 1U;
        uasset_data_table_row_write_desc row{};
        row.struct_size = sizeof(row);
        row.row_name = {N_ROW_NAME, 0};
        row.fields = &nesting;
        row.field_count = 1U;
        uasset_data_table_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.rows = &row;
        desc.row_count = 1U;
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_root_control(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        i32(expected, 1, swapped);
        name_ref(expected, N_ROW_NAME, 0U, swapped);
        append_nested_row_stream(expected, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
}

void test_data_table_versions_and_errors() {
    // Generated rows require complete-type tags (UE5 >= 1012).
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1011U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        uasset_tagged_struct_field field{};
        field.name = {N_ROW_FIELD, 0};
        field.type_name = {N_INT_PROPERTY, 0};
        field.kind = UASSET_TAGGED_STRUCT_FIELD_NUMERIC;
        field.value.numeric.kind = UASSET_NUMERIC_INT32;
        field.value.numeric.value.i32 = 1;
        uasset_data_table_row_write_desc row{};
        row.struct_size = sizeof(row);
        row.row_name = {N_ROW_NAME, 0};
        row.fields = &field;
        row.field_count = 1U;
        uasset_data_table_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.rows = &row;
        desc.row_count = 1U;
        uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
        size_t size = 77U;
        uasset_error error{};
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
                  UASSET_ERROR_UNSUPPORTED_VERSION &&
              raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    }
    // Pre-encoded historical row stream (UE4 522) uses legacy framing.
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 0U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        std::vector<uint8_t> none_row;
        append_none(none_row, swapped);
        uasset_data_table_row_write_desc row{};
        row.struct_size = sizeof(row);
        row.row_name = {N_ROW_NAME, 0};
        row.encoded_value = none_row.data();
        row.encoded_size = none_row.size();
        row.has_encoded_value = 1U;
        uasset_data_table_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.rows = &row;
        desc.row_count = 1U;
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        i32(expected, 1, swapped);
        name_ref(expected, N_ROW_NAME, 0U, swapped);
        expected.insert(expected.end(), none_row.begin(), none_row.end());
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    Owner p = make_package(false, 1018U);
    if (!p)
        return;
    std::vector<uint8_t> row_none;
    append_none(row_none, false);
    uasset_data_table_row_write_desc row{};
    row.struct_size = sizeof(row);
    row.row_name = {N_ROW_NAME, 0};
    row.encoded_value = row_none.data();
    row.encoded_size = row_none.size();
    row.has_encoded_value = 1U;
    uasset_data_table_payload_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.rows = &row;
    desc.row_count = 1U;
    uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
    size_t size = 77U;
    uasset_error error{};
    desc.struct_size = 1U;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    desc.struct_size = sizeof(desc);
    desc.rows = nullptr;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    desc.rows = &row;
    desc.is_class_default_object = 2U;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    desc.is_class_default_object = 0U;
    desc.has_lazy_guid = 1U;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT); /* zero lazy words */
    desc.has_lazy_guid = 0U;
    uasset_data_table_row_write_desc bad_row = row;
    bad_row.struct_size = 1U;
    desc.rows = &bad_row;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad_row = row;
    bad_row.row_name = {999, 0};
    desc.rows = &bad_row;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad_row = row;
    bad_row.has_encoded_value = 2U;
    desc.rows = &bad_row;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad_row = row;
    bad_row.fields = reinterpret_cast<const uasset_tagged_struct_field*>(0x1);
    bad_row.field_count = 1U;
    desc.rows = &bad_row;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    bad_row = row;
    bad_row.encoded_value = nullptr;
    bad_row.encoded_size = 0U;
    desc.rows = &bad_row;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    // Raw row stream with trailing bytes is rejected.
    std::vector<uint8_t> trailing = row_none;
    trailing.push_back(0U);
    bad_row = row;
    bad_row.encoded_value = trailing.data();
    bad_row.encoded_size = trailing.size();
    desc.rows = &bad_row;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    // Cooked package state is refused before emission.
    desc.rows = &row;
    p->package.summary.package_flags |= libuasset::package_flags::kCooked;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    p->package.summary.package_flags = 0U;
    // Row count limit.
    p->package.limits.max_container_elements = 0U;
    CHECK(uasset_package_encode_data_table_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
}

void test_asset_import_data_payload() {
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1018U);
        CHECK(p != nullptr);
        if (!p)
            continue;
        std::vector<uint8_t> json_ansi;
        append_ansi(json_ansi, "{}", swapped);
        const uint32_t guid_words[4]{0x01020304U, 0x05060708U, 0x090a0b0cU, 0x0d0e0f10U};
        uasset_asset_import_data_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        uint8_t* raw = nullptr;
        size_t size = 0U;
        // Gate clear: no JSON prefix.
        CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size,
                                                              nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        append_root_control(expected, swapped, 1018U);
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
        // Gate set: JSON FString prefix exact bytes followed by tagged suffix.
        StreamFixture stream(N_TOP_FIELD, 5, swapped);
        desc.has_json_blob_gate = 1U;
        desc.json_string_wire = json_ansi.data();
        desc.json_string_wire_size = json_ansi.size();
        desc.stream = &stream.stream;
        desc.has_lazy_guid = 1U;
        for (size_t i = 0; i < 4U; ++i)
            desc.lazy_guid_words[i] = guid_words[i];
        CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size,
                                                              nullptr) == UASSET_OK);
        expected.clear();
        expected.insert(expected.end(), json_ansi.begin(), json_ansi.end());
        append_root_control(expected, swapped, 1018U);
        append_modern_int_field(expected, N_TOP_FIELD, N_INT_PROPERTY, 5, swapped);
        append_none(expected, swapped);
        append_marker(expected, true, guid_words, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
        // CDO omits marker; opaque UTF-16 FString wire is copied verbatim.
        std::vector<uint8_t> json_wide;
        i32(json_wide, -3, swapped);
        const uint16_t units[2]{0x007bU, 0x007dU};
        for (uint16_t unit : units) {
            json_wide.push_back(static_cast<uint8_t>(swapped ? unit >> 8U : unit & 0xffU));
            json_wide.push_back(static_cast<uint8_t>(swapped ? unit & 0xffU : unit >> 8U));
        }
        json_wide.push_back(0U);
        json_wide.push_back(0U);
        desc.json_string_wire = json_wide.data();
        desc.json_string_wire_size = json_wide.size();
        desc.stream = nullptr;
        desc.is_class_default_object = 1U;
        desc.has_lazy_guid = 0U;
        for (uint32_t& value : desc.lazy_guid_words)
            value = 0U;
        CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size,
                                                              nullptr) == UASSET_OK);
        expected.clear();
        expected.insert(expected.end(), json_wide.begin(), json_wide.end());
        append_root_control(expected, swapped, 1018U);
        append_none(expected, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    // Version gate: UE5 1010 omits root class control.
    for (const bool swapped : {false, true}) {
        Owner p = make_package(swapped, 1010U);
        if (!p)
            continue;
        std::vector<uint8_t> json;
        append_ansi(json, "{}", swapped);
        uasset_asset_import_data_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        desc.has_json_blob_gate = 1U;
        desc.json_string_wire = json.data();
        desc.json_string_wire_size = json.size();
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size,
                                                              nullptr) == UASSET_OK);
        std::vector<uint8_t> expected = json;
        append_none(expected, swapped);
        append_marker(expected, false, nullptr, swapped);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    Owner p = make_package(false, 1018U);
    if (!p)
        return;
    std::vector<uint8_t> valid_json;
    append_ansi(valid_json, "{}", false);
    uasset_asset_import_data_payload_desc desc{};
    desc.struct_size = sizeof(desc);
    desc.has_json_blob_gate = 1U;
    desc.json_string_wire = valid_json.data();
    desc.json_string_wire_size = valid_json.size();
    uint8_t* raw = reinterpret_cast<uint8_t*>(0x1);
    size_t size = 77U;
    uasset_error error{};
    desc.struct_size = 1U;
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
    desc.struct_size = sizeof(desc);
    desc.has_json_blob_gate = 1U;
    desc.json_string_wire = nullptr;
    desc.json_string_wire_size = 0U;
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    desc.has_json_blob_gate = 0U;
    desc.json_string_wire = valid_json.data();
    desc.json_string_wire_size = valid_json.size();
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    // Malformed FString length/terminator and trailing bytes.
    const std::vector<uint8_t> bad_wire{3U, 0U, 0U, 0U, '{', '}'};
    desc.has_json_blob_gate = 1U;
    desc.json_string_wire = bad_wire.data();
    desc.json_string_wire_size = bad_wire.size();
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_MALFORMED_STRUCTURE);
    std::vector<uint8_t> trailing = valid_json;
    trailing.push_back(0U);
    desc.json_string_wire = trailing.data();
    desc.json_string_wire_size = trailing.size();
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_MALFORMED_PROPERTY);
    // CDO plus lazy GUID rejected; cooked package state rejected.
    desc.json_string_wire = valid_json.data();
    desc.json_string_wire_size = valid_json.size();
    desc.is_class_default_object = 1U;
    desc.has_lazy_guid = 1U;
    desc.lazy_guid_words[0] = 1U;
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
    desc.is_class_default_object = 0U;
    desc.has_lazy_guid = 0U;
    desc.lazy_guid_words[0] = 0U;
    p->package.summary.package_flags |= libuasset::package_flags::kCooked;
    CHECK(uasset_package_encode_asset_import_data_payload(p.get(), &desc, &raw, &size, &error) ==
          UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(raw == reinterpret_cast<uint8_t*>(0x1) && size == 77U);
}

void test_asset_user_data_and_strip_flags() {
    Owner p = make_package(false, 1018U);
    CHECK(p != nullptr);
    if (p) {
        uasset_data_asset_payload_desc desc{};
        desc.struct_size = sizeof(desc);
        uint8_t* raw = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_asset_user_data_payload(p.get(), &desc, &raw, &size, nullptr) ==
              UASSET_OK);
        std::vector<uint8_t> expected;
        append_root_control(expected, false, 1018U);
        append_none(expected, false);
        append_marker(expected, false, nullptr, false);
        CHECK(equal_bytes(take_bytes(raw, size), expected));
    }
    for (uint32_t flags : {0x07U, 0x85U, 0xAAU}) {
        uint8_t out[2]{0xee, 0xee};
        CHECK(uasset_strip_data_flags_encode(static_cast<uint8_t>(flags), 0x3cU, out, sizeof(out),
                                             nullptr) == UASSET_OK);
        CHECK(out[0] == static_cast<uint8_t>(flags) && out[1] == 0x3cU);
        uasset_strip_data_flags decoded{};
        size_t consumed = 0U;
        CHECK(uasset_strip_data_flags_decode(out, sizeof(out), &decoded, &consumed, nullptr) ==
                  UASSET_OK &&
              consumed == 2U && decoded.global_strip_flags == out[0] &&
              decoded.class_strip_flags == out[1]);
    }
    uint8_t untouched[2]{0xaa, 0xbb};
    uasset_error error{};
    CHECK(uasset_strip_data_flags_encode(1U, 2U, untouched, 1U, &error) ==
              UASSET_ERROR_INVALID_ARGUMENT &&
          untouched[0] == 0xaa && untouched[1] == 0xbb);
    CHECK(uasset_strip_data_flags_encode(1U, 2U, nullptr, 2U, &error) ==
          UASSET_ERROR_INVALID_ARGUMENT);
}
} // namespace

int main() {
    test_data_asset_payload();
    test_data_table_payload();
    test_data_table_nested_row();
    test_data_table_versions_and_errors();
    test_asset_import_data_payload();
    test_asset_user_data_and_strip_flags();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
