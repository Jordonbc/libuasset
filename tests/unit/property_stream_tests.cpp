#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>

#include "binary_io.h"
#include "binary_types.h"
#include "error.h"
#include "parse_limits.h"
#include "package_tables.h"
#include "properties.h"
#include "versioning.h"

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    out.push_back(static_cast<std::uint8_t>(raw & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((raw >> 8U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((raw >> 16U) & 0xFFU));
    out.push_back(static_cast<std::uint8_t>((raw >> 24U) & 0xFFU));
}

void append_name_ref(std::vector<std::uint8_t>& out, std::int32_t index,
                     std::int32_t number = 0) {
    append_i32(out, index);
    append_i32(out, number);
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
    table.entries()[static_cast<std::size_t>(index)].name =
        libuasset::FString::from_ascii(text);
}

std::vector<std::uint8_t> make_tv04() {
    return {
        0x00,
        0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x00, 0x00,
        0x00,
        0x2A, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
}

std::vector<std::uint8_t> make_tv05() {
    return {
        0x00,
        0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x0D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x10,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
}

libuasset::NameTable make_names_tv04() {
    libuasset::NameTable names = make_name_table(12);
    set_name(names, 10, "Count");
    set_name(names, 11, "IntProperty");
    return names;
}

libuasset::NameTable make_names_tv05() {
    libuasset::NameTable names = make_name_table(14);
    set_name(names, 12, "bEnabled");
    set_name(names, 13, "BoolProperty");
    return names;
}

std::vector<std::uint8_t> make_skipped_stream() {
    std::vector<std::uint8_t> stream;
    stream.push_back(0x00);
    append_name_ref(stream, 10, 0);
    append_name_ref(stream, 11, 0);
    append_i32(stream, 0); // type-name InnerCount
    append_i32(stream, 4); // nonzero Size on a SkippedSerialize tag
    stream.push_back(0x20);
    append_name_ref(stream, 0, 0);
    return stream;
}

void test_tv04_modern_int_stream() {
    const std::vector<std::uint8_t> tv04 = make_tv04();
    CHECK(tv04.size() == 38U);

    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    const libuasset::NameTable names = make_names_tv04();
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(tv04, true, versions, names, limits,
                                                diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(stream.byte_swapped == false);
    CHECK(stream.has_root_class_control);
    CHECK(stream.root_control_mask == 0x00U);
    CHECK(!stream.root_has_overridden_operation);
    CHECK(stream.properties.size() == 2U);
    if (stream.properties.size() != 2U) {
        return;
    }

    const libuasset::TaggedPropertyTag& tag = stream.properties[0];
    CHECK(!tag.terminator);
    CHECK(tag.modern);
    CHECK(tag.name == (libuasset::NameRef{10, 0}));
    CHECK(tag.name_text == "Count");
    CHECK(tag.root_type_name == "IntProperty");
    CHECK(tag.type_tree.size() == 1U);
    if (tag.type_tree.size() == 1U) {
        CHECK(tag.type_tree[0].name == (libuasset::NameRef{11, 0}));
        CHECK(tag.type_tree[0].name_text == "IntProperty");
        CHECK(tag.type_tree[0].inner_count == 0);
        CHECK(tag.type_tree[0].children.empty());
    }
    CHECK(tag.size == 4);
    CHECK(tag.size_field_offset == 20);
    CHECK(tag.flags == 0x00U);
    CHECK(!tag.has_array_index);
    CHECK(!tag.has_property_guid);
    CHECK(!tag.has_extensions);
    CHECK(!tag.has_binary_or_native_serialize);
    CHECK(!tag.bool_true);
    CHECK(!tag.skipped_serialize);
    CHECK(tag.tag_offset == 1U);
    CHECK(tag.tag_size == 25U);
    CHECK(tag.value_offset == 26U);
    CHECK(tag.value_size == 4U);
    CHECK(tag.has_value_bytes);
    CHECK(stream.raw.size() == 38U);
    if (stream.raw.size() == 38U) {
        CHECK(stream.raw[26] == 0x2AU);
        CHECK(stream.raw[27] == 0x00U);
        CHECK(stream.raw[28] == 0x00U);
        CHECK(stream.raw[29] == 0x00U);
    }

    const libuasset::TaggedPropertyTag& terminator = stream.properties[1];
    CHECK(terminator.terminator);
    CHECK(terminator.name_text == "None");
    CHECK(terminator.tag_offset == 30U);
    CHECK(terminator.tag_size == 8U);
    CHECK(!terminator.has_value_bytes);
    CHECK(stream.terminator_offset == 30U);
    CHECK(stream.consumed_size == 38U);
}

void test_tv05_modern_bool_stream() {
    const std::vector<std::uint8_t> tv05 = make_tv05();
    CHECK(tv05.size() == 34U);
    const libuasset::NameTable names = make_names_tv05();

    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(tv05, true, versions, names, limits,
                                                diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(stream.has_root_class_control);
    CHECK(stream.root_control_mask == 0U);
    CHECK(stream.properties.size() == 2U);
    if (stream.properties.size() == 2U) {
        const libuasset::TaggedPropertyTag& tag = stream.properties[0];
        CHECK(tag.modern);
        CHECK(!tag.terminator);
        CHECK(tag.name == (libuasset::NameRef{12, 0}));
        CHECK(tag.name_text == "bEnabled");
        CHECK(tag.root_type_name == "BoolProperty");
        CHECK(tag.type_tree.size() == 1U);
        if (tag.type_tree.size() == 1U) {
            CHECK(tag.type_tree[0].name == (libuasset::NameRef{13, 0}));
            CHECK(tag.type_tree[0].name_text == "BoolProperty");
            CHECK(tag.type_tree[0].inner_count == 0);
        }
        CHECK(tag.size == 0);
        CHECK(tag.flags == 0x10U);
        CHECK(tag.bool_true);
        CHECK(!tag.skipped_serialize);
        CHECK(!tag.has_value_bytes);
        CHECK(tag.value_size == 0U);
        CHECK(tag.tag_offset == 1U);
        CHECK(tag.tag_size == 25U);
        CHECK(stream.terminator_offset == 26U);
        CHECK(stream.consumed_size == 34U);
    }

    // The same tag with Flags = 0x00 represents a false tagged boolean.
    std::vector<std::uint8_t> false_stream = tv05;
    false_stream[25] = 0x00U;
    libuasset::Diagnostics false_diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> false_parsed =
        libuasset::parse_tagged_property_stream(false_stream, true, versions, names,
                                                limits, false_diagnostics);
    CHECK(false_parsed.has_value());
    if (false_parsed && false_parsed->properties.size() == 2U) {
        CHECK(false_parsed->properties[0].flags == 0x00U);
        CHECK(!false_parsed->properties[0].bool_true);
        CHECK(!false_parsed->properties[0].has_value_bytes);
    }
}

void test_tv06_complete_type_tree() {
    const std::vector<std::uint8_t> type_tree = {
        0x0E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
        0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
        0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
    };
    CHECK(type_tree.size() == 48U);

    std::vector<std::uint8_t> stream_bytes;
    stream_bytes.push_back(0x00);
    append_name_ref(stream_bytes, 18, 0);
    stream_bytes.insert(stream_bytes.end(), type_tree.begin(), type_tree.end());
    append_i32(stream_bytes, 0); // Size
    stream_bytes.push_back(0x00); // Flags
    append_name_ref(stream_bytes, 0, 0);
    CHECK(stream_bytes.size() == 70U);

    libuasset::NameTable names = make_name_table(19);
    set_name(names, 14, "ArrayProperty");
    set_name(names, 15, "StructProperty");
    set_name(names, 16, "FMyStruct");
    set_name(names, 17, "MyGame");
    set_name(names, 18, "Items");

    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(stream_bytes, true, versions, names,
                                                limits, diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(stream.properties.size() == 2U);
    if (stream.properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& tag = stream.properties[0];
    CHECK(tag.root_type_name == "ArrayProperty");
    CHECK(tag.name_text == "Items");
    CHECK(tag.size_field_offset == 56);
    CHECK(tag.size == 0);
    CHECK(tag.flags == 0U);
    CHECK(tag.tag_size == 61U);
    CHECK(tag.value_offset == 62U);
    CHECK(tag.value_size == 0U);
    CHECK(tag.has_value_bytes);
    CHECK(tag.type_tree.size() == 1U);
    if (tag.type_tree.size() == 1U) {
        const libuasset::TypeNameNode& root = tag.type_tree[0];
        CHECK(root.name == (libuasset::NameRef{14, 0}));
        CHECK(root.name_text == "ArrayProperty");
        CHECK(root.inner_count == 1);
        CHECK(root.children.size() == 1U);
        if (root.children.size() == 1U) {
            const libuasset::TypeNameNode& struct_node = root.children[0];
            CHECK(struct_node.name == (libuasset::NameRef{15, 0}));
            CHECK(struct_node.name_text == "StructProperty");
            CHECK(struct_node.inner_count == 1);
            CHECK(struct_node.children.size() == 1U);
            if (struct_node.children.size() == 1U) {
                const libuasset::TypeNameNode& struct_name =
                    struct_node.children[0];
                CHECK(struct_name.name == (libuasset::NameRef{16, 0}));
                CHECK(struct_name.name_text == "FMyStruct");
                CHECK(struct_name.inner_count == 1);
                CHECK(struct_name.children.size() == 1U);
                if (struct_name.children.size() == 1U) {
                    const libuasset::TypeNameNode& outer =
                        struct_name.children[0];
                    CHECK(outer.name == (libuasset::NameRef{17, 0}));
                    CHECK(outer.name_text == "MyGame");
                    CHECK(outer.inner_count == 0);
                    CHECK(outer.children.empty());
                }
            }
        }
    }
    CHECK(stream.terminator_offset == 62U);
    CHECK(stream.consumed_size == 70U);
    CHECK(stream.raw.size() == 70U);
}

void test_tv07_legacy_bool_stream() {
    const std::vector<std::uint8_t> tv07 = {
        0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x01,
        0x00,
        0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    CHECK(tv07.size() == 35U);

    libuasset::NameTable names = make_name_table(10);
    set_name(names, 8, "bFlag");
    set_name(names, 9, "BoolProperty");

    libuasset::PackageFileVersion files;
    files.ue4 = 522;
    files.ue5 = 1011;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(tv07, false, versions, names, limits,
                                                diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(!stream.has_root_class_control);
    CHECK(stream.properties.size() == 2U);
    if (stream.properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& tag = stream.properties[0];
    CHECK(!tag.terminator);
    CHECK(!tag.modern);
    CHECK(tag.name == (libuasset::NameRef{8, 0}));
    CHECK(tag.name_text == "bFlag");
    CHECK(tag.legacy_type == (libuasset::NameRef{9, 0}));
    CHECK(tag.root_type_name == "BoolProperty");
    CHECK(tag.size == 0);
    CHECK(tag.has_array_index);
    CHECK(tag.array_index == 0);
    CHECK(tag.has_legacy_bool_value);
    CHECK(tag.legacy_bool_value);
    CHECK(tag.bool_true);
    CHECK(!tag.has_property_guid);
    CHECK(tag.has_extensions);
    CHECK(tag.extension_mask == 0U);
    CHECK(!tag.has_overridable_information);
    CHECK(!tag.has_external_objects);
    CHECK(!tag.has_value_bytes);
    CHECK(tag.tag_offset == 0U);
    CHECK(tag.tag_size == 27U);
    CHECK(stream.terminator_offset == 27U);
    CHECK(stream.consumed_size == 35U);
    CHECK(stream.properties[1].terminator);
    CHECK(stream.properties[1].name_text == "None");
}

void test_tv08_nested_struct_stream() {
    const std::vector<std::uint8_t> tv08 = {
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x15, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x00, 0x00,
        0x00,
        0x05, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    CHECK(tv08.size() == 37U);

    libuasset::NameTable names = make_name_table(22);
    set_name(names, 20, "A");
    set_name(names, 21, "IntProperty");

    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;

    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(tv08, false, versions, names, limits,
                                                diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(!stream.has_root_class_control);
    CHECK(stream.properties.size() == 2U);
    if (stream.properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& tag = stream.properties[0];
    CHECK(tag.modern);
    CHECK(!tag.terminator);
    CHECK(tag.name == (libuasset::NameRef{20, 0}));
    CHECK(tag.name_text == "A");
    CHECK(tag.root_type_name == "IntProperty");
    CHECK(tag.type_tree.size() == 1U);
    if (tag.type_tree.size() == 1U) {
        CHECK(tag.type_tree[0].name == (libuasset::NameRef{21, 0}));
        CHECK(tag.type_tree[0].inner_count == 0);
    }
    CHECK(tag.size == 4);
    CHECK(tag.flags == 0U);
    CHECK(tag.tag_offset == 0U);
    CHECK(tag.tag_size == 25U);
    CHECK(tag.value_offset == 25U);
    CHECK(tag.value_size == 4U);
    CHECK(tag.has_value_bytes);
    CHECK(stream.terminator_offset == 29U);
    CHECK(stream.consumed_size == 37U);
    if (stream.raw.size() == 37U) {
        CHECK(stream.raw[25] == 0x05U);
        CHECK(stream.raw[26] == 0x00U);
        CHECK(stream.raw[27] == 0x00U);
        CHECK(stream.raw[28] == 0x00U);
    }
}

void test_f6_payload_stream() {
    libuasset::NameTable names = make_name_table(3);
    set_name(names, 1, "StrProperty");
    set_name(names, 2, "Zeta");

    std::vector<std::uint8_t> f6;
    f6.push_back(0x00);            // root class-control mask
    append_name_ref(f6, 2, 0);     // Zeta
    append_name_ref(f6, 1, 0);     // StrProperty
    append_i32(f6, 0);             // InnerCount
    append_i32(f6, 7);             // FString "Hi" is 7 bytes
    f6.push_back(0x00);            // flags
    append_i32(f6, 3);             // FString length N=3
    f6.push_back(0x48);
    f6.push_back(0x69);
    f6.push_back(0x00);
    append_name_ref(f6, 0, 0);     // None terminator
    CHECK(f6.size() == 41U);

    std::vector<std::uint8_t> full = f6;
    full.push_back(0xDE); // lazy marker outside the tagged stream
    full.push_back(0xAD);
    full.push_back(0xBE);
    full.push_back(0xEF);
    CHECK(full.size() == 45U);

    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const std::span<const std::uint8_t> first_stream(full.data(), 41U);
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(first_stream, true, versions, names,
                                                limits, diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;
    CHECK(stream.has_root_class_control);
    CHECK(stream.root_control_mask == 0x00U);
    CHECK(stream.properties.size() == 2U);
    if (stream.properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& tag = stream.properties[0];
    CHECK(tag.modern);
    CHECK(!tag.terminator);
    CHECK(tag.name == (libuasset::NameRef{2, 0}));
    CHECK(tag.name_text == "Zeta");
    CHECK(tag.root_type_name == "StrProperty");
    CHECK(tag.type_tree.size() == 1U);
    if (tag.type_tree.size() == 1U) {
        CHECK(tag.type_tree[0].name == (libuasset::NameRef{1, 0}));
        CHECK(tag.type_tree[0].name_text == "StrProperty");
        CHECK(tag.type_tree[0].inner_count == 0);
    }
    CHECK(tag.size == 7);
    CHECK(tag.flags == 0U);
    CHECK(tag.tag_size == 25U);
    CHECK(tag.value_offset == 26U);
    CHECK(tag.value_size == 7U);
    CHECK(tag.has_value_bytes);
    CHECK(stream.raw == f6);
    CHECK(stream.raw.size() == 41U);
    CHECK(stream.terminator_offset == 33U);
    CHECK(stream.consumed_size == 41U);
    CHECK(stream.properties[1].terminator);
    CHECK(stream.properties[1].tag_offset == 33U);
    if (stream.raw.size() == 41U) {
        CHECK(stream.raw[26] == 0x03U);
        CHECK(stream.raw[27] == 0x00U);
        CHECK(stream.raw[30] == 0x48U);
        CHECK(stream.raw[31] == 0x69U);
        CHECK(stream.raw[32] == 0x00U);
    }
}

void test_replace_tagged_property_value() {
    const std::vector<std::uint8_t> tv04 = make_tv04();
    const libuasset::NameTable names = make_names_tv04();
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(tv04, true, versions, names, limits,
                                                diagnostics);
    CHECK(parsed.has_value());
    if (!parsed) {
        return;
    }
    const libuasset::TaggedPropertyStream& stream = *parsed;

    const std::vector<std::uint8_t> new_value = {0x01, 0x00, 0x00, 0x00,
                                                 0x02, 0x00, 0x00, 0x00};
    libuasset::ValueResult<std::vector<std::uint8_t>> replaced =
        libuasset::replace_tagged_property_value(stream, 0, new_value);
    CHECK(replaced.has_value());
    if (replaced) {
        std::vector<std::uint8_t> expected;
        expected.reserve(42U);
        expected.insert(expected.end(), tv04.begin(), tv04.begin() + 21);
        append_i32(expected, 8);
        expected.push_back(tv04[25]);
        expected.insert(expected.end(), new_value.begin(), new_value.end());
        expected.insert(expected.end(), tv04.begin() + 30, tv04.end());
        CHECK(expected.size() == 42U);
        CHECK(replaced->size() == 42U);
        CHECK(*replaced == expected);
        if (replaced->size() == 42U) {
            for (std::size_t index = 0; index < 21U; ++index) {
                CHECK((*replaced)[index] == tv04[index]);
            }
            CHECK(tv04[30] == 0x00U);
            CHECK((*replaced)[21] == 0x08U);
            CHECK((*replaced)[22] == 0x00U);
            CHECK((*replaced)[23] == 0x00U);
            CHECK((*replaced)[24] == 0x00U);
            CHECK((*replaced)[25] == 0x00U);
            CHECK((*replaced)[34] == 0x00U);
        }
    }

    // Out of range, terminator and bool/skipped tags are rejected.
    CHECK(!libuasset::replace_tagged_property_value(stream, 2, new_value).has_value());
    CHECK(!libuasset::replace_tagged_property_value(stream, 1, new_value).has_value());

    libuasset::Diagnostics bool_diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> bool_parsed =
        libuasset::parse_tagged_property_stream(make_tv05(), true, versions,
                                                make_names_tv05(), limits,
                                                bool_diagnostics);
    CHECK(bool_parsed.has_value());
    if (bool_parsed) {
        CHECK(!libuasset::replace_tagged_property_value(*bool_parsed, 0, new_value)
                   .has_value());
    }

    const std::vector<std::uint8_t> skipped_bytes = make_skipped_stream();
    libuasset::Diagnostics skipped_diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> skipped_parsed =
        libuasset::parse_tagged_property_stream(skipped_bytes, true, versions, names,
                                                limits, skipped_diagnostics);
    CHECK(skipped_parsed.has_value());
    if (skipped_parsed) {
        CHECK(!libuasset::replace_tagged_property_value(*skipped_parsed, 0, new_value)
                   .has_value());
    }
}

void test_malformed_and_skipped_properties() {
    libuasset::PackageFileVersion files;
    libuasset::CustomVersionContainer custom;
    libuasset::VersionView versions(files, custom);
    libuasset::ParseLimits limits;
    const libuasset::NameTable names = make_names_tv04();

    // Negative InnerCount in the complete type-name tree.
    {
        std::vector<std::uint8_t> bytes;
        bytes.push_back(0x00);
        append_name_ref(bytes, 10, 0);
        append_name_ref(bytes, 11, 0);
        append_i32(bytes, -1);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            libuasset::parse_tagged_property_stream(bytes, true, versions, names,
                                                    limits, diagnostics);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category ==
                  libuasset::ErrorCategory::malformed_property);
        }
    }
    // Excessive InnerCount beyond the configured node limit.
    {
        std::vector<std::uint8_t> bytes;
        bytes.push_back(0x00);
        append_name_ref(bytes, 10, 0);
        append_name_ref(bytes, 11, 0);
        append_i32(bytes, static_cast<std::int32_t>(limits.max_type_tree_nodes + 1U));
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            libuasset::parse_tagged_property_stream(bytes, true, versions, names,
                                                    limits, diagnostics);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category ==
                  libuasset::ErrorCategory::malformed_property);
        }
    }
    // Truncated type-name tree (declared child node missing).
    {
        std::vector<std::uint8_t> bytes;
        bytes.push_back(0x00);
        append_name_ref(bytes, 10, 0);
        append_name_ref(bytes, 11, 0);
        append_i32(bytes, 1);
        bytes.push_back(0x00);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            libuasset::parse_tagged_property_stream(bytes, true, versions, names,
                                                    limits, diagnostics);
        CHECK(!parsed.has_value());
    }

    // Unknown / reserved extension mask bits are rejected.
    {
        const std::uint8_t masks[] = {0x01U, 0x08U, 0x80U};
        for (std::size_t index = 0; index < 3U; ++index) {
            std::vector<std::uint8_t> bytes;
            bytes.push_back(0x00);
            append_name_ref(bytes, 10, 0);
            append_name_ref(bytes, 11, 0);
            append_i32(bytes, 0);
            append_i32(bytes, 0); // Size
            bytes.push_back(0x04); // HasPropertyExtensions
            bytes.push_back(masks[index]);
            libuasset::Diagnostics diagnostics;
            libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
                libuasset::parse_tagged_property_stream(bytes, true, versions, names,
                                                        limits, diagnostics);
            CHECK(!parsed.has_value());
            if (!parsed) {
                CHECK(parsed.error().category ==
                      libuasset::ErrorCategory::malformed_property);
            }
        }
    }

    // A tagged BoolProperty must have Size == 0.
    {
        std::vector<std::uint8_t> bytes = make_tv05();
        bytes[21] = 0x01U; // Size = 1
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            libuasset::parse_tagged_property_stream(bytes, true, versions,
                                                    make_names_tv05(), limits,
                                                    diagnostics);
        CHECK(!parsed.has_value());
        if (!parsed) {
            CHECK(parsed.error().category ==
                  libuasset::ErrorCategory::malformed_property);
        }
    }

    // SkippedSerialize with nonzero Size warns and consumes no value bytes.
    {
        const std::vector<std::uint8_t> bytes = make_skipped_stream();
        CHECK(bytes.size() == 34U);
        libuasset::Diagnostics diagnostics;
        libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
            libuasset::parse_tagged_property_stream(bytes, true, versions, names,
                                                    limits, diagnostics);
        CHECK(parsed.has_value());
        CHECK(diagnostics.has_warnings());
        bool saw_warning = false;
        for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
            if (diagnostic.severity == libuasset::Severity::warning) {
                saw_warning = true;
            }
        }
        CHECK(saw_warning);
        if (parsed) {
            const libuasset::TaggedPropertyStream& stream = *parsed;
            CHECK(stream.properties.size() == 2U);
            if (stream.properties.size() == 2U) {
                const libuasset::TaggedPropertyTag& tag = stream.properties[0];
                CHECK(tag.skipped_serialize);
                CHECK(tag.size == 4);
                CHECK(!tag.has_value_bytes);
                CHECK(tag.value_size == 0U);
                CHECK(tag.tag_size == 25U);
                CHECK(stream.terminator_offset == 26U);
                CHECK(stream.consumed_size == 34U);
                CHECK(stream.properties[1].terminator);
            }
        }
    }
}

} // namespace

int main() {
    test_tv04_modern_int_stream();
    test_tv05_modern_bool_stream();
    test_tv06_complete_type_tree();
    test_tv07_legacy_bool_stream();
    test_tv08_nested_struct_stream();
    test_f6_payload_stream();
    test_replace_tagged_property_value();
    test_malformed_and_skipped_properties();

    if (GFailures == 0) {
        std::cout << "[PASS] unit.property_stream\n";
        return 0;
    }
    std::cerr << GFailures << " property stream check(s) failed\n";
    return 1;
}
