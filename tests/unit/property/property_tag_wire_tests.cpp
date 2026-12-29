// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "property/properties.h"
#include "property/property_tag_wire.h"
#include "property/tagged_stream_writer.h"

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
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = swapped ? (3U - index) * 8U : index * 8U;
        out.push_back(static_cast<std::uint8_t>((raw >> shift) & 0xFFU));
    }
}

void append_name(std::vector<std::uint8_t>& out, std::int32_t index, std::int32_t number = 0,
                 bool swapped = false) {
    append_i32(out, index, swapped);
    append_i32(out, number, swapped);
}

void append_guid(std::vector<std::uint8_t>& out, const libuasset::Guid& guid, bool swapped) {
    append_i32(out, static_cast<std::int32_t>(guid.a), swapped);
    append_i32(out, static_cast<std::int32_t>(guid.b), swapped);
    append_i32(out, static_cast<std::int32_t>(guid.c), swapped);
    append_i32(out, static_cast<std::int32_t>(guid.d), swapped);
}

void append_bool32(std::vector<std::uint8_t>& out, bool value, bool swapped = false) {
    append_i32(out, value ? 1 : 0, swapped);
}

void append_type_node(std::vector<std::uint8_t>& out, std::int32_t name, std::int32_t inner_count,
                      bool swapped = false) {
    append_name(out, name, 0, swapped);
    append_i32(out, inner_count, swapped);
}

libuasset::Package make_package(bool swapped, std::int32_t ue4, std::int32_t ue5,
                                const std::vector<const char*>& names) {
    libuasset::Package package;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    package.summary.versions.legacy_file_version = libuasset::kCurrentLegacyFileVersion;
    package.summary.versions.ue4 = ue4;
    package.summary.versions.ue5 = ue5;
    package.names.resize(names.size() + 1U);
    package.names[0].name = libuasset::FString::from_ascii("None");
    for (std::size_t index = 0; index < names.size(); ++index) {
        package.names[index + 1U].name = libuasset::FString::from_ascii(names[index]);
    }
    return package;
}

libuasset::TypeNameNode make_node(libuasset::NameRef name,
                                  std::vector<libuasset::TypeNameNode> children = {}) {
    libuasset::TypeNameNode node;
    node.name = name;
    node.inner_count = static_cast<std::int32_t>(children.size());
    node.children = std::move(children);
    return node;
}

libuasset::PropertyTagEncodingContext context_for(const libuasset::Package& package) {
    return libuasset::PropertyTagEncodingContext{&package, nullptr};
}

void test_shared_predicates() {
    CHECK(libuasset::GTagInt32WireBytes == 4U);
    CHECK(libuasset::GTagNameRefWireBytes == 8U);
    CHECK(libuasset::GTagGuidWireBytes == 16U);
    CHECK(libuasset::GTagByteWireBytes == 1U);
    CHECK(libuasset::GPropertyTypeNodeWireBytes == 12U);
    CHECK(libuasset::GLegacyBoolTrueByte == 1U);

    libuasset::PackageFileVersion versions;
    libuasset::CustomVersionContainer custom;
    versions.ue5 = 1011;
    libuasset::VersionView legacy(versions, custom);
    CHECK(!libuasset::tag_encoding_is_modern(versions));
    CHECK(!libuasset::tag_encoding_is_modern(legacy));
    CHECK(libuasset::tag_class_stream_has_root_control(true, versions));
    CHECK(libuasset::tag_class_stream_has_root_control(true, legacy));
    CHECK(!libuasset::tag_class_stream_has_root_control(false, legacy));
    CHECK(libuasset::legacy_tag_has_extension_block(legacy));
    CHECK(libuasset::legacy_tag_has_property_guid(legacy));

    libuasset::PackageFileVersion before_extension;
    libuasset::CustomVersionContainer before_custom;
    before_extension.ue5 = 1010;
    libuasset::VersionView before_extension_view(before_extension, before_custom);
    CHECK(!libuasset::tag_class_stream_has_root_control(true, before_extension));
    CHECK(!libuasset::tag_class_stream_has_root_control(true, before_extension_view));
    CHECK(!libuasset::legacy_tag_has_extension_block(before_extension_view));

    versions.ue4 = 441;
    versions.ue5 = 1012;
    libuasset::VersionView modern(versions, custom);
    CHECK(libuasset::tag_encoding_is_modern(versions));
    CHECK(libuasset::tag_encoding_is_modern(modern));
    CHECK(!libuasset::tag_class_stream_has_root_control(false, modern));

    CHECK(libuasset::tag_flags_have_array_index(libuasset::GTagFlagHasArrayIndex));
    CHECK(libuasset::tag_flags_have_property_guid(libuasset::GTagFlagHasPropertyGuid));
    CHECK(libuasset::tag_flags_have_extensions(libuasset::GTagFlagHasExtensions));
    CHECK(
        libuasset::tag_flags_have_binary_or_native(libuasset::GTagFlagHasBinaryOrNativeSerialize));
    CHECK(libuasset::tag_flags_have_bool_true(libuasset::GTagFlagBoolTrue));
    CHECK(libuasset::tag_flags_have_skipped_serialize(libuasset::GTagFlagSkippedSerialize));
    CHECK(!libuasset::tag_flags_have_unknown_bits(0x3FU));
    CHECK(libuasset::tag_flags_have_unknown_bits(0x40U));
    CHECK(libuasset::tag_flags_have_unknown_bits(0x80U));

    CHECK(libuasset::extension_mask_is_reserved(0x01U));
    CHECK(!libuasset::extension_mask_is_reserved(0x06U));
    CHECK(libuasset::extension_mask_has_unknown_bits(0x08U));
    CHECK(libuasset::extension_mask_has_unknown_bits(0x80U));
    CHECK(!libuasset::extension_mask_has_unknown_bits(0x06U));
    CHECK(libuasset::extension_mask_is_overridable(0x02U));
    CHECK(libuasset::extension_mask_has_external_objects(0x04U));
    CHECK(libuasset::extension_block_payload_bytes(0x00U) == 0U);
    CHECK(libuasset::extension_block_wire_bytes(0x00U) == 1U);
    CHECK(libuasset::extension_block_payload_bytes(0x02U) == 5U);
    CHECK(libuasset::extension_block_wire_bytes(0x02U) == 6U);
    CHECK(libuasset::extension_block_payload_bytes(0x04U) == 4U);
    CHECK(libuasset::extension_block_wire_bytes(0x04U) == 5U);
    CHECK(libuasset::extension_block_payload_bytes(0x06U) == 9U);
    CHECK(libuasset::extension_block_wire_bytes(0x06U) == 10U);

    CHECK(!libuasset::root_control_mask_has_unknown_bits(0x00U));
    CHECK(!libuasset::root_control_mask_has_unknown_bits(0x02U));
    CHECK(libuasset::root_control_mask_has_unknown_bits(0x01U));
    CHECK(libuasset::root_control_wire_bytes(false) == 1U);
    CHECK(libuasset::root_control_wire_bytes(true) == 2U);
    CHECK(libuasset::modern_tag_tail_wire_bytes(false, false, false, 0x00U) == 5U);
    CHECK(libuasset::modern_tag_tail_wire_bytes(true, false, false, 0x00U) == 9U);
    CHECK(libuasset::modern_tag_tail_wire_bytes(true, true, false, 0x00U) == 25U);
    CHECK(libuasset::modern_tag_tail_wire_bytes(true, true, true, 0x06U) == 35U);
    CHECK(libuasset::overridden_property_operation_is_valid(0U));
    CHECK(libuasset::overridden_property_operation_is_valid(6U));
    CHECK(!libuasset::overridden_property_operation_is_valid(7U));

    CHECK(libuasset::tag_bool_wire_mask(true) == libuasset::GTagFlagBoolTrue);
    CHECK(libuasset::tag_bool_wire_mask(false) == libuasset::GLegacyBoolTrueByte);
    CHECK(libuasset::tag_type_is_bool_property("BoolProperty"));
    CHECK(!libuasset::tag_type_is_bool_property("IntProperty"));
    CHECK(!libuasset::tag_has_value_region(false, true, false));
    CHECK(libuasset::tag_has_value_region(false, false, true));
    CHECK(!libuasset::tag_has_value_region(true, false, true));
    CHECK(libuasset::tag_has_value_region(true, false, false));
    CHECK(!libuasset::tag_has_value_region(true, true, true));
}

void test_legacy_extras_gates() {
    libuasset::PackageFileVersion versions;
    libuasset::CustomVersionContainer custom;
    versions.ue4 = 281;
    versions.ue5 = 1010;
    libuasset::VersionView low(versions, custom);
    const libuasset::LegacyTagExtras low_struct =
        libuasset::legacy_tag_extras_for("StructProperty", low);
    CHECK(low_struct.struct_name && !low_struct.struct_guid);
    const libuasset::LegacyTagExtras low_array =
        libuasset::legacy_tag_extras_for("ArrayProperty", low);
    CHECK(!low_array.inner_type && !low_array.value_type);
    const libuasset::LegacyTagExtras low_map = libuasset::legacy_tag_extras_for("MapProperty", low);
    CHECK(!low_map.inner_type && !low_map.value_type);

    versions.ue4 = 441;
    libuasset::VersionView mid(versions, custom);
    const libuasset::LegacyTagExtras struct_extra =
        libuasset::legacy_tag_extras_for("StructProperty", mid);
    CHECK(struct_extra.struct_name && struct_extra.struct_guid);
    const libuasset::LegacyTagExtras array_extra =
        libuasset::legacy_tag_extras_for("ArrayProperty", mid);
    CHECK(array_extra.inner_type);

    versions.ue4 = 282;
    libuasset::VersionView array_gate(versions, custom);
    CHECK(libuasset::legacy_tag_extras_for("ArrayProperty", array_gate).inner_type);
    CHECK(libuasset::legacy_tag_extras_for("OptionalProperty", array_gate).inner_type);

    versions.ue4 = 508;
    libuasset::VersionView set_map_low(versions, custom);
    CHECK(!libuasset::legacy_tag_extras_for("SetProperty", set_map_low).inner_type);
    versions.ue4 = 509;
    libuasset::VersionView set_map_gate(versions, custom);
    const libuasset::LegacyTagExtras set_extra =
        libuasset::legacy_tag_extras_for("SetProperty", set_map_gate);
    const libuasset::LegacyTagExtras map_extra =
        libuasset::legacy_tag_extras_for("MapProperty", set_map_gate);
    CHECK(set_extra.inner_type && !set_extra.value_type);
    CHECK(map_extra.inner_type && map_extra.value_type);

    const libuasset::LegacyTagExtras bool_extra =
        libuasset::legacy_tag_extras_for("BoolProperty", set_map_gate);
    CHECK(bool_extra.bool_value && !bool_extra.inner_type);
    const libuasset::LegacyTagExtras enum_extra =
        libuasset::legacy_tag_extras_for("EnumProperty", set_map_gate);
    CHECK(enum_extra.enum_name && !enum_extra.value_type);
    const libuasset::LegacyTagExtras byte_extra =
        libuasset::legacy_tag_extras_for("ByteProperty", set_map_gate);
    CHECK(byte_extra.enum_name);

    CHECK(libuasset::legacy_tag_extras_wire_bytes(struct_extra) == 24U);
    CHECK(libuasset::legacy_tag_bool_value_offset(struct_extra) == 24U);
    CHECK(libuasset::legacy_tag_extras_wire_bytes(bool_extra) == 1U);
    CHECK(libuasset::legacy_tag_bool_value_offset(bool_extra) == 0U);
    CHECK(libuasset::legacy_tag_extras_wire_bytes(map_extra) == 16U);
    CHECK(libuasset::legacy_tag_bool_value_offset(map_extra) == 0U);
}

void test_modern_exact_layout_and_parse(bool swapped) {
    const libuasset::Package package = make_package(swapped, 522, 1018, {"Value", "IntProperty"});
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.type_tree = make_node({2, 0});
    tag.has_array_index = true;
    tag.array_index = 5;
    tag.has_property_guid = true;
    tag.property_guid = {1U, 2U, 3U, 4U};
    tag.has_extensions = true;
    tag.extension_mask = 0x06U;
    tag.overridden_property_operation = 2U;
    tag.experimental_overridable_logic = true;
    tag.experimental_external_objects = true;

    std::vector<std::uint8_t> expected;
    append_name(expected, 1, 0, swapped);
    append_type_node(expected, 2, 0, swapped);
    append_i32(expected, 4, swapped);
    expected.push_back(0x07U);
    append_i32(expected, 5, swapped);
    append_guid(expected, tag.property_guid, swapped);
    expected.push_back(0x06U);
    expected.push_back(2U);
    append_bool32(expected, true, swapped);
    append_bool32(expected, true, swapped);

    std::vector<std::uint8_t> header;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(tag, 4U, context_for(package), header);
    CHECK(layout.has_value());
    if (!layout) {
        return;
    }
    CHECK(layout->modern && layout->tag_size == expected.size());
    CHECK(layout->size_field_offset == 20U);
    CHECK(layout->bool_wire_offset == 24U && layout->bool_wire_mask == 0U);
    CHECK(layout->has_value_bytes && header == expected);

    const std::vector<std::uint8_t> value = {0x2A, 0, 0, 0};
    std::vector<std::uint8_t> stream;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> entry =
        libuasset::encode_property_entry(tag, value, context_for(package), stream);
    CHECK(entry.has_value());
    std::vector<std::uint8_t> expected_stream = expected;
    expected_stream.insert(expected_stream.end(), value.begin(), value.end());
    CHECK(stream == expected_stream);
    append_name(stream, 0, 0, swapped);

    libuasset::VersionView versions(package.summary.versions, package.summary.custom_versions);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(stream, false, versions, package.names, limits,
                                                diagnostics, swapped, true);
    CHECK(parsed.has_value() && diagnostics.items().empty());
    if (!parsed) {
        return;
    }
    CHECK(parsed->raw == stream && parsed->consumed_size == stream.size());
    CHECK(parsed->properties.size() == 2U && parsed->properties[1].terminator);
    if (parsed->properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& first = parsed->properties[0];
    CHECK(first.modern && first.root_type_name == "IntProperty");
    CHECK(first.tag_size == expected.size() && first.tag_offset == 0U);
    CHECK(first.size == 4 && first.size_field_offset == 20);
    CHECK(first.flags == 0x07U && first.has_array_index && first.array_index == 5);
    CHECK(first.has_property_guid && first.property_guid == tag.property_guid);
    CHECK(first.has_extensions && first.extension_mask == 0x06U);
    CHECK(first.has_overridable_information && first.overridden_property_operation == 2U);
    CHECK(first.experimental_overridable_logic && first.has_external_objects);
    CHECK(first.experimental_external_objects);
    CHECK(first.has_value_bytes && first.value_offset == expected.size());
    CHECK(first.value_size == 4U && first.bool_wire_mask == 0U);
}

void test_legacy_exact_layout_and_parse(bool swapped) {
    const libuasset::Package package =
        make_package(swapped, 522, 1011, {"Value", "StructProperty", "MyStruct"});
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.legacy_type = {2, 0};
    tag.legacy_struct_name = {3, 0};
    tag.legacy_struct_guid = {5U, 6U, 7U, 8U};
    tag.has_array_index = true;
    tag.array_index = 2;
    tag.has_property_guid = true;
    tag.property_guid = {9U, 10U, 11U, 12U};
    tag.has_extensions = true;
    tag.extension_mask = 0x02U;
    tag.overridden_property_operation = 5U;

    std::vector<std::uint8_t> expected;
    append_name(expected, 1, 0, swapped);
    append_name(expected, 2, 0, swapped);
    append_i32(expected, 4, swapped);
    append_i32(expected, 2, swapped);
    append_name(expected, 3, 0, swapped);
    append_guid(expected, tag.legacy_struct_guid, swapped);
    expected.push_back(1U);
    append_guid(expected, tag.property_guid, swapped);
    expected.push_back(0x02U);
    expected.push_back(5U);
    append_bool32(expected, false, swapped);

    std::vector<std::uint8_t> header;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(tag, 4U, context_for(package), header);
    CHECK(layout.has_value());
    if (!layout) {
        return;
    }
    CHECK(!layout->modern && layout->tag_size == expected.size());
    CHECK(layout->size_field_offset == 16U);
    CHECK(layout->bool_wire_offset == 0U && layout->bool_wire_mask == 0U);
    CHECK(header == expected);

    const std::vector<std::uint8_t> value = {0x11, 0, 0, 0};
    std::vector<std::uint8_t> stream;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> entry =
        libuasset::encode_property_entry(tag, value, context_for(package), stream);
    CHECK(entry.has_value());
    std::vector<std::uint8_t> expected_stream = expected;
    expected_stream.insert(expected_stream.end(), value.begin(), value.end());
    CHECK(stream == expected_stream);
    append_name(stream, 0, 0, swapped);

    libuasset::VersionView versions(package.summary.versions, package.summary.custom_versions);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(stream, false, versions, package.names, limits,
                                                diagnostics, swapped, true);
    CHECK(parsed.has_value() && diagnostics.items().empty());
    if (!parsed || parsed->properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& first = parsed->properties[0];
    CHECK(!first.modern && first.root_type_name == "StructProperty");
    CHECK(first.tag_size == expected.size() && first.size_field_offset == 16);
    CHECK(first.has_legacy_struct_name && (first.legacy_struct_name == libuasset::NameRef{3, 0}));
    CHECK(first.has_legacy_struct_guid && first.legacy_struct_guid == tag.legacy_struct_guid);
    CHECK(first.has_property_guid && first.property_guid == tag.property_guid);
    CHECK(first.has_extensions && first.extension_mask == 0x02U);
    CHECK(first.has_overridable_information && first.overridden_property_operation == 5U);
    CHECK(first.has_value_bytes && first.value_offset == expected.size() && first.value_size == 4U);
}

void test_legacy_bool_wire(bool swapped) {
    const libuasset::Package package = make_package(swapped, 522, 1010, {"Flag", "BoolProperty"});
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.legacy_type = {2, 0};
    tag.bool_true = true;

    std::vector<std::uint8_t> expected;
    append_name(expected, 1, 0, swapped);
    append_name(expected, 2, 0, swapped);
    append_i32(expected, 0, swapped);
    append_i32(expected, 0, swapped);
    expected.push_back(1U);
    expected.push_back(0U);

    std::vector<std::uint8_t> header;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_tag(tag, 0U, context_for(package), header);
    CHECK(layout.has_value());
    if (!layout) {
        return;
    }
    CHECK(!layout->has_value_bytes && header == expected);
    CHECK(layout->bool_wire_offset == 24U && layout->bool_wire_mask == 1U);

    std::vector<std::uint8_t> stream = header;
    append_name(stream, 0, 0, swapped);
    libuasset::VersionView versions(package.summary.versions, package.summary.custom_versions);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(stream, false, versions, package.names, limits,
                                                diagnostics, swapped, true);
    CHECK(parsed.has_value() && diagnostics.items().empty());
    if (!parsed || parsed->properties.size() != 2U) {
        return;
    }
    const libuasset::TaggedPropertyTag& first = parsed->properties[0];
    CHECK(first.root_type_name == "BoolProperty" && first.has_legacy_bool_value);
    CHECK(first.legacy_bool_value && first.bool_true);
    CHECK(!first.has_value_bytes && first.bool_wire_offset == 24U);
    CHECK(first.bool_wire_mask == 1U);
}

void test_unknown_flags_and_extension_errors() {
    const libuasset::Package package = make_package(false, 522, 1018, {"Value", "IntProperty"});
    libuasset::VersionView versions(package.summary.versions, package.summary.custom_versions);
    libuasset::ParseLimits limits;

    std::vector<std::uint8_t> raw;
    append_name(raw, 1);
    append_type_node(raw, 2, 0);
    append_i32(raw, 0);
    raw.push_back(0x40U);
    append_name(raw, 0);
    libuasset::Diagnostics diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(raw, false, versions, package.names, limits,
                                                diagnostics, false, true);
    CHECK(parsed.has_value());
    if (parsed && parsed->properties.size() == 2U) {
        CHECK(parsed->properties[0].has_unknown_flags && parsed->properties[0].flags == 0x40U);
        CHECK(diagnostics.items().size() == 1U);
        if (diagnostics.items().size() == 1U) {
            const libuasset::Diagnostic& warning = diagnostics.items()[0];
            CHECK(warning.severity == libuasset::Severity::warning);
            CHECK(warning.section == "property-tag" && warning.has_offset && warning.offset == 0U);
            CHECK(warning.message == "Property tag has unknown flag bits 0x64");
        }
    }

    libuasset::PropertyTagDescriptor unknown_flags;
    unknown_flags.name = {1, 0};
    unknown_flags.type_tree = make_node({2, 0});
    unknown_flags.flags = 0x40U;
    std::vector<std::uint8_t> out;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> refused_flags =
        libuasset::encode_property_tag(unknown_flags, 0U, context_for(package), out);
    CHECK(!refused_flags);
    if (!refused_flags) {
        CHECK(refused_flags.error().category == libuasset::ErrorCategory::invalid_argument);
        CHECK(refused_flags.error().message == "Unknown modern property tag flag bits are refused");
    }

    libuasset::PropertyTagDescriptor reserved;
    reserved.name = {1, 0};
    reserved.type_tree = make_node({2, 0});
    reserved.has_extensions = true;
    reserved.extension_mask = 0x01U;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> refused_reserved =
        libuasset::encode_property_tag(reserved, 0U, context_for(package), out);
    CHECK(!refused_reserved &&
          refused_reserved.error().category == libuasset::ErrorCategory::invalid_argument);
    if (!refused_reserved) {
        CHECK(refused_reserved.error().message == "Property extension mask bit 0 is reserved");
    }
    reserved.extension_mask = 0x08U;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> refused_unknown =
        libuasset::encode_property_tag(reserved, 0U, context_for(package), out);
    CHECK(!refused_unknown &&
          refused_unknown.error().category == libuasset::ErrorCategory::invalid_argument);
    if (!refused_unknown) {
        CHECK(refused_unknown.error().message == "Property extension mask has unknown bits");
    }

    std::vector<std::uint8_t> bad_extension;
    append_name(bad_extension, 1);
    append_type_node(bad_extension, 2, 0);
    append_i32(bad_extension, 0);
    bad_extension.push_back(0x04U);
    bad_extension.push_back(0x01U);
    append_name(bad_extension, 0);
    libuasset::Diagnostics extension_diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> rejected_extension =
        libuasset::parse_tagged_property_stream(bad_extension, false, versions, package.names,
                                                limits, extension_diagnostics, false, true);
    CHECK(!rejected_extension);
    if (!rejected_extension) {
        const libuasset::Error& error = rejected_extension.error();
        CHECK(error.category == libuasset::ErrorCategory::malformed_property);
        CHECK(error.section == "property-extensions");
        CHECK(error.has_offset && error.offset == 25U);
        CHECK(error.message ==
              "Property extension mask bit 0 is reserved and has unknown payload length");
    }

    std::vector<std::uint8_t> bad_root_control = {0x01U};
    append_name(bad_root_control, 0);
    libuasset::Diagnostics root_diagnostics;
    const libuasset::ValueResult<libuasset::TaggedPropertyStream> rejected_root =
        libuasset::parse_tagged_property_stream(bad_root_control, true, versions, package.names,
                                                limits, root_diagnostics, false, true);
    CHECK(!rejected_root);
    if (!rejected_root) {
        const libuasset::Error& error = rejected_root.error();
        CHECK(error.category == libuasset::ErrorCategory::malformed_property);
        CHECK(error.section == "property-stream");
        CHECK(error.has_offset && error.offset == 0U);
        CHECK(error.message == "Root class-control mask contains unknown extension bits");
    }
}

} // namespace

int main() {
    test_shared_predicates();
    test_legacy_extras_gates();
    test_modern_exact_layout_and_parse(false);
    test_modern_exact_layout_and_parse(true);
    test_legacy_exact_layout_and_parse(false);
    test_legacy_exact_layout_and_parse(true);
    test_legacy_bool_wire(false);
    test_legacy_bool_wire(true);
    test_unknown_flags_and_extension_errors();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.property.property_tag_wire\n";
        return 0;
    }
    std::cerr << GFailures << " property tag wire check(s) failed\n";
    return 1;
}
