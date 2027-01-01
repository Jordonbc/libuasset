// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/custom_versions.h>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>
#include <libuasset/advanced/property/values.h>
#include <libuasset/libuasset.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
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

void put_u8(std::vector<std::uint8_t>& out, std::uint8_t value) {
    out.push_back(value);
}

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    put_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
    put_u8(out, static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    put_u8(out, static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    put_u8(out, static_cast<std::uint8_t>((value >> 24U) & 0xFFU));
}

void put_name(std::vector<std::uint8_t>& out, std::uint32_t index, std::uint32_t number = 0U) {
    put_u32(out, index);
    put_u32(out, number);
}

struct TypeNode {
    std::uint32_t name;
    std::uint32_t children;
};

void put_tag(std::vector<std::uint8_t>& out, std::uint32_t property_name,
             const std::vector<TypeNode>& nodes, const std::vector<std::uint8_t>& value,
             std::uint8_t flags = 0U) {
    put_name(out, property_name);
    for (const TypeNode& node : nodes) {
        put_name(out, node.name);
        put_u32(out, node.children);
    }
    put_u32(out, static_cast<std::uint32_t>(value.size()));
    put_u8(out, flags);
    out.insert(out.end(), value.begin(), value.end());
}

void put_terminator(std::vector<std::uint8_t>& out) {
    put_name(out, 0U);
}

struct Fixture {
    uasset_package* package = nullptr;
    uasset_tagged_stream_range range{};
    std::vector<std::uint8_t> payload;
};

Fixture make_fixture(const std::vector<std::uint8_t>& payload, std::size_t stream_length,
                     std::uint8_t class_stream, const std::map<std::uint32_t, std::string>& names,
                     std::int32_t ue5_version = 1018) {
    Fixture fixture;
    fixture.payload = payload;
    fixture.package = uasset_package_create(nullptr);
    if (fixture.package == nullptr) {
        return fixture;
    }
    if (ue5_version != 1018) {
        fixture.package->package.summary.versions.ue5 = ue5_version;
    }
    static const uasset_custom_version_key kFortnite = {0x601D1886U, 0xAC644F84U, 0xAA16D3DEU,
                                                        0x0DEAC7D6U};
    static const uasset_custom_version_key kEditor = {0xE4B068EDU, 0xF49442E9U, 0xA231DA0BU,
                                                      0x2E46BB41U};
    if (uasset_package_declare_custom_version(fixture.package, kFortnite, 273, nullptr) !=
            UASSET_OK ||
        uasset_package_declare_custom_version(fixture.package, kEditor, 40, nullptr) != UASSET_OK) {
        return fixture;
    }
    std::uint32_t max_index = 5U;
    for (const std::pair<const std::uint32_t, std::string>& entry : names) {
        if (entry.first > max_index) {
            max_index = entry.first;
        }
    }
    const char* base_names[] = {"None", "/Script/CoreUObject", "Package", "Class", "Object",
                                "Asset"};
    for (std::uint32_t index = 0U; index <= max_index; ++index) {
        std::string text;
        if (index < 6U) {
            text = base_names[index];
        } else {
            const std::map<std::uint32_t, std::string>::const_iterator found = names.find(index);
            text = found != names.end() ? found->second : ("Pad" + std::to_string(index));
        }
        std::uint32_t added = 0U;
        if (uasset_package_add_name(fixture.package, text.c_str(), &added, nullptr) != UASSET_OK ||
            added != index) {
            return fixture;
        }
    }
    uasset_import_info import{};
    import.class_package.index = 1;
    import.class_name.index = 2;
    import.object_name.index = 1;
    std::uint32_t import_index = 0U;
    if (uasset_package_add_import(fixture.package, &import, &import_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    import.class_name.index = 3;
    import.outer_index = -1;
    import.object_name.index = 4;
    if (uasset_package_add_import(fixture.package, &import, &import_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    std::vector<std::uint8_t> stored = payload;
    uasset_export_info entry{};
    entry.class_index = -2;
    entry.object_name.index = 5;
    entry.first_export_dependency = -1;
    entry.script_serialization_start_offset = 0;
    entry.script_serialization_end_offset = static_cast<std::int64_t>(stream_length);
    std::uint32_t export_index = 0U;
    if (uasset_package_add_export(fixture.package, &entry, stored.data(), stored.size(),
                                  &export_index, nullptr) != UASSET_OK) {
        return fixture;
    }
    fixture.range.offset = 0U;
    fixture.range.length = stream_length;
    fixture.range.export_index = export_index;
    fixture.range.class_stream = class_stream;
    return fixture;
}

void release_fixture(Fixture& fixture) {
    uasset_package_release(fixture.package);
    fixture.package = nullptr;
}

uasset_status decode_ordinal(const Fixture& fixture, std::uint32_t ordinal,
                             uasset_property_value** out, uasset_error* error = nullptr) {
    return uasset_package_decode_property_value(fixture.package, &fixture.range, ordinal, out,
                                                error);
}

bool node_info(const uasset_property_value* value, std::uint32_t index,
               uasset_value_node_info& out) {
    std::memset(&out, 0, sizeof(out));
    return uasset_property_value_get_node(value, index, &out, nullptr) == UASSET_OK;
}

bool text_equals(uasset_string& text, const char* expected) {
    const bool equal = text.data != nullptr && text.length == std::strlen(expected) &&
                       std::memcmp(text.data, expected, text.length) == 0;
    uasset_string_release(&text);
    return equal;
}

bool property_text_equals(const uasset_property_value* value, std::uint32_t index,
                          const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_property_name(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

bool type_text_equals(const uasset_property_value* value, std::uint32_t index,
                      const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_type_name(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

bool name_text_equals(const uasset_property_value* value, std::uint32_t index,
                      const char* expected) {
    uasset_string text{};
    if (uasset_property_value_get_name_text(value, index, &text, nullptr) != UASSET_OK) {
        return false;
    }
    return text_equals(text, expected);
}

bool wire_equals(const uasset_property_value* value, std::uint32_t index,
                 const std::vector<std::uint8_t>& expected) {
    uasset_value_wire_view view{};
    if (uasset_property_value_get_wire(value, index, &view, nullptr) != UASSET_OK) {
        return false;
    }
    return view.size == expected.size() &&
           (expected.empty() || std::memcmp(view.data, expected.data(), expected.size()) == 0);
}

void test_tv04_to_tv07_public_semantics() {
    // TV-04 modern UClass stream with IntProperty = 42 (38 bytes).
    {
        const std::vector<std::uint8_t> bytes = {
            0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0B, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00,
            0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        };
        CHECK(bytes.size() == 38U);
        Fixture fixture =
            make_fixture(bytes, bytes.size(), 1U, {{10, "Count"}, {11, "IntProperty"}});
        uasset_property_value* value = nullptr;
        CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_INT32 && root.numeric.value.i32 == 42);
            CHECK(root.modern_tag == 1U && root.raw_tag_flags == 0U);
            CHECK(root.value_offset == 0U && root.value_size == 4U);
            CHECK(property_text_equals(value, 0U, "Count"));
            CHECK(type_text_equals(value, 0U, "IntProperty"));
            CHECK(wire_equals(value, 0U, {0x2A, 0x00, 0x00, 0x00}));
            uasset_property_value_release(value);
        }
        release_fixture(fixture);
    }
    // TV-05 modern BoolProperty true (34 bytes) and false variant.
    {
        const std::vector<std::uint8_t> bytes = {
            0x00, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        };
        CHECK(bytes.size() == 34U);
        Fixture fixture =
            make_fixture(bytes, bytes.size(), 1U, {{12, "bEnabled"}, {13, "BoolProperty"}});
        uasset_property_value* value = nullptr;
        CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_BOOL && root.boolean == 1U);
            CHECK(root.value_size == 0U && root.raw_tag_flags == 0x10U);
            CHECK(property_text_equals(value, 0U, "bEnabled"));
            uasset_property_value_release(value);
            value = nullptr;
        }
        std::vector<std::uint8_t> false_bytes = bytes;
        false_bytes[25] = 0x00U;
        Fixture false_fixture = make_fixture(false_bytes, false_bytes.size(), 1U,
                                             {{12, "bEnabled"}, {13, "BoolProperty"}});
        CHECK(decode_ordinal(false_fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_BOOL && root.boolean == 0U && root.raw_tag_flags == 0U);
            uasset_property_value_release(value);
        }
        release_fixture(fixture);
        release_fixture(false_fixture);
    }
    // TV-06 complete type tree for ArrayProperty(StructProperty(FMyStruct(MyGame))).
    {
        std::vector<std::uint8_t> bytes;
        put_u8(bytes, 0x00U);
        put_name(bytes, 18U);
        // 48-byte type-name node stream from the specification.
        put_name(bytes, 14U);
        put_u32(bytes, 1U);
        put_name(bytes, 15U);
        put_u32(bytes, 1U);
        put_name(bytes, 16U);
        put_u32(bytes, 1U);
        put_name(bytes, 17U);
        put_u32(bytes, 0U);
        put_u32(bytes, 4U); // empty array value count 0 + tag size 4
        put_u8(bytes, 0U);
        put_u32(bytes, 0U);
        put_terminator(bytes);
        Fixture fixture = make_fixture(bytes, bytes.size(), 1U,
                                       {{14, "ArrayProperty"},
                                        {15, "StructProperty"},
                                        {16, "FMyStruct"},
                                        {17, "MyGame"},
                                        {18, "Items"}});
        uasset_property_value* value = nullptr;
        CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_ARRAY && root.child_count == 0U &&
                  root.element_count == 0U);
            CHECK(root.value_size == 4U);
            CHECK(property_text_equals(value, 0U, "Items"));
            CHECK(wire_equals(value, 0U, {0x00, 0x00, 0x00, 0x00}));
            uasset_property_value_release(value);
        }
        release_fixture(fixture);
    }
    // TV-07 legacy BoolProperty struct stream at UE5=1011 (35 bytes).
    {
        const std::vector<std::uint8_t> bytes = {
            0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        };
        CHECK(bytes.size() == 35U);
        Fixture fixture =
            make_fixture(bytes, bytes.size(), 0U, {{8, "bFlag"}, {9, "BoolProperty"}}, 1011);
        uasset_property_value* value = nullptr;
        CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_BOOL && root.boolean == 1U);
            CHECK(root.modern_tag == 0U && root.value_size == 0U);
            CHECK(property_text_equals(value, 0U, "bFlag"));
            uasset_property_value_release(value);
            value = nullptr;
        }
        // UE5=1010 omits the extension-mask byte (34 bytes); remove byte 26.
        std::vector<std::uint8_t> older = bytes;
        older.erase(older.begin() + 26);
        CHECK(older.size() == 34U);
        Fixture older_fixture =
            make_fixture(older, older.size(), 0U, {{8, "bFlag"}, {9, "BoolProperty"}}, 1010);
        CHECK(decode_ordinal(older_fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            CHECK(node_info(value, 0U, root));
            CHECK(root.kind == UASSET_VALUE_BOOL && root.boolean == 1U);
            uasset_property_value_release(value);
        }
        release_fixture(fixture);
        release_fixture(older_fixture);
    }
}

void test_tv09_scalar_enum_bool_public_semantics() {
    std::vector<std::uint8_t> bytes;
    put_u8(bytes, 0x00U);
    put_tag(bytes, 6U, {{15U, 0U}}, {0xFE, 0xFF, 0xFF, 0xFF});       // Int -2
    put_tag(bytes, 7U, {{16U, 0U}}, {0x01, 0, 0, 0, 0, 0, 0, 0});    // UInt64 1
    put_tag(bytes, 8U, {{17U, 0U}}, {0x00, 0x00, 0xC0, 0x3F});       // Float 1.5
    put_tag(bytes, 9U, {{18U, 0U}}, {0x00, 0, 0, 0, 0, 0, 0, 0xC0}); // Double -2
    put_tag(bytes, 10U, {{19U, 0U}}, {0xFF});                        // Byte 255
    put_tag(bytes, 11U, {{20U, 2U}, {21U, 1U}, {22U, 0U}, {19U, 0U}},
            {0x19, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}); // Enum Running
    put_tag(bytes, 12U, {{20U, 2U}, {21U, 1U}, {22U, 0U}, {19U, 0U}},
            {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});                   // Enum None
    put_tag(bytes, 13U, {{23U, 1U}, {24U, 0U}}, {0x01, 0x00, 0x00, 0x00, 0x01}); // direct bool true
    put_terminator(bytes);
    Fixture fixture = make_fixture(bytes, bytes.size(), 1U,
                                   {{6, "IntVal"},
                                    {7, "U64Val"},
                                    {8, "FloatVal"},
                                    {9, "DoubleVal"},
                                    {10, "ByteVal"},
                                    {11, "EnumVal"},
                                    {12, "EnumNone"},
                                    {13, "BoolArray"},
                                    {15, "IntProperty"},
                                    {16, "UInt64Property"},
                                    {17, "FloatProperty"},
                                    {18, "DoubleProperty"},
                                    {19, "ByteProperty"},
                                    {20, "EnumProperty"},
                                    {21, "EState"},
                                    {22, "MyGame"},
                                    {23, "ArrayProperty"},
                                    {24, "BoolProperty"},
                                    {25, "Running"}});

    uasset_property_value* value = nullptr;
    CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_INT32 && root.numeric.value.i32 == -2);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 1U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_UINT64 && root.numeric.value.u64 == 1U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 2U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_FLOAT && root.numeric.value.f32 == 1.5F);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 3U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_DOUBLE && root.numeric.value.f64 == -2.0);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 4U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_UINT8 && root.byte_value == 255U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 5U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ENUM);
        CHECK(name_text_equals(value, 0U, "Running"));
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 6U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ENUM);
        CHECK(name_text_equals(value, 0U, "None"));
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 7U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.child_count == 1U &&
              root.element_count == 1U);
        uasset_value_node_info element{};
        CHECK(node_info(value, root.first_child, element));
        CHECK(element.kind == UASSET_VALUE_BOOL && element.boolean == 1U);
        uasset_property_value_release(value);
        value = nullptr;
    }

    // Malformed variants: truncated int value and invalid direct bool byte.
    {
        Fixture truncated = fixture;
        truncated.package = nullptr; // Use a fresh package to avoid ownership issues.
        std::vector<std::uint8_t> bad;
        put_u8(bad, 0x00U);
        put_tag(bad, 6U, {{15U, 0U}}, {0xFE, 0xFF});
        put_terminator(bad);
        Fixture bad_fixture =
            make_fixture(bad, bad.size(), 1U, {{6, "IntVal"}, {15, "IntProperty"}});
        uasset_error error{};
        CHECK(decode_ordinal(bad_fixture, 0U, &value, &error) != UASSET_OK);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
        release_fixture(bad_fixture);
    }
    {
        std::vector<std::uint8_t> bad;
        put_u8(bad, 0x00U);
        put_tag(bad, 13U, {{23U, 1U}, {24U, 0U}}, {0x01, 0x00, 0x00, 0x00, 0x02});
        put_terminator(bad);
        Fixture bad_fixture = make_fixture(
            bad, bad.size(), 1U, {{13, "BoolArray"}, {23, "ArrayProperty"}, {24, "BoolProperty"}});
        uasset_error error{};
        CHECK(decode_ordinal(bad_fixture, 0U, &value, &error) != UASSET_OK);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
        release_fixture(bad_fixture);
    }
    release_fixture(fixture);
}

void test_byte_swapped_tv04_semantics() {
    // TV-04 with every multi-byte tag/value word byte-swapped.
    const std::vector<std::uint8_t> little = {
        0x00, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0B, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00,
        0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    std::vector<std::uint8_t> swapped = little;
    for (std::size_t offset : {1U, 5U, 9U, 13U, 17U, 21U, 26U, 30U, 34U}) {
        std::swap(swapped[offset], swapped[offset + 3U]);
        std::swap(swapped[offset + 1U], swapped[offset + 2U]);
    }
    Fixture fixture = make_fixture(little, little.size(), 1U, {{10, "Count"}, {11, "IntProperty"}});
    // Replace the payload bytes and mark the package swapped through the handle.
    fixture.payload = swapped;
    release_fixture(fixture);
    Fixture swapped_fixture =
        make_fixture(swapped, swapped.size(), 1U, {{10, "Count"}, {11, "IntProperty"}});
    swapped_fixture.package->package.byte_swapped = true;
    swapped_fixture.payload = swapped;
    uasset_property_value* value = nullptr;
    CHECK(decode_ordinal(swapped_fixture, 0U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_INT32 && root.numeric.value.i32 == 42);
        uasset_value_wire_view view{};
        CHECK(uasset_property_value_get_wire(value, 0U, &view, nullptr) == UASSET_OK);
        CHECK(view.swapped == 1U && view.size == 4U);
        uasset_property_value_release(value);
    }
    release_fixture(swapped_fixture);
}

void test_tv10_container_optional_public_semantics() {
    std::vector<std::uint8_t> bytes;
    put_u8(bytes, 0x00U);
    // 0: Array(Int) empty
    put_tag(bytes, 6U, {{22U, 1U}, {20U, 0U}}, {0, 0, 0, 0});
    // 1: Array(Int) [1,2]
    put_tag(bytes, 7U, {{22U, 1U}, {20U, 0U}}, {2, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0});
    // 2: Array(Bool) [true,false]
    put_tag(bytes, 8U, {{22U, 1U}, {21U, 0U}}, {2, 0, 0, 0, 1, 0});
    // 3: Set(Int) empty
    put_tag(bytes, 9U, {{23U, 1U}, {20U, 0U}}, {0, 0, 0, 0, 0, 0, 0, 0});
    // 4: Set(Int) {7}
    put_tag(bytes, 10U, {{23U, 1U}, {20U, 0U}}, {0, 0, 0, 0, 1, 0, 0, 0, 7, 0, 0, 0});
    // 5: Map(Int,Int) empty
    put_tag(bytes, 11U, {{24U, 2U}, {20U, 0U}, {20U, 0U}}, {0, 0, 0, 0, 0, 0, 0, 0});
    // 6: Map(Int,Int) replace sentinel empty
    put_tag(bytes, 12U, {{24U, 2U}, {20U, 0U}, {20U, 0U}}, {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 0, 0});
    // 7: Map(Int,Bool) {1:true}
    put_tag(bytes, 13U, {{24U, 2U}, {20U, 0U}, {21U, 0U}}, {0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1});
    // 8: Optional(Int) unset
    put_tag(bytes, 14U, {{25U, 1U}, {20U, 0U}}, {0, 0, 0, 0});
    // 9: Optional(Int) set 42
    put_tag(bytes, 15U, {{25U, 1U}, {20U, 0U}}, {1, 0, 0, 0, 42, 0, 0, 0});
    // 10: Optional(Bool) set true
    put_tag(bytes, 16U, {{25U, 1U}, {21U, 0U}}, {1, 0, 0, 0, 1});
    put_terminator(bytes);
    Fixture fixture = make_fixture(bytes, bytes.size(), 1U,
                                   {{6, "EmptyIntArray"},
                                    {7, "IntArray12"},
                                    {8, "BoolArray"},
                                    {9, "EmptyIntSet"},
                                    {10, "IntSet7"},
                                    {11, "EmptyIntMap"},
                                    {12, "ReplaceEmptyIntMap"},
                                    {13, "IntBoolMap"},
                                    {14, "UnsetOptionalInt"},
                                    {15, "SetOptionalInt"},
                                    {16, "SetOptionalBool"},
                                    {20, "IntProperty"},
                                    {21, "BoolProperty"},
                                    {22, "ArrayProperty"},
                                    {23, "SetProperty"},
                                    {24, "MapProperty"},
                                    {25, "OptionalProperty"}});

    uasset_property_value* value = nullptr;
    CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 0U &&
              root.child_count == 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 1U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 2U &&
              root.child_count == 2U);
        uasset_value_node_info first{};
        uasset_value_node_info second{};
        CHECK(node_info(value, root.first_child, first));
        CHECK(node_info(value, first.next_sibling, second));
        CHECK(first.kind == UASSET_VALUE_INT32 && first.numeric.value.i32 == 1);
        CHECK(second.kind == UASSET_VALUE_INT32 && second.numeric.value.i32 == 2);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 2U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_ARRAY && root.element_count == 2U &&
              root.child_count == 2U);
        uasset_value_node_info first{};
        uasset_value_node_info second{};
        CHECK(node_info(value, root.first_child, first));
        CHECK(node_info(value, first.next_sibling, second));
        CHECK(first.kind == UASSET_VALUE_BOOL && first.boolean == 1U);
        CHECK(second.kind == UASSET_VALUE_BOOL && second.boolean == 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 3U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_SET && root.child_count == 0U && root.value_size == 8U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 4U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_SET && root.child_count == 1U);
        uasset_value_node_info element{};
        CHECK(node_info(value, root.first_child, element));
        CHECK(element.kind == UASSET_VALUE_INT32 && element.numeric.value.i32 == 7);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 5U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_MAP && root.child_count == 0U && root.value_size == 8U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 6U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_MAP &&
              (root.flags & UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS) != 0U &&
              root.child_count == 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 7U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_MAP && root.child_count == 1U && root.element_count == 1U);
        uasset_value_node_info pair{};
        CHECK(node_info(value, root.first_child, pair));
        CHECK(pair.kind == UASSET_VALUE_MAP_PAIR && pair.role == UASSET_VALUE_ROLE_MAP_ENTRY);
        uasset_value_node_info key{};
        uasset_value_node_info map_value{};
        CHECK(node_info(value, pair.first_child, key));
        CHECK(node_info(value, key.next_sibling, map_value));
        CHECK(key.kind == UASSET_VALUE_INT32 && key.numeric.value.i32 == 1);
        CHECK(map_value.kind == UASSET_VALUE_BOOL && map_value.boolean == 1U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 8U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_OPTIONAL &&
              (root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) == 0U);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 9U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_OPTIONAL &&
              (root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && root.child_count == 1U);
        uasset_value_node_info optional_value{};
        CHECK(node_info(value, root.first_child, optional_value));
        CHECK(optional_value.kind == UASSET_VALUE_INT32 && optional_value.numeric.value.i32 == 42);
        uasset_property_value_release(value);
        value = nullptr;
    }
    CHECK(decode_ordinal(fixture, 10U, &value) == UASSET_OK && value != nullptr);
    if (value != nullptr) {
        uasset_value_node_info root{};
        CHECK(node_info(value, 0U, root));
        CHECK(root.kind == UASSET_VALUE_OPTIONAL &&
              (root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && root.child_count == 1U);
        uasset_value_node_info optional_value{};
        CHECK(node_info(value, root.first_child, optional_value));
        CHECK(optional_value.kind == UASSET_VALUE_BOOL && optional_value.boolean == 1U);
        uasset_property_value_release(value);
    }
    release_fixture(fixture);

    // Truncated container count is rejected as malformed.
    {
        std::vector<std::uint8_t> bad;
        put_u8(bad, 0x00U);
        put_tag(bad, 7U, {{22U, 1U}, {20U, 0U}}, {2, 0, 0});
        put_terminator(bad);
        Fixture bad_fixture = make_fixture(
            bad, bad.size(), 1U, {{7, "IntArray12"}, {20, "IntProperty"}, {22, "ArrayProperty"}});
        uasset_error error{};
        uasset_property_value* bad_value = nullptr;
        CHECK(decode_ordinal(bad_fixture, 0U, &bad_value, &error) != UASSET_OK);
        CHECK(error.code == UASSET_ERROR_MALFORMED_PROPERTY);
        release_fixture(bad_fixture);
    }
}

} // namespace

int main() {
    test_tv04_to_tv07_public_semantics();
    test_tv09_scalar_enum_bool_public_semantics();
    test_byte_swapped_tv04_semantics();
    test_tv10_container_optional_public_semantics();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_value_vector_semantics\n");
        return 0;
    }
    std::fprintf(stderr, "%d property value vector semantic check(s) failed\n", GFailures);
    return 1;
}
