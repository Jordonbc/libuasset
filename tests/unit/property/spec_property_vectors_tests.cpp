// SPDX-License-Identifier: MPL-2.0

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package_tables.h"
#include "property/properties.h"

namespace {

int GFailures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

constexpr std::size_t kTagFixedHeaderSize = 8U, kTypeNodeSize = 12U, kTagSizeFieldSize = 4U,
                      kTagFlagsSize = 1U, kTerminatorTagSize = 8U;
constexpr std::uint8_t kRootControlMask = 0x00U, kBoolExtensionBit = 0x02U,
                       kExternalExtensionBit = 0x04U, kExtensionFlag = 0x04U,
                       kAllExtensionBits = 0x06U;
constexpr std::size_t kTv10NameCount = 18U, kF4NameCount = 32U, kF3NameCount = 46U,
                      kTv09NameCount = 32U, kModernIntNameCount = 12U, kLegacyBoolNameCount = 14U;
constexpr std::size_t kF4NestedStructOffset = 49U, kF4NestedStructSize = 37U;
constexpr std::size_t kF4ArrayTagOffset = 86U, kF4MapTagOffset = 135U, kF4OptionalTagOffset = 200U;
constexpr std::size_t kF4TerminatorOffset = 245U, kF4StreamSize = 253U;
void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    out.push_back(static_cast<std::uint8_t>(raw & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((raw >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((raw >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((raw >> 24U) & 0xFFU));
}
void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number = 0) {
    append_i32(out, index);
    append_i32(out, number);
}
struct TypeNodeInput {
    std::int32_t index;
    std::int32_t inner_count;
};
void append_modern_tag(std::vector<std::uint8_t>& out, std::int32_t name_index,
                       const std::vector<TypeNodeInput>& nodes,
                       const std::vector<std::uint8_t>& value, std::uint8_t flags = 0) {
    append_name_ref(out, name_index, 0);
    for (const TypeNodeInput& node : nodes) {
        append_name_ref(out, node.index, 0);
        append_i32(out, node.inner_count);
    }
    append_i32(out, static_cast<std::int32_t>(value.size()));
    out.push_back(flags);
    out.insert(out.end(), value.begin(), value.end());
}
libuasset::NameTable make_name_table(std::int32_t count) {
    libuasset::NameTable table;
    table.entries().resize(static_cast<std::size_t>(count));
    for (std::size_t index = 0; index < table.size(); ++index) {
        table.entries()[index].name =
            libuasset::FString::from_ascii(index == 0U ? "None" : "Unused");
    }
    return table;
}
void set_name(libuasset::NameTable& table, std::int32_t index, const char* text) {
    table.entries()[static_cast<std::size_t>(index)].name = libuasset::FString::from_ascii(text);
}
struct NameEntry {
    std::int32_t index;
    const char* text;
};
void set_names(libuasset::NameTable& table, std::initializer_list<NameEntry> entries) {
    for (const NameEntry& entry : entries) {
        set_name(table, entry.index, entry.text);
    }
}

bool value_equals(const libuasset::TaggedPropertyStream& stream,
                  const libuasset::TaggedPropertyTag& tag,
                  const std::vector<std::uint8_t>& expected) {
    if (tag.value_offset + tag.value_size > stream.raw.size()) {
        return false;
    }
    if (tag.value_size != expected.size()) {
        return false;
    }
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (stream.raw[tag.value_offset + index] != expected[index]) {
            return false;
        }
    }
    return true;
}
struct ExpectedNode {
    std::int32_t index;
    const char* text;
    std::int32_t inner_count;
};
void flatten_nodes(const libuasset::TypeNameNode& node,
                   std::vector<const libuasset::TypeNameNode*>& out) {
    out.push_back(&node);
    for (const libuasset::TypeNameNode& child : node.children) {
        flatten_nodes(child, out);
    }
}

bool tree_matches(const libuasset::TypeNameNode& root, const std::vector<ExpectedNode>& expected) {
    std::vector<const libuasset::TypeNameNode*> actual;
    flatten_nodes(root, actual);
    if (actual.size() != expected.size()) {
        return false;
    }
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const libuasset::TypeNameNode& node = *actual[index];
        if (node.name.index != expected[index].index || node.name.number != 0 ||
            node.name_text != expected[index].text ||
            node.inner_count != expected[index].inner_count ||
            node.children.size() != static_cast<std::size_t>(node.inner_count)) {
            return false;
        }
    }
    return true;
}

bool tag_layout_matches(const libuasset::TaggedPropertyTag& tag, const char* name_text,
                        const char* root_type_name, std::int32_t size, std::uint64_t tag_offset,
                        std::uint64_t tag_size, std::uint64_t value_offset,
                        std::uint64_t value_size) {
    return tag.name_text == name_text && tag.root_type_name == root_type_name && tag.size == size &&
           tag.tag_offset == tag_offset && tag.tag_size == tag_size &&
           tag.value_offset == value_offset && tag.value_size == value_size && tag.has_value_bytes;
}

bool parse_fails_with(const std::vector<std::uint8_t>& bytes, bool class_stream,
                      const libuasset::VersionView& versions, const libuasset::NameTable& names,
                      const libuasset::ParseLimits& limits, libuasset::ErrorCategory category) {
    libuasset::Diagnostics diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(bytes, class_stream, versions, names, limits,
                                                diagnostics);
    return !parsed.has_value() && parsed.error().category == category;
}
libuasset::ValueResult<libuasset::TaggedPropertyStream>
parse_simple(const std::vector<std::uint8_t>& bytes, bool class_stream,
             const libuasset::VersionView& versions, const libuasset::NameTable& names,
             const libuasset::ParseLimits& limits) {
    libuasset::Diagnostics diagnostics;
    return libuasset::parse_tagged_property_stream(bytes, class_stream, versions, names, limits,
                                                   diagnostics);
}
std::int32_t read_i32_le(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    const std::int32_t b0 = bytes[offset];
    const std::int32_t b1 = bytes[offset + 1U];
    const std::int32_t b2 = bytes[offset + 2U];
    const std::int32_t b3 = bytes[offset + 3U];
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

// TV-10 name table: 0=None, 1=IntProperty, 2=BoolProperty, 3=ArrayProperty,
// 4=SetProperty, 5=MapProperty, 6=OptionalProperty, 7..17 property names.
libuasset::NameTable make_tv10_names() {
    libuasset::NameTable names = make_name_table(static_cast<std::int32_t>(kTv10NameCount));
    set_names(names, {{1, "IntProperty"},
                      {2, "BoolProperty"},
                      {3, "ArrayProperty"},
                      {4, "SetProperty"},
                      {5, "MapProperty"},
                      {6, "OptionalProperty"},
                      {7, "EmptyIntArray"},
                      {8, "IntArray12"},
                      {9, "BoolArray"},
                      {10, "EmptyIntSet"},
                      {11, "IntSet7"},
                      {12, "EmptyIntMap"},
                      {13, "ReplaceEmptyIntMap"},
                      {14, "IntBoolMap"},
                      {15, "UnsetOptionalInt"},
                      {16, "SetOptionalInt"},
                      {17, "SetOptionalBool"}});
    return names;
}
std::vector<std::uint8_t> build_tv10_stream() {
    std::vector<std::uint8_t> stream;
    append_modern_tag(stream, 7, {{3, 1}, {1, 0}}, {0x00, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 8, {{3, 1}, {1, 0}},
                      {0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 9, {{3, 1}, {2, 0}}, {0x02, 0x00, 0x00, 0x00, 0x01, 0x00});
    append_modern_tag(stream, 10, {{4, 1}, {1, 0}},
                      {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 11, {{4, 1}, {1, 0}},
                      {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 12, {{5, 2}, {1, 0}, {1, 0}},
                      {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 13, {{5, 2}, {1, 0}, {1, 0}},
                      {0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00});
    append_modern_tag(
        stream, 14, {{5, 2}, {1, 0}, {2, 0}},
        {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01});
    append_modern_tag(stream, 15, {{6, 1}, {1, 0}}, {0x00, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 16, {{6, 1}, {1, 0}},
                      {0x01, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 17, {{6, 1}, {2, 0}}, {0x01, 0x00, 0x00, 0x00, 0x01});
    append_name_ref(stream, 0, 0);
    return stream;
}
void test_tv10_container_and_optional_vectors() {
    struct ExpectedTag {
        std::int32_t name_index;
        const char* name_text;
        const char* root_text;
        std::vector<ExpectedNode> nodes;
        std::vector<std::uint8_t> value;
    };
    const std::vector<ExpectedTag> expected = {
        {7,
         "EmptyIntArray",
         "ArrayProperty",
         {{3, "ArrayProperty", 1}, {1, "IntProperty", 0}},
         {0x00, 0x00, 0x00, 0x00}},
        {8,
         "IntArray12",
         "ArrayProperty",
         {{3, "ArrayProperty", 1}, {1, "IntProperty", 0}},
         {0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00}},
        {9,
         "BoolArray",
         "ArrayProperty",
         {{3, "ArrayProperty", 1}, {2, "BoolProperty", 0}},
         {0x02, 0x00, 0x00, 0x00, 0x01, 0x00}},
        {10,
         "EmptyIntSet",
         "SetProperty",
         {{4, "SetProperty", 1}, {1, "IntProperty", 0}},
         {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {11,
         "IntSet7",
         "SetProperty",
         {{4, "SetProperty", 1}, {1, "IntProperty", 0}},
         {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00}},
        {12,
         "EmptyIntMap",
         "MapProperty",
         {{5, "MapProperty", 2}, {1, "IntProperty", 0}, {1, "IntProperty", 0}},
         {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {13,
         "ReplaceEmptyIntMap",
         "MapProperty",
         {{5, "MapProperty", 2}, {1, "IntProperty", 0}, {1, "IntProperty", 0}},
         {0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}},
        {14,
         "IntBoolMap",
         "MapProperty",
         {{5, "MapProperty", 2}, {1, "IntProperty", 0}, {2, "BoolProperty", 0}},
         {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01}},
        {15,
         "UnsetOptionalInt",
         "OptionalProperty",
         {{6, "OptionalProperty", 1}, {1, "IntProperty", 0}},
         {0x00, 0x00, 0x00, 0x00}},
        {16,
         "SetOptionalInt",
         "OptionalProperty",
         {{6, "OptionalProperty", 1}, {1, "IntProperty", 0}},
         {0x01, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00}},
        {17,
         "SetOptionalBool",
         "OptionalProperty",
         {{6, "OptionalProperty", 1}, {2, "BoolProperty", 0}},
         {0x01, 0x00, 0x00, 0x00, 0x01}},
    };

    const std::vector<std::uint8_t> bytes = build_tv10_stream();
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        parse_simple(bytes, false, versions, make_tv10_names(), limits);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(!stream.has_root_class_control);
    CHECK(stream.properties.size() == expected.size() + 1U);
    if (stream.properties.size() != expected.size() + 1U) {
        return;
    }

    std::uint64_t expected_offset = 0;
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const ExpectedTag& exp = expected[index];
        const libuasset::TaggedPropertyTag& tag = stream.properties[index];
        const std::uint64_t expected_tag_size =
            kTagFixedHeaderSize + kTypeNodeSize * static_cast<std::uint64_t>(exp.nodes.size()) +
            kTagSizeFieldSize + kTagFlagsSize;
        CHECK(!tag.terminator && tag.modern);
        CHECK(tag.name == (libuasset::NameRef{exp.name_index, 0}));
        CHECK(tag.name_text == exp.name_text && tag.root_type_name == exp.root_text);
        CHECK(tag.type_tree.size() == 1U && tree_matches(tag.type_tree[0], exp.nodes));
        CHECK(tag.size == static_cast<std::int32_t>(exp.value.size()) && tag.flags == 0U);
        CHECK(tag.tag_offset == expected_offset && tag.tag_size == expected_tag_size);
        CHECK(tag.value_offset == expected_offset + expected_tag_size &&
              tag.value_size == exp.value.size() && tag.has_value_bytes);
        CHECK(value_equals(stream, tag, exp.value));
        expected_offset += expected_tag_size + exp.value.size();
    }

    const libuasset::TaggedPropertyTag& terminator = stream.properties.back();
    CHECK(terminator.terminator && terminator.name_text == "None");
    CHECK(terminator.tag_offset == expected_offset && terminator.tag_size == kTerminatorTagSize);
    CHECK(stream.terminator_offset == expected_offset);
    CHECK(stream.consumed_size == expected_offset + kTerminatorTagSize &&
          stream.consumed_size == bytes.size());
    CHECK(stream.raw.size() == bytes.size());
}
void test_tv10_container_value_replacement() {
    const std::vector<std::uint8_t> bytes = build_tv10_stream();
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        parse_simple(bytes, false, versions, make_tv10_names(), limits);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    const libuasset::TaggedPropertyTag& array_tag = stream.properties[1];
    CHECK(array_tag.name_text == "IntArray12");
    CHECK(array_tag.size == 12);

    // Replace the [1,2] int array value with [9] (count 1 + one int32).
    const std::vector<std::uint8_t> new_value = {0x01, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00};
    libuasset::ValueResult<std::vector<std::uint8_t>> replaced =
        libuasset::replace_tagged_property_value(stream, 1, new_value);
    CHECK(replaced.has_value());
    if (!replaced) {
        return;
    }
    const std::size_t expected_size = bytes.size() - 12U + new_value.size();
    CHECK(replaced->size() == expected_size);
    if (replaced->size() != expected_size) {
        return;
    }
    for (std::size_t index = 0; index < array_tag.tag_offset; ++index) {
        CHECK((*replaced)[index] == bytes[index]);
    }
    const std::size_t size_position = static_cast<std::size_t>(array_tag.tag_offset) +
                                      static_cast<std::size_t>(array_tag.size_field_offset);
    CHECK(read_i32_le(*replaced, size_position) == static_cast<std::int32_t>(new_value.size()));
    for (std::size_t index = 0; index < new_value.size(); ++index) {
        CHECK((*replaced)[array_tag.value_offset + index] == new_value[index]);
    }
    const std::size_t suffix_old =
        static_cast<std::size_t>(array_tag.value_offset + array_tag.value_size);
    const std::size_t suffix_new =
        static_cast<std::size_t>(array_tag.value_offset) + new_value.size();
    for (std::size_t index = 0; suffix_old + index < bytes.size(); ++index) {
        CHECK((*replaced)[suffix_new + index] == bytes[suffix_old + index]);
    }
}
void test_tv10_invalid_value_payloads_preserved_opaque() {
    // Specifications 12.4 §5.2 and §4.1 require strict readers to reject optional
    // presence values > 1 and map remove counts other than -1 or >= 0. The tag
    // parser (src/properties.cpp) only frames values by tag Size and does not
    // decode container/optional value grammars, so these malformed payloads are
    // preserved as opaque bytes instead of being rejected at parse time.
    std::vector<std::uint8_t> stream_bytes;
    append_modern_tag(stream_bytes, 16, {{6, 1}, {1, 0}},
                      {0x02, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00});
    append_modern_tag(stream_bytes, 12, {{5, 2}, {1, 0}, {1, 0}},
                      {0xFE, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00});
    append_name_ref(stream_bytes, 0, 0);

    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        parse_simple(stream_bytes, false, versions, make_tv10_names(), limits);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(stream.properties.size() == 3U);
    if (stream.properties.size() != 3U) {
        return;
    }
    CHECK(value_equals(stream, stream.properties[0],
                       {0x02, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00}));
    CHECK(value_equals(stream, stream.properties[1],
                       {0xFE, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}));
}
std::vector<std::uint8_t> build_f4_stream() {
    // Example F4 (29-Test-Vectors/Complete-Package-Examples.md §5, 253 bytes).
    std::vector<std::uint8_t> nested_struct;
    append_modern_tag(nested_struct, 20, {{21, 0}}, {0x05, 0x00, 0x00, 0x00});
    append_name_ref(nested_struct, 0, 0);
    CHECK(nested_struct.size() == kF4NestedStructSize);

    std::vector<std::uint8_t> stream;
    append_modern_tag(stream, 22, {{23, 1}, {30, 1}, {31, 0}}, nested_struct);
    append_modern_tag(stream, 24, {{25, 1}, {21, 0}},
                      {0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00});
    append_modern_tag(stream, 26, {{27, 2}, {21, 0}, {21, 0}},
                      {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02,
                       0x00, 0x00, 0x00});
    append_modern_tag(stream, 28, {{29, 1}, {21, 0}},
                      {0x01, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00});
    append_name_ref(stream, 0, 0);
    CHECK(stream.size() == kF4StreamSize);
    return stream;
}
libuasset::NameTable make_f4_names() {
    libuasset::NameTable names = make_name_table(static_cast<std::int32_t>(kF4NameCount));
    set_names(names, {{20, "A"},
                      {21, "IntProperty"},
                      {22, "S"},
                      {23, "StructProperty"},
                      {24, "Arr"},
                      {25, "ArrayProperty"},
                      {26, "M"},
                      {27, "MapProperty"},
                      {28, "Opt"},
                      {29, "OptionalProperty"},
                      {30, "FMyStruct"},
                      {31, "MyGame"}});
    return names;
}
void test_f4_nested_struct_stream() {
    const std::vector<std::uint8_t> f4 = build_f4_stream();
    const libuasset::NameTable names = make_f4_names();
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        parse_simple(f4, false, versions, names, limits);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(!stream.has_root_class_control);
    CHECK(stream.properties.size() == 5U);
    if (stream.properties.size() != 5U) {
        return;
    }

    // Struct property S with complete type tree StructProperty(FMyStruct(MyGame)).
    const libuasset::TaggedPropertyTag& s_tag = stream.properties[0];
    CHECK(s_tag.modern && !s_tag.terminator);
    CHECK(tag_layout_matches(s_tag, "S", "StructProperty", 37, 0U, 49U, 49U, 37U));
    CHECK(s_tag.type_tree.size() == 1U &&
          tree_matches(s_tag.type_tree[0],
                       {{23, "StructProperty", 1}, {30, "FMyStruct", 1}, {31, "MyGame", 0}}));

    // Array property Arr with type tree ArrayProperty(IntProperty) and [1,2].
    const libuasset::TaggedPropertyTag& arr_tag = stream.properties[1];
    CHECK(tag_layout_matches(arr_tag, "Arr", "ArrayProperty", 12, kF4ArrayTagOffset, 37U,
                             kF4ArrayTagOffset + 37U, 12U));
    CHECK(arr_tag.type_tree.size() == 1U &&
          tree_matches(arr_tag.type_tree[0], {{25, "ArrayProperty", 1}, {21, "IntProperty", 0}}));
    CHECK(value_equals(stream, arr_tag,
                       {0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00}));

    // Map property M with type tree MapProperty(IntProperty, IntProperty).
    const libuasset::TaggedPropertyTag& map_tag = stream.properties[2];
    CHECK(tag_layout_matches(map_tag, "M", "MapProperty", 16, kF4MapTagOffset, 49U,
                             kF4MapTagOffset + 49U, 16U));
    CHECK(map_tag.type_tree.size() == 1U &&
          tree_matches(map_tag.type_tree[0],
                       {{27, "MapProperty", 2}, {21, "IntProperty", 0}, {21, "IntProperty", 0}}));
    CHECK(value_equals(stream, map_tag,
                       {0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
                        0x02, 0x00, 0x00, 0x00}));

    // Optional property Opt with type tree OptionalProperty(IntProperty) set to 42.
    const libuasset::TaggedPropertyTag& opt_tag = stream.properties[3];
    CHECK(tag_layout_matches(opt_tag, "Opt", "OptionalProperty", 8, kF4OptionalTagOffset, 37U,
                             kF4OptionalTagOffset + 37U, 8U));
    CHECK(
        opt_tag.type_tree.size() == 1U &&
        tree_matches(opt_tag.type_tree[0], {{29, "OptionalProperty", 1}, {21, "IntProperty", 0}}));
    CHECK(value_equals(stream, opt_tag, {0x01, 0x00, 0x00, 0x00, 0x2A, 0x00, 0x00, 0x00}));

    const libuasset::TaggedPropertyTag& terminator = stream.properties[4];
    CHECK(terminator.terminator && terminator.tag_offset == kF4TerminatorOffset &&
          terminator.tag_size == kTerminatorTagSize);
    CHECK(stream.terminator_offset == kF4TerminatorOffset && stream.consumed_size == kF4StreamSize);
    CHECK(stream.raw == f4);

    // The nested struct value (spec offset 49..85) is itself a struct tagged
    // stream. The top-level parser keeps it opaque; parse that prefix directly.
    const std::vector<std::uint8_t> nested(f4.begin() + kF4NestedStructOffset,
                                           f4.begin() + kF4NestedStructOffset +
                                               kF4NestedStructSize);
    CHECK(nested.size() == kF4NestedStructSize);
    libuasset::ValueResult<libuasset::TaggedPropertyStream> nested_parsed =
        parse_simple(nested, false, versions, names, limits);
    CHECK(nested_parsed.has_value());
    if (nested_parsed && nested_parsed->properties.size() == 2U) {
        const libuasset::TaggedPropertyStream& nested_stream = *nested_parsed;
        const libuasset::TaggedPropertyTag& a_tag = nested_stream.properties[0];
        CHECK(a_tag.name_text == "A" && a_tag.root_type_name == "IntProperty");
        CHECK(tag_layout_matches(a_tag, "A", "IntProperty", 4, 0U, 25U, 25U, 4U));
        CHECK(value_equals(nested_stream, a_tag, {0x05, 0x00, 0x00, 0x00}));
        CHECK(nested_stream.properties[1].terminator &&
              nested_stream.terminator_offset == kF4NestedStructSize - kTerminatorTagSize &&
              nested_stream.consumed_size == kF4NestedStructSize);
    }
}
std::vector<std::uint8_t> build_f3_payload() {
    // Example F3 (29-Test-Vectors/Complete-Package-Examples.md §4, 145 bytes).
    std::vector<std::uint8_t> payload;
    payload.push_back(kRootControlMask); // root class-control mask 0
    append_modern_tag(payload, 40, {{41, 0}}, {0x01, 0x00, 0x00, 0x00}); // Ref -> export 0
    append_modern_tag(payload, 42, {{41, 0}}, {0xFF, 0xFF, 0xFF, 0xFF}); // Imp -> import 0
    append_modern_tag(payload, 43, {{41, 0}}, {0x00, 0x00, 0x00, 0x00}); // Null
    append_modern_tag(payload, 44, {{45, 0}}, {0x01, 0x00, 0x00, 0x00}); // Lazy -> export 0
    append_name_ref(payload, 0, 0);
    CHECK(payload.size() == 125U);
    append_i32(payload, 1); // lazy marker bHasGuid = 1
    const std::uint8_t guid_bytes[16] = {0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55,
                                         0xCC, 0xBB, 0xAA, 0x99, 0x00, 0xFF, 0xEE, 0xDD};
    payload.insert(payload.end(), guid_bytes, guid_bytes + 16);
    CHECK(payload.size() == 145U);
    return payload;
}
libuasset::NameTable make_f3_names() {
    libuasset::NameTable names = make_name_table(static_cast<std::int32_t>(kF3NameCount));
    set_names(names, {{40, "Ref"},
                      {41, "ObjectProperty"},
                      {42, "Imp"},
                      {43, "Null"},
                      {44, "Lazy"},
                      {45, "LazyObjectProperty"}});
    return names;
}
void test_f3_object_reference_payload() {
    const std::vector<std::uint8_t> f3 = build_f3_payload();
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        parse_simple(f3, true, versions, make_f3_names(), limits);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(stream.has_root_class_control);
    CHECK(stream.root_control_mask == 0U);
    CHECK(stream.properties.size() == 5U);
    if (stream.properties.size() != 5U) {
        return;
    }

    const libuasset::TaggedPropertyTag& ref_tag = stream.properties[0];
    CHECK(tag_layout_matches(ref_tag, "Ref", "ObjectProperty", 4, 1U, 25U, 26U, 4U));
    CHECK(ref_tag.type_tree.size() == 1U &&
          tree_matches(ref_tag.type_tree[0], {{41, "ObjectProperty", 0}}));
    CHECK(value_equals(stream, ref_tag, {0x01, 0x00, 0x00, 0x00})); // +1 = export 0

    const libuasset::TaggedPropertyTag& imp_tag = stream.properties[1];
    CHECK(tag_layout_matches(imp_tag, "Imp", "ObjectProperty", 4, 30U, 25U, 55U, 4U));
    CHECK(value_equals(stream, imp_tag, {0xFF, 0xFF, 0xFF, 0xFF})); // -1 = import 0

    const libuasset::TaggedPropertyTag& null_tag = stream.properties[2];
    CHECK(tag_layout_matches(null_tag, "Null", "ObjectProperty", 4, 59U, 25U, 84U, 4U));
    CHECK(value_equals(stream, null_tag, {0x00, 0x00, 0x00, 0x00})); // 0 = null

    const libuasset::TaggedPropertyTag& lazy_tag = stream.properties[3];
    CHECK(tag_layout_matches(lazy_tag, "Lazy", "LazyObjectProperty", 4, 88U, 25U, 113U, 4U));
    CHECK(lazy_tag.type_tree.size() == 1U &&
          tree_matches(lazy_tag.type_tree[0], {{45, "LazyObjectProperty", 0}}));
    CHECK(value_equals(stream, lazy_tag, {0x01, 0x00, 0x00, 0x00})); // +1 = export 0

    // Script range ends at the None terminator (offset 117..124); the lazy marker
    // and annotation GUID (offsets 125..144) follow the script range. The property
    // API parses only the tagged stream and does not decode the lazy GUID.
    const libuasset::TaggedPropertyTag& terminator = stream.properties[4];
    CHECK(terminator.terminator && terminator.tag_offset == 117U && terminator.tag_size == 8U);
    CHECK(stream.terminator_offset == 117U && stream.consumed_size == 125U &&
          stream.raw.size() == 125U);
    CHECK(f3[125] == 0x01U && f3[126] == 0x00U && f3[129] == 0x44U && f3[144] == 0xDD);
    for (std::size_t index = 0; index < 125U; ++index) {
        CHECK(stream.raw[index] == f3[index]);
    }
}
libuasset::NameTable make_tv09_names() {
    libuasset::NameTable names = make_name_table(static_cast<std::int32_t>(kTv09NameCount));
    set_names(names, {{20, "Running"},
                      {21, "EnumProperty"},
                      {22, "EState"},
                      {23, "MyGame"},
                      {24, "ByteProperty"},
                      {25, "State"},
                      {26, "EnumNone"},
                      {27, "ByteEnum"},
                      {28, "PlainByte"},
                      {29, "LegacyEnum"},
                      {30, "LegacyByte"}});
    return names;
}
void test_tv09_enum_and_byte_tags() {
    const libuasset::NameTable names = make_tv09_names();
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;

    std::vector<std::uint8_t> modern;
    const std::vector<TypeNodeInput> enum_nodes = {{21, 2}, {22, 1}, {23, 0}, {24, 0}};
    append_modern_tag(modern, 25, enum_nodes, {0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    append_modern_tag(modern, 26, enum_nodes, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    append_modern_tag(modern, 28, {{24, 0}}, {0xFF});
    append_modern_tag(modern, 27, {{24, 1}, {22, 1}, {23, 0}},
                      {0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    append_name_ref(modern, 0, 0);

    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        parse_simple(modern, false, versions, names, limits);
    CHECK(parsed.has_value());
    if (parsed) {
        const libuasset::TaggedPropertyStream& stream = *parsed;
        CHECK(stream.properties.size() == 5U);
        if (stream.properties.size() == 5U) {
            const libuasset::TaggedPropertyTag& state_tag = stream.properties[0];
            CHECK(tag_layout_matches(state_tag, "State", "EnumProperty", 8, 0U, 61U, 61U, 8U));
            CHECK(
                value_equals(stream, state_tag, {0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
            CHECK(state_tag.type_tree.size() == 1U &&
                  tree_matches(state_tag.type_tree[0], {{21, "EnumProperty", 2},
                                                        {22, "EState", 1},
                                                        {23, "MyGame", 0},
                                                        {24, "ByteProperty", 0}}));

            const libuasset::TaggedPropertyTag& none_tag = stream.properties[1];
            CHECK(tag_layout_matches(none_tag, "EnumNone", "EnumProperty", 8, 69U, 61U, 130U, 8U));
            CHECK(value_equals(stream, none_tag, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));

            const libuasset::TaggedPropertyTag& plain_byte = stream.properties[2];
            CHECK(tag_layout_matches(plain_byte, "PlainByte", "ByteProperty", 1, 138U, 25U, 163U,
                                     1U));
            CHECK(plain_byte.type_tree.size() == 1U &&
                  tree_matches(plain_byte.type_tree[0], {{24, "ByteProperty", 0}}));
            CHECK(value_equals(stream, plain_byte, {0xFF}));

            const libuasset::TaggedPropertyTag& byte_enum = stream.properties[3];
            CHECK(
                tag_layout_matches(byte_enum, "ByteEnum", "ByteProperty", 8, 164U, 49U, 213U, 8U));
            CHECK(byte_enum.type_tree.size() == 1U &&
                  tree_matches(byte_enum.type_tree[0],
                               {{24, "ByteProperty", 1}, {22, "EState", 1}, {23, "MyGame", 0}}));
            CHECK(
                value_equals(stream, byte_enum, {0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));

            CHECK(stream.properties[4].terminator);
            CHECK(stream.terminator_offset == 221U);
            CHECK(stream.consumed_size == 229U);
            CHECK(stream.raw.size() == 229U);
        }
    }

    // Legacy (UE5 = 1011) ByteProperty / EnumProperty tags carry EnumName extras.
    libuasset::PackageFileVersion legacy_files;
    legacy_files.ue4 = 522;
    legacy_files.ue5 = 1011;
    libuasset::VersionView legacy_versions(legacy_files, custom);
    std::vector<std::uint8_t> legacy;
    append_name_ref(legacy, 30, 0); // Name LegacyByte
    append_name_ref(legacy, 24, 0); // Type ByteProperty
    append_i32(legacy, 1);          // Size 1
    append_i32(legacy, 0);          // ArrayIndex 0
    append_name_ref(legacy, 0, 0);  // EnumName None
    legacy.push_back(0x00);         // HasPropertyGuid = 0
    legacy.push_back(0x00);         // Extension mask 0
    legacy.push_back(0xFF);         // Value 255
    append_name_ref(legacy, 29, 0); // Name LegacyEnum
    append_name_ref(legacy, 21, 0); // Type EnumProperty
    append_i32(legacy, 8);          // Size 8
    append_i32(legacy, 0);          // ArrayIndex 0
    append_name_ref(legacy, 22, 0); // EnumName EState
    legacy.push_back(0x00);         // HasPropertyGuid = 0
    legacy.push_back(0x00);         // Extension mask 0
    append_name_ref(legacy, 20, 0); // Value FName(20) Running
    append_name_ref(legacy, 0, 0);  // Terminator None

    libuasset::ValueResult<libuasset::TaggedPropertyStream> legacy_parsed =
        parse_simple(legacy, false, legacy_versions, names, limits);
    CHECK(legacy_parsed.has_value());
    if (legacy_parsed) {
        const libuasset::TaggedPropertyStream& stream = *legacy_parsed;
        CHECK(stream.properties.size() == 3U);
        if (stream.properties.size() == 3U) {
            const libuasset::TaggedPropertyTag& byte_tag = stream.properties[0];
            CHECK(!byte_tag.modern && byte_tag.has_legacy_enum_name);
            CHECK(tag_layout_matches(byte_tag, "LegacyByte", "ByteProperty", 1, 0U, 34U, 34U, 1U));
            CHECK(byte_tag.legacy_enum_name == (libuasset::NameRef{0, 0}));
            CHECK(value_equals(stream, byte_tag, {0xFF}));

            const libuasset::TaggedPropertyTag& enum_tag = stream.properties[1];
            CHECK(!enum_tag.modern && enum_tag.has_legacy_enum_name);
            CHECK(tag_layout_matches(enum_tag, "LegacyEnum", "EnumProperty", 8, 35U, 34U, 69U, 8U));
            CHECK(enum_tag.legacy_enum_name == (libuasset::NameRef{22, 0}));
            CHECK(value_equals(stream, enum_tag, {0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
            CHECK(stream.properties[2].terminator);
            CHECK(stream.terminator_offset == 77U && stream.consumed_size == 85U);
        }
    }
}
std::vector<std::uint8_t> make_modern_int_tag_with_extension(std::uint8_t extension_mask,
                                                             std::uint8_t operation,
                                                             std::int32_t bool32_overridable,
                                                             std::int32_t bool32_external) {
    std::vector<std::uint8_t> bytes;
    bytes.push_back(kRootControlMask); // root class-control mask
    append_name_ref(bytes, 10, 0);
    append_name_ref(bytes, 11, 0);
    append_i32(bytes, 0);            // type tree IntProperty InnerCount 0
    append_i32(bytes, 4);            // Size 4
    bytes.push_back(kExtensionFlag); // HasPropertyExtensions
    bytes.push_back(extension_mask);
    if ((extension_mask & kBoolExtensionBit) != 0U) {
        bytes.push_back(operation);
        append_i32(bytes, bool32_overridable);
    }
    if ((extension_mask & kExternalExtensionBit) != 0U) {
        append_i32(bytes, bool32_external);
    }
    append_i32(bytes, 42);
    append_name_ref(bytes, 0, 0);
    return bytes;
}
void test_tv09_invalid_bool32_and_operations() {
    libuasset::NameTable names = make_name_table(static_cast<std::int32_t>(kModernIntNameCount));
    set_names(names, {{10, "Count"}, {11, "IntProperty"}});
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;

    // Generic 32-bit booleans in the extension block must be 0 or 1.
    CHECK(parse_fails_with(make_modern_int_tag_with_extension(kBoolExtensionBit, 0x01U, 2, 0), true,
                           versions, names, limits, libuasset::ErrorCategory::malformed_structure));
    CHECK(parse_fails_with(make_modern_int_tag_with_extension(kExternalExtensionBit, 0x00U, 0, 2),
                           true, versions, names, limits,
                           libuasset::ErrorCategory::malformed_structure));

    // Valid extension payloads with both bits decode as expected.
    {
        const std::vector<std::uint8_t> bytes =
            make_modern_int_tag_with_extension(kAllExtensionBits, 0x01U, 1, 1);
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            parse_simple(bytes, true, versions, names, limits);
        CHECK(parsed.has_value());
        if (parsed && parsed->properties.size() == 2U) {
            const libuasset::TaggedPropertyTag& tag = parsed->properties[0];
            CHECK(tag.has_extensions && tag.extension_mask == kAllExtensionBits);
            CHECK(tag.has_overridable_information && tag.overridden_property_operation == 1U &&
                  tag.experimental_overridable_logic);
            CHECK(tag.has_external_objects && tag.experimental_external_objects);
            CHECK(tag_layout_matches(tag, "Count", "IntProperty", 4, 1U, 35U, 36U, 4U));
            CHECK(value_equals(*parsed, tag, {0x2A, 0x00, 0x00, 0x00}));
        }
    }

    // OverriddenPropertyOperation must be within 0..6.
    CHECK(parse_fails_with(make_modern_int_tag_with_extension(kBoolExtensionBit, 0x07U, 1, 0), true,
                           versions, names, limits, libuasset::ErrorCategory::malformed_property));

    // Root class-control operation must be within 0..6 and unknown bits rejected.
    CHECK(parse_fails_with({0x02, 0x07}, true, versions, names, limits,
                           libuasset::ErrorCategory::malformed_property));
    CHECK(parse_fails_with({0x04}, true, versions, names, limits,
                           libuasset::ErrorCategory::malformed_property));

    // Legacy BoolVal must be 0 or 1.
    {
        libuasset::PackageFileVersion legacy_files;
        legacy_files.ue4 = 522;
        legacy_files.ue5 = 1011;
        libuasset::VersionView legacy_versions(legacy_files, custom);
        libuasset::NameTable bool_names =
            make_name_table(static_cast<std::int32_t>(kLegacyBoolNameCount));
        set_names(bool_names, {{12, "bFlag"}, {13, "BoolProperty"}});
        std::vector<std::uint8_t> bytes;
        append_name_ref(bytes, 12, 0); // Name bFlag
        append_name_ref(bytes, 13, 0); // Type BoolProperty
        append_i32(bytes, 0);          // Size 0
        append_i32(bytes, 0);          // ArrayIndex 0
        bytes.push_back(0x02);         // Invalid BoolVal
        bytes.push_back(0x00);         // HasPropertyGuid = 0
        bytes.push_back(0x00);         // Extension mask 0
        CHECK(parse_fails_with(bytes, false, legacy_versions, bool_names, limits,
                               libuasset::ErrorCategory::malformed_property));
    }
}

} // namespace
int main() {
    test_tv10_container_and_optional_vectors();
    test_tv10_container_value_replacement();
    test_tv10_invalid_value_payloads_preserved_opaque();
    test_f4_nested_struct_stream();
    test_f3_object_reference_payload();
    test_tv09_enum_and_byte_tags();
    test_tv09_invalid_bool32_and_operations();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.spec_property_vectors\n";
        return 0;
    }
    std::cerr << GFailures << " spec property vector check(s) failed\n";
    return 1;
}
