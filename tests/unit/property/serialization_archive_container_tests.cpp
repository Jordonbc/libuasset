// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "core/versioning.h"
#include "package/package.h"
#include "property/container_value_encode.h"
#include "property/container_value_wire.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::NumericKind;
using libuasset::NumericType;
using libuasset::NumericValue;
using libuasset::Package;
using libuasset::ValueResult;
using namespace libuasset::container_detail;

/** Builds a modern UE5 package fixture with a small named table. */
Package make_modern_package(bool swapped, std::int32_t ue5) {
    Package package;
    package.byte_swapped = swapped;
    package.summary.versions.ue4 = libuasset::kCurrentUE4Version;
    package.summary.versions.ue5 = ue5;
    libuasset::NameTable names;
    for (const char* text :
         {"None", "Field", "IntProperty", "BoolProperty", "StrProperty", "OptionalProperty"}) {
        libuasset::NameEntry entry;
        entry.name = libuasset::FString::from_ascii(text);
        names.push_back(std::move(entry));
    }
    package.names = std::move(names);
    package.summary.name_count = static_cast<std::uint32_t>(package.names.size());
    return package;
}

void append_i32(std::vector<std::uint8_t>& out, std::int32_t value, bool swapped) {
    const std::uint32_t word = static_cast<std::uint32_t>(value);
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = (swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((word >> shift) & 0xFFU));
    }
}

TypeSpec array_of(ContainerValueKind child_kind, NumericKind numeric = NumericKind::none) {
    TypeSpec type;
    type.kind = ContainerValueKind::array;
    TypeSpec child;
    child.kind = child_kind;
    child.numeric_kind = numeric;
    type.children.push_back(std::move(child));
    return type;
}

void test_shared_predicates_and_counts() {
    CHECK(is_container_value_kind(ContainerValueKind::array));
    CHECK(is_container_value_kind(ContainerValueKind::optional));
    CHECK(!is_container_value_kind(ContainerValueKind::numeric));
    CHECK(is_unary_container_kind(ContainerValueKind::array));
    CHECK(is_unary_container_kind(ContainerValueKind::optional));
    CHECK(!is_unary_container_kind(ContainerValueKind::set));
    CHECK(is_replace_sentinel(-1));
    CHECK(!is_replace_sentinel(0));

    TypeSpec overridden;
    overridden.kind = ContainerValueKind::array;
    overridden.flags = GStepFlagOverrideRecord;
    CHECK(is_override_record(overridden));
    bool include_shadowed = false;
    CHECK(!override_record_supported(libuasset::ue5_version::kPropertyTagExtension - 1, overridden,
                                     include_shadowed));
    CHECK(override_record_supported(libuasset::ue5_version::kPropertyTagExtension, overridden,
                                    include_shadowed));
    CHECK(!include_shadowed);
    CHECK(override_record_supported(libuasset::ue5_version::kOsSubObjectShadowSerialization,
                                    overridden, include_shadowed));
    CHECK(include_shadowed);
    overridden.flags |= GStepFlagOverrideOmitShadowed;
    CHECK(!override_shadowed_available(libuasset::ue5_version::kOsSubObjectShadowSerialization,
                                       overridden));

    Limits limits;
    limits.max_container_elements = 4U;
    limits.max_nodes = 6U;
    CHECK(container_count_fits(4, limits, 2U));
    CHECK(!container_count_fits(-1, limits, 0U));
    CHECK(!container_count_fits(5, limits, 0U));
    CHECK(!container_count_fits(4, limits, 3U));
    CHECK(container_node_available(5U, limits));
    CHECK(!container_node_available(6U, limits));
    CHECK(encode_count_fits(4U, limits));
    CHECK(!encode_count_fits(5U, limits));
    limits.max_strings = 2U;
    limits.max_string_wire = 8U;
    CHECK(container_string_count_available(1U, limits));
    CHECK(!container_string_count_available(2U, limits));
    CHECK(container_string_wire_available(3U, 5U, limits));
    CHECK(!container_string_wire_available(4U, 5U, limits));
}

void test_leaf_codec_byte_orders() {
    for (const bool swapped : {false, true}) {
        std::array<std::uint8_t, GContainerNumericMaxWidth> bytes{};
        const NumericType* i32 = libuasset::numeric_type(NumericKind::int32);
        CHECK(i32 != nullptr);
        if (i32 == nullptr)
            return;
        NumericValue value{};
        value.kind = NumericKind::int32;
        value.value.i32 = 0x11223344;
        CHECK(encode_container_numeric(*i32, swapped, value, bytes).has_value());
        const std::uint8_t expected_le[4] = {0x44U, 0x33U, 0x22U, 0x11U};
        const std::uint8_t expected_be[4] = {0x11U, 0x22U, 0x33U, 0x44U};
        const std::uint8_t* expected = swapped ? expected_be : expected_le;
        for (std::size_t index = 0U; index < 4U; ++index) {
            CHECK(bytes[index] == expected[index]);
        }
        const ValueResult<NumericValue> decoded = decode_container_numeric(
            *i32, swapped, std::span<const std::uint8_t>(bytes.data(), 4U));
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->kind == NumericKind::int32 && decoded->value.i32 == 0x11223344);
        }
    }
    CHECK(is_valid_nested_bool_byte(0U));
    CHECK(is_valid_nested_bool_byte(1U));
    CHECK(!is_valid_nested_bool_byte(2U));
}

void test_name_leaf_shared() {
    for (const bool swapped : {false, true}) {
        const Package package = make_modern_package(swapped, 1018);
        Context context;
        context.package = &package;
        context.swapped = swapped;

        libuasset::BinaryWriter writer(swapped);
        libuasset::SaveArchive save(writer, make_archive_context(context));
        const NameRef ref{1, -7};
        CHECK(write_container_name_leaf(save, context, ref).has_value());
        const std::vector<std::uint8_t> expected = [&] {
            std::vector<std::uint8_t> out;
            append_i32(out, 1, swapped);
            append_i32(out, -7, swapped);
            return out;
        }();
        CHECK(writer.bytes() == expected);
        // Missing index is rejected before writing.
        libuasset::BinaryWriter rejected_writer(swapped);
        libuasset::SaveArchive rejected(rejected_writer, make_archive_context(context));
        CHECK(!write_container_name_leaf(rejected, context, NameRef{99, 0}).has_value());

        libuasset::BinaryReader reader(expected, swapped);
        libuasset::LoadArchive load(reader, make_archive_context(context));
        const ContainerNameLeafRead decoded = read_container_name_leaf(load, context);
        CHECK(decoded.valid());
        CHECK(decoded.name.index == 1 && decoded.name.number == -7);
        CHECK(decoded.offset == 8U);

        // Truncated number reports cursor after the 4-byte index.
        std::vector<std::uint8_t> truncated;
        append_i32(truncated, 1, swapped);
        libuasset::BinaryReader truncated_reader(truncated, swapped);
        libuasset::LoadArchive truncated_load(truncated_reader, make_archive_context(context));
        const ContainerNameLeafRead short_read = read_container_name_leaf(truncated_load, context);
        CHECK(!short_read.valid());
        CHECK(short_read.offset == 4U);
        CHECK(std::string(short_read.message) == "Truncated FName container leaf");

        // Out-of-table index reports cursor after both words.
        std::vector<std::uint8_t> outside;
        append_i32(outside, 99, swapped);
        append_i32(outside, 0, swapped);
        libuasset::BinaryReader outside_reader(outside, swapped);
        libuasset::LoadArchive outside_load(outside_reader, make_archive_context(context));
        const ContainerNameLeafRead outside_read = read_container_name_leaf(outside_load, context);
        CHECK(!outside_read.valid());
        CHECK(outside_read.offset == 8U);
        CHECK(std::string(outside_read.message) == "Nested FName is outside the package table");
    }
}

void test_encode_name_budget_before_write() {
    for (const bool swapped : {false, true}) {
        Package package = make_modern_package(swapped, 1018);
        Context context;
        context.package = &package;
        context.swapped = swapped;
        TypeSpec type;
        type.kind = ContainerValueKind::optional;
        TypeSpec inner;
        inner.kind = ContainerValueKind::name;
        type.children.push_back(std::move(inner));
        Value root;
        root.kind = ContainerValueKind::optional;
        Value child;
        child.kind = ContainerValueKind::name;
        child.name = NameRef{1, 0};
        root.children.push_back(std::move(child));

        // Element count=1 (4 bytes) plus presence=1 (4 bytes) leaves no room for the 8-byte name.
        Context tight = context;
        tight.limits.max_value_bytes = 8U;
        const ValueResult<std::vector<std::uint8_t>> over_budget = encode_value(type, root, tight);
        CHECK(!over_budget.has_value());
        if (!over_budget) {
            CHECK(over_budget.error().category == ErrorCategory::unsupported_operation);
            CHECK(std::string(over_budget.error().message) ==
                  "Encoded container exceeds the byte budget");
        }

        // Invalid name index is rejected before the 8-byte budget is charged.
        Value bad = root;
        bad.children[0].name = NameRef{99, 0};
        Context tiny = context;
        tiny.limits.max_value_bytes = 9U; /* count + presence fit, name does not */
        const ValueResult<std::vector<std::uint8_t>> bad_name = encode_value(type, bad, tiny);
        CHECK(!bad_name.has_value());
        if (!bad_name) {
            CHECK(bad_name.error().category == ErrorCategory::invalid_argument);
        }
        const ValueResult<std::vector<std::uint8_t>> bad_name_full =
            encode_value(type, bad, context);
        CHECK(!bad_name_full.has_value());
        if (!bad_name_full) {
            CHECK(bad_name_full.error().category == ErrorCategory::invalid_argument);
        }
    }
}

void test_legacy_optional_and_array_child_ordering() {
    const Package package = make_modern_package(false, 1011);
    Context context;
    context.package = &package;
    context.swapped = false;

    // Legacy optional of int32: presence bool32, inner tag, then element bytes.
    TypeSpec optional;
    optional.kind = ContainerValueKind::optional;
    optional.flags = GStepFlagLegacyInnerTag;
    optional.legacy_tag_present = true;
    optional.legacy_property_name = NameRef{1, 0};
    optional.legacy_type_name = NameRef{2, 0};
    TypeSpec inner_int;
    inner_int.kind = ContainerValueKind::numeric;
    inner_int.numeric_kind = NumericKind::int32;
    inner_int.type_name = "IntProperty";
    optional.children.push_back(inner_int);
    Value root;
    root.kind = ContainerValueKind::optional;
    Value child;
    child.kind = ContainerValueKind::numeric;
    child.numeric = NumericValue{};
    child.numeric.kind = NumericKind::int32;
    child.numeric.value.i32 = 42;
    root.children.push_back(std::move(child));
    const ValueResult<std::vector<std::uint8_t>> encoded = encode_value(optional, root, context);
    CHECK(encoded.has_value());
    if (encoded) {
        // Presence(4) + tag[prop(8)+type(8)+size(4)+index(4)+guid(1)+ext(1)] + 42.
        CHECK(encoded->size() == 4U + 8U + 8U + 4U + 4U + 1U + 1U + 4U);
        const std::uint8_t tail[4] = {42U, 0U, 0U, 0U};
        CHECK(std::equal(tail, tail + 4U, encoded->end() - 4U));
    }
}

void test_nested_legacy_optional_both_orders() {
    for (const bool swapped : {false, true}) {
        const Package package = make_modern_package(swapped, 1011);
        Context context;
        context.package = &package;
        context.swapped = swapped;

        TypeSpec inner_int;
        inner_int.kind = ContainerValueKind::numeric;
        inner_int.numeric_kind = NumericKind::int32;
        inner_int.type_name = "IntProperty";

        TypeSpec inner_optional;
        inner_optional.kind = ContainerValueKind::optional;
        inner_optional.type_name = "OptionalProperty";
        inner_optional.flags = GStepFlagLegacyInnerTag;
        inner_optional.legacy_tag_present = true;
        inner_optional.legacy_property_name = NameRef{1, 0};
        inner_optional.legacy_type_name = NameRef{2, 0};
        inner_optional.children.push_back(inner_int);

        TypeSpec outer_optional;
        outer_optional.kind = ContainerValueKind::optional;
        outer_optional.type_name = "OptionalProperty";
        outer_optional.flags = GStepFlagLegacyInnerTag;
        outer_optional.legacy_tag_present = true;
        outer_optional.legacy_property_name = NameRef{1, 0};
        outer_optional.legacy_type_name = NameRef{5, 0}; /* OptionalProperty */
        outer_optional.legacy_inner_type_name = NameRef{2, 0};
        outer_optional.children.push_back(inner_optional);

        Value root;
        root.kind = ContainerValueKind::optional;
        Value inner_value;
        inner_value.kind = ContainerValueKind::optional;
        Value leaf;
        leaf.kind = ContainerValueKind::numeric;
        leaf.numeric = NumericValue{};
        leaf.numeric.kind = NumericKind::int32;
        leaf.numeric.value.i32 = 42;
        inner_value.children.push_back(std::move(leaf));
        root.children.push_back(std::move(inner_value));

        const ValueResult<std::vector<std::uint8_t>> encoded =
            encode_value(outer_optional, root, context);
        CHECK(encoded.has_value());
        if (!encoded)
            continue;

        std::vector<std::uint8_t> expected;
        append_i32(expected, 1, swapped); /* outer optional present */
        append_i32(expected, 1, swapped); /* outer tag property name index */
        append_i32(expected, 0, swapped);
        append_i32(expected, 5, swapped); /* outer tag type name OptionalProperty */
        append_i32(expected, 0, swapped);
        // The inner bytes are the nested optional encoding.
        std::vector<std::uint8_t> inner_bytes;
        append_i32(inner_bytes, 1, swapped); /* inner optional present */
        append_i32(inner_bytes, 1, swapped); /* inner tag property name index */
        append_i32(inner_bytes, 0, swapped);
        append_i32(inner_bytes, 2, swapped); /* inner tag type name IntProperty */
        append_i32(inner_bytes, 0, swapped);
        append_i32(inner_bytes, 4, swapped); /* inner tag Size */
        append_i32(inner_bytes, 0, swapped);
        inner_bytes.push_back(0U); /* property GUID present */
        inner_bytes.push_back(0U); /* extension mask */
        append_i32(inner_bytes, 42, swapped);
        append_i32(expected, static_cast<std::int32_t>(inner_bytes.size()), swapped);
        append_i32(expected, 0, swapped);
        append_i32(expected, 2, swapped); /* outer inner type name FName index */
        append_i32(expected, 0, swapped);
        expected.push_back(0U); /* property GUID present */
        expected.push_back(0U); /* extension mask */
        expected.insert(expected.end(), inner_bytes.begin(), inner_bytes.end());
        CHECK(*encoded == expected);
    }
}

void test_array_roundtrip_both_orders() {
    for (const bool swapped : {false, true}) {
        Package package = make_modern_package(swapped, 1018);
        Context context;
        context.package = &package;
        context.swapped = swapped;
        TypeSpec type = array_of(ContainerValueKind::numeric, NumericKind::int32);
        Value root;
        root.kind = ContainerValueKind::array;
        Value first;
        first.kind = ContainerValueKind::numeric;
        first.numeric = NumericValue{};
        first.numeric.kind = NumericKind::int32;
        first.numeric.value.i32 = 7;
        Value second = first;
        second.numeric.value.i32 = -2;
        root.children.push_back(std::move(first));
        root.children.push_back(std::move(second));
        const ValueResult<std::vector<std::uint8_t>> encoded = encode_value(type, root, context);
        CHECK(encoded.has_value());
        if (!encoded) {
            continue;
        }
        std::vector<std::uint8_t> expected;
        append_i32(expected, 2, swapped);
        append_i32(expected, 7, swapped);
        append_i32(expected, -2, swapped);
        CHECK(*encoded == expected);
        const ValueResult<Value> decoded = decode_value(type, *encoded, context);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->children.size() == 2U);
            CHECK(decoded->children[0].numeric.value.i32 == 7);
            CHECK(decoded->children[1].numeric.value.i32 == -2);
        }
    }
}

void test_decode_count_and_depth_errors() {
    const Package package = make_modern_package(false, 1018);
    Context context;
    context.package = &package;
    context.swapped = false;
    const TypeSpec type = array_of(ContainerValueKind::numeric, NumericKind::int32);
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, -1, false);
        const ValueResult<Value> decoded = decode_value(type, bytes, context);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == ErrorCategory::malformed_property);
            CHECK(std::string(decoded.error().message) == "Array element count is invalid");
        }
    }
    {
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1, false);
        append_i32(bytes, 5, false);
        bytes.push_back(0xAAU);
        const ValueResult<Value> decoded = decode_value(type, bytes, context);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(std::string(decoded.error().message) ==
                  "Unexpected bytes after the container value");
        }
    }
    {
        Context tight = context;
        tight.limits.max_depth = 1U;
        TypeSpec nested = array_of(ContainerValueKind::array);
        nested.children[0].children.push_back(TypeSpec{});
        nested.children[0].children[0].kind = ContainerValueKind::numeric;
        nested.children[0].children[0].numeric_kind = NumericKind::int32;
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1, false);
        append_i32(bytes, 1, false);
        append_i32(bytes, 3, false);
        const ValueResult<Value> decoded = decode_value(nested, bytes, tight);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == ErrorCategory::malformed_property);
            CHECK(std::string(decoded.error().message) ==
                  "Container value nesting exceeds the depth limit");
        }
    }
}

void test_inline_soft_path_name_errors() {
    Package package = make_modern_package(false, 1018);
    package.summary.soft_object_paths_count = 0;
    package.summary.custom_versions.set(
        libuasset::kFortniteMainBranchObjectVersionKey,
        libuasset::custom_version::kFortniteMainSoftObjectPathUtf8SubPaths);
    Context context;
    context.package = &package;
    context.swapped = false;
    TypeSpec soft;
    soft.kind = ContainerValueKind::soft_path;

    {
        // Truncated second FName: message and cursor offset after the 4-byte partial index.
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1, false); /* package name index */
        append_i32(bytes, 0, false); /* package name number */
        append_i32(bytes, 2, false); /* asset name index; number missing */
        const ValueResult<Value> decoded = decode_value(soft, bytes, context);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == ErrorCategory::malformed_property);
            CHECK(std::string(decoded.error().message) == "Truncated inline soft path names");
            CHECK(decoded.error().has_offset && decoded.error().offset == 12U);
        }
    }
    {
        // Out-of-table second FName after both refs were read.
        std::vector<std::uint8_t> bytes;
        append_i32(bytes, 1, false);
        append_i32(bytes, 0, false);
        append_i32(bytes, 99, false);
        append_i32(bytes, 0, false);
        const ValueResult<Value> decoded = decode_value(soft, bytes, context);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == ErrorCategory::malformed_property);
            CHECK(std::string(decoded.error().message) ==
                  "Inline soft path name is outside the table");
            CHECK(decoded.error().has_offset && decoded.error().offset == 16U);
        }
    }
}

void test_override_gate_shared() {
    const Package legacy =
        make_modern_package(false, libuasset::ue5_version::kPropertyTagExtension - 1);
    Context legacy_context;
    legacy_context.package = &legacy;
    TypeSpec overridden = array_of(ContainerValueKind::numeric, NumericKind::int32);
    overridden.flags = GStepFlagOverrideRecord;
    std::vector<std::uint8_t> bytes;
    append_i32(bytes, 0, false);
    const ValueResult<Value> legacy_decoded = decode_value(overridden, bytes, legacy_context);
    CHECK(!legacy_decoded.has_value());
    if (!legacy_decoded) {
        CHECK(legacy_decoded.error().category == ErrorCategory::unsupported_operation);
    }
}

} // namespace

int main() {
    test_shared_predicates_and_counts();
    test_leaf_codec_byte_orders();
    test_name_leaf_shared();
    test_encode_name_budget_before_write();
    test_legacy_optional_and_array_child_ordering();
    test_nested_legacy_optional_both_orders();
    test_inline_soft_path_name_errors();
    test_array_roundtrip_both_orders();
    test_decode_count_and_depth_errors();
    test_override_gate_shared();
    if (GFailures == 0) {
        std::printf("[PASS] unit.serialization_archive_container\n");
        return 0;
    }
    std::fprintf(stderr, "%d serialization archive container check(s) failed\n", GFailures);
    return 1;
}
