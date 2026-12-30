// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_table.h>
#include <libuasset/advanced/package/object_tables.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/common/c_api_internal.h"
#include "format/binary_io.h"
#include "package/package_lookup.h"
#include "property/delegate_codec.h"
#include "property/ftext_encode_internal.h"
#include "property/object_property_frame.h"
#include "property/object_values.h"
#include "property/property_mutation.h"
#include "property/property_mutation_internal.h"
#include "property/property_values.h"
#include "property/tagged_stream_constants.h"
#include "property/tagged_stream_writer.h"

namespace {

using libuasset::BinaryReader;
using libuasset::BinaryWriter;
using libuasset::Diagnostics;
using libuasset::encode_property_entry;
using libuasset::FString;
using libuasset::GTagFlagBoolTrue;
using libuasset::GTagFlagHasArrayIndex;
using libuasset::GTagFlagHasBinaryOrNativeSerialize;
using libuasset::GTagFlagHasPropertyGuid;
using libuasset::NameRef;
using libuasset::ObjectPropertySnapshot;
using libuasset::parse_tagged_property_stream;
using libuasset::PropertyEditOperation;
using libuasset::PropertyMutation;
using libuasset::PropertyMutationValue;
using libuasset::PropertyMutationValueKind;
using libuasset::PropertyPath;
using libuasset::PropertyPathSegment;
using libuasset::PropertyTagDescriptor;
using libuasset::PropertyTagEncodingContext;
using libuasset::PropertyTagLayout;
using libuasset::Status;
using libuasset::TaggedPropertyStream;
using libuasset::TaggedPropertyTag;
using libuasset::TypeNameNode;
using libuasset::ValueResult;
using libuasset::VersionView;
using libuasset::delegate_detail::DelegateEncodeSpec;
using libuasset::delegate_detail::DelegateErrorContext;
using libuasset::delegate_detail::encode_delegate_record;
using libuasset::ftext_encode_detail::EncodeDesc;
using libuasset::ftext_encode_detail::Gate;
using libuasset::ftext_encode_detail::GHistoryBase;
using libuasset::ftext_encode_detail::write_text_record;

using Bytes = std::vector<std::uint8_t>;
using Handle = std::unique_ptr<uasset_package, decltype(&uasset_package_release)>;

int GFailures = 0;

void verify(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++GFailures;
    }
}

#define CHECK(condition) verify(static_cast<bool>(condition), #condition, __LINE__)

enum Name : std::int32_t {
    kNone = 0,
    kCore,
    kPackage,
    kClass,
    kObject,
    kAsset,
    kIntProperty,
    kBoolProperty,
    kStrProperty,
    kNameProperty,
    kStructProperty,
    kFloatProperty,
    kArrayProperty,
    kSetProperty,
    kMapProperty,
    kOptionalProperty,
    kByteProperty,
    kEnumProperty,
    kObjectProperty,
    kTextProperty,
    kFieldPathProperty,
    kDelegateProperty,
    kLazyObjectProperty,
    kUtf8StrProperty,
    kOuter,
    kInner,
    kLabel,
    kFlag,
    kCount,
    kNumbers,
    kOpt,
    kMapValue,
    kPlainByte,
    kEnumName,
    kEnumPath,
    kTarget,
    kOther,
    kMunich,
    kExtra,
    kVector3f,
};

constexpr const char* kNames[] = {"None",
                                  "/Script/CoreUObject",
                                  "Package",
                                  "Class",
                                  "Object",
                                  "Asset",
                                  "IntProperty",
                                  "BoolProperty",
                                  "StrProperty",
                                  "NameProperty",
                                  "StructProperty",
                                  "FloatProperty",
                                  "ArrayProperty",
                                  "SetProperty",
                                  "MapProperty",
                                  "OptionalProperty",
                                  "ByteProperty",
                                  "EnumProperty",
                                  "ObjectProperty",
                                  "TextProperty",
                                  "FieldPathProperty",
                                  "DelegateProperty",
                                  "LazyObjectProperty",
                                  "Utf8StrProperty",
                                  "Outer",
                                  "Inner",
                                  "Label",
                                  "Flag",
                                  "Count",
                                  "Numbers",
                                  "Opt",
                                  "MapValue",
                                  "PlainByte",
                                  "EnumName",
                                  "EnumPath",
                                  "Target",
                                  "Other",
                                  "Munich",
                                  "Extra",
                                  "Vector3f"};

Handle make_package(bool swapped, const Bytes& payload, std::size_t script_end) {
    Handle package(uasset_package_create(nullptr), uasset_package_release);
    if (!package) {
        return package;
    }
    package->package.byte_swapped = swapped;
    package->package.summary.byte_swapped = swapped;
    std::uint32_t index = 0;
    for (const char* name : kNames) {
        CHECK(uasset_package_add_name(package.get(), name, &index, nullptr) == UASSET_OK);
    }
    uasset_import_info import{};
    import.class_package.index = kCore;
    import.class_name.index = kPackage;
    import.object_name.index = kCore;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    import.class_name.index = kClass;
    import.outer_index = -1;
    import.object_name.index = kObject;
    CHECK(uasset_package_add_import(package.get(), &import, &index, nullptr) == UASSET_OK);
    uasset_export_info item{};
    item.class_index = -2;
    item.object_name.index = kAsset;
    item.first_export_dependency = -1;
    item.script_serialization_end_offset = static_cast<std::int64_t>(script_end);
    CHECK(uasset_package_add_export(package.get(), &item, payload.data(), payload.size(), &index,
                                    nullptr) == UASSET_OK);
    return package;
}

void name_ref(BinaryWriter& writer, Name name) {
    writer.write_name_ref(NameRef{static_cast<std::int32_t>(name), 0});
}

struct TypeNode {
    Name name;
    std::vector<TypeNode> children;
};

void emit_type(BinaryWriter& writer, const TypeNode& node) {
    name_ref(writer, node.name);
    writer.write_i32(static_cast<std::int32_t>(node.children.size()));
    for (const TypeNode& child : node.children) {
        emit_type(writer, child);
    }
}

void entry(BinaryWriter& writer, Name name, const TypeNode& type, const Bytes& value,
           std::uint8_t extra_flags = 0U, std::optional<std::int32_t> array_index = std::nullopt,
           std::optional<std::array<std::uint32_t, 4>> guid = std::nullopt) {
    name_ref(writer, name);
    emit_type(writer, type);
    writer.write_i32(static_cast<std::int32_t>(value.size()));
    std::uint8_t flags = extra_flags;
    if (array_index.has_value()) {
        flags |= GTagFlagHasArrayIndex;
    }
    if (guid.has_value()) {
        flags |= GTagFlagHasPropertyGuid;
    }
    writer.write_u8(flags);
    if (array_index.has_value()) {
        writer.write_i32(*array_index);
    }
    if (guid.has_value()) {
        writer.write_guid(libuasset::Guid{(*guid)[0], (*guid)[1], (*guid)[2], (*guid)[3]});
    }
    writer.write_bytes(value);
}

void terminator(BinaryWriter& writer) {
    writer.write_name_ref(NameRef{static_cast<std::int32_t>(kNone), 0});
}

TypeNode leaf(Name type) {
    return TypeNode{type, {}};
}

Bytes word_bytes(std::uint32_t value, bool swapped) {
    BinaryWriter writer(swapped);
    writer.write_u32(value);
    return writer.take_bytes();
}

Bytes int_bytes(std::int32_t value, bool swapped) {
    BinaryWriter writer(swapped);
    writer.write_i32(value);
    return writer.take_bytes();
}

Bytes fname_bytes(Name name, bool swapped) {
    BinaryWriter writer(swapped);
    writer.write_name_ref(NameRef{static_cast<std::int32_t>(name), 0});
    return writer.take_bytes();
}

Bytes float_word(float value, bool swapped) {
    std::uint32_t bits = 0U;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    return word_bytes(bits, swapped);
}

Bytes fstring_bytes(std::string_view text, bool swapped) {
    BinaryWriter writer(swapped);
    writer.write_i32(static_cast<std::int32_t>(text.size() + 1U));
    writer.write_bytes(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    writer.write_u8(0U);
    return writer.take_bytes();
}

PropertyPath fields(std::initializer_list<std::string_view> names) {
    PropertyPath path;
    for (std::string_view name : names) {
        PropertyPathSegment segment;
        segment.kind = PropertyPathSegment::Kind::field;
        segment.name = std::string(name);
        path.push_back(std::move(segment));
    }
    return path;
}

PropertyPath container(PropertyPath path, PropertyPathSegment::Kind kind, std::uint32_t index) {
    PropertyPathSegment segment;
    segment.kind = kind;
    segment.index = index;
    path.push_back(segment);
    return path;
}

PropertyMutationValue int_value(std::int64_t value) {
    PropertyMutationValue out;
    out.kind = PropertyMutationValueKind::signed_integer;
    out.signed_integer = value;
    return out;
}

PropertyMutationValue uint_value(std::uint64_t value) {
    PropertyMutationValue out;
    out.kind = PropertyMutationValueKind::unsigned_integer;
    out.unsigned_integer = value;
    return out;
}

PropertyMutationValue string_value(std::string text, PropertyMutationValueKind kind) {
    PropertyMutationValue out;
    out.kind = kind;
    out.text = std::move(text);
    return out;
}

PropertyMutationValue name_value(std::string text, PropertyMutationValueKind kind) {
    PropertyMutationValue out;
    out.kind = kind;
    out.text = std::move(text);
    return out;
}

PropertyMutationValue reference_value(std::string text, bool is_null = false) {
    PropertyMutationValue out;
    out.kind = PropertyMutationValueKind::reference;
    out.text = std::move(text);
    out.reference_is_null = is_null;
    return out;
}

PropertyTagDescriptor descriptor(Name name, TypeNode type, std::int32_t array_index = 0) {
    PropertyTagDescriptor out{};
    out.name = NameRef{static_cast<std::int32_t>(name), 0};
    out.type_tree = TypeNameNode{NameRef{static_cast<std::int32_t>(type.name), 0},
                                 static_cast<std::int32_t>(type.children.size()),
                                 {},
                                 {}};
    for (const TypeNode& child : type.children) {
        out.type_tree.children.push_back(
            TypeNameNode{NameRef{static_cast<std::int32_t>(child.name), 0},
                         static_cast<std::int32_t>(child.children.size()),
                         {},
                         {}});
    }
    if (array_index != 0) {
        out.has_array_index = true;
        out.array_index = array_index;
    }
    return out;
}

Bytes inner_body(bool swapped, std::int32_t value, std::string_view label, bool flag = true) {
    BinaryWriter writer(swapped);
    // BoolProperty stores its value in the tag bool flag.
    name_ref(writer, kFlag);
    emit_type(writer, leaf(kBoolProperty));
    writer.write_i32(0);
    writer.write_u8(flag ? GTagFlagBoolTrue : 0U);
    entry(writer, kLabel, leaf(kStrProperty), fstring_bytes(label, swapped));
    entry(writer, kCount, leaf(kIntProperty), int_bytes(value, swapped));
    terminator(writer);
    return writer.take_bytes();
}

Bytes fixture_stream(bool swapped, std::int32_t inner_value, std::string_view label,
                     std::optional<std::int32_t> optional_value = std::nullopt,
                     std::optional<std::int32_t> top_count = std::nullopt) {
    BinaryWriter writer(swapped);
    entry(writer, kOuter, TypeNode{kStructProperty, {leaf(kStructProperty)}},
          inner_body(swapped, inner_value, label));
    if (top_count.has_value()) {
        entry(writer, kCount, leaf(kIntProperty), int_bytes(*top_count, swapped));
    }
    {
        BinaryWriter array(swapped);
        array.write_i32(2);
        array.write_i32(10);
        array.write_i32(20);
        entry(writer, kNumbers, TypeNode{kArrayProperty, {leaf(kIntProperty)}}, array.take_bytes());
    }
    {
        BinaryWriter map(swapped);
        map.write_i32(1); // one removal key
        map.write_i32(99);
        map.write_i32(1); // one entry
        map.write_i32(7);
        map.write_i32(8);
        entry(writer, kMapValue, TypeNode{kMapProperty, {leaf(kIntProperty), leaf(kIntProperty)}},
              map.take_bytes());
    }
    {
        BinaryWriter option(swapped);
        option.write_i32(optional_value.has_value() ? 1 : 0);
        if (optional_value.has_value()) {
            option.write_i32(*optional_value);
        }
        entry(writer, kOpt, TypeNode{kOptionalProperty, {leaf(kIntProperty)}}, option.take_bytes());
    }
    entry(writer, kPlainByte, leaf(kByteProperty), Bytes{5U});
    entry(writer, kEnumName, TypeNode{kByteProperty, {leaf(kEnumPath)}},
          fname_bytes(kMunich, swapped));
    terminator(writer);
    return writer.take_bytes();
}

const TaggedPropertyTag& find_tag(const TaggedPropertyStream& stream, Name name) {
    for (const TaggedPropertyTag& tag : stream.properties) {
        if (!tag.terminator && tag.name.index == static_cast<std::int32_t>(name)) {
            return tag;
        }
    }
    return stream.properties.back();
}

ValueResult<TaggedPropertyStream> parse(const Bytes& bytes, bool swapped, const Handle& package) {
    const libuasset::VersionView versions(package->package.summary.versions,
                                          package->package.summary.custom_versions);
    libuasset::Diagnostics diagnostics;
    return parse_tagged_property_stream(bytes, false, versions, package->package.names,
                                        package->package.limits, diagnostics, swapped, true);
}

int field_int(const Handle& package, const TaggedPropertyStream& stream, Name name) {
    const TaggedPropertyTag& tag = find_tag(stream, name);
    if (tag.terminator || !tag.has_value_bytes) {
        return -9999;
    }
    libuasset::BinaryReader reader(
        std::span<const std::uint8_t>(stream.raw.data() + tag.value_offset,
                                      static_cast<std::size_t>(tag.value_size)),
        package->package.byte_swapped);
    std::int32_t value = 0;
    if (!reader.read_i32(value)) {
        return -9998;
    }
    return value;
}

void expect_mutation_ok(const Handle& package, const Bytes& stream, const PropertyPath& path,
                        PropertyMutation mutation, const Bytes& expected) {
    const ValueResult<std::vector<std::uint8_t>> edited =
        edit_tagged_stream_with_path(package->package, stream, path, mutation);
    if (!edited) {
        std::cerr << "mutation error: " << edited.error().message << '\n';
    }
    CHECK(edited.has_value());
    if (edited.has_value()) {
        if (*edited != expected) {
            std::cerr << "mismatch got=" << edited->size() << " want=" << expected.size()
                      << " src=" << stream.size() << '\n';
            std::size_t at = 0;
            while (at < edited->size() && at < expected.size() && (*edited)[at] == expected[at]) {
                ++at;
            }
            std::cerr << " first diff at " << at << '\n';
        }
        CHECK(*edited == expected);
    }
}

void test_leaf_and_struct_mutations() {
    for (const bool swapped : {false, true}) {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        // Top-level insert of IntProperty.
        PropertyMutation insert;
        insert.path = fields({"Count"});
        insert.operation = PropertyEditOperation::insert;
        insert.field_descriptor = descriptor(kCount, leaf(kIntProperty));
        insert.value = int_value(41);
        {
            BinaryWriter writer(swapped);
            entry(writer, kOuter, TypeNode{kStructProperty, {leaf(kStructProperty)}},
                  inner_body(swapped, 5, "abc"));
            BinaryWriter array(swapped);
            array.write_i32(2);
            array.write_i32(10);
            array.write_i32(20);
            entry(writer, kNumbers, TypeNode{kArrayProperty, {leaf(kIntProperty)}},
                  array.take_bytes());
            BinaryWriter map(swapped);
            map.write_i32(1);
            map.write_i32(99);
            map.write_i32(1);
            map.write_i32(7);
            map.write_i32(8);
            entry(writer, kMapValue,
                  TypeNode{kMapProperty, {leaf(kIntProperty), leaf(kIntProperty)}},
                  map.take_bytes());
            BinaryWriter option(swapped);
            option.write_i32(0);
            entry(writer, kOpt, TypeNode{kOptionalProperty, {leaf(kIntProperty)}},
                  option.take_bytes());
            entry(writer, kPlainByte, leaf(kByteProperty), Bytes{5U});
            entry(writer, kEnumName, TypeNode{kByteProperty, {leaf(kEnumPath)}},
                  fname_bytes(kMunich, swapped));
            entry(writer, kCount, leaf(kIntProperty), int_bytes(41, swapped));
            terminator(writer);
            expect_mutation_ok(package, stream, insert.path, insert, writer.take_bytes());
        }
        // Replace nested struct leaf.
        {
            PropertyMutation replace;
            replace.path = fields({"Outer", "Count"});
            replace.value = int_value(42);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, replace.path, replace);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& outer = find_tag(*parsed, kOuter);
                    CHECK(outer.has_value_bytes && outer.value_size > 0U);
                    // Outer body holds nested Count = 42.
                    const std::span<const std::uint8_t> inner(
                        edited->data() + outer.value_offset,
                        static_cast<std::size_t>(outer.value_size));
                    Diagnostics diagnostics;
                    const VersionView versions(package->package.summary.versions,
                                               package->package.summary.custom_versions);
                    ValueResult<TaggedPropertyStream> nested = parse_tagged_property_stream(
                        inner, false, versions, package->package.names, package->package.limits,
                        diagnostics, swapped, true);
                    CHECK(nested.has_value());
                    if (nested.has_value()) {
                        CHECK(field_int(package, *nested, kCount) == 42);
                        CHECK(nested->properties[1].size == 8); // Label unchanged length
                    }
                }
            }
        }
        // Variable-length nested FString replacement shifts nested Size and outer Size.
        {
            PropertyMutation replace;
            replace.path = fields({"Outer", "Label"});
            replace.value = string_value("a much longer label", PropertyMutationValueKind::string);
            ValueResult<TaggedPropertyStream> before = parse(stream, swapped, package);
            CHECK(before.has_value());
            ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, replace.path, replace);
            CHECK(edited.has_value());
            if (edited.has_value() && before.has_value()) {
                ValueResult<TaggedPropertyStream> after = parse(*edited, swapped, package);
                CHECK(after.has_value());
                if (after.has_value()) {
                    const TaggedPropertyTag& outer_before = find_tag(*before, kOuter);
                    const TaggedPropertyTag& outer_after = find_tag(*after, kOuter);
                    const std::size_t expected_growth =
                        std::string_view("a much longer label").size() -
                        std::string_view("abc").size();
                    CHECK(outer_after.value_size == outer_before.value_size + expected_growth);
                    CHECK(outer_after.size == static_cast<std::int32_t>(outer_after.value_size));
                    // Decode the nested stream and verify the FString value.
                    const std::span<const std::uint8_t> inner(
                        edited->data() + outer_after.value_offset,
                        static_cast<std::size_t>(outer_after.value_size));
                    const VersionView versions(package->package.summary.versions,
                                               package->package.summary.custom_versions);
                    Diagnostics diagnostics;
                    ValueResult<TaggedPropertyStream> nested = parse_tagged_property_stream(
                        inner, false, versions, package->package.names, package->package.limits,
                        diagnostics, swapped, true);
                    CHECK(nested.has_value());
                    if (nested.has_value()) {
                        const TaggedPropertyTag& label_tag = find_tag(*nested, kLabel);
                        BinaryReader reader(std::span<const std::uint8_t>(
                                                nested->raw.data() + label_tag.value_offset,
                                                static_cast<std::size_t>(label_tag.value_size)),
                                            swapped);
                        ValueResult<FString> text = reader.read_fstring(package->package.limits);
                        CHECK(text.has_value());
                        if (text.has_value()) {
                            CHECK(text->to_utf8() == "a much longer label");
                        }
                    }
                }
            }
        }
        // Delete nested struct field Flag.
        {
            PropertyMutation remove;
            remove.path = fields({"Outer", "Flag"});
            remove.operation = PropertyEditOperation::remove;
            const Bytes expected_inner = [&] {
                BinaryWriter writer(swapped);
                entry(writer, kLabel, leaf(kStrProperty), fstring_bytes("abc", swapped));
                entry(writer, kCount, leaf(kIntProperty), int_bytes(5, swapped));
                terminator(writer);
                return writer.take_bytes();
            }();
            BinaryWriter writer(swapped);
            entry(writer, kOuter, TypeNode{kStructProperty, {leaf(kStructProperty)}},
                  expected_inner);
            BinaryWriter array(swapped);
            array.write_i32(2);
            array.write_i32(10);
            array.write_i32(20);
            entry(writer, kNumbers, TypeNode{kArrayProperty, {leaf(kIntProperty)}},
                  array.take_bytes());
            BinaryWriter map(swapped);
            map.write_i32(1);
            map.write_i32(99);
            map.write_i32(1);
            map.write_i32(7);
            map.write_i32(8);
            entry(writer, kMapValue,
                  TypeNode{kMapProperty, {leaf(kIntProperty), leaf(kIntProperty)}},
                  map.take_bytes());
            BinaryWriter option(swapped);
            option.write_i32(0);
            entry(writer, kOpt, TypeNode{kOptionalProperty, {leaf(kIntProperty)}},
                  option.take_bytes());
            entry(writer, kPlainByte, leaf(kByteProperty), Bytes{5U});
            entry(writer, kEnumName, TypeNode{kByteProperty, {leaf(kEnumPath)}},
                  fname_bytes(kMunich, swapped));
            terminator(writer);
            expect_mutation_ok(package, stream, remove.path, remove, writer.take_bytes());
        }
        // Insert a new nested struct field Extra.
        {
            PropertyMutation insert;
            insert.path = fields({"Outer", "Extra"});
            insert.operation = PropertyEditOperation::insert;
            insert.field_descriptor = descriptor(kExtra, leaf(kIntProperty));
            insert.value = int_value(7);
            const Bytes expected_inner = [&] {
                BinaryWriter writer(swapped);
                name_ref(writer, kFlag);
                emit_type(writer, leaf(kBoolProperty));
                writer.write_i32(0);
                writer.write_u8(GTagFlagBoolTrue);
                entry(writer, kLabel, leaf(kStrProperty), fstring_bytes("abc", swapped));
                entry(writer, kCount, leaf(kIntProperty), int_bytes(5, swapped));
                entry(writer, kExtra, leaf(kIntProperty), int_bytes(7, swapped));
                terminator(writer);
                return writer.take_bytes();
            }();
            BinaryWriter writer(swapped);
            entry(writer, kOuter, TypeNode{kStructProperty, {leaf(kStructProperty)}},
                  expected_inner);
            BinaryWriter array(swapped);
            array.write_i32(2);
            array.write_i32(10);
            array.write_i32(20);
            entry(writer, kNumbers, TypeNode{kArrayProperty, {leaf(kIntProperty)}},
                  array.take_bytes());
            BinaryWriter map(swapped);
            map.write_i32(1);
            map.write_i32(99);
            map.write_i32(1);
            map.write_i32(7);
            map.write_i32(8);
            entry(writer, kMapValue,
                  TypeNode{kMapProperty, {leaf(kIntProperty), leaf(kIntProperty)}},
                  map.take_bytes());
            BinaryWriter option(swapped);
            option.write_i32(0);
            entry(writer, kOpt, TypeNode{kOptionalProperty, {leaf(kIntProperty)}},
                  option.take_bytes());
            entry(writer, kPlainByte, leaf(kByteProperty), Bytes{5U});
            entry(writer, kEnumName, TypeNode{kByteProperty, {leaf(kEnumPath)}},
                  fname_bytes(kMunich, swapped));
            terminator(writer);
            expect_mutation_ok(package, stream, insert.path, insert, writer.take_bytes());
        }
        // Removing a bool field that lives in the tag.
        {
            PropertyMutation remove;
            remove.path = fields({"Outer", "Flag"});
            remove.operation = PropertyEditOperation::remove;
            ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, remove.path, remove);
            CHECK(edited.has_value());
        }
    }
}

void test_container_mutations() {
    for (const bool swapped : {false, true}) {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        // Array replace element 1 -> 25.
        {
            PropertyMutation mutation;
            mutation.path =
                container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 1);
            mutation.value = int_value(25);
            ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            if (!edited) {
                std::cerr << "array edit: " << edited.error().message << '\n';
            }
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& numbers = find_tag(*parsed, kNumbers);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + numbers.value_offset,
                                                      static_cast<std::size_t>(numbers.value_size)),
                        swapped);
                    std::int32_t count = 0;
                    std::int32_t first = 0;
                    std::int32_t second = 0;
                    CHECK(reader.read_i32(count) && reader.read_i32(first) &&
                          reader.read_i32(second));
                    CHECK(count == 2 && first == 10 && second == 25);
                }
            }
        }
        // Array insert at index 1 grows the container and parent Size.
        {
            PropertyMutation mutation;
            mutation.operation = PropertyEditOperation::insert;
            mutation.path =
                container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 1);
            mutation.value = int_value(15);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                CHECK(edited->size() == stream.size() + 4U);
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& numbers = find_tag(*parsed, kNumbers);
                    CHECK(numbers.size == 16);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + numbers.value_offset,
                                                      static_cast<std::size_t>(numbers.value_size)),
                        swapped);
                    std::int32_t count = 0, a = 0, b = 0, c = 0;
                    CHECK(reader.read_i32(count) && reader.read_i32(a) && reader.read_i32(b) &&
                          reader.read_i32(c));
                    CHECK(count == 3 && a == 10 && b == 15 && c == 20);
                }
            }
        }
        // Array remove at index 0.
        {
            PropertyMutation mutation;
            mutation.operation = PropertyEditOperation::remove;
            mutation.path =
                container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 0);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                CHECK(edited->size() == stream.size() - 4U);
            }
        }
        // Optional absent -> present (optional_set at field path root).
        {
            PropertyMutation mutation;
            mutation.path = fields({"Opt"});
            mutation.operation = PropertyEditOperation::optional_set;
            mutation.value = int_value(77);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                CHECK(edited->size() == stream.size() + 4U);
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& opt = find_tag(*parsed, kOpt);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + opt.value_offset,
                                                      static_cast<std::size_t>(opt.value_size)),
                        swapped);
                    std::int32_t present = 0, value = 0;
                    CHECK(reader.read_i32(present) && reader.read_i32(value));
                    CHECK(present == 1 && value == 77);
                }
            }
        }
        // Present -> absent -> present round trip.
        {
            const Bytes present_stream = fixture_stream(swapped, 5, "abc", std::int32_t{33});
            PropertyMutation unset;
            unset.path = fields({"Opt"});
            unset.operation = PropertyEditOperation::optional_unset;
            ValueResult<std::vector<std::uint8_t>> absent_stream =
                edit_tagged_stream_with_path(package->package, present_stream, unset.path, unset);
            CHECK(absent_stream.has_value());
            if (absent_stream.has_value()) {
                CHECK(absent_stream->size() == present_stream.size() - 4U);
                PropertyMutation set;
                set.path = fields({"Opt"});
                set.operation = PropertyEditOperation::optional_set;
                set.value = int_value(33);
                ValueResult<std::vector<std::uint8_t>> restored =
                    edit_tagged_stream_with_path(package->package, *absent_stream, set.path, set);
                CHECK(restored.has_value());
                if (restored.has_value()) {
                    CHECK(*restored == present_stream);
                }
            }
        }
        // Map: replace entry value (entry index 0, value step).
        {
            PropertyMutation mutation;
            mutation.path =
                container(fields({"MapValue"}), PropertyPathSegment::Kind::map_value, 0);
            mutation.value = int_value(-3);
            ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& map = find_tag(*parsed, kMapValue);
                    CHECK(map.value_size == 20U);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + map.value_offset,
                                                      static_cast<std::size_t>(map.value_size)),
                        swapped);
                    std::int32_t removals = 0, removed_key = 0, entries = 0, key = 0, value = 0;
                    CHECK(reader.read_i32(removals) && reader.read_i32(removed_key) &&
                          reader.read_i32(entries) && reader.read_i32(key) &&
                          reader.read_i32(value));
                    CHECK(removals == 1 && removed_key == 99 && entries == 1 && key == 7 &&
                          value == -3);
                }
            }
        }
        // Map: replace key preserving removal list and sentinel semantics.
        {
            PropertyMutation mutation;
            mutation.path = container(fields({"MapValue"}), PropertyPathSegment::Kind::map_key, 0);
            mutation.value = int_value(12);
            ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
        }
        // Standard map insert, duplicate active key refusal, and sentinel preservation.
        {
            PropertyMutation mutation;
            mutation.operation = PropertyEditOperation::insert;
            mutation.path =
                container(fields({"MapValue"}), PropertyPathSegment::Kind::container_element, 1);
            const std::shared_ptr<PropertyMutationValue> key =
                std::make_shared<PropertyMutationValue>(int_value(9));
            const std::shared_ptr<PropertyMutationValue> value =
                std::make_shared<PropertyMutationValue>(int_value(10));
            mutation.value.map_key = key;
            mutation.value.map_value = value;
            const ValueResult<std::vector<std::uint8_t>> inserted =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(inserted.has_value());
            if (inserted.has_value()) {
                CHECK(inserted->size() == stream.size() + 8U);
                ValueResult<TaggedPropertyStream> parsed = parse(*inserted, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& map = find_tag(*parsed, kMapValue);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + map.value_offset,
                                                      static_cast<std::size_t>(map.value_size)),
                        swapped);
                    std::int32_t removals = 0, entry_count = 0, removed_key = 0;
                    std::int32_t k0 = 0, v0 = 0, k1 = 0, v1 = 0;
                    CHECK(reader.read_i32(removals) && reader.read_i32(removed_key) &&
                          reader.read_i32(entry_count) && reader.read_i32(k0) &&
                          reader.read_i32(v0) && reader.read_i32(k1) && reader.read_i32(v1));
                    CHECK(removals == 1 && removed_key == 99 && entry_count == 2 && k0 == 7 &&
                          v0 == 8 && k1 == 9 && v1 == 10);
                }
            }
            mutation.value.map_key = std::make_shared<PropertyMutationValue>(int_value(7));
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
}

void test_other_leaf_codes() {
    const bool swapped = false;
    Handle package(nullptr, uasset_package_release);
    {
        BinaryWriter writer(swapped);
        entry(writer, kPlainByte, leaf(kByteProperty), Bytes{5U});
        entry(writer, kEnumName, TypeNode{kByteProperty, {leaf(kEnumPath)}},
              fname_bytes(kMunich, swapped));
        entry(writer, kLabel, leaf(kNameProperty),
              word_bytes(static_cast<std::uint32_t>(kTarget), swapped));
        entry(writer, kOther, leaf(kObjectProperty), int_bytes(0, swapped));
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (!package) {
            return;
        }
        // Plain byte replacement.
        {
            PropertyMutation mutation;
            mutation.path = fields({"PlainByte"});
            mutation.value = uint_value(200);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& byte = find_tag(*parsed, kPlainByte);
                    CHECK(parsed->raw[byte.value_offset] == 200U);
                }
            }
        }
        // Enum-backed ByteProperty refuses mutation without enum membership resolution.
        {
            PropertyMutation mutation;
            mutation.path = fields({"EnumName"});
            mutation.value = name_value("Munich", PropertyMutationValueKind::enum_name);
            const ValueResult<std::vector<std::uint8_t>> refused =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(!refused.has_value());
            if (!refused.has_value()) {
                CHECK(refused.error().category == libuasset::ErrorCategory::schema_unresolved);
            }
            auto resolver = [](void*, std::string_view, std::uint64_t, const char*,
                               const libuasset::ParseLimits&)
                -> ValueResult<std::optional<libuasset::EnumSchemaDefinition>> {
                libuasset::EnumSchemaDefinition schema{};
                schema.storage_width = 1U;
                schema.is_flags = false;
                schema.storage_unsigned = true;
                schema.members.push_back(libuasset::EnumSchemaMember{"Munich", 1});
                return std::optional<libuasset::EnumSchemaDefinition>{schema};
            };
            mutation.enum_resolver.user_data = nullptr;
            mutation.enum_resolver.callback = resolver;
            const ValueResult<std::vector<std::uint8_t>> accepted =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            if (!accepted) {
                std::cerr << "enum accept: " << accepted.error().message << '\n';
            }
            CHECK(accepted.has_value());
            mutation.value = name_value("MissingEntry", PropertyMutationValueKind::enum_name);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
        // Name property replacement.
        {
            PropertyMutation mutation;
            mutation.path = fields({"Label"});
            mutation.value = name_value("Other", PropertyMutationValueKind::name);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& name = find_tag(*parsed, kLabel);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + name.value_offset,
                                                      static_cast<std::size_t>(name.value_size)),
                        swapped);
                    NameRef ref{};
                    CHECK(reader.read_name_ref(ref) &&
                          ref.index == static_cast<std::int32_t>(kOther));
                }
            }
        }
        // Object reference: null and import path.
        {
            PropertyMutation mutation;
            mutation.path = fields({"Other"});
            mutation.value = reference_value("", true);
            ValueResult<std::vector<std::uint8_t>> ref_edit =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            if (!ref_edit) {
                std::cerr << "ref null: " << ref_edit.error().message << '\n';
            }
            CHECK(ref_edit.has_value());
            mutation.value = reference_value("/Script/CoreUObject.Object");
            ValueResult<std::vector<std::uint8_t>> ref_import =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            if (!ref_import) {
                std::cerr << "ref import: " << ref_import.error().message << '\n';
            }
            CHECK(ref_import.has_value());
            mutation.value = reference_value("/Script/CoreUObject.Missing");
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
        // Ambiguous duplicate named field is rejected.
        {
            BinaryWriter writer(swapped);
            entry(writer, kCount, leaf(kIntProperty), int_bytes(1, swapped));
            entry(writer, kCount, leaf(kIntProperty), int_bytes(2, swapped));
            terminator(writer);
            const Bytes duplicate = writer.take_bytes();
            PropertyMutation mutation;
            mutation.path = fields({"Count"});
            mutation.value = int_value(3);
            CHECK(
                !edit_tagged_stream_with_path(package->package, duplicate, mutation.path, mutation)
                     .has_value());
        }
        // Path through a non-container leaf fails closed.
        {
            PropertyMutation mutation;
            mutation.path = fields({"PlainByte", "X"});
            mutation.value = int_value(3);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
}

void test_package_transaction() {
    const bool swapped = false;
    const Bytes stream = fixture_stream(swapped, 5, "abc");
    BinaryWriter payload_writer(swapped);
    payload_writer.write_u8(0U); // root class-control mask byte
    payload_writer.write_bytes(stream);
    payload_writer.write_i32(1); // lazy GUID present
    payload_writer.write_u32(0x11112222U);
    payload_writer.write_u32(0x33334444U);
    payload_writer.write_u32(0x55556666U);
    payload_writer.write_u32(0x77778888U);
    const Bytes payload = payload_writer.take_bytes();
    Handle package = make_package(swapped, payload, stream.size() + 1U);
    CHECK(package != nullptr);
    package->package.summary.custom_versions.set(
        libuasset::kFortniteMainBranchObjectVersionKey,
        libuasset::custom_version::kFortniteMainFieldPathOwnerSerialization);
    if (!package) {
        return;
    }
    ValueResult<ObjectPropertySnapshot> snapshot =
        read_object_property_snapshot(package->package, 0U);
    if (!snapshot) {
        std::cerr << "snapshot error: " << snapshot.error().message << '\n';
    }
    CHECK(snapshot.has_value());
    if (!snapshot.has_value()) {
        return;
    }
    // Failed mutation leaves the package bytes untouched and the snapshot valid.
    std::span<const std::uint8_t> after;
    const Bytes original_payload(payload.begin(), payload.end());
    PropertyMutation failing;
    failing.path = fields({"Outer", "Missing"});
    failing.value = int_value(1);
    CHECK(!mutate_object_property(package->package, *snapshot, failing).has_value());
    CHECK(package->package.get_export_payload(0U, after) &&
          std::equal(after.begin(), after.end(), original_payload.begin(), original_payload.end()));
    // Same-size mutation keeps script bounds and payload length.
    PropertyMutation replace;
    replace.path = fields({"Outer", "Count"});
    replace.value = int_value(99);
    const Status applied = mutate_object_property(package->package, *snapshot, replace);
    if (!applied) {
        std::cerr << "apply: " << applied.error().message << '\n';
    }
    CHECK(applied.has_value());
    CHECK(package->package.get_export_payload(0U, after));
    CHECK(after.size() == payload.size());
    CHECK(package->package.exports[0].script_serialization_end_offset ==
          static_cast<std::int64_t>(stream.size() + 1U));
    // Stale snapshot is rejected and leaves the package unchanged.
    const Status stale = mutate_object_property(package->package, *snapshot, replace);
    CHECK(!stale.has_value());
    // Variable-length FString edit updates the authoritative script end and payload.
    ValueResult<ObjectPropertySnapshot> fresh = read_object_property_snapshot(package->package, 0U);
    CHECK(fresh.has_value());
    if (fresh.has_value()) {
        PropertyMutation grow;
        grow.path = fields({"Outer", "Label"});
        grow.value = string_value("longer", PropertyMutationValueKind::string);
        const Status grown = mutate_object_property(package->package, *fresh, grow);
        if (!grown) {
            std::cerr << "grow: " << grown.error().message << '\n';
        }
        CHECK(grown.has_value());
        std::span<const std::uint8_t> grown_payload;
        CHECK(package->package.get_export_payload(0U, grown_payload));
        CHECK(grown_payload.size() == payload.size() + 3U);
        CHECK(package->package.exports[0].script_serialization_end_offset ==
              static_cast<std::int64_t>(stream.size() + 1U + 3U));
        // Save and reopen to prove a valid package remains.
        std::uint8_t* raw = nullptr;
        std::size_t length = 0;
        uasset_error error{};
        const uasset_status written =
            uasset_package_write_memory(package.get(), nullptr, &raw, &length, &error);
        CHECK(written == UASSET_OK && raw != nullptr);
        std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> buffer(
            raw, uasset_buffer_release);
        uasset_open_options options{};
        uasset_open_options_init(&options);
        options.verify_saved_hash = 1;
        Handle reopened(uasset_package_open_memory(raw, length, &options, &error),
                        uasset_package_release);
        CHECK(reopened != nullptr);
    }
}

void test_native_struct_edit() {
    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        Bytes body;
        {
            BinaryWriter vectors(swapped);
            const Bytes x = float_word(1.0F, swapped);
            const Bytes y = float_word(2.0F, swapped);
            const Bytes z = float_word(3.5F, swapped);
            vectors.write_bytes(x);
            vectors.write_bytes(y);
            vectors.write_bytes(z);
            body = vectors.take_bytes();
        }
        entry(writer, kTarget, TypeNode{kStructProperty, {TypeNode{kVector3f, {leaf(kCore)}}}},
              body, GTagFlagHasBinaryOrNativeSerialize);
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        PropertyMutation mutation;
        mutation.path = fields({"Target", "X"});
        mutation.value.kind = PropertyMutationValueKind::floating_point;
        mutation.value.float_bits = 7.25F;
        mutation.value.floating_point = 7.25F;
        const ValueResult<std::vector<std::uint8_t>> edited =
            edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
        if (!edited) {
            std::cerr << "native: " << edited.error().message << '\n';
        }
        CHECK(edited.has_value());
        if (edited.has_value()) {
            CHECK(edited->size() == stream.size());
            ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
            CHECK(parsed.has_value());
            if (parsed.has_value()) {
                const TaggedPropertyTag& target = find_tag(*parsed, kTarget);
                const std::span<const std::uint8_t> edited_body(
                    edited->data() + target.value_offset,
                    static_cast<std::size_t>(target.value_size));
                const std::span<const std::uint8_t> original(
                    stream.data() + target.value_offset,
                    static_cast<std::size_t>(target.value_size));
                CHECK(std::equal(edited_body.begin() + 4, edited_body.end(), original.begin() + 4));
                BinaryReader reader(edited_body, swapped);
                std::uint32_t bits = 0;
                CHECK(reader.read_u32(bits));
                CHECK(bits == 0x40e80000U);
            }
        }
        // Structural native edits fail closed.
        PropertyMutation remove;
        remove.path = fields({"Target", "X"});
        remove.operation = PropertyEditOperation::remove;
        CHECK(!edit_tagged_stream_with_path(package->package, stream, remove.path, remove)
                   .has_value());
    }
}

void test_field_path_and_text() {
    const bool swapped = false;
    BinaryWriter writer(swapped);
    // FieldPath: modern owner serialized path with two segments.
    {
        BinaryWriter path(swapped);
        path.write_i32(2);
        path.write_name_ref(NameRef{static_cast<std::int32_t>(kTarget), 0});
        path.write_name_ref(NameRef{static_cast<std::int32_t>(kOuter), 0});
        path.write_i32(-1); // import 0 owner
        entry(writer, kTarget, leaf(kFieldPathProperty), path.take_bytes());
    }
    terminator(writer);
    const Bytes stream = writer.take_bytes();
    Handle package = make_package(swapped, stream, stream.size());
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    package->package.summary.custom_versions.set(
        libuasset::kFortniteMainBranchObjectVersionKey,
        libuasset::custom_version::kFortniteMainFieldPathOwnerSerialization);
    PropertyMutation mutation;
    mutation.path = fields({"Target"});
    mutation.value = name_value("Outer.Flag", PropertyMutationValueKind::field_path);
    ValueResult<std::vector<std::uint8_t>> edited =
        edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
    if (!edited) {
        std::cerr << "fieldpath: " << edited.error().message << '\n';
    }
    CHECK(edited.has_value());
    if (edited.has_value()) {
        ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
        CHECK(parsed.has_value());
        if (parsed.has_value()) {
            const TaggedPropertyTag& path = find_tag(*parsed, kTarget);
            CHECK(path.value_size == 24U);
            BinaryReader reader(
                std::span<const std::uint8_t>(parsed->raw.data() + path.value_offset,
                                              static_cast<std::size_t>(path.value_size)),
                swapped);
            std::int32_t count = 0, owner = 0;
            NameRef first{};
            NameRef second{};
            CHECK(reader.read_i32(count) && reader.read_name_ref(first) &&
                  reader.read_name_ref(second) && reader.read_i32(owner));
            CHECK(count == 2 && owner == -1 && first.index == static_cast<std::int32_t>(kOuter) &&
                  second.index == static_cast<std::int32_t>(kFlag));
        }
    }
    // Wrong value kind for FieldPath fails closed.
    mutation.value = int_value(1);
    CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
               .has_value());
    // Unknown field path segment name fails closed.
    mutation.value = name_value("Outer.Missing", PropertyMutationValueKind::field_path);
    CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
               .has_value());
}

void test_text_and_delegate() {
    for (const bool swapped : {false, true}) {
        // TextProperty with placeholder original bytes validated only through the new value.
        BinaryWriter writer(swapped);
        entry(writer, kLabel, leaf(kTextProperty), Bytes{0, 0, 0, 0});
        // Unbound DelegateProperty with placeholder bytes.
        entry(writer, kOther, leaf(kDelegateProperty), Bytes{0, 0, 0, 0});
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        auto text_wire = [&](std::string_view text) {
            EncodeDesc desc{};
            const Gate gates{};
            desc.history = GHistoryBase;
            desc.has_base = true;
            desc.base_name_space = FString::empty();
            desc.base_key = FString::empty();
            desc.base_source = *FString::from_utf8(text);
            BinaryWriter text_writer(swapped);
            const Status written =
                write_text_record(package->package, desc, gates, text_writer, 0U);
            CHECK(written.has_value());
            return text_writer.take_bytes();
        };
        PropertyMutation text;
        text.path = fields({"Label"});
        text.value.text = "hello";
        text.value.kind = PropertyMutationValueKind::text;
        ValueResult<std::vector<std::uint8_t>> edited =
            edit_tagged_stream_with_path(package->package, stream, text.path, text);
        if (!edited) {
            std::cerr << "text: " << edited.error().message << '\n';
        }
        CHECK(edited.has_value());
        if (edited.has_value()) {
            BinaryWriter expected_writer(swapped);
            entry(expected_writer, kLabel, leaf(kTextProperty), text_wire("hello"));
            entry(expected_writer, kOther, leaf(kDelegateProperty), Bytes{0, 0, 0, 0});
            terminator(expected_writer);
            const Bytes expected = expected_writer.take_bytes();
            if (*edited != expected) {
                std::cerr << "text mismatch got=" << edited->size() << " want=" << expected.size()
                          << '\n';
            }
            CHECK(*edited == expected);
        }
        // Unbound DelegateProperty replacement.
        const ValueResult<NameRef> none = [&] {
            const std::optional<std::size_t> index = find_name_index(package->package, "None");
            return ValueResult<NameRef>(NameRef{static_cast<std::int32_t>(index.value_or(0)), 0});
        }();
        const VersionView versions(package->package.summary.versions,
                                   package->package.summary.custom_versions);
        DelegateErrorContext error;
        error.section = "semantic-property-mutation-test";
        BinaryWriter delegate_writer(swapped);
        DelegateEncodeSpec spec{};
        spec.package_index = 0;
        spec.function = *none;
        spec.has_function_name = false;
        spec.payload_present = false;
        const Status delegate_encoded =
            encode_delegate_record(package->package, spec, versions, delegate_writer, error);
        CHECK(delegate_encoded.has_value());
        PropertyMutation delegate;
        delegate.path = fields({"Other"});
        delegate.value.kind = PropertyMutationValueKind::delegate_unbound;
        ValueResult<std::vector<std::uint8_t>> delegate_edited =
            edit_tagged_stream_with_path(package->package, stream, delegate.path, delegate);
        if (!delegate_edited) {
            std::cerr << "delegate: " << delegate_edited.error().message << '\n';
        }
        CHECK(delegate_edited.has_value());
        if (delegate_edited.has_value()) {
            CHECK(delegate_edited->size() == stream.size() - 4U + delegate_writer.bytes().size());
            BinaryWriter expected_writer(swapped);
            entry(expected_writer, kLabel, leaf(kTextProperty), Bytes{0, 0, 0, 0});
            entry(expected_writer, kOther, leaf(kDelegateProperty), delegate_writer.bytes());
            terminator(expected_writer);
            CHECK(*delegate_edited == expected_writer.take_bytes());
        }
        // Bound delegate requires dynamic payload resolution and is refused.
        delegate.value.kind = PropertyMutationValueKind::delegate_function;
        delegate.value.text = "/Script/CoreUObject.Object";
        CHECK(!edit_tagged_stream_with_path(package->package, stream, delegate.path, delegate)
                   .has_value());
    }
}

void test_rollback_and_malformed() {
    const bool swapped = false;
    BinaryWriter writer(swapped);
    entry(writer, kCount, leaf(kIntProperty), int_bytes(5, swapped));
    entry(writer, kNumbers, TypeNode{kArrayProperty, {leaf(kIntProperty)}}, Bytes{0, 0, 0, 0});
    terminator(writer);
    const Bytes stream = writer.take_bytes();
    Handle package = make_package(swapped, stream, stream.size());
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    PropertyMutation good;
    good.path = fields({"Count"});
    good.value = int_value(9);
    CHECK(edit_tagged_stream_with_path(package->package, stream, good.path, good).has_value());
    // Out-of-range container index fails without output.
    PropertyMutation bad;
    bad.path = container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 4);
    bad.value = int_value(1);
    CHECK(!edit_tagged_stream_with_path(package->package, stream, bad.path, bad).has_value());
    // Malformed truncated stream fails closed.
    const Bytes truncated(stream.begin(),
                          stream.begin() + static_cast<std::ptrdiff_t>(stream.size() - 2U));
    CHECK(!edit_tagged_stream_with_path(package->package, truncated, good.path, good).has_value());
    // Ambiguous array index fields reject.
    BinaryWriter dup_writer(swapped);
    entry(dup_writer, kCount, leaf(kIntProperty), int_bytes(1, swapped), 0U, std::int32_t{0});
    entry(dup_writer, kCount, leaf(kIntProperty), int_bytes(2, swapped), 0U, std::int32_t{0});
    terminator(dup_writer);
    const Bytes duplicates = dup_writer.take_bytes();
    CHECK(!edit_tagged_stream_with_path(package->package, duplicates, good.path, good).has_value());
    // Unknown binary struct layout fails closed without guessing.
    {
        BinaryWriter opaque(swapped);
        entry(opaque, kTarget, TypeNode{kStructProperty, {TypeNode{kOther, {leaf(kCore)}}}},
              int_bytes(0x12345678, swapped), GTagFlagHasBinaryOrNativeSerialize);
        terminator(opaque);
        const Bytes opaque_stream = opaque.take_bytes();
        PropertyMutation mutate;
        mutate.path = fields({"Target", "X"});
        mutate.value = int_value(1);
        const ValueResult<std::vector<std::uint8_t>> result =
            edit_tagged_stream_with_path(package->package, opaque_stream, mutate.path, mutate);
        CHECK(!result.has_value());
        if (!result.has_value()) {
            CHECK(result.error().category == libuasset::ErrorCategory::unsupported_operation);
        }
    }
    // Nested container path: Array<Array<IntProperty>> inner element edit.
    {
        BinaryWriter nested_writer(swapped);
        BinaryWriter outer(swapped);
        outer.write_i32(1); // one outer element
        outer.write_i32(2); // two inner elements
        outer.write_i32(1);
        outer.write_i32(2);
        entry(nested_writer, kNumbers,
              TypeNode{kArrayProperty, {TypeNode{kArrayProperty, {leaf(kIntProperty)}}}},
              outer.take_bytes());
        terminator(nested_writer);
        const Bytes nested_stream = nested_writer.take_bytes();
        Handle nested_package = make_package(swapped, nested_stream, nested_stream.size());
        CHECK(nested_package != nullptr);
        if (nested_package) {
            PropertyMutation nested;
            PropertyPath path =
                container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 0);
            path = container(std::move(path), PropertyPathSegment::Kind::container_element, 1);
            nested.path = std::move(path);
            nested.value = int_value(9);
            const ValueResult<std::vector<std::uint8_t>> nested_edited =
                edit_tagged_stream_with_path(nested_package->package, nested_stream, nested.path,
                                             nested);
            if (!nested_edited) {
                std::cerr << "nested container: " << nested_edited.error().message << '\n';
            }
            CHECK(nested_edited.has_value());
            if (nested_edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed =
                    parse(*nested_edited, swapped, nested_package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& numbers = find_tag(*parsed, kNumbers);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + numbers.value_offset,
                                                      static_cast<std::size_t>(numbers.value_size)),
                        swapped);
                    std::int32_t outer_count = 0, inner_count = 0, a = 0, b = 0;
                    CHECK(reader.read_i32(outer_count) && reader.read_i32(inner_count) &&
                          reader.read_i32(a) && reader.read_i32(b));
                    CHECK(outer_count == 1 && inner_count == 2 && a == 1 && b == 9);
                }
            }
        }
    }
    // Override-mode record: container path edits are refused, raw value stays exact.
    {
        PropertyTagDescriptor desc{};
        desc.name = NameRef{static_cast<std::int32_t>(kNumbers), 0};
        desc.type_tree =
            TypeNameNode{NameRef{static_cast<std::int32_t>(kArrayProperty), 0}, 1, {}, {}};
        desc.type_tree.children.push_back(
            TypeNameNode{NameRef{static_cast<std::int32_t>(kIntProperty), 0}, 0, {}, {}});
        desc.has_extensions = true;
        desc.extension_mask = 0x02U;
        desc.overridden_property_operation = 0U;
        desc.experimental_overridable_logic = true;
        BinaryWriter value_writer(swapped);
        value_writer.write_i32(-1); // delta sentinel
        value_writer.write_i32(1);  // removed
        value_writer.write_i32(99);
        value_writer.write_i32(1); // modified
        value_writer.write_i32(7);
        value_writer.write_i32(0); // shadowed
        value_writer.write_i32(0); // added
        const Bytes override_value = value_writer.take_bytes();
        PropertyTagEncodingContext context{&package->package, nullptr};
        std::vector<std::uint8_t> entry_bytes;
        const ValueResult<PropertyTagLayout> encoded =
            encode_property_entry(desc, override_value, context, entry_bytes);
        CHECK(encoded.has_value());
        if (encoded.has_value()) {
            Bytes override_stream = entry_bytes;
            BinaryWriter tail(swapped);
            terminator(tail);
            override_stream.insert(override_stream.end(), tail.bytes().begin(), tail.bytes().end());
            PropertyMutation mutation;
            mutation.path =
                container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 0);
            mutation.value = int_value(1);
            const ValueResult<std::vector<std::uint8_t>> result = edit_tagged_stream_with_path(
                package->package, override_stream, mutation.path, mutation);
            CHECK(!result.has_value());
            if (!result.has_value()) {
                CHECK(result.error().category == libuasset::ErrorCategory::unsupported_operation);
            }
            // Override-mode values are never rewritten or flattened through this seam.
            mutation.path = fields({"Numbers"});
            mutation.value.kind = PropertyMutationValueKind::raw_bytes;
            mutation.value.bytes = override_value;
            CHECK(!edit_tagged_stream_with_path(package->package, override_stream, mutation.path,
                                                mutation)
                       .has_value());
            // Untouched override siblings stay byte-identical when another field is edited.
            BinaryWriter combined(swapped);
            entry(combined, kCount, leaf(kIntProperty), int_bytes(1, swapped));
            combined.write_bytes(override_stream);
            const Bytes combined_stream = combined.take_bytes();
            PropertyMutation sibling;
            sibling.path = fields({"Count"});
            sibling.value = int_value(2);
            const ValueResult<std::vector<std::uint8_t>> sibling_edited =
                edit_tagged_stream_with_path(package->package, combined_stream, sibling.path,
                                             sibling);
            CHECK(sibling_edited.has_value());
            if (sibling_edited.has_value()) {
                CHECK(sibling_edited->size() == combined_stream.size());
                CHECK(std::equal(override_stream.begin(), override_stream.end(),
                                 sibling_edited->end() -
                                     static_cast<std::ptrdiff_t>(override_stream.size())));
            }
        }
    }
}

void test_set_and_delegate() {
    for (const bool swapped : {false, true}) {
        BinaryWriter writer(swapped);
        BinaryWriter set(swapped);
        set.write_i32(0); // removals
        set.write_i32(2); // elements
        set.write_i32(4);
        set.write_i32(5);
        entry(writer, kNumbers, TypeNode{kSetProperty, {leaf(kIntProperty)}}, set.take_bytes());
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        PropertyMutation insert;
        insert.operation = PropertyEditOperation::insert;
        insert.path =
            container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 1);
        insert.value = int_value(9);
        const ValueResult<std::vector<std::uint8_t>> edited =
            edit_tagged_stream_with_path(package->package, stream, insert.path, insert);
        CHECK(edited.has_value());
        if (edited.has_value()) {
            ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
            CHECK(parsed.has_value());
            if (parsed.has_value()) {
                const TaggedPropertyTag& numbers = find_tag(*parsed, kNumbers);
                BinaryReader reader(
                    std::span<const std::uint8_t>(parsed->raw.data() + numbers.value_offset,
                                                  static_cast<std::size_t>(numbers.value_size)),
                    swapped);
                std::int32_t removals = 0, count = 0, a = 0, b = 0, c = 0;
                CHECK(reader.read_i32(removals) && reader.read_i32(count) && reader.read_i32(a) &&
                      reader.read_i32(b) && reader.read_i32(c));
                CHECK(removals == 0 && count == 3 && a == 4 && b == 9 && c == 5);
            }
        }
        // Removing a set element leaves the removal count intact.
        PropertyMutation remove;
        remove.operation = PropertyEditOperation::remove;
        remove.path =
            container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 0);
        const ValueResult<std::vector<std::uint8_t>> removed =
            edit_tagged_stream_with_path(package->package, stream, remove.path, remove);
        CHECK(removed.has_value());
        if (removed.has_value()) {
            CHECK(removed->size() == stream.size() - 4U);
        }
    }
}

void test_legacy_inner_tags() {
    for (const bool swapped : {false, true}) {
        BinaryWriter dummy(swapped);
        terminator(dummy);
        const Bytes empty_stream = dummy.take_bytes();
        Handle probe = make_package(swapped, empty_stream, empty_stream.size());
        CHECK(probe != nullptr);
        if (!probe) {
            continue;
        }
        probe->package.summary.versions.ue5 = 1000;
        PropertyTagEncodingContext ctx{&probe->package, nullptr};
        // Legacy Array<IntProperty> mutation.
        {
            BinaryWriter body(swapped);
            body.write_i32(2);
            body.write_i32(10);
            body.write_i32(20);
            PropertyTagDescriptor desc{};
            desc.name = NameRef{static_cast<std::int32_t>(kNumbers), 0};
            desc.legacy_type = NameRef{static_cast<std::int32_t>(kArrayProperty), 0};
            desc.legacy_inner_type = NameRef{static_cast<std::int32_t>(kIntProperty), 0};
            std::vector<std::uint8_t> encoded;
            const ValueResult<PropertyTagLayout> layout =
                encode_property_entry(desc, body.take_bytes(), ctx, encoded);
            CHECK(layout.has_value());
            BinaryWriter stream_writer(swapped);
            stream_writer.write_bytes(encoded);
            terminator(stream_writer);
            const Bytes stream = stream_writer.take_bytes();
            PropertyMutation mutation;
            mutation.path =
                container(fields({"Numbers"}), PropertyPathSegment::Kind::container_element, 1);
            mutation.value = int_value(25);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(probe->package, stream, mutation.path, mutation);
            if (!edited)
                std::cerr << "legacy array: " << edited.error().message << '\n';
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, probe);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& numbers = find_tag(*parsed, kNumbers);
                    CHECK(numbers.has_legacy_inner_type);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + numbers.value_offset,
                                                      static_cast<std::size_t>(numbers.value_size)),
                        swapped);
                    std::int32_t count = 0, first = 0, second = 0;
                    CHECK(reader.read_i32(count) && reader.read_i32(first) &&
                          reader.read_i32(second));
                    CHECK(count == 2 && first == 10 && second == 25);
                }
            }
        }
        // Legacy Optional<IntProperty> present replacement and absence transition.
        {
            PropertyTagDescriptor inner{};
            inner.name = NameRef{static_cast<std::int32_t>(kCount), 0};
            inner.legacy_type = NameRef{static_cast<std::int32_t>(kIntProperty), 0};
            std::vector<std::uint8_t> inner_entry;
            CHECK(
                encode_property_entry(inner, int_bytes(33, swapped), ctx, inner_entry).has_value());
            BinaryWriter body(swapped);
            body.write_i32(1);
            body.write_bytes(inner_entry);
            PropertyTagDescriptor desc{};
            desc.name = NameRef{static_cast<std::int32_t>(kOpt), 0};
            desc.legacy_type = NameRef{static_cast<std::int32_t>(kOptionalProperty), 0};
            desc.legacy_inner_type = NameRef{static_cast<std::int32_t>(kIntProperty), 0};
            std::vector<std::uint8_t> encoded;
            CHECK(encode_property_entry(desc, body.take_bytes(), ctx, encoded).has_value());
            BinaryWriter stream_writer(swapped);
            stream_writer.write_bytes(encoded);
            terminator(stream_writer);
            const Bytes stream = stream_writer.take_bytes();
            PropertyMutation mutation;
            mutation.path = fields({"Opt"});
            mutation.operation = PropertyEditOperation::optional_set;
            mutation.value = int_value(44);
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(probe->package, stream, mutation.path, mutation);
            if (!edited)
                std::cerr << "legacy opt: " << edited.error().message << '\n';
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, probe);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& opt = find_tag(*parsed, kOpt);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + opt.value_offset,
                                                      static_cast<std::size_t>(opt.value_size)),
                        swapped);
                    bool present = false;
                    CHECK(reader.read_bool32(present) && present);
                    Diagnostics inner_diagnostics;
                    const VersionView legacy_versions(probe->package.summary.versions,
                                                      probe->package.summary.custom_versions);
                    ValueResult<TaggedPropertyTag> inner = parse_single_legacy_property_tag(
                        reader, legacy_versions, probe->package.names, probe->package.limits,
                        inner_diagnostics);
                    CHECK(inner.has_value());
                    if (inner.has_value()) {
                        CHECK(inner->root_type_name == "IntProperty");
                        CHECK(inner->value_size == 4);
                        BinaryReader value_reader(
                            std::span<const std::uint8_t>(
                                parsed->raw.data() + opt.value_offset + reader.position(),
                                static_cast<std::size_t>(inner->value_size)),
                            swapped);
                        std::int32_t value = 0;
                        CHECK(value_reader.read_i32(value) && value == 44);
                    }
                }
            }
            mutation.operation = PropertyEditOperation::optional_unset;
            CHECK(edit_tagged_stream_with_path(probe->package, stream, mutation.path, mutation)
                      .has_value());
        }
    }
}

ValueResult<std::optional<libuasset::EnumSchemaDefinition>>
test_resolver_callback(void*, std::string_view, std::uint64_t, const char*,
                       const libuasset::ParseLimits&);

void test_legacy_array_of_structs_and_optional_string() {
    for (const bool swapped : {false, true}) {
        BinaryWriter dummy(swapped);
        terminator(dummy);
        const Bytes empty_stream = dummy.take_bytes();
        Handle package = make_package(swapped, empty_stream, empty_stream.size());
        CHECK(package != nullptr);
        if (!package) {
            continue;
        }
        package->package.summary.versions.ue5 = 1000;
        PropertyTagEncodingContext ctx{&package->package, nullptr};

        BinaryWriter struct_body_writer(swapped);
        {
            PropertyTagDescriptor count_desc{};
            count_desc.name = NameRef{static_cast<std::int32_t>(kCount), 0};
            count_desc.legacy_type = NameRef{static_cast<std::int32_t>(kIntProperty), 0};
            PropertyTagDescriptor label_desc{};
            label_desc.name = NameRef{static_cast<std::int32_t>(kLabel), 0};
            label_desc.legacy_type = NameRef{static_cast<std::int32_t>(kStrProperty), 0};
            std::vector<std::uint8_t> encoded_count;
            std::vector<std::uint8_t> encoded_label;
            CHECK(encode_property_entry(count_desc, int_bytes(7, swapped), ctx, encoded_count)
                      .has_value());
            CHECK(encode_property_entry(label_desc, fstring_bytes("a", swapped), ctx, encoded_label)
                      .has_value());
            struct_body_writer.write_bytes(encoded_count);
            struct_body_writer.write_bytes(encoded_label);
        }
        terminator(struct_body_writer);
        const Bytes struct_body = struct_body_writer.take_bytes();

        PropertyTagDescriptor inner{};
        inner.name = NameRef{static_cast<std::int32_t>(kNumbers), 0};
        inner.legacy_type = NameRef{static_cast<std::int32_t>(kStructProperty), 0};
        inner.legacy_struct_name = NameRef{static_cast<std::int32_t>(kOther), 0};
        inner.has_property_guid = true;
        inner.property_guid = libuasset::Guid{1, 2, 3, 4};
        std::vector<std::uint8_t> inner_entry;
        const ValueResult<PropertyTagLayout> inner_layout =
            encode_property_entry(inner, struct_body, ctx, inner_entry);
        CHECK(inner_layout.has_value());

        PropertyTagDescriptor outer{};
        outer.name = NameRef{static_cast<std::int32_t>(kNumbers), 0};
        outer.legacy_type = NameRef{static_cast<std::int32_t>(kArrayProperty), 0};
        outer.legacy_inner_type = NameRef{static_cast<std::int32_t>(kStructProperty), 0};
        BinaryWriter body(swapped);
        body.write_i32(1);
        body.write_bytes(inner_entry);
        std::vector<std::uint8_t> encoded;
        const ValueResult<PropertyTagLayout> outer_layout =
            encode_property_entry(outer, body.take_bytes(), ctx, encoded);
        if (!outer_layout)
            std::cerr << "outer encode: " << outer_layout.error().message << '\n';
        CHECK(outer_layout.has_value());
        BinaryWriter stream_writer(swapped);
        stream_writer.write_bytes(encoded);
        terminator(stream_writer);
        const Bytes stream = stream_writer.take_bytes();

        PropertyMutation mutation;
        mutation.path = fields({"Numbers"});
        PropertyPathSegment element;
        element.kind = PropertyPathSegment::Kind::container_element;
        element.index = 0;
        mutation.path.push_back(element);
        PropertyPathSegment field;
        field.kind = PropertyPathSegment::Kind::field;
        field.name = "Label";
        mutation.path.push_back(field);
        mutation.value = string_value("longer", PropertyMutationValueKind::string);
        const ValueResult<std::vector<std::uint8_t>> edited =
            edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
        if (!edited) {
            std::cerr << "legacy array<struct>: " << edited.error().message << '\n';
        }
        CHECK(edited.has_value());
        if (edited.has_value()) {
            ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
            CHECK(parsed.has_value());
            if (parsed.has_value()) {
                const TaggedPropertyTag& numbers = find_tag(*parsed, kNumbers);
                BinaryReader reader(
                    std::span<const std::uint8_t>(parsed->raw.data() + numbers.value_offset,
                                                  static_cast<std::size_t>(numbers.value_size)),
                    swapped);
                std::int32_t count = 0;
                CHECK(reader.read_i32(count) && count == 1);
                Diagnostics diagnostics;
                const VersionView versions(package->package.summary.versions,
                                           package->package.summary.custom_versions);
                ValueResult<TaggedPropertyTag> stored_inner = parse_single_legacy_property_tag(
                    reader, versions, package->package.names, package->package.limits, diagnostics);
                CHECK(stored_inner.has_value());
                if (stored_inner.has_value()) {
                    CHECK(stored_inner->root_type_name == "StructProperty");
                    CHECK(stored_inner->has_legacy_struct_name &&
                          stored_inner->legacy_struct_name.index ==
                              static_cast<std::int32_t>(kOther));
                    const libuasset::Guid expected_guid{1, 2, 3, 4};
                    CHECK(stored_inner->has_property_guid);
                    CHECK(stored_inner->property_guid == expected_guid);
                    CHECK(stored_inner->value_size > struct_body.size());
                }
            }
        }

        // Legacy Optional<StrProperty> variable-length inner update.
        PropertyTagDescriptor string_inner{};
        string_inner.name = NameRef{static_cast<std::int32_t>(kCount), 0};
        string_inner.legacy_type = NameRef{static_cast<std::int32_t>(kStrProperty), 0};
        std::vector<std::uint8_t> value_entry;
        CHECK(encode_property_entry(string_inner, fstring_bytes("a", swapped), ctx, value_entry)
                  .has_value());
        BinaryWriter optional_body(swapped);
        optional_body.write_i32(1);
        optional_body.write_bytes(value_entry);
        PropertyTagDescriptor optional_desc{};
        optional_desc.name = NameRef{static_cast<std::int32_t>(kOpt), 0};
        optional_desc.legacy_type = NameRef{static_cast<std::int32_t>(kOptionalProperty), 0};
        optional_desc.legacy_inner_type = NameRef{static_cast<std::int32_t>(kStrProperty), 0};
        std::vector<std::uint8_t> optional_encoded;
        CHECK(
            encode_property_entry(optional_desc, optional_body.take_bytes(), ctx, optional_encoded)
                .has_value());
        BinaryWriter optional_stream(swapped);
        optional_stream.write_bytes(optional_encoded);
        terminator(optional_stream);
        const Bytes opt_stream = optional_stream.take_bytes();
        PropertyMutation set;
        set.path = fields({"Opt"});
        set.operation = PropertyEditOperation::optional_set;
        set.value = string_value("changed string", PropertyMutationValueKind::string);
        const ValueResult<std::vector<std::uint8_t>> opt_edited =
            edit_tagged_stream_with_path(package->package, opt_stream, set.path, set);
        if (!opt_edited) {
            std::cerr << "legacy optional string: " << opt_edited.error().message << '\n';
        }
        CHECK(opt_edited.has_value());
    }
}

void test_snapshot_context_binding() {
    const bool swapped = false;
    const Bytes stream = fixture_stream(swapped, 5, "abc");
    BinaryWriter payload_writer(swapped);
    payload_writer.write_u8(0U);
    payload_writer.write_bytes(stream);
    payload_writer.write_i32(0);
    const Bytes payload = payload_writer.take_bytes();
    Handle package = make_package(swapped, payload, stream.size() + 1U);
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    PropertyMutation replacement;
    replacement.path = fields({"Outer", "Count"});
    replacement.value = int_value(55);
    replacement.enum_resolver.callback = &test_resolver_callback;
    replacement.enum_resolver.user_data = reinterpret_cast<void*>(0x1234);
    const std::uint64_t digest =
        libuasset::property_mutation_detail::mutation_context_digest(replacement);
    ValueResult<ObjectPropertySnapshot> snapshot =
        read_object_property_snapshot(package->package, 0U, digest);
    CHECK(snapshot.has_value());
    if (!snapshot.has_value()) {
        return;
    }
    PropertyMutation substituted = replacement;
    substituted.enum_resolver.user_data = reinterpret_cast<void*>(0x5678);
    CHECK(!mutate_object_property(package->package, *snapshot, substituted).has_value());
    std::span<const std::uint8_t> unchanged;
    CHECK(package->package.get_export_payload(0U, unchanged));
    CHECK(unchanged.size() == payload.size());
    const Status same = mutate_object_property(package->package, *snapshot, replacement);
    CHECK(same.has_value());
}

void test_target_identity_guid_snapshot_and_framing() {
    const bool swapped = false;
    // Duplicate names with distinct GUID selectors.
    {
        BinaryWriter writer(swapped);
        entry(writer, kCount, leaf(kIntProperty), int_bytes(1, swapped), 0U, std::int32_t{0},
              std::array<std::uint32_t, 4>{1, 2, 3, 4});
        entry(writer, kCount, leaf(kIntProperty), int_bytes(2, swapped), 0U, std::int32_t{0},
              std::array<std::uint32_t, 4>{5, 6, 7, 8});
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation mutation;
            mutation.path = fields({"Count"});
            mutation.value = int_value(9);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
            mutation.path[0].property_guid = libuasset::Guid{5, 6, 7, 8};
            const ValueResult<std::vector<std::uint8_t>> selected =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(selected.has_value());
        }
    }
    // Insert descriptor FName number must match the path.
    {
        BinaryWriter writer(swapped);
        terminator(writer);
        const Bytes empty_stream = writer.take_bytes();
        Handle package = make_package(swapped, empty_stream, empty_stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation insert;
            insert.operation = PropertyEditOperation::insert;
            insert.path = fields({"Count"});
            insert.field_descriptor = descriptor(kCount, leaf(kIntProperty));
            insert.field_descriptor->name.number = 1;
            insert.value = int_value(1);
            CHECK(!edit_tagged_stream_with_path(package->package, empty_stream, insert.path, insert)
                       .has_value());
            insert.field_descriptor->name.number = 0;
            CHECK(edit_tagged_stream_with_path(package->package, empty_stream, insert.path, insert)
                      .has_value());
        }
    }
    // Optional operations cannot carry trailing path steps.
    {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation mutation;
            mutation.path = fields({"Opt", "Count"});
            mutation.operation = PropertyEditOperation::optional_set;
            mutation.value = int_value(2);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
    // Snapshot cannot be replayed against another package instance.
    {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        BinaryWriter payload_writer(swapped);
        payload_writer.write_u8(0U);
        payload_writer.write_bytes(stream);
        payload_writer.write_i32(0); // no lazy GUID
        const Bytes payload = payload_writer.take_bytes();
        Handle first = make_package(swapped, payload, stream.size() + 1U);
        Handle second = make_package(swapped, payload, stream.size() + 1U);
        CHECK(first != nullptr && second != nullptr);
        if (first && second) {
            ValueResult<ObjectPropertySnapshot> snapshot =
                read_object_property_snapshot(first->package, 0U);
            CHECK(snapshot.has_value());
            if (snapshot.has_value()) {
                PropertyMutation mutation;
                mutation.path = fields({"Outer", "Count"});
                mutation.value = int_value(3);
                CHECK(!mutate_object_property(second->package, *snapshot, mutation).has_value());
            }
        }
    }
    // Opaque binary struct that looks tagged stays native and fails closed.
    {
        BinaryWriter tagged_body(swapped);
        entry(tagged_body, kCount, leaf(kIntProperty), int_bytes(7, swapped));
        terminator(tagged_body);
        BinaryWriter writer(swapped);
        entry(writer, kTarget, TypeNode{kStructProperty, {TypeNode{kOther, {leaf(kCore)}}}},
              tagged_body.take_bytes(), GTagFlagHasBinaryOrNativeSerialize);
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation mutation;
            mutation.path = fields({"Target", "Count"});
            mutation.value = int_value(1);
            const ValueResult<std::vector<std::uint8_t>> result =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            CHECK(!result.has_value());
            if (!result.has_value()) {
                CHECK(result.error().category == libuasset::ErrorCategory::unsupported_operation);
            }
        }
    }
    // Raw lazy retarget, malformed UTF-8, and enum membership policy refusals.
    {
        BinaryWriter writer(swapped);
        entry(writer, kOther, leaf(kLazyObjectProperty), int_bytes(0, swapped));
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation mutation;
            mutation.path = fields({"Other"});
            mutation.value.kind = PropertyMutationValueKind::raw_bytes;
            mutation.value.bytes = int_bytes(-1, swapped);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
    {
        BinaryWriter writer(swapped);
        BinaryWriter compact(swapped);
        compact.write_i32(2);
        compact.write_u8(0xFFU);
        compact.write_u8(0xFEU);
        entry(writer, kLabel, leaf(kUtf8StrProperty), compact.take_bytes());
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation mutation;
            mutation.path = fields({"Label"});
            mutation.value.kind = PropertyMutationValueKind::utf8_string;
            mutation.value.text = std::string("\xFF\xFE", 2);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
    // Descriptor cached type text must not override the serialized FName.
    {
        BinaryWriter writer(swapped);
        terminator(writer);
        const Bytes empty_stream = writer.take_bytes();
        Handle package = make_package(swapped, empty_stream, empty_stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation insert;
            insert.operation = PropertyEditOperation::insert;
            insert.path = fields({"Count"});
            insert.field_descriptor = descriptor(kCount, leaf(kIntProperty));
            insert.field_descriptor->type_tree.name.index = kFloatProperty;
            insert.field_descriptor->type_tree.name_text = "IntProperty";
            insert.value = int_value(1);
            CHECK(!edit_tagged_stream_with_path(package->package, empty_stream, insert.path, insert)
                       .has_value());
        }
    }
    // Optional value step must use index zero.
    {
        const Bytes stream = fixture_stream(swapped, 5, "abc", std::int32_t{4});
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation mutation;
            mutation.path =
                container(fields({"Opt"}), PropertyPathSegment::Kind::optional_value, 99);
            mutation.value = int_value(7);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
    // Package parse tag limit must bound insertion.
    {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            package->package.limits.max_property_tags = 1U;
            PropertyMutation mutation;
            mutation.path = fields({"Count"});
            mutation.operation = PropertyEditOperation::insert;
            mutation.field_descriptor = descriptor(kCount, leaf(kIntProperty));
            mutation.value = int_value(1);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
    // Trailing FieldPath dot is rejected.
    {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            package->package.summary.custom_versions.set(
                libuasset::kFortniteMainBranchObjectVersionKey,
                libuasset::custom_version::kFortniteMainFieldPathOwnerSerialization);
            BinaryWriter writer(swapped);
            writer.write_i32(0);
            writer.write_i32(0);
            entry(writer, kTarget, leaf(kFieldPathProperty), writer.take_bytes());
            terminator(writer);
            const Bytes field_path_stream = writer.take_bytes();
            PropertyMutation mutation;
            mutation.path = fields({"Target"});
            mutation.value = name_value("Outer.", PropertyMutationValueKind::field_path);
            CHECK(!edit_tagged_stream_with_path(package->package, field_path_stream, mutation.path,
                                                mutation)
                       .has_value());
        }
    }
    // Caller immutable schema resolves an otherwise opaque fixed-width struct.
    {
        BinaryWriter writer(swapped);
        Bytes body;
        {
            BinaryWriter fields(swapped);
            fields.write_i32(5);
            fields.write_i32(6);
            body = fields.take_bytes();
        }
        entry(writer, kTarget, TypeNode{kStructProperty, {leaf(kOther)}}, body);
        terminator(writer);
        const Bytes stream = writer.take_bytes();
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            libuasset::immutable_struct::FieldSchema a{};
            a.name = "A";
            a.type.name = "IntProperty";
            libuasset::immutable_struct::FieldSchema b{};
            b.name = "B";
            b.type.name = "IntProperty";
            std::shared_ptr<std::vector<libuasset::immutable_struct::FieldSchema>> schema =
                std::make_shared<std::vector<libuasset::immutable_struct::FieldSchema>>();
            schema->push_back(std::move(a));
            schema->push_back(std::move(b));
            PropertyMutation mutation;
            mutation.path = fields({"Target", "B"});
            mutation.value = int_value(9);
            mutation.immutable_fields = schema;
            mutation.immutable_struct_name = "Other";
            const ValueResult<std::vector<std::uint8_t>> edited =
                edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation);
            if (!edited) {
                std::cerr << "schema: " << edited.error().message << '\n';
            }
            CHECK(edited.has_value());
            if (edited.has_value()) {
                ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
                CHECK(parsed.has_value());
                if (parsed.has_value()) {
                    const TaggedPropertyTag& target = find_tag(*parsed, kTarget);
                    BinaryReader reader(
                        std::span<const std::uint8_t>(parsed->raw.data() + target.value_offset, 8),
                        swapped);
                    std::int32_t first = 0, second = 0;
                    CHECK(reader.read_i32(first) && reader.read_i32(second));
                    CHECK(first == 5 && second == 9);
                }
            }
            mutation.path = fields({"Target", "C"});
            CHECK(!edit_tagged_stream_with_path(package->package, stream, mutation.path, mutation)
                       .has_value());
        }
    }
    // Map key/value steps cannot remove the whole pair.
    {
        const Bytes stream = fixture_stream(swapped, 5, "abc");
        Handle package = make_package(swapped, stream, stream.size());
        CHECK(package != nullptr);
        if (package) {
            PropertyMutation remove;
            remove.operation = PropertyEditOperation::remove;
            remove.path = container(fields({"MapValue"}), PropertyPathSegment::Kind::map_value, 0);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, remove.path, remove)
                       .has_value());
            PropertyMutation pair;
            pair.path =
                container(fields({"MapValue"}), PropertyPathSegment::Kind::container_element, 0);
            pair.value = int_value(5);
            CHECK(!edit_tagged_stream_with_path(package->package, stream, pair.path, pair)
                       .has_value());
        }
    }
}

namespace reentrant {

enum class ResolverRole : std::uint8_t {
    observed,
    runs_inner,
};

struct Scenario {
    const libuasset::Package* package = nullptr;
    PropertyMutation inner_mutation;
    std::vector<std::uint8_t> bytes;
    ResolverRole role = ResolverRole::observed;
    int calls = 0;
    int nested_calls = 0;
    bool reentrant_flag = false;
    std::optional<libuasset::ErrorCategory> inner_error;
    const char* members[2] = {nullptr, nullptr};
    std::int64_t member_values[2] = {0, 0};
    std::size_t member_count = 0U;
};

ValueResult<std::optional<libuasset::EnumSchemaDefinition>>
make_enum_schema(const Scenario& scenario) {
    libuasset::EnumSchemaDefinition schema{};
    schema.storage_width = 1U;
    schema.storage_unsigned = true;
    for (std::size_t index = 0U; index < scenario.member_count; ++index) {
        schema.members.push_back(libuasset::EnumSchemaMember{
            scenario.members[index], static_cast<std::int64_t>(scenario.member_values[index])});
    }
    return std::optional<libuasset::EnumSchemaDefinition>{schema};
}

ValueResult<std::optional<libuasset::EnumSchemaDefinition>>
inner_resolver(void* user_data, std::string_view enum_path, std::uint64_t, const char*,
               const libuasset::ParseLimits&) {
    Scenario& scenario = *static_cast<Scenario*>(user_data);
    if (enum_path.empty() || scenario.reentrant_flag) {
        return std::unexpected(libuasset::make_error(libuasset::ErrorCategory::invalid_argument,
                                                     "reentrant context mismatch",
                                                     "property-mutation-test"));
    }
    ++scenario.calls;
    if (scenario.role != ResolverRole::runs_inner) {
        return make_enum_schema(scenario);
    }
    ++scenario.nested_calls;
    scenario.reentrant_flag = true;
    const PropertyMutation inner = scenario.inner_mutation;
    {
        const libuasset::ValueResult<std::vector<std::uint8_t>> nested =
            libuasset::edit_tagged_stream_with_path(*scenario.package, scenario.bytes, inner.path,
                                                    inner);
        if (nested) {
            scenario.bytes = *nested;
        } else {
            scenario.inner_error = nested.error().category;
        }
    }
    scenario.reentrant_flag = false;
    return make_enum_schema(scenario);
}

} // namespace reentrant

void test_reentrant_explicit_context() {
    const bool swapped = false;
    const Bytes fixture = fixture_stream(swapped, 5, "abc");
    Handle package = make_package(swapped, fixture, fixture.size());
    CHECK(package != nullptr);
    if (!package) {
        return;
    }
    reentrant::Scenario scenario{};
    scenario.package = &package->package;
    PropertyMutation outer;
    outer.path = fields({"EnumName"});
    outer.value = name_value("Munich", PropertyMutationValueKind::enum_name);
    outer.enum_resolver.callback = &reentrant::inner_resolver;
    outer.enum_resolver.user_data = &scenario;
    PropertyMutation inner;
    inner.path = fields({"EnumName"});
    inner.value = name_value("Other", PropertyMutationValueKind::enum_name);
    CHECK(libuasset::property_mutation_detail::mutation_context_digest(outer) !=
          libuasset::property_mutation_detail::mutation_context_digest(inner));

    // Nested edit without a resolver must fail closed, not inherit outer state; the
    // outer edit keeps its own resolver after the nested call returns.
    scenario.role = reentrant::ResolverRole::runs_inner;
    scenario.members[0] = "Munich";
    scenario.members[1] = "Other";
    scenario.member_values[0] = 1;
    scenario.member_values[1] = 2;
    scenario.member_count = 2U;
    scenario.inner_mutation = inner;
    scenario.bytes = fixture;
    const libuasset::ValueResult<std::vector<std::uint8_t>> edited =
        edit_tagged_stream_with_path(package->package, fixture, outer.path, outer);
    CHECK(edited.has_value());
    CHECK(scenario.calls == 1);
    CHECK(scenario.nested_calls == 1);
    CHECK(!scenario.reentrant_flag);
    CHECK(scenario.inner_error.has_value());
    if (scenario.inner_error.has_value()) {
        CHECK(*scenario.inner_error == libuasset::ErrorCategory::schema_unresolved);
    }
    if (edited.has_value()) {
        ValueResult<TaggedPropertyStream> parsed = parse(*edited, swapped, package);
        CHECK(parsed.has_value());
        if (parsed.has_value()) {
            const TaggedPropertyTag& tag = find_tag(*parsed, kEnumName);
            BinaryReader reader(
                std::span<const std::uint8_t>(parsed->raw.data() + tag.value_offset, 8), swapped);
            NameRef ref{};
            CHECK(reader.read_name_ref(ref) && ref.index == static_cast<std::int32_t>(kMunich));
        }
    }

    // A different resolver context must observe only its own schema and digest, and a
    // resolver mismatch is still rejected by the snapshot digest check.
    scenario.role = reentrant::ResolverRole::observed;
    scenario.calls = 0;
    scenario.nested_calls = 0;
    scenario.inner_error.reset();
    scenario.member_count = 2U;
    scenario.members[0] = "Munich";
    scenario.members[1] = "Other";
    scenario.member_values[0] = 1;
    scenario.member_values[1] = 2;
    scenario.inner_mutation = inner;
    scenario.inner_mutation.enum_resolver.callback = &reentrant::inner_resolver;
    scenario.inner_mutation.enum_resolver.user_data = &scenario;
    CHECK(libuasset::property_mutation_detail::mutation_context_digest(outer) !=
          libuasset::property_mutation_detail::mutation_context_digest(inner));
    const libuasset::ValueResult<std::vector<std::uint8_t>> inner_edited =
        edit_tagged_stream_with_path(package->package, fixture, inner.path,
                                     scenario.inner_mutation);
    CHECK(inner_edited.has_value());
    CHECK(scenario.calls == 1);
    CHECK(scenario.nested_calls == 0);
    CHECK(!scenario.inner_error.has_value());
    scenario.member_count = 1U;
    scenario.members[0] = "Munich";
    scenario.member_values[0] = 1;
    const libuasset::ValueResult<std::vector<std::uint8_t>> outer_after =
        edit_tagged_stream_with_path(package->package, fixture, outer.path, outer);
    CHECK(outer_after.has_value());

    // Snapshot binding captures the explicit context digest; a mismatched resolver fails
    // before any edit is applied.
    {
        BinaryWriter payload_writer(swapped);
        payload_writer.write_u8(0U);
        payload_writer.write_bytes(fixture);
        payload_writer.write_i32(0);
        const Bytes payload = payload_writer.take_bytes();
        Handle bound = make_package(swapped, payload, fixture.size() + 1U);
        CHECK(bound != nullptr);
        if (!bound) {
            return;
        }
        const std::uint64_t digest =
            libuasset::property_mutation_detail::mutation_context_digest(outer);
        ValueResult<ObjectPropertySnapshot> snapshot =
            read_object_property_snapshot(bound->package, 0U, digest);
        CHECK(snapshot.has_value());
        if (!snapshot.has_value()) {
            return;
        }
        PropertyMutation mismatched = outer;
        mismatched.enum_resolver.user_data = reinterpret_cast<void*>(0x5678);
        CHECK(!mutate_object_property(bound->package, *snapshot, mismatched).has_value());
        CHECK(mutate_object_property(bound->package, *snapshot, outer).has_value());
    }
}

ValueResult<std::optional<libuasset::EnumSchemaDefinition>>
test_resolver_callback(void*, std::string_view, std::uint64_t, const char*,
                       const libuasset::ParseLimits&) {
    return std::optional<libuasset::EnumSchemaDefinition>{};
}

} // namespace

int main() {
    test_package_transaction();
    test_leaf_and_struct_mutations();
    test_container_mutations();
    test_other_leaf_codes();
    test_native_struct_edit();
    test_field_path_and_text();
    test_text_and_delegate();
    test_set_and_delegate();
    test_rollback_and_malformed();
    test_target_identity_guid_snapshot_and_framing();
    test_legacy_inner_tags();
    test_legacy_array_of_structs_and_optional_string();
    test_snapshot_context_binding();
    test_reentrant_explicit_context();
    return GFailures == 0 ? 0 : 1;
}
