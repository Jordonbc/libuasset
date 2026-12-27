// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/name_types.h>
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

void test_root_control_and_extensions() {
    const libuasset::Package package = make_package(false, 522, 1018, {"Value", "IntProperty"});
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.type_tree = node({2, 0}, {});
    tag.has_extensions = true;
    tag.extension_mask = 0x06U;
    tag.overridden_property_operation = 3U;
    tag.experimental_overridable_logic = true;
    tag.experimental_external_objects = true;
    const std::vector<std::uint8_t> value = {0x2A, 0x00, 0x00, 0x00};
    std::vector<std::uint8_t> encoded_entry;
    const libuasset::ValueResult<libuasset::PropertyTagLayout> layout =
        libuasset::encode_property_entry(tag, value, context, encoded_entry);
    CHECK(layout.has_value() && encoded_entry.size() == 35U + value.size());
    if (!layout) {
        return;
    }
    CHECK(encoded_entry[24] == 0x04U && encoded_entry[25] == 0x06U && encoded_entry[26] == 0x03U &&
          encoded_entry[27] == 0x01U && encoded_entry[31] == 0x01U);
    libuasset::TaggedStreamInput input;
    input.class_stream = true;
    input.root_control.has_overridden_operation = true;
    input.root_control.overridden_property_operation = 4U;
    libuasset::PropertyEntryInput item;
    item.tag = tag;
    item.value = value;
    input.entries.push_back(item);
    const libuasset::ValueResult<std::vector<std::uint8_t>> stream =
        libuasset::encode_tagged_stream(input, context);
    CHECK(stream.has_value() && stream->size() == 2U + encoded_entry.size() + 8U);
    if (stream && stream->size() >= 2U + encoded_entry.size()) {
        CHECK((*stream)[0] == 0x02U && (*stream)[1] == 0x04U);
        CHECK(std::equal(encoded_entry.begin(), encoded_entry.end(), stream->begin() + 2));
    }
    // The strict reconstruction proof refuses active experimental override/external flags.
    libuasset::TaggedPropertyTag parsed_tag;
    parsed_tag.root_type_name = "IntProperty";
    parsed_tag.has_value_bytes = true;
    parsed_tag.has_binary_or_native_serialize = false;
    parsed_tag.has_extensions = true;
    parsed_tag.extension_mask = 0x06U;
    parsed_tag.has_overridable_information = true;
    parsed_tag.experimental_overridable_logic = true;
    CHECK(!libuasset::prove_reconstructable_tagged_value(package, parsed_tag, value).has_value());

    // A legacy UE5-1011 unconditional zero-mask extension block is empty framing:
    // the canonical value can be proved, while any real mask/payload stays refused
    // during relocation unless accurately preserved (24 §4.4).
    libuasset::TaggedPropertyTag parsed_plain;
    parsed_plain.root_type_name = "IntProperty";
    parsed_plain.has_value_bytes = true;
    parsed_plain.has_extensions = true;
    parsed_plain.extension_mask = 0x00U;
    CHECK(libuasset::prove_reconstructable_tagged_value(package, parsed_plain, value).has_value());
    parsed_plain.modern = true;
    CHECK(!libuasset::prove_reconstructable_tagged_value(package, parsed_plain, value).has_value());
}

void test_c_abi_legacy_tag_encoding() {
    for (const bool swapped : {false, true}) {
        uasset_package* package = uasset_package_create(nullptr);
        CHECK(package != nullptr);
        if (package == nullptr) {
            continue;
        }
        uint32_t index = 0U;
        CHECK(uasset_package_add_name(package, "Value", &index, nullptr) == UASSET_OK &&
              index == 1U);
        CHECK(uasset_package_add_name(package, "IntProperty", &index, nullptr) == UASSET_OK &&
              index == 2U);
        package->package.summary.versions.ue4 = 522;
        package->package.summary.versions.ue5 = 1010;
        package->package.byte_swapped = swapped;
        package->package.summary.byte_swapped = swapped;
        uasset_property_tag_desc descriptor{};
        descriptor.struct_size = sizeof descriptor;
        descriptor.name = uasset_name_ref{1, 0};
        descriptor.legacy_type = uasset_name_ref{2, 0};
        descriptor.has_array_index = 1U;
        descriptor.array_index = 1;
        std::vector<std::uint8_t> expected;
        append_i32(expected, 1, swapped);
        append_i32(expected, 0, swapped);
        append_i32(expected, 2, swapped);
        append_i32(expected, 0, swapped);
        append_i32(expected, 4, swapped);
        append_i32(expected, 1, swapped);
        expected.push_back(0U);
        std::uint8_t* encoded = nullptr;
        size_t size = 0U;
        CHECK(uasset_package_encode_property_tag(package, &descriptor, 4U, &encoded, &size,
                                                 nullptr) == UASSET_OK &&
              size == expected.size() && encoded != nullptr &&
              std::equal(expected.begin(), expected.end(), encoded));
        uasset_buffer_release(encoded);
        encoded = nullptr;
        size = 0U;

        descriptor.has_extensions = 1U;
        descriptor.extension_mask = 0U;
        CHECK(uasset_package_encode_property_tag(package, &descriptor, 4U, &encoded, &size,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        package->package.summary.versions.ue5 = 1011;
        CHECK(uasset_package_encode_property_tag(package, &descriptor, 4U, &encoded, &size,
                                                 nullptr) == UASSET_OK &&
              size == expected.size() + 1U && encoded != nullptr && encoded[size - 1U] == 0U);
        uasset_buffer_release(encoded);
        encoded = nullptr;
        size = 0U;

        descriptor.has_extensions = 0U;
        descriptor.extension_mask = 0U;
        descriptor.skipped_serialize = 1U;
        CHECK(uasset_package_encode_property_tag(package, &descriptor, 4U, &encoded, &size,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        descriptor.skipped_serialize = 0U;
        descriptor.binary_or_native_serialize = 1U;
        CHECK(uasset_package_encode_property_tag(package, &descriptor, 4U, &encoded, &size,
                                                 nullptr) == UASSET_ERROR_INVALID_ARGUMENT);
        uasset_package_release(package);
    }
}

void test_legacy_stream_editing() {
    const libuasset::Package package = make_package(false, 522, 1010, {"Value", "IntProperty"});
    libuasset::VersionView versions(package.summary.versions, package.summary.custom_versions);
    libuasset::PropertyTagEncodingContext context = context_for(package);
    libuasset::PropertyTagDescriptor tag;
    tag.name = {1, 0};
    tag.legacy_type = {2, 0};
    tag.has_array_index = true;
    std::vector<std::uint8_t> raw;
    const std::vector<std::uint8_t> original_value = {0x07, 0x00, 0x00, 0x00};
    CHECK(libuasset::encode_property_entry(tag, original_value, context, raw).has_value());
    append_name(raw, 0);
    libuasset::ParseLimits limits;
    libuasset::Diagnostics diagnostics;
    libuasset::ValueResult<libuasset::TaggedPropertyStream> parsed =
        libuasset::parse_tagged_property_stream(raw, false, versions, package.names, limits,
                                                diagnostics, false, true);
    CHECK(parsed.has_value() && parsed->properties.size() == 2U && !parsed->properties[0].modern);
    if (!parsed) {
        return;
    }
    const std::vector<std::uint8_t> new_value = {0x01, 0x00, 0x00, 0x00};
    const libuasset::ValueResult<std::vector<std::uint8_t>> replaced =
        libuasset::replace_tagged_property_entry(*parsed, 0U, tag, new_value, context);
    CHECK(replaced.has_value());
    if (replaced) {
        std::vector<std::uint8_t> expected;
        CHECK(libuasset::encode_property_entry(tag, new_value, context, expected).has_value());
        append_name(expected, 0);
        CHECK(*replaced == expected && replaced->size() == raw.size());
    }
    const libuasset::ValueResult<std::vector<std::uint8_t>> removed =
        libuasset::remove_tagged_property_entry(*parsed, 0U);
    CHECK(removed.has_value() && removed->size() == 8U && (*removed)[0] == 0U);
}

std::pair<std::vector<std::uint8_t>, std::size_t>
build_legacy_export_payload(bool swapped, const std::vector<std::uint8_t>& first_entry,
                            const std::vector<std::uint8_t>& appended_entry,
                            bool include_appended) {
    libuasset::BinaryWriter terminator(swapped);
    terminator.write_name_ref(libuasset::NameRef{0, 0});
    std::vector<std::uint8_t> payload;
    payload.push_back(0U); // Legacy UE5 1011 root control mask.
    payload.insert(payload.end(), first_entry.begin(), first_entry.end());
    if (include_appended) {
        payload.insert(payload.end(), appended_entry.begin(), appended_entry.end());
    }
    payload.insert(payload.end(), terminator.bytes().begin(), terminator.bytes().end());
    const std::size_t script_end = payload.size();
    libuasset::BinaryWriter lazy_marker(swapped);
    lazy_marker.write_bool32(false);
    payload.insert(payload.end(), lazy_marker.bytes().begin(), lazy_marker.bytes().end());
    return {std::move(payload), script_end};
}

void test_legacy_zero_mask_extension_relocation_proof() {
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_package(
            swapped, 522, 1011,
            {"Value", "IntProperty", "Package", "Class", "Object", "/Script/CoreUObject"});
        libuasset::ImportEntry package_import;
        package_import.class_package = {6, 0};
        package_import.class_name = {3, 0};
        package_import.object_name = {6, 0};
        package.imports.entries().push_back(package_import);
        libuasset::ImportEntry object_class;
        object_class.class_package = {6, 0};
        object_class.class_name = {4, 0};
        object_class.object_name = {5, 0};
        object_class.outer_index = -1;
        package.imports.entries().push_back(object_class);

        libuasset::PropertyTagDescriptor first;
        first.name = {1, 0};
        first.legacy_type = {2, 0};
        first.has_extensions = true;
        first.extension_mask = 0U;
        libuasset::PropertyTagDescriptor appended = first;
        const libuasset::PropertyTagEncodingContext context = context_for(package);
        const std::vector<std::uint8_t> int_value = {0x2A, 0, 0, 0};
        const std::vector<std::uint8_t> next_value = {0x7B, 0, 0, 0};
        std::vector<std::uint8_t> first_entry;
        std::vector<std::uint8_t> appended_entry;
        CHECK(libuasset::encode_property_entry(first, int_value, context, first_entry).has_value());
        CHECK(libuasset::encode_property_entry(appended, next_value, context, appended_entry)
                  .has_value());
        if (first_entry.empty() || appended_entry.empty()) {
            continue;
        }

        libuasset::ExportEntry entry;
        entry.class_index = -2;
        entry.object_name = {5, 0};
        entry.has_script_offsets = true;
        entry.script_serialization_start_offset = 0;
        const std::pair<std::vector<std::uint8_t>, std::size_t> initial =
            build_legacy_export_payload(swapped, first_entry, appended_entry, false);
        entry.script_serialization_end_offset = static_cast<std::int64_t>(initial.second);
        const libuasset::Status initial_proof =
            libuasset::prove_offset_independent_uobject(package, entry, initial.first);
        if (!initial_proof) {
            std::cerr << "proof: " << initial_proof.error().message
                      << " section=" << initial_proof.error().section << "\n";
        }
        CHECK(initial_proof.has_value());
        const std::pair<std::vector<std::uint8_t>, std::size_t> relocated =
            build_legacy_export_payload(swapped, first_entry, appended_entry, true);
        entry.script_serialization_end_offset = static_cast<std::int64_t>(relocated.second);
        CHECK(libuasset::prove_offset_independent_uobject(package, entry, relocated.first)
                  .has_value());

        first.extension_mask = 0x02U;
        first.overridden_property_operation = 1U;
        std::vector<std::uint8_t> extended_entry;
        CHECK(libuasset::encode_property_entry(first, int_value, context, extended_entry)
                  .has_value());
        libuasset::BinaryWriter terminator(swapped);
        terminator.write_name_ref(libuasset::NameRef{0, 0});
        std::vector<std::uint8_t> extended_payload;
        extended_payload.push_back(0U);
        extended_payload.insert(extended_payload.end(), extended_entry.begin(),
                                extended_entry.end());
        extended_payload.insert(extended_payload.end(), terminator.bytes().begin(),
                                terminator.bytes().end());
        const std::size_t extended_script_end = extended_payload.size();
        libuasset::BinaryWriter extended_lazy(swapped);
        extended_lazy.write_bool32(false);
        extended_payload.insert(extended_payload.end(), extended_lazy.bytes().begin(),
                                extended_lazy.bytes().end());
        entry.script_serialization_end_offset = static_cast<std::int64_t>(extended_script_end);
        CHECK(!libuasset::prove_offset_independent_uobject(package, entry, extended_payload)
                   .has_value());
    }
}

} // namespace

int main() {
    test_root_control_and_extensions();
    test_c_abi_legacy_tag_encoding();
    test_legacy_stream_editing();
    test_legacy_zero_mask_extension_relocation_proof();
    if (GFailures == 0) {
        std::cout << "[PASS] unit.tagged_stream_extension\n";
        return 0;
    }
    std::cerr << GFailures << " tagged stream extension check(s) failed\n";
    return 1;
}
