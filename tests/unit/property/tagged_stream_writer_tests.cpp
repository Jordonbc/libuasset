// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/tagged_reconstruction_proof.h"
#include "property/tagged_stream_writer.h"
#include <libuasset/advanced/property/property_stream_write.h>

namespace {

int GFailures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << "\n";
        ++GFailures;
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped = false) {
    const std::uint32_t raw = static_cast<std::uint32_t>(value);
    for (std::uint32_t index = 0; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((raw >> shift) & 0xFFU));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number = 0,
                 bool swapped = false) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_guid(std::vector<std::uint8_t>& out, const std::uint32_t words[4], bool swapped) {
    for (std::uint32_t word = 0; word < 4U; ++word) {
        append_i32(out, static_cast<std::int32_t>(words[word]), swapped);
    }
}

libuasset::Package make_package(bool swapped, std::int32_t ue4, std::int32_t ue5,
                                const std::vector<const char*>& names) {
    libuasset::Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.legacy_file_version = libuasset::kCurrentLegacyFileVersion;
    package.summary.versions.ue4 = ue4;
    package.summary.versions.ue5 = ue5;
    package.summary.versions.licensee = 0;
    package.names.entries().resize(names.size() + 1U);
    package.names.entries()[0].name = libuasset::FString::from_ascii("None");
    for (std::size_t index = 0; index < names.size(); ++index) {
        package.names.entries()[index + 1U].name = libuasset::FString::from_ascii(names[index]);
    }
    return package;
}

libuasset::PropertyTagEncodingContext context_for(const libuasset::Package& package) {
    return libuasset::PropertyTagEncodingContext{&package, nullptr};
}

libuasset::TypeNameNode node(libuasset::NameRef name,
                             std::vector<libuasset::TypeNameNode> children) {
    libuasset::TypeNameNode value;
    value.name = name;
    value.inner_count = static_cast<std::int32_t>(children.size());
    value.children = std::move(children);
    return value;
}

libuasset::TaggedPropertyStream parse_modern_stream(const std::vector<std::uint8_t>& raw,
                                                    bool class_stream,
                                                    const libuasset::Package& package) {
    libuasset::VersionView versions(package.summary.versions, package.summary.custom_versions);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(raw, class_stream, versions, package.names, limits,
                                                diagnostics, package.byte_swapped, true);
    CHECK(parsed.has_value());
    if (!parsed) {
        return {};
    }
    return *parsed;
}

void test_modern_int_tag_vectors() {
    const libuasset::Package package = make_package(false, 522, 1018, {"Count", "IntProperty"});
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.type_tree = node({2, 0}, {});
    std::vector<std::uint8_t> expected;
    append_name(expected, 1);
    append_name(expected, 2);
    append_i32(expected, 0);
    append_i32(expected, 4);
    expected.push_back(0x00U);
    CHECK(expected.size() == 25U);

    libuasset::PropertyTagEncodingContext context = context_for(package);
    std::vector<std::uint8_t> header;
    libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(tag, 4U, context, header);
    CHECK(layout.has_value() && layout->modern && layout->tag_size == 25U &&
          layout->size_field_offset == 20U && layout->has_value_bytes);
    CHECK(header == expected);

    std::vector<std::uint8_t> entry;
    const std::vector<std::uint8_t> value = {0x2A, 0x00, 0x00, 0x00};
    layout = libuasset::encode_property_entry(tag, value, context, entry);
    CHECK(layout.has_value() && entry.size() == 29U);
    std::vector<std::uint8_t> expected_entry = expected;
    expected_entry.insert(expected_entry.end(), value.begin(), value.end());
    CHECK(entry == expected_entry);

    const libuasset::Package swapped_package =
        make_package(true, 522, 1018, {"Count", "IntProperty"});
    std::vector<std::uint8_t> expected_swapped;
    append_name(expected_swapped, 1, 0, true);
    append_name(expected_swapped, 2, 0, true);
    append_i32(expected_swapped, 0, true);
    append_i32(expected_swapped, 4, true);
    expected_swapped.push_back(0x00U);
    std::vector<std::uint8_t> swapped_header;
    libuasset::PropertyTagEncodingContext swapped_context = context_for(swapped_package);
    layout = libuasset::encode_property_tag(tag, 4U, swapped_context, swapped_header);
    CHECK(layout.has_value() && swapped_header == expected_swapped);
}

void test_modern_bool_and_skipped_vectors() {
    const libuasset::Package package =
        make_package(false, 522, 1018, {"bEnabled", "BoolProperty", "IntProperty"});
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.type_tree = node({2, 0}, {});
    tag.bool_true = true;
    std::vector<std::uint8_t> expected;
    append_name(expected, 1);
    append_name(expected, 2);
    append_i32(expected, 0);
    append_i32(expected, 0);
    expected.push_back(0x10U);
    std::vector<std::uint8_t> header;
    libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(tag, 0U, context, header);
    CHECK(layout.has_value() && !layout->has_value_bytes && header == expected);
    std::vector<std::uint8_t> entry;
    layout = libuasset::encode_property_entry(tag, {}, context, entry);
    CHECK(layout.has_value() && entry == expected);
    const std::vector<std::uint8_t> nonempty = {0x01};
    CHECK(!libuasset::encode_property_entry(tag, nonempty, context, entry).has_value());
    CHECK(!libuasset::encode_property_tag(tag, 1U, context, header).has_value());

    tag.bool_true = false;
    header.clear();
    layout = libuasset::encode_property_tag(tag, 0U, context, header);
    CHECK(layout.has_value() && header.back() == 0x00U);

    libuasset::PropertyTagDescriptor skipped;
    skipped.name = {1, 0};
    skipped.type_tree = node({3, 0}, {});
    skipped.skipped_serialize = true;
    skipped.flags = 0x20U;
    header.clear();
    layout = libuasset::encode_property_tag(skipped, 0U, context, header);
    CHECK(layout.has_value() && !layout->has_value_bytes && header.back() == 0x20U);
    CHECK(!libuasset::encode_property_tag(skipped, 1U, context, header).has_value());
    // Unknown flag bits are refused rather than dropped.
    skipped.flags = 0x60U;
    header.clear();
    CHECK(!libuasset::encode_property_tag(skipped, 0U, context, header).has_value());
}

void test_type_tree_vector() {
    const std::vector<const char*> names = {"ArrayProperty", "StructProperty", "FMyStruct",
                                            "MyGame"};
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(swapped, 522, 1018, names);
        libuasset::TypeNameNode root =
            node({1, 0}, {node({2, 0}, {node({3, 0}, {node({4, 0}, {})})})});
        std::vector<std::uint8_t> expected;
        append_name(expected, 1, 0, swapped);
        append_i32(expected, 1, swapped);
        append_name(expected, 2, 0, swapped);
        append_i32(expected, 1, swapped);
        append_name(expected, 3, 0, swapped);
        append_i32(expected, 1, swapped);
        append_name(expected, 4, 0, swapped);
        append_i32(expected, 0, swapped);
        CHECK(expected.size() == 48U);
        const libuasset::ValueResult<std::vector<std::uint8_t>> encoded =
            libuasset::encode_property_type_tree(root, package);
        CHECK(encoded.has_value() && *encoded == expected);
    }
}

void test_flags_guid_array_extensions() {
    const libuasset::Package package = make_package(false, 522, 1018, {"Value", "IntProperty"});
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.type_tree = node({2, 0}, {});
    tag.has_array_index = true;
    tag.array_index = 2;
    tag.has_property_guid = true;
    const std::uint32_t guid_words[4] = {0x11111111U, 0x22222222U, 0x33333333U, 0x44444444U};
    tag.property_guid = {guid_words[0], guid_words[1], guid_words[2], guid_words[3]};
    tag.has_extensions = true;
    tag.extension_mask = 0x06U;
    tag.overridden_property_operation = 3U;
    tag.experimental_overridable_logic = true;
    tag.experimental_external_objects = false;
    std::vector<std::uint8_t> expected;
    append_name(expected, 1);
    append_name(expected, 2);
    append_i32(expected, 0);
    append_i32(expected, 4);
    expected.push_back(0x07U);
    append_i32(expected, 2);
    append_guid(expected, guid_words, false);
    expected.push_back(0x06U);
    expected.push_back(0x03U);
    append_i32(expected, 1);
    append_i32(expected, 0);
    CHECK(expected.size() == 55U);
    std::vector<std::uint8_t> header;
    libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(tag, 4U, context, header);
    CHECK(layout.has_value() && layout->tag_size == 55U && header == expected);

    tag.flags = 0x40U;
    header.clear();
    CHECK(!libuasset::encode_property_tag(tag, 4U, context, header).has_value());
    tag.flags = 0x00U;
    tag.extension_mask = 0x01U;
    CHECK(!libuasset::encode_property_tag(tag, 4U, context, header).has_value());
    tag.extension_mask = 0x06U;
    tag.overridden_property_operation = 7U;
    CHECK(!libuasset::encode_property_tag(tag, 4U, context, header).has_value());
    tag.overridden_property_operation = 3U;
    tag.array_index = -1;
    CHECK(!libuasset::encode_property_tag(tag, 4U, context, header).has_value());
    tag.array_index = 2;
    CHECK(!libuasset::encode_property_tag(
               tag, static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) + 1U,
               context, header)
               .has_value());
}

void test_legacy_vectors_and_gates() {
    for (const bool swapped : {false, true}) {
        const libuasset::Package package =
            make_package(swapped, 522, 1011, {"bFlag", "BoolProperty"});
        libuasset::PropertyTagEncodingContext context = context_for(package);
        libuasset::PropertyTagDescriptor tag;
        tag.name = {1, 0};
        tag.legacy_type = {2, 0};
        tag.bool_true = true;
        std::vector<std::uint8_t> expected;
        append_name(expected, 1, 0, swapped);
        append_name(expected, 2, 0, swapped);
        append_i32(expected, 0, swapped);
        append_i32(expected, 0, swapped);
        expected.push_back(0x01U);
        expected.push_back(0x00U);
        expected.push_back(0x00U);
        CHECK(expected.size() == 27U);
        std::vector<std::uint8_t> header;
        libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
            libuasset::encode_property_tag(tag, 0U, context, header);
        CHECK(layout.has_value() && !layout->modern && header == expected);
        libuasset::TaggedStreamInput stream_input;
        stream_input.class_stream = false;
        libuasset::PropertyEntryInput entry;
        entry.tag = tag;
        stream_input.entries.push_back(entry);
        const libuasset::ValueResult<std::vector<std::uint8_t>> stream =
            libuasset::encode_tagged_stream(stream_input, context);
        std::vector<std::uint8_t> expected_stream = expected;
        append_name(expected_stream, 0, 0, swapped);
        CHECK(stream.has_value() && stream->size() == 35U && *stream == expected_stream);
    }

    // UE4 440 vs 441 StructGuid gate.
    libuasset::PropertyTagDescriptor struct_tag;
    struct_tag.name = {1, 0};
    struct_tag.legacy_type = {2, 0};
    struct_tag.legacy_struct_name = {3, 0};
    std::vector<std::uint8_t> out_440;
    libuasset::ValueResult<libuasset::PropertyTagLayout> layout = libuasset::encode_property_tag(
        struct_tag, 12U,
        context_for(make_package(false, 440, 1010, {"Value", "StructProperty", "FVector"})),
        out_440);
    CHECK(layout.has_value() && layout->tag_size == 32U);
    struct_tag.legacy_struct_guid = {1, 2, 3, 4};
    out_440.clear();
    CHECK(!libuasset::encode_property_tag(
               struct_tag, 12U,
               context_for(make_package(false, 440, 1010, {"Value", "StructProperty", "FVector"})),
               out_440)
               .has_value());
    std::vector<std::uint8_t> out_441;
    layout = libuasset::encode_property_tag(
        struct_tag, 12U,
        context_for(make_package(false, 441, 1010, {"Value", "StructProperty", "FVector"})),
        out_441);
    CHECK(layout.has_value() && layout->tag_size == 48U && out_441.size() == 48U);

    // Legacy property GUID gate at UE4 503; extension block gate at UE5 1011.
    libuasset::PropertyTagDescriptor guid_tag;
    guid_tag.name = {1, 0};
    guid_tag.legacy_type = {2, 0};
    guid_tag.has_property_guid = true;
    guid_tag.property_guid = {9, 8, 7, 6};
    std::vector<std::uint8_t> out;
    CHECK(!libuasset::encode_property_tag(
               guid_tag, 4U, context_for(make_package(false, 502, 1010, {"Value", "IntProperty"})),
               out)
               .has_value());
    layout = libuasset::encode_property_tag(
        guid_tag, 4U, context_for(make_package(false, 503, 1010, {"Value", "IntProperty"})), out);
    // 8 Name + 8 Type + 4 Size + 4 ArrayIndex + 1 HasPropertyGuid + 16 GUID = 41.
    CHECK(layout.has_value() && layout->tag_size == 41U);
    guid_tag.has_extensions = true;
    guid_tag.extension_mask = 0x02U;
    guid_tag.overridden_property_operation = 1U;
    out.clear();
    CHECK(!libuasset::encode_property_tag(
               guid_tag, 4U, context_for(make_package(false, 503, 1010, {"Value", "IntProperty"})),
               out)
               .has_value());
    layout = libuasset::encode_property_tag(
        guid_tag, 4U, context_for(make_package(false, 503, 1011, {"Value", "IntProperty"})), out);
    // Previous 41 + extension mask 1 + overridden op 1 + bool32 4 = 47.
    CHECK(layout.has_value() && layout->tag_size == 47U && out.size() == 47U);

    // Legacy Map extra gates at UE4 508 / 509.
    libuasset::PropertyTagDescriptor map_tag;
    map_tag.name = {1, 0};
    map_tag.legacy_type = {2, 0};
    map_tag.legacy_inner_type = {3, 0};
    map_tag.legacy_value_type = {4, 0};
    out.clear();
    CHECK(!libuasset::encode_property_tag(
               map_tag, 16U,
               context_for(make_package(false, 508, 1010, {"Value", "MapProperty", "Key", "Val"})),
               out)
               .has_value());
    layout = libuasset::encode_property_tag(
        map_tag, 16U,
        context_for(make_package(false, 509, 1010, {"Value", "MapProperty", "Key", "Val"})), out);
    // 8 Name + 8 Type + 4 Size + 4 ArrayIndex + 8 Inner + 8 Value = 40
    // plus the UE4 >= 503 HasPropertyGuid byte = 41.
    CHECK(layout.has_value() && layout->tag_size == 41U && out.size() == 41U);

    // Modern generation refuses legacy extras and legacy-only flags.
    libuasset::PropertyTagDescriptor legacy_only;
    legacy_only.name = {1, 0};
    legacy_only.legacy_type = {2, 0};
    legacy_only.skipped_serialize = true;
    out.clear();
    CHECK(!libuasset::encode_property_tag(
               legacy_only, 0U,
               context_for(make_package(false, 522, 1010, {"Value", "IntProperty"})), out)
               .has_value());
}

void test_generation_field_mismatch_refusals() {
    const libuasset::Package modern_package =
        make_package(false, 522, 1018, {"Value", "IntProperty", "Other", "StructProperty", "Enum"});
    const libuasset::PropertyTagEncodingContext modern_context = context_for(modern_package);
    libuasset::PropertyTagDescriptor modern_bad;
    modern_bad.name = {1, 0};
    modern_bad.type_tree = node({2, 0}, {});
    const std::pair<const char*, void (*)(libuasset::PropertyTagDescriptor&)>
        rejects_legacy_fields[] = {
            {"legacy_type",
             [](libuasset::PropertyTagDescriptor& descriptor) { descriptor.legacy_type = {3, 0}; }},
            {"legacy_inner_type",
             [](libuasset::PropertyTagDescriptor& descriptor) {
                 descriptor.legacy_inner_type = {3, 0};
             }},
            {"legacy_value_type",
             [](libuasset::PropertyTagDescriptor& descriptor) {
                 descriptor.legacy_value_type = {3, 0};
             }},
            {"legacy_struct_name",
             [](libuasset::PropertyTagDescriptor& descriptor) {
                 descriptor.legacy_struct_name = {3, 0};
             }},
            {"legacy_struct_guid",
             [](libuasset::PropertyTagDescriptor& descriptor) {
                 descriptor.legacy_struct_guid = {1, 2, 3, 4};
             }},
            {"legacy_enum_name",
             [](libuasset::PropertyTagDescriptor& descriptor) {
                 descriptor.legacy_enum_name = {3, 0};
             }},
    };
    for (const std::pair<const char*, void (*)(libuasset::PropertyTagDescriptor&)>& entry :
         rejects_legacy_fields) {
        libuasset::PropertyTagDescriptor bad = modern_bad;
        entry.second(bad);
        std::vector<std::uint8_t> bytes;
        CHECK(!libuasset::encode_property_tag(bad, 4U, modern_context, bytes).has_value());
    }

    const libuasset::Package legacy_package =
        make_package(false, 522, 1011, {"Value", "IntProperty", "Other"});
    const libuasset::PropertyTagEncodingContext legacy_context = context_for(legacy_package);
    libuasset::PropertyTagDescriptor legacy_bad;
    legacy_bad.name = {1, 0};
    legacy_bad.legacy_type = {2, 0};
    legacy_bad.type_tree = node({2, 0}, {});
    std::vector<std::uint8_t> legacy_bytes;
    CHECK(
        !libuasset::encode_property_tag(legacy_bad, 4U, legacy_context, legacy_bytes).has_value());
    legacy_bad.type_tree = libuasset::TypeNameNode{};
    legacy_bad.flags = 0x20U;
    CHECK(
        !libuasset::encode_property_tag(legacy_bad, 4U, legacy_context, legacy_bytes).has_value());

    libuasset::Package unversioned = modern_package;
    unversioned.summary.versions.ue4 = 0;
    unversioned.summary.versions.ue5 = 0;
    unversioned.summary.versions.legacy_file_version = 0;
    CHECK(!libuasset::encode_property_type_tree(modern_bad.type_tree, unversioned).has_value());
}

void test_backpatch_and_stream_editing() {
    libuasset::Package package = make_package(
        false, 522, 1018, {"Count", "IntProperty", "UnknownProperty", "StrProperty", "Label"});
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor count_tag;
    count_tag.name = {1, 0};
    count_tag.type_tree = node({2, 0}, {});
    std::vector<std::uint8_t> tag;
    libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(count_tag, 0U, context, tag);
    CHECK(layout.has_value() && tag.size() == 25U);
    CHECK(libuasset::backpatch_property_tag_size(tag, 0U, layout->size_field_offset, 8U, false)
              .has_value());
    CHECK(tag[20] == 0x08U && tag[21] == 0x00U && tag[22] == 0x00U && tag[23] == 0x00U);
    const std::vector<std::uint8_t> before_patch = tag;
    CHECK(!libuasset::backpatch_property_tag_size(
               tag, 0U, layout->size_field_offset,
               static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) + 1U, false)
               .has_value());
    CHECK(tag == before_patch);
    CHECK(!libuasset::backpatch_property_tag_size(tag, 0U, 999U, 1U, false).has_value());

    std::vector<std::uint8_t> raw;
    raw.push_back(0x00U);
    append_name(raw, 1);
    append_name(raw, 2);
    append_i32(raw, 0);
    append_i32(raw, 4);
    raw.push_back(0x00U);
    append_i32(raw, 42);
    const std::size_t unknown_offset = raw.size();
    append_name(raw, 3);
    append_name(raw, 3);
    append_i32(raw, 0);
    append_i32(raw, 3);
    raw.push_back(0x00U);
    const std::uint8_t opaque[3] = {0xDE, 0xAD, 0xBE};
    raw.insert(raw.end(), opaque, opaque + 3);
    const std::size_t unknown_end = raw.size();
    append_name(raw, 0);
    const libuasset::TaggedPropertyStream parsed = parse_modern_stream(raw, true, package);
    CHECK(parsed.properties.size() == 3U);
    if (parsed.properties.size() != 3U) {
        return;
    }
    CHECK(parsed.properties[1].tag_offset == unknown_offset &&
          parsed.properties[1].value_offset == unknown_end - 3U);

    const std::vector<std::uint8_t> new_int = {0x2A, 0x00, 0x00, 0x00, 0x01};
    const std::vector<std::uint8_t> int_value = {0x2A, 0x00, 0x00, 0x00};
    const libuasset::ValueResult<std::vector<std::uint8_t>> replaced =
        libuasset::replace_tagged_property_entry(parsed, 0U, count_tag, int_value, context);
    CHECK(replaced.has_value());
    if (replaced) {
        std::vector<std::uint8_t> expected;
        expected.push_back(0x00U);
        append_name(expected, 1);
        append_name(expected, 2);
        append_i32(expected, 0);
        append_i32(expected, 4);
        expected.push_back(0x00U);
        expected.insert(expected.end(), int_value.begin(), int_value.end());
        expected.insert(expected.end(), raw.begin() + static_cast<std::ptrdiff_t>(unknown_offset),
                        raw.end());
        CHECK(*replaced == expected && replaced->size() == raw.size());
        CHECK(!libuasset::replace_tagged_property_entry(parsed, 0U, count_tag, new_int, context)
                   .has_value());
    }

    // Replace with a changed type and larger value; unknown tag, root prefix and None stay.
    libuasset::PropertyTagDescriptor label_tag;
    label_tag.name = {5, 0};
    label_tag.type_tree = node({4, 0}, {});
    const std::vector<std::uint8_t> text_value = {0x03, 0x00, 0x00, 0x00, 'h', 'i', 0x00};
    const libuasset::ValueResult<std::vector<std::uint8_t>> retyped =
        libuasset::replace_tagged_property_entry(parsed, 0U, label_tag, text_value, context);
    CHECK(retyped.has_value());
    if (retyped) {
        CHECK(retyped->front() == 0x00U);
        CHECK(
            std::equal(raw.begin() + static_cast<std::ptrdiff_t>(unknown_offset), raw.end(),
                       retyped->end() - static_cast<std::ptrdiff_t>(raw.size() - unknown_offset)));
        const libuasset::TaggedPropertyStream reparsed =
            parse_modern_stream(*retyped, true, package);
        CHECK(reparsed.properties.size() == 3U &&
              reparsed.properties[0].root_type_name == "StrProperty" &&
              reparsed.properties[2].terminator);
    }

    std::vector<std::uint8_t> encoded_label;
    CHECK(libuasset::encode_property_entry(label_tag, text_value, context, encoded_label)
              .has_value());
    const libuasset::ValueResult<std::vector<std::uint8_t>> inserted =
        libuasset::insert_tagged_property_entry(parsed, 1U, label_tag, text_value, context);
    CHECK(inserted.has_value());
    if (inserted) {
        const libuasset::TaggedPropertyStream reparsed =
            parse_modern_stream(*inserted, true, package);
        CHECK(reparsed.properties.size() == 4U);
        if (reparsed.properties.size() == 4U) {
            CHECK(reparsed.properties[0].root_type_name == "IntProperty" &&
                  reparsed.properties[1].root_type_name == "StrProperty" &&
                  reparsed.properties[2].root_type_name == "UnknownProperty" &&
                  reparsed.properties[3].terminator);
            CHECK(std::equal(opaque, opaque + 3,
                             inserted->begin() +
                                 static_cast<std::ptrdiff_t>(reparsed.properties[2].value_offset)));
        }
        CHECK(inserted->size() == raw.size() + encoded_label.size());
    }

    const libuasset::ValueResult<std::vector<std::uint8_t>> appended =
        libuasset::insert_tagged_property_entry(parsed, 2U, count_tag, int_value, context);
    CHECK(appended.has_value());
    if (appended) {
        const libuasset::TaggedPropertyStream reparsed =
            parse_modern_stream(*appended, true, package);
        CHECK(reparsed.properties.size() == 4U &&
              reparsed.properties[2].root_type_name == "IntProperty" &&
              reparsed.properties[3].terminator);
    }

    const libuasset::ValueResult<std::vector<std::uint8_t>> removed =
        libuasset::remove_tagged_property_entry(parsed, 1U);
    CHECK(removed.has_value());
    if (removed) {
        std::vector<std::uint8_t> expected;
        expected.insert(expected.end(), raw.begin(),
                        raw.begin() + static_cast<std::ptrdiff_t>(unknown_offset));
        expected.insert(expected.end(), raw.begin() + static_cast<std::ptrdiff_t>(unknown_end),
                        raw.end());
        CHECK(*removed == expected);
        const libuasset::TaggedPropertyStream reparsed =
            parse_modern_stream(*removed, true, package);
        CHECK(reparsed.properties.size() == 2U &&
              reparsed.properties[0].root_type_name == "IntProperty" &&
              reparsed.properties[1].terminator);
    }

    // Stream-level invalid ordinal/type generation refuses without changing output.
    std::vector<std::uint8_t> sentinel = {0x5A};
    CHECK(!libuasset::replace_tagged_property_entry(parsed, 5U, count_tag, new_int, context)
               .has_value());
    CHECK(!libuasset::insert_tagged_property_entry(parsed, 3U, count_tag, int_value, context)
               .has_value());
    CHECK(!libuasset::remove_tagged_property_entry(parsed, 2U).has_value());
    std::vector<std::uint8_t> output = sentinel;
    CHECK(!libuasset::rebuild_tagged_property_stream(
               parsed, std::span<const libuasset::PropertyStreamStep>{}, output)
               .has_value());
    CHECK(output == sentinel);

    // Rebuild with explicit steps copies untouched slices and appends exact None.
    const libuasset::PropertyStreamStep steps[] = {
        {libuasset::StreamEditKind::copy_source, 0U, 1U, {}},
        {libuasset::StreamEditKind::insert, 1U, 1U, std::span<const std::uint8_t>(encoded_label)},
        {libuasset::StreamEditKind::copy_source, 1U, 2U, {}},
    };
    std::vector<std::uint8_t> rebuilt;
    CHECK(libuasset::rebuild_tagged_property_stream(parsed, steps, rebuilt).has_value());
    CHECK(inserted.has_value() && rebuilt == *inserted);
}

void test_stream_framing_and_nested() {
    const libuasset::Package package = make_package(false, 522, 1018, {"Count", "IntProperty"});
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.type_tree = node({2, 0}, {});
    const std::vector<std::uint8_t> value = {0x2A, 0x00, 0x00, 0x00};
    libuasset::TaggedStreamInput input;
    input.class_stream = false;
    libuasset::PropertyEntryInput entry;
    entry.tag = tag;
    entry.value = value;
    input.entries.push_back(entry);
    const libuasset::ValueResult<std::vector<std::uint8_t>> nested =
        libuasset::encode_tagged_stream(input, context);
    CHECK(nested.has_value() && nested->size() == 37U);
    if (nested) {
        std::vector<std::uint8_t> expected;
        append_name(expected, 1);
        append_name(expected, 2);
        append_i32(expected, 0);
        append_i32(expected, 4);
        expected.push_back(0x00U);
        expected.insert(expected.end(), value.begin(), value.end());
        append_name(expected, 0);
        CHECK(*nested == expected);
        CHECK((*nested)[0] == 0x01U); // First tag name index, no root class-control byte.
    }

    input.class_stream = true;
    const libuasset::ValueResult<std::vector<std::uint8_t>> class_stream =
        libuasset::encode_tagged_stream(input, context);
    CHECK(class_stream.has_value() && class_stream->size() == 38U);
    if (class_stream) {
        CHECK(class_stream->front() == 0x00U &&
              std::equal(nested->begin(), nested->end(), class_stream->begin() + 1));
    }
    input.root_control.has_overridden_operation = true;
    input.root_control.overridden_property_operation = 4U;
    const libuasset::ValueResult<std::vector<std::uint8_t>> overridden =
        libuasset::encode_tagged_stream(input, context);
    CHECK(overridden.has_value() && overridden->size() == 39U && (*overridden)[0] == 0x02U &&
          (*overridden)[1] == 0x04U);
    input.root_control.overridden_property_operation = 7U;
    CHECK(!libuasset::encode_tagged_stream(input, context).has_value());

    // Class stream before the root-control gate has no prefix and refuses override metadata.
    const libuasset::Package old_package = make_package(false, 522, 1010, {"Count", "IntProperty"});
    libuasset::PropertyTagDescriptor legacy_tag;
    legacy_tag.name = {1, 0};
    legacy_tag.legacy_type = {2, 0};
    libuasset::TaggedStreamInput old_input = input;
    old_input.entries[0].tag = legacy_tag;
    old_input.root_control = {};
    old_input.root_control.has_overridden_operation = true;
    old_input.root_control.overridden_property_operation = 1U;
    CHECK(!libuasset::encode_tagged_stream(old_input, context_for(old_package)).has_value());
    old_input.root_control = {};
    const libuasset::ValueResult<std::vector<std::uint8_t>> old_stream =
        libuasset::encode_tagged_stream(old_input, context_for(old_package));
    CHECK(old_stream.has_value() && old_stream->size() == 37U && old_stream->front() == 0x01U);

    // Descendant type tree is carried by modern tags.
    const libuasset::Package array_package =
        make_package(false, 522, 1018, {"Items", "ArrayProperty", "IntProperty"});
    libuasset::PropertyTagDescriptor array_tag;
    array_tag.name = {1, 0};
    array_tag.type_tree = node({2, 0}, {node({3, 0}, {})});
    const std::vector<std::uint8_t> array_value = {0x01, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00};
    libuasset::TaggedStreamInput array_input;
    libuasset::PropertyEntryInput array_entry;
    array_entry.tag = array_tag;
    array_entry.value = array_value;
    array_input.entries.push_back(array_entry);
    const libuasset::ValueResult<std::vector<std::uint8_t>> array_stream =
        libuasset::encode_tagged_stream(array_input, context_for(array_package));
    CHECK(array_stream.has_value());
    if (array_stream) {
        const libuasset::TaggedPropertyStream parsed =
            parse_modern_stream(*array_stream, false, array_package);
        CHECK(parsed.properties.size() == 2U && parsed.properties[0].type_tree.size() == 1U &&
              parsed.properties[0].type_tree[0].children.size() == 1U &&
              parsed.properties[0].type_tree[0].children[0].name_text == "IntProperty");
    }
}

void test_value_validation_contract() {
    const libuasset::Package package = make_package(
        false, 522, 1018, {"Count", "IntProperty", "Text", "StrProperty", "Label", "NameProperty"});
    libuasset::PropertyTagDescriptor int_tag;
    int_tag.name = {1, 0};
    int_tag.type_tree = node({2, 0}, {});
    const std::vector<std::uint8_t> int_value = {0x2A, 0x00, 0x00, 0x00};
    CHECK(libuasset::validate_tagged_entry_value(package, int_tag, int_value).has_value());
    const std::vector<std::uint8_t> short_value = {0x2A, 0x00};
    CHECK(!libuasset::validate_tagged_entry_value(package, int_tag, short_value).has_value());

    libuasset::PropertyTagDescriptor str_tag;
    str_tag.name = {3, 0};
    str_tag.type_tree = node({4, 0}, {});
    const std::vector<std::uint8_t> str_value = {0x03, 0x00, 0x00, 0x00, 'h', 'i', 0x00};
    CHECK(libuasset::validate_tagged_entry_value(package, str_tag, str_value).has_value());
    const std::vector<std::uint8_t> str_truncated = {0x03, 0x00, 0x00, 0x00, 'h'};
    CHECK(!libuasset::validate_tagged_entry_value(package, str_tag, str_truncated).has_value());
    const std::vector<std::uint8_t> str_extra = {0x03, 0x00, 0x00, 0x00, 'h', 'i', 0x00, 0x7F};
    CHECK(!libuasset::validate_tagged_entry_value(package, str_tag, str_extra).has_value());

    libuasset::PropertyTagDescriptor name_tag;
    name_tag.name = {5, 0};
    name_tag.type_tree = node({6, 0}, {});
    const std::vector<std::uint8_t> name_value(8U, 0U);
    CHECK(libuasset::validate_tagged_entry_value(package, name_tag, name_value).has_value());
    CHECK(!libuasset::validate_tagged_entry_value(package, name_tag, short_value).has_value());

    libuasset::PropertyTagDescriptor unknown_tag;
    unknown_tag.name = {1, 0};
    unknown_tag.type_tree = node({1, 0}, {});
    CHECK(!libuasset::validate_tagged_entry_value(package, unknown_tag, int_value).has_value());
}

void test_extended_typed_values() {
    const libuasset::Package package = make_package(
        false, 522, 1018, {"Items", "ArrayProperty", "Utf8StrProperty", "Text", "Utf8StrProperty"});
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor array_tag;
    array_tag.name = {1, 0};
    array_tag.type_tree = node({2, 0}, {node({3, 0}, {})});
    const std::vector<std::uint8_t> valid = {2, 0, 0, 0, 3, 0, 0, 0, 'a', 'b', 'c', 0, 0, 0, 0};
    CHECK(libuasset::validate_tagged_entry_value(package, array_tag, valid).has_value());
    const std::vector<std::uint8_t> truncated = {1, 0, 0, 0, 5, 0, 0, 0, 'a'};
    CHECK(!libuasset::validate_tagged_entry_value(package, array_tag, truncated).has_value());

    libuasset::TaggedStreamInput input;
    input.class_stream = true;
    libuasset::PropertyEntryInput entry;
    entry.tag = array_tag;
    entry.value = valid;
    input.entries.push_back(entry);
    const libuasset::ValueResult<std::vector<std::uint8_t>> stream =
        libuasset::encode_tagged_stream(input, context);
    CHECK(stream.has_value());
    if (stream) {
        const libuasset::TaggedPropertyStream parsed = parse_modern_stream(*stream, true, package);
        CHECK(parsed.properties.size() == 2U);
        if (parsed.properties.size() == 2U) {
            const libuasset::TaggedPropertyTag& tag = parsed.properties[0];
            const std::span<const std::uint8_t> script(stream->data(), stream->size());
            CHECK(libuasset::prove_reconstructable_tagged_stream(package, parsed, script)
                      .has_value());
            CHECK(libuasset::prove_reconstructable_tagged_value(
                      package, tag, std::span<const std::uint8_t>(valid))
                      .has_value());
        }
    }
}

} // namespace

int main() {
    test_modern_int_tag_vectors();
    test_modern_bool_and_skipped_vectors();
    test_type_tree_vector();
    test_flags_guid_array_extensions();
    test_legacy_vectors_and_gates();
    test_generation_field_mismatch_refusals();
    test_backpatch_and_stream_editing();
    test_stream_framing_and_nested();
    test_value_validation_contract();
    test_extended_typed_values();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.tagged_stream_writer\n";
        return 0;
    }
    std::cerr << GFailures << " tagged stream writer check(s) failed\n";
    return 1;
}
