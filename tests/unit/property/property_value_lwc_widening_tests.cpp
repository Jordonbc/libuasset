// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/values.h>

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_types.h"
#include "package/package.h"
#include "package/package_tables.h"
#include "property/properties.h"
#include "property/property_values.h"

namespace {

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                           \
            return false;                                                                          \
        }                                                                                          \
    } while (false)

constexpr std::uint32_t GPropertyName = 1U;
constexpr std::uint32_t GStructPropertyName = 2U;
constexpr std::uint32_t GPrelwcUe5 = 1003U;
constexpr std::uint32_t GLwcUe5 = 1004U;
constexpr std::uint32_t GFloatValues[4] = {0x3f800000U, 0x40000000U, 0x40400000U, 0x40800000U};

struct Names {
    libuasset::NameTable table;
};

void add_name(libuasset::NameTable& table, const char* text) {
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(text);
    table.entries().push_back(std::move(entry));
}

Names make_names() {
    Names names;
    add_name(names.table, "None");
    add_name(names.table, "Field");
    add_name(names.table, "StructProperty");
    add_name(names.table, "Vector");
    add_name(names.table, "Rotator");
    add_name(names.table, "Matrix");
    add_name(names.table, "Box");
    add_name(names.table, "Vector2D");
    add_name(names.table, "Vector4");
    add_name(names.table, "Vector3f");
    add_name(names.table, "Box3f");
    return names;
}

libuasset::Package make_package(const Names& names, bool swapped, std::uint32_t ue5) {
    libuasset::Package package;
    package.names = names.table;
    package.summary.versions.legacy_file_version = -9;
    package.summary.versions.legacy_ue3_version = 864;
    package.summary.versions.ue4 = 522;
    package.summary.versions.ue5 = static_cast<std::int32_t>(ue5);
    package.summary.versions.licensee = 0;
    package.byte_swapped = swapped;
    package.summary.byte_swapped = swapped;
    return package;
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 4U; ++index) {
        const std::uint32_t shift = (swapped ? 3U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_u64(std::vector<std::uint8_t>& out, std::uint64_t value, bool swapped) {
    for (std::uint32_t index = 0U; index < 8U; ++index) {
        const std::uint32_t shift = (swapped ? 7U - index : index) * 8U;
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_floats(std::vector<std::uint8_t>& out, std::size_t count, bool swapped) {
    for (std::size_t index = 0U; index < count; ++index) {
        append_u32(out, GFloatValues[index % 4U], swapped);
    }
}

void append_doubles(std::vector<std::uint8_t>& out, std::size_t count, bool swapped) {
    for (std::size_t index = 0U; index < count; ++index) {
        const std::uint32_t bits = GFloatValues[index % 4U];
        const float value = std::bit_cast<float>(bits);
        const double wide = static_cast<double>(value);
        std::uint64_t wide_bits = 0U;
        std::memcpy(&wide_bits, &wide, sizeof(wide_bits));
        append_u64(out, wide_bits, swapped);
    }
}

libuasset::TaggedPropertyTag make_struct_tag(std::uint32_t struct_name, std::size_t size) {
    libuasset::TaggedPropertyTag tag;
    tag.name = libuasset::NameRef{static_cast<std::int32_t>(GPropertyName), 0};
    tag.name_text = "Field";
    tag.modern = false;
    tag.root_type_name = "StructProperty";
    tag.legacy_type = libuasset::NameRef{static_cast<std::int32_t>(GStructPropertyName), 0};
    tag.size = static_cast<std::int32_t>(size);
    tag.has_legacy_struct_name = true;
    tag.legacy_struct_name = libuasset::NameRef{static_cast<std::int32_t>(struct_name), 0};
    tag.has_value_bytes = true;
    tag.value_size = size;
    return tag;
}

bool field_text_equals(const libuasset::DecodedPropertyValue& document,
                       const libuasset::DecodedValueNode& node, const char* text) {
    const libuasset::ValueTextSpan& span = node.property_name_text;
    return span.length == std::strlen(text) &&
           span.offset + span.length <= document.text_pool.size() &&
           std::memcmp(document.text_pool.data() + span.offset, text, span.length) == 0;
}

std::vector<const libuasset::DecodedValueNode*>
flatten(const libuasset::DecodedPropertyValue& document) {
    std::vector<const libuasset::DecodedValueNode*> result;
    std::vector<std::uint32_t> stack;
    if (!document.nodes.empty()) {
        stack.push_back(0U);
    }
    while (!stack.empty()) {
        const std::uint32_t index = stack.back();
        stack.pop_back();
        const libuasset::DecodedValueNode& node = document.nodes[index];
        result.push_back(&node);
        std::vector<std::uint32_t> children;
        std::uint32_t child = node.first_child;
        while (child != UASSET_VALUE_NO_INDEX) {
            children.push_back(child);
            child = document.nodes[child].next_sibling;
        }
        for (std::size_t position = children.size(); position > 0U; --position) {
            stack.push_back(children[position - 1U]);
        }
    }
    return result;
}

bool test_prelwc_widens_double_variants() {
    const Names names = make_names();
    for (const bool swapped : {false, true}) {
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 3U, swapped);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(3U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            CHECK(decoded->value_bytes == value);
            CHECK(decoded->nodes.size() == 4U && decoded->nodes[0].kind == UASSET_VALUE_STRUCT);
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 4U);
            for (std::size_t index = 1U; index < nodes.size(); ++index) {
                CHECK(nodes[index]->kind == UASSET_VALUE_DOUBLE &&
                      nodes[index]->numeric.kind == libuasset::NumericKind::float64 &&
                      nodes[index]->value_size == 4U &&
                      (nodes[index]->flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
                const float narrow = std::bit_cast<float>(GFloatValues[(index - 1U) % 4U]);
                CHECK(nodes[index]->numeric.value.f64 == static_cast<double>(narrow));
            }
            CHECK(field_text_equals(*decoded, *nodes[1], "X"));
            CHECK(field_text_equals(*decoded, *nodes[2], "Y"));
            CHECK(field_text_equals(*decoded, *nodes[3], "Z"));
        }
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 3U, swapped);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(4U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 4U);
            for (std::size_t index = 1U; index < nodes.size(); ++index) {
                const float narrow = std::bit_cast<float>(GFloatValues[(index - 1U) % 4U]);
                CHECK(nodes[index]->kind == UASSET_VALUE_DOUBLE &&
                      nodes[index]->numeric.value.f64 == static_cast<double>(narrow) &&
                      nodes[index]->value_size == 4U &&
                      (nodes[index]->flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
            }
            CHECK(field_text_equals(*decoded, *nodes[1], "Pitch"));
            CHECK(field_text_equals(*decoded, *nodes[2], "Yaw"));
            CHECK(field_text_equals(*decoded, *nodes[3], "Roll"));
        }
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 16U, swapped);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(5U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            CHECK(decoded->value_bytes == value);
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 17U);
            for (std::size_t index = 1U; index < nodes.size(); ++index) {
                const float narrow = std::bit_cast<float>(GFloatValues[(index - 1U) % 4U]);
                CHECK(nodes[index]->kind == UASSET_VALUE_DOUBLE &&
                      nodes[index]->numeric.value.f64 == static_cast<double>(narrow) &&
                      nodes[index]->value_size == 4U &&
                      (nodes[index]->flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 6U, swapped);
            value.push_back(1U);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(6U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            CHECK(decoded->value_bytes == value);
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 10U);
            const std::size_t double_positions[6] = {2U, 3U, 4U, 6U, 7U, 8U};
            for (std::size_t position = 0U; position < 6U; ++position) {
                const libuasset::DecodedValueNode* node = nodes[double_positions[position]];
                const float narrow = std::bit_cast<float>(GFloatValues[position % 4U]);
                CHECK(node->kind == UASSET_VALUE_DOUBLE &&
                      node->numeric.value.f64 == static_cast<double>(narrow) &&
                      node->value_size == 4U && (node->flags & UASSET_VALUE_FLAG_CONVERTED) != 0U);
            }
            CHECK(nodes[1]->kind == UASSET_VALUE_STRUCT && nodes[5]->kind == UASSET_VALUE_STRUCT);
            CHECK(nodes[5 + 1]->kind == UASSET_VALUE_DOUBLE);
        }
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 2U, swapped);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(7U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 3U && nodes[1]->kind == UASSET_VALUE_DOUBLE &&
                  nodes[2]->kind == UASSET_VALUE_DOUBLE && nodes[1]->numeric.value.f64 == 1.0 &&
                  nodes[2]->numeric.value.f64 == 2.0);
        }
    }
    return true;
}

bool test_prelwc_explicit_float_variants_unchanged() {
    const Names names = make_names();
    for (const bool swapped : {false, true}) {
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 3U, swapped);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(9U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 4U);
            for (std::size_t index = 1U; index < nodes.size(); ++index) {
                CHECK(nodes[index]->kind == UASSET_VALUE_FLOAT &&
                      nodes[index]->numeric.kind == libuasset::NumericKind::float32 &&
                      nodes[index]->value_size == 4U &&
                      (nodes[index]->flags & UASSET_VALUE_FLAG_CONVERTED) == 0U);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_floats(value, 6U, swapped);
            value.push_back(1U);
            const libuasset::Package package = make_package(names, swapped, GPrelwcUe5);
            const libuasset::TaggedPropertyTag tag = make_struct_tag(10U, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value,
                                                        libuasset::ParseLimits{});
            CHECK(decoded.has_value());
            if (!decoded) {
                return false;
            }
            const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
            CHECK(nodes.size() == 10U);
            CHECK(nodes[2]->kind == UASSET_VALUE_FLOAT && nodes[2]->value_size == 4U);
            CHECK(nodes[6]->kind == UASSET_VALUE_FLOAT && nodes[6]->value_size == 4U);
            CHECK(nodes[9]->kind == UASSET_VALUE_UINT8);
        }
    }
    return true;
}

bool test_current_lwc_stays_double_and_malformed_rejected() {
    const Names names = make_names();
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> value;
        append_doubles(value, 4U, swapped);
        const libuasset::Package package = make_package(names, swapped, GLwcUe5);
        const libuasset::TaggedPropertyTag tag = make_struct_tag(8U, value.size());
        const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
            libuasset::decode_tagged_property_value(package, tag, value, libuasset::ParseLimits{});
        CHECK(decoded.has_value());
        if (!decoded) {
            return false;
        }
        CHECK(decoded->value_bytes == value);
        const std::vector<const libuasset::DecodedValueNode*> nodes = flatten(*decoded);
        CHECK(nodes.size() == 5U);
        for (std::size_t index = 1U; index < nodes.size(); ++index) {
            CHECK(nodes[index]->kind == UASSET_VALUE_DOUBLE && nodes[index]->value_size == 8U &&
                  (nodes[index]->flags & UASSET_VALUE_FLAG_CONVERTED) == 0U);
        }

        std::vector<std::uint8_t> truncated = value;
        truncated.pop_back();
        const libuasset::TaggedPropertyTag bad_tag = make_struct_tag(8U, truncated.size());
        const libuasset::ValueResult<libuasset::DecodedPropertyValue> bad =
            libuasset::decode_tagged_property_value(package, bad_tag, truncated,
                                                    libuasset::ParseLimits{});
        CHECK(!bad.has_value());
        if (!bad) {
            CHECK(bad.error().category == libuasset::ErrorCategory::malformed_property);
        }
    }
    return true;
}

} // namespace

int main() {
    if (!test_prelwc_widens_double_variants() || !test_prelwc_explicit_float_variants_unchanged() ||
        !test_current_lwc_stays_double_and_malformed_rejected()) {
        return 1;
    }
    return 0;
}
