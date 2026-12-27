// SPDX-License-Identifier: MPL-2.0

#include "api/common/c_api_internal.h"
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/package/raw.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/property_convert_write.h>
#include <libuasset/advanced/property/property_stream_write.h>
#include <libuasset/advanced/property/values.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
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
    N_CORE = 1,
    N_PACKAGE = 2,
    N_CLASS = 3,
    N_OBJECT = 4,
    N_ASSET = 5,
    N_INT = 6,
    N_INT64 = 7,
    N_STR = 8,
    N_UTF8 = 9,
    N_ANSI = 10,
    N_NAME = 11,
    N_BYTE = 12,
    N_ENUM = 13,
    N_ESTATE = 14,
    N_STATE_A = 15,
    N_STATE_B = 16,
    N_FLOAT = 17,
    N_DOUBLE = 18,
    N_INT8 = 19,
    N_VALUE = 20,
    N_TEXT = 21
};

const char* const GNames[] = {"None",
                              "/Script/CoreUObject",
                              "Package",
                              "Class",
                              "Object",
                              "Asset",
                              "IntProperty",
                              "Int64Property",
                              "StrProperty",
                              "Utf8StrProperty",
                              "AnsiStrProperty",
                              "NameProperty",
                              "ByteProperty",
                              "EnumProperty",
                              "EState",
                              "StateA",
                              "StateB",
                              "FloatProperty",
                              "DoubleProperty",
                              "Int8Property",
                              "Value",
                              "TextProperty"};

void word(std::vector<uint8_t>& out, uint32_t value, bool swapped) {
    for (size_t i = 0; i < 4U; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 3U - i : i) * 8U)));
}

void u64(std::vector<uint8_t>& out, uint64_t value, bool swapped) {
    for (size_t i = 0; i < 8U; ++i)
        out.push_back(static_cast<uint8_t>(value >> ((swapped ? 7U - i : i) * 8U)));
}

void name_ref(std::vector<uint8_t>& out, uint32_t index, bool swapped) {
    word(out, index, swapped);
    word(out, 0U, swapped);
}

void append_ansi(std::vector<uint8_t>& out, const char* text, bool swapped) {
    const size_t length = std::strlen(text);
    word(out, static_cast<uint32_t>(length + 1U), swapped);
    out.insert(out.end(), text, text + length);
    out.push_back(0U);
}

void append_utf16(std::vector<uint8_t>& out, const std::u16string& text, bool swapped) {
    word(out, static_cast<uint32_t>(-static_cast<int32_t>(text.size() + 1U)), swapped);
    for (char16_t unit : text) {
        const uint16_t value = static_cast<uint16_t>(unit);
        out.push_back(static_cast<uint8_t>(swapped ? value >> 8U : value & 0xffU));
        out.push_back(static_cast<uint8_t>(swapped ? value & 0xffU : value >> 8U));
    }
    out.push_back(0U);
    out.push_back(0U);
}

std::vector<uint8_t> field_tag(const std::vector<std::pair<uint32_t, int32_t>>& nodes,
                               uint32_t name_index, size_t value_size, bool swapped, bool modern) {
    std::vector<uint8_t> out;
    name_ref(out, name_index, swapped);
    if (modern) {
        for (const std::pair<uint32_t, int32_t>& node : nodes) {
            name_ref(out, node.first, swapped);
            word(out, static_cast<uint32_t>(node.second), swapped);
        }
    } else {
        name_ref(out, nodes.front().first, swapped);
    }
    word(out, static_cast<uint32_t>(value_size), swapped);
    if (!modern) {
        word(out, 0U, swapped); /* array index */
        out.push_back(0U);      /* has property guid */
    } else {
        out.push_back(0U); /* flags */
    }
    return out;
}

Owner make_package_with_export(bool swapped, uint32_t ue5, bool modern, uint32_t /*type_index*/,
                               const std::vector<std::pair<uint32_t, int32_t>>& nodes,
                               const std::vector<uint8_t>& value) {
    Owner p(uasset_package_create(nullptr), uasset_package_release);
    CHECK(p != nullptr);
    if (p == nullptr)
        return p;
    p->package.summary.versions.ue4 = 522;
    p->package.summary.versions.ue5 = ue5;
    p->package.summary.byte_swapped = swapped;
    p->package.byte_swapped = swapped;
    uint32_t index = 0U;
    for (const char* text : GNames)
        CHECK(uasset_package_add_name(p.get(), text, &index, nullptr) == UASSET_OK);
    uasset_import_info imp{};
    imp.class_package.index = N_CORE;
    imp.class_name.index = N_PACKAGE;
    imp.object_name.index = N_CORE;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);
    imp.class_name.index = N_CLASS;
    imp.outer_index = -1;
    imp.object_name.index = N_OBJECT;
    CHECK(uasset_package_add_import(p.get(), &imp, &index, nullptr) == UASSET_OK);

    std::vector<uint8_t> payload;
    if (ue5 >= libuasset::ue5_version::kPropertyTagExtension)
        payload.push_back(0U);
    const std::vector<uint8_t> tag = field_tag(nodes, N_VALUE, value.size(), swapped, modern);
    payload.insert(payload.end(), tag.begin(), tag.end());
    payload.insert(payload.end(), value.begin(), value.end());
    name_ref(payload, N_NONE, swapped);
    const size_t script_end = payload.size();
    word(payload, 0U, swapped); /* lazy GUID marker absent */

    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = N_ASSET;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<int64_t>(script_end);
    uint32_t export_index = 0U;
    CHECK(uasset_package_add_export(p.get(), &entry, payload.data(), payload.size(), &export_index,
                                    nullptr) == UASSET_OK);
    return p;
}

struct EnumSchemaState {
    uasset_enum_member members[2];
    uasset_enum_schema schema;
};

uasset_status enum_resolver(void* user_data, const char* path,
                            const uasset_enum_schema** out_schema, uasset_error* error) {
    (void)error;
    EnumSchemaState* state = static_cast<EnumSchemaState*>(user_data);
    if (std::strcmp(path, "EState") == 0)
        *out_schema = &state->schema;
    else
        *out_schema = nullptr;
    return UASSET_OK;
}

EnumSchemaState make_schema() {
    EnumSchemaState state{};
    state.members[0] = {"StateA", 0};
    state.members[1] = {"StateB", 1};
    state.schema.struct_size = sizeof(state.schema);
    state.schema.members = state.members;
    state.schema.member_count = 2U;
    state.schema.is_flags = 0U;
    state.schema.underlying_width = 1U;
    state.schema.underlying_unsigned = 1U;
    return state;
}

uasset_value_decode_options make_options(EnumSchemaState* state) {
    uasset_value_decode_options options{};
    options.struct_size = sizeof(options);
    options.user_data = state;
    options.enum_resolver = &enum_resolver;
    return options;
}

struct ExportBytes {
    std::vector<uint8_t> bytes;
};

ExportBytes current_payload(const uasset_package* p) {
    const uint8_t* raw = nullptr;
    size_t size = 0U;
    CHECK(uasset_package_get_export_payload(const_cast<uasset_package*>(p), 0U, &raw, &size,
                                            nullptr) == UASSET_OK);
    ExportBytes out;
    if (raw != nullptr)
        out.bytes.assign(raw, raw + size);
    return out;
}

bool equal_bytes(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected) {
    return actual.size() == expected.size() &&
           (actual.empty() || std::memcmp(actual.data(), expected.data(), actual.size()) == 0);
}

uasset_numeric_value read_property_numeric(const uasset_package* p) {
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_export_properties(const_cast<uasset_package*>(p), 0U, &frame, &list,
                                                nullptr) == UASSET_OK);
    if (list != nullptr)
        uasset_tagged_property_list_release(list);
    uasset_property_value* value = nullptr;
    CHECK(uasset_package_decode_property_value(p, &frame.stream, 0U, &value, nullptr) == UASSET_OK);
    uasset_numeric_value out{};
    if (value != nullptr) {
        uasset_value_node_info node{};
        CHECK(uasset_property_value_get_node(value, 0U, &node, nullptr) == UASSET_OK);
        out = node.numeric;
        uasset_property_value_release(value);
    }
    return out;
}

void test_numeric_conversion_write() {
    for (const bool swapped : {false, true}) {
        std::vector<uint8_t> source_value;
        word(source_value, 42U, swapped);
        Owner p = make_package_with_export(swapped, 1018U, true, N_INT, {{N_INT, 0}}, source_value);
        if (!p)
            continue;
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "Int64Property";
        uasset_property_value* converted = nullptr;
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                    &converted, nullptr) == UASSET_OK &&
              converted != nullptr);
        if (converted != nullptr) {
            uasset_property_value_release(converted);
        }
        // Independent expected modern Int64 tag and value.
        std::vector<uint8_t> expected;
        expected.push_back(0U);
        const std::vector<uint8_t> tag = field_tag({{N_INT64, 0}}, N_VALUE, 8U, swapped, true);
        expected.insert(expected.end(), tag.begin(), tag.end());
        u64(expected, 42U, swapped);
        name_ref(expected, N_NONE, swapped);
        word(expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(p.get()).bytes, expected));
        const uasset_numeric_value decoded = read_property_numeric(p.get());
        CHECK(decoded.kind == UASSET_NUMERIC_INT64 && decoded.value.i64 == 42);
    }
    // Legacy tag generation (UE5 1010): IntProperty -> Int64Property.
    for (const bool swapped : {false, true}) {
        std::vector<uint8_t> source_value;
        word(source_value, 7U, swapped);
        Owner p =
            make_package_with_export(swapped, 1010U, false, N_INT, {{N_INT, 0}}, source_value);
        if (!p)
            continue;
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "Int64Property";
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                    nullptr, nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        const std::vector<uint8_t> tag = field_tag({{N_INT64, 0}}, N_VALUE, 8U, swapped, false);
        expected.insert(expected.end(), tag.begin(), tag.end());
        u64(expected, 7U, swapped);
        name_ref(expected, N_NONE, swapped);
        word(expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(p.get()).bytes, expected));
    }
}

void test_scalar_range_and_warnings() {
    std::vector<uint8_t> source_value;
    word(source_value, 300U, false);
    Owner p = make_package_with_export(false, 1018U, true, N_INT, {{N_INT, 0}}, source_value);
    if (!p)
        return;
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) == UASSET_OK);
    if (list != nullptr)
        uasset_tagged_property_list_release(list);
    uasset_value_type_desc dest{};
    dest.struct_size = sizeof(dest);
    dest.type_name = "Int8Property";
    uasset_property_value* converted = nullptr;
    CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                &converted, nullptr) == UASSET_OK &&
          converted != nullptr);
    if (converted != nullptr) {
        CHECK(uasset_property_value_diagnostic_count(converted) > 0U);
        uasset_property_value_release(converted);
    }
    const uasset_numeric_value decoded = read_property_numeric(p.get());
    CHECK(decoded.kind == UASSET_NUMERIC_INT8 && decoded.value.i8 == 44);

    // NaN to integer is refused atomically.
    std::vector<uint8_t> nan_value;
    u64(nan_value, 0x7ff8000000000000ULL, false);
    Owner q = make_package_with_export(false, 1018U, true, N_DOUBLE, {{N_DOUBLE, 0}}, nan_value);
    if (!q)
        return;
    const ExportBytes before = current_payload(q.get());
    uasset_object_property_frame qframe{};
    uasset_tagged_property_list* qlist = nullptr;
    CHECK(uasset_package_read_export_properties(q.get(), 0U, &qframe, &qlist, nullptr) ==
          UASSET_OK);
    if (qlist != nullptr)
        uasset_tagged_property_list_release(qlist);
    uasset_value_type_desc int_dest{};
    int_dest.struct_size = sizeof(int_dest);
    int_dest.type_name = "IntProperty";
    uasset_property_value* untouched = nullptr;
    CHECK(uasset_package_convert_property_value(q.get(), &qframe.stream, 0U, &int_dest, nullptr,
                                                &untouched,
                                                nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
    CHECK(untouched == nullptr && equal_bytes(current_payload(q.get()).bytes, before.bytes));
}

void test_string_and_name_conversion_write() {
    for (const bool swapped : {false, true}) {
        // StrProperty UTF-16 -> Utf8StrProperty compact encoding.
        std::vector<uint8_t> source_value;
        append_utf16(source_value, u"Hi\u03a9", swapped);
        Owner p = make_package_with_export(swapped, 1018U, true, N_STR, {{N_STR, 0}}, source_value);
        if (!p)
            continue;
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "Utf8StrProperty";
        uasset_property_value* converted = nullptr;
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                    &converted, nullptr) == UASSET_OK &&
              converted != nullptr);
        if (converted != nullptr)
            uasset_property_value_release(converted);
        std::vector<uint8_t> expected;
        expected.push_back(0U);
        const std::vector<uint8_t> tag = field_tag({{N_UTF8, 0}}, N_VALUE, 8U, swapped, true);
        expected.insert(expected.end(), tag.begin(), tag.end());
        word(expected, 4U, swapped);
        expected.insert(expected.end(), {'H', 'i', 0xce, 0xa9});
        name_ref(expected, N_NONE, swapped);
        word(expected, 0U, swapped);
        if (!equal_bytes(current_payload(p.get()).bytes, expected)) {
            const std::vector<uint8_t> actual_bytes = current_payload(p.get()).bytes;
            std::fprintf(stderr, "str actual=%zu expected=%zu\n", actual_bytes.size(),
                         expected.size());
            for (uint8_t b : actual_bytes)
                std::fprintf(stderr, "%02x ", b);
            std::fprintf(stderr, "\n");
            for (uint8_t b : expected)
                std::fprintf(stderr, "%02x ", b);
            std::fprintf(stderr, "\n");
        }
        CHECK(equal_bytes(current_payload(p.get()).bytes, expected));
    }
    // StrProperty -> NameProperty using existing name table entry.
    for (const bool swapped : {false, true}) {
        std::vector<uint8_t> source_value;
        append_ansi(source_value, "Asset", swapped);
        Owner p = make_package_with_export(swapped, 1018U, true, N_STR, {{N_STR, 0}}, source_value);
        if (!p)
            continue;
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "NameProperty";
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                    nullptr, nullptr) == UASSET_OK);
        const std::vector<uint8_t> tag = field_tag({{N_NAME, 0}}, N_VALUE, 8U, swapped, true);
        std::vector<uint8_t> expected;
        expected.push_back(0U);
        expected.insert(expected.end(), tag.begin(), tag.end());
        name_ref(expected, N_ASSET, swapped);
        name_ref(expected, N_NONE, swapped);
        word(expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(p.get()).bytes, expected));
    }
    // Missing name destination target fails closed without mutation.
    std::vector<uint8_t> missing_value;
    append_ansi(missing_value, "NotInNameTable", false);
    Owner p = make_package_with_export(false, 1018U, true, N_STR, {{N_STR, 0}}, missing_value);
    if (p) {
        const ExportBytes before = current_payload(p.get());
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "NameProperty";
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                    nullptr,
                                                    nullptr) == UASSET_ERROR_UNSUPPORTED_OPERATION);
        CHECK(equal_bytes(current_payload(p.get()).bytes, before.bytes));
    }
}

void test_enum_conversion_write() {
    EnumSchemaState schema_state = make_schema();
    uasset_value_decode_options options = make_options(&schema_state);
    for (const bool swapped : {false, true}) {
        // Numeric Int -> EnumProperty(EState, ByteProperty) writes canonical entry name.
        std::vector<uint8_t> source_value;
        word(source_value, 1U, swapped);
        Owner p = make_package_with_export(swapped, 1018U, true, N_INT, {{N_INT, 0}}, source_value);
        if (!p)
            continue;
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc enum_child{};
        enum_child.struct_size = sizeof(enum_child);
        enum_child.type_name = "EState";
        uasset_value_type_desc underlying{};
        underlying.struct_size = sizeof(underlying);
        underlying.type_name = "ByteProperty";
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "EnumProperty";
        dest.child_count = 2U;
        uasset_value_type_desc children[2]{enum_child, underlying};
        dest.children = children;
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, &options,
                                                    nullptr, nullptr) == UASSET_OK);
        std::vector<uint8_t> expected;
        expected.push_back(0U);
        const std::vector<uint8_t> tag =
            field_tag({{N_ENUM, 2}, {N_ESTATE, 0}, {N_BYTE, 0}}, N_VALUE, 8U, swapped, true);
        expected.insert(expected.end(), tag.begin(), tag.end());
        name_ref(expected, N_STATE_B, swapped);
        name_ref(expected, N_NONE, swapped);
        word(expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(p.get()).bytes, expected));

        // EnumProperty stored name -> IntProperty numeric value.
        std::vector<uint8_t> enum_value;
        name_ref(enum_value, N_STATE_B, swapped);
        Owner q = make_package_with_export(swapped, 1018U, true, N_ENUM,
                                           {{N_ENUM, 2}, {N_ESTATE, 0}, {N_BYTE, 0}}, enum_value);
        if (!q)
            continue;
        uasset_object_property_frame qframe{};
        uasset_tagged_property_list* qlist = nullptr;
        CHECK(uasset_package_read_export_properties(q.get(), 0U, &qframe, &qlist, nullptr) ==
              UASSET_OK);
        if (qlist != nullptr)
            uasset_tagged_property_list_release(qlist);
        uasset_value_type_desc int_dest{};
        int_dest.struct_size = sizeof(int_dest);
        int_dest.type_name = "IntProperty";
        CHECK(uasset_package_convert_property_value(q.get(), &qframe.stream, 0U, &int_dest,
                                                    &options, nullptr, nullptr) == UASSET_OK);
        std::vector<uint8_t> int_expected;
        int_expected.push_back(0U);
        const std::vector<uint8_t> int_tag = field_tag({{N_INT, 0}}, N_VALUE, 4U, swapped, true);
        int_expected.insert(int_expected.end(), int_tag.begin(), int_tag.end());
        word(int_expected, 1U, swapped);
        name_ref(int_expected, N_NONE, swapped);
        word(int_expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(q.get()).bytes, int_expected));

        // Enum-backed byte name -> plain byte.
        Owner b = make_package_with_export(swapped, 1018U, true, N_BYTE,
                                           {{N_BYTE, 1}, {N_ESTATE, 0}}, enum_value);
        if (!b)
            continue;
        uasset_object_property_frame bframe{};
        uasset_tagged_property_list* blist = nullptr;
        CHECK(uasset_package_read_export_properties(b.get(), 0U, &bframe, &blist, nullptr) ==
              UASSET_OK);
        if (blist != nullptr)
            uasset_tagged_property_list_release(blist);
        uasset_value_type_desc byte_dest{};
        byte_dest.struct_size = sizeof(byte_dest);
        byte_dest.type_name = "ByteProperty";
        CHECK(uasset_package_convert_property_value(b.get(), &bframe.stream, 0U, &byte_dest,
                                                    &options, nullptr, nullptr) == UASSET_OK);
        const std::vector<uint8_t> byte_tag = field_tag({{N_BYTE, 0}}, N_VALUE, 1U, swapped, true);
        std::vector<uint8_t> byte_expected;
        byte_expected.push_back(0U);
        byte_expected.insert(byte_expected.end(), byte_tag.begin(), byte_tag.end());
        byte_expected.push_back(1U);
        name_ref(byte_expected, N_NONE, swapped);
        word(byte_expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(b.get()).bytes, byte_expected));
    }
    // Missing enum schema fails closed with unchanged export.
    std::vector<uint8_t> source_value;
    word(source_value, 1U, false);
    Owner p = make_package_with_export(false, 1018U, true, N_INT, {{N_INT, 0}}, source_value);
    if (p) {
        const ExportBytes before = current_payload(p.get());
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc underlying{};
        underlying.struct_size = sizeof(underlying);
        underlying.type_name = "ByteProperty";
        uasset_value_type_desc enum_child{};
        enum_child.struct_size = sizeof(enum_child);
        enum_child.type_name = "EState";
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "EnumProperty";
        dest.child_count = 2U;
        uasset_value_type_desc children[2]{enum_child, underlying};
        dest.children = children;
        CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &dest, nullptr,
                                                    nullptr,
                                                    nullptr) == UASSET_ERROR_SCHEMA_UNRESOLVED);
        CHECK(equal_bytes(current_payload(p.get()).bytes, before.bytes));
    }
}

void test_text_conversion_write() {
    for (const bool swapped : {false, true}) {
        std::vector<uint8_t> source_value;
        append_ansi(source_value, "Hello", swapped);
        Owner p = make_package_with_export(swapped, 1018U, true, N_STR, {{N_STR, 0}}, source_value);
        if (!p)
            continue;
        uasset_object_property_frame frame{};
        uasset_tagged_property_list* list = nullptr;
        CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) ==
              UASSET_OK);
        if (list != nullptr)
            uasset_tagged_property_list_release(list);
        uasset_value_type_desc dest{};
        dest.struct_size = sizeof(dest);
        dest.type_name = "TextProperty";
        uasset_property_value* converted = nullptr;
        uasset_error error{};
        const uasset_status status = uasset_package_convert_property_value(
            p.get(), &frame.stream, 0U, &dest, nullptr, &converted, &error);
        if (status != UASSET_OK)
            std::fprintf(stderr, "text convert status=%d msg=%s\n", static_cast<int>(status),
                         error.message);
        CHECK(status == UASSET_OK && converted != nullptr);
        if (converted != nullptr)
            uasset_property_value_release(converted);
        // Base-history FText: zero flags, history byte 0, empty namespace/key,
        // then "Hello" FString; trailing tag terminator and lazy marker.
        std::vector<uint8_t> value;
        word(value, 0U, swapped);
        value.push_back(0U);
        word(value, 0U, swapped); /* empty namespace */
        word(value, 0U, swapped); /* empty key */
        append_ansi(value, "Hello", swapped);
        std::vector<uint8_t> expected;
        expected.push_back(0U);
        const std::vector<uint8_t> tag =
            field_tag({{N_TEXT, 0}}, N_VALUE, value.size(), swapped, true);
        expected.insert(expected.end(), tag.begin(), tag.end());
        expected.insert(expected.end(), value.begin(), value.end());
        name_ref(expected, N_NONE, swapped);
        word(expected, 0U, swapped);
        CHECK(equal_bytes(current_payload(p.get()).bytes, expected));
    }
}

void test_noop_preservation_and_atomic_rejection() {
    std::vector<uint8_t> value;
    word(value, 42U, false);
    Owner p = make_package_with_export(false, 1018U, true, N_INT, {{N_INT, 0}}, value);
    if (!p)
        return;
    const ExportBytes before = current_payload(p.get());
    uasset_object_property_frame frame{};
    uasset_tagged_property_list* list = nullptr;
    CHECK(uasset_package_read_export_properties(p.get(), 0U, &frame, &list, nullptr) == UASSET_OK);
    if (list != nullptr)
        uasset_tagged_property_list_release(list);
    uasset_value_type_desc same{};
    same.struct_size = sizeof(same);
    same.type_name = "IntProperty";
    uasset_property_value* converted = nullptr;
    CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 0U, &same, nullptr,
                                                &converted, nullptr) == UASSET_OK &&
          converted != nullptr);
    if (converted != nullptr)
        uasset_property_value_release(converted);
    CHECK(equal_bytes(current_payload(p.get()).bytes, before.bytes));
    // Invalid ordinal leaves bytes untouched and output unchanged.
    uasset_property_value* untouched = reinterpret_cast<uasset_property_value*>(0x1);
    CHECK(uasset_package_convert_property_value(p.get(), &frame.stream, 99U, &same, nullptr,
                                                &untouched,
                                                nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
    CHECK(untouched == reinterpret_cast<uasset_property_value*>(0x1));
}
} // namespace

int main() {
    test_numeric_conversion_write();
    test_scalar_range_and_warnings();
    test_string_and_name_conversion_write();
    test_enum_conversion_write();
    test_text_conversion_write();
    test_noop_preservation_and_atomic_rejection();
    if (GFailures != 0) {
        std::fprintf(stderr, "%u failure(s)\n", GFailures);
        return 1;
    }
    return 0;
}
