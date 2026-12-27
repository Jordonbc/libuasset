// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "support/property/property_value_semantics_fixture.h"

namespace {

int GFailures = 0;

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                          \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (false)

using namespace property_value_semantics;

void test_nested_and_empty_containers() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        {
            TypeNode type;
            type.name = N_ARRAY;
            TypeNode optional;
            optional.name = N_OPTIONAL;
            optional.children.push_back(unary_type(N_ARRAY, N_INT));
            type.children.push_back(std::move(optional));
            std::vector<std::uint8_t> value;
            append_i32(value, 1, swapped);
            append_u32(value, kOneWord, swapped);
            append_i32(value, 2, swapped);
            append_i32(value, 7, swapped);
            append_i32(value, 8, swapped);
            const libuasset::TaggedPropertyTag tag = make_modern_tag(N_VALUE, type, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes.size() == 5U);
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_ARRAY &&
                      decoded->nodes[0].element_count == 1U && decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_OPTIONAL &&
                      (decoded->nodes[1].flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U &&
                      decoded->nodes[1].child_count == 1U);
                CHECK(decoded->nodes[2].kind == UASSET_VALUE_ARRAY &&
                      decoded->nodes[2].element_count == 2U);
                CHECK(decoded->nodes[3].numeric.value.i32 == 7);
                CHECK(decoded->nodes[4].numeric.value.i32 == 8);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 0, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_ARRAY &&
                      decoded->nodes[0].element_count == 0U &&
                      decoded->nodes[0].child_count == 0U && decoded->nodes[0].value_size == 4U);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 0, swapped);
            append_i32(value, 0, swapped);
            const libuasset::TaggedPropertyTag set_tag =
                make_modern_tag(N_VALUE, unary_type(N_SET, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> set_decoded =
                decode(package, set_tag, value);
            CHECK(set_decoded.has_value());
            if (set_decoded) {
                CHECK(set_decoded->nodes[0].kind == UASSET_VALUE_SET &&
                      set_decoded->nodes[0].element_count == 0U &&
                      set_decoded->nodes[0].child_count == 0U &&
                      set_decoded->nodes[0].value_size == 8U);
            }
            const libuasset::TaggedPropertyTag map_tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> map_decoded =
                decode(package, map_tag, value);
            CHECK(map_decoded.has_value());
            if (map_decoded) {
                CHECK(map_decoded->nodes[0].kind == UASSET_VALUE_MAP &&
                      map_decoded->nodes[0].element_count == 0U &&
                      map_decoded->nodes[0].child_count == 0U &&
                      map_decoded->nodes[0].flags == 0U && map_decoded->nodes[0].value_size == 8U);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, -1, swapped);
            append_i32(value, 0, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_MAP &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS) != 0U &&
                      decoded->nodes[0].child_count == 0U);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_u32(value, kZeroWord, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_OPTIONAL, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_OPTIONAL &&
                      decoded->nodes[0].flags == 0U && decoded->nodes[0].child_count == 0U &&
                      decoded->nodes[0].value_size == 4U);
            }
        }
        {
            TypeNode optional_array;
            optional_array.name = N_OPTIONAL;
            optional_array.children.push_back(unary_type(N_ARRAY, N_INT));
            std::vector<std::uint8_t> value;
            append_u32(value, kOneWord, swapped);
            append_i32(value, 0, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, optional_array, value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_OPTIONAL &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U &&
                      decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_ARRAY &&
                      decoded->nodes[1].element_count == 0U && decoded->nodes[0].value_size == 8U);
            }
        }
    }
}

void test_removal_entries() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 1, swapped);
            append_i32(value, 5, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 7, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_SET, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_SET &&
                      decoded->nodes[0].element_count == 1U && decoded->nodes[0].child_count == 2U);
                CHECK(decoded->nodes[1].role == UASSET_VALUE_ROLE_SET_REMOVAL &&
                      decoded->nodes[1].numeric.value.i32 == 5);
                CHECK(decoded->nodes[2].role == UASSET_VALUE_ROLE_SET_ELEMENT &&
                      decoded->nodes[2].numeric.value.i32 == 7);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 2, swapped);
            append_i32(value, 3, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_MAP &&
                      decoded->nodes[0].element_count == 1U && decoded->nodes[0].child_count == 2U);
                CHECK(decoded->nodes[1].role == UASSET_VALUE_ROLE_MAP_REMOVAL &&
                      decoded->nodes[1].numeric.value.i32 == 1);
                CHECK(decoded->nodes[2].kind == UASSET_VALUE_MAP_PAIR &&
                      decoded->nodes[2].role == UASSET_VALUE_ROLE_MAP_ENTRY &&
                      decoded->nodes[2].child_count == 2U);
                CHECK(decoded->nodes[3].role == UASSET_VALUE_ROLE_MAP_KEY &&
                      decoded->nodes[3].numeric.value.i32 == 2);
                CHECK(decoded->nodes[4].role == UASSET_VALUE_ROLE_MAP_VALUE &&
                      decoded->nodes[4].numeric.value.i32 == 3);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, -1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 4, swapped);
            append_i32(value, 5, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_MAP &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS) != 0U &&
                      decoded->nodes[0].element_count == 1U && decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_MAP_PAIR &&
                      decoded->nodes[2].numeric.value.i32 == 4 &&
                      decoded->nodes[3].numeric.value.i32 == 5);
            }
        }
    }
}

void test_override_records() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        {
            std::vector<std::uint8_t> value;
            append_i32(value, -1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 2, swapped);
            append_i32(value, 0, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 3, swapped);
            const libuasset::TaggedPropertyTag tag =
                enable_override(make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size()));
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_ARRAY &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U &&
                      decoded->nodes[0].child_count == 4U);
                CHECK(decoded->nodes[1].role == UASSET_VALUE_ROLE_OVERRIDE_REMOVED &&
                      decoded->nodes[1].element_count == 1U &&
                      decoded->nodes[2].numeric.value.i32 == 1);
                CHECK(decoded->nodes[3].role == UASSET_VALUE_ROLE_OVERRIDE_MODIFIED &&
                      decoded->nodes[3].element_count == 1U &&
                      decoded->nodes[4].numeric.value.i32 == 2);
                CHECK(decoded->nodes[5].role == UASSET_VALUE_ROLE_OVERRIDE_SHADOWED &&
                      decoded->nodes[5].element_count == 0U);
                CHECK(decoded->nodes[6].role == UASSET_VALUE_ROLE_OVERRIDE_ADDED &&
                      decoded->nodes[6].element_count == 1U &&
                      decoded->nodes[7].numeric.value.i32 == 3);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 2, swapped);
            append_i32(value, 5, swapped);
            append_i32(value, 6, swapped);
            const libuasset::TaggedPropertyTag tag =
                enable_override(make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size()));
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_ARRAY &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U &&
                      decoded->nodes[0].child_count == 1U && decoded->nodes[0].value_size == 12U);
                CHECK(decoded->nodes[1].role == UASSET_VALUE_ROLE_OVERRIDE_REPLACED &&
                      decoded->nodes[1].element_count == 2U);
                CHECK(decoded->nodes[2].numeric.value.i32 == 5);
                CHECK(decoded->nodes[3].numeric.value.i32 == 6);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, -1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 2, swapped);
            append_i32(value, 20, swapped);
            append_i32(value, 0, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 3, swapped);
            append_i32(value, 30, swapped);
            const libuasset::TaggedPropertyTag tag =
                enable_override(make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size()));
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_MAP &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U &&
                      decoded->nodes[0].child_count == 4U);
                CHECK(decoded->nodes[1].role == UASSET_VALUE_ROLE_OVERRIDE_REMOVED &&
                      decoded->nodes[1].element_count == 1U);
                CHECK(decoded->nodes[2].numeric.value.i32 == 1);
                CHECK(decoded->nodes[3].role == UASSET_VALUE_ROLE_OVERRIDE_MODIFIED &&
                      decoded->nodes[3].child_count == 1U &&
                      decoded->nodes[5].numeric.value.i32 == 2 &&
                      decoded->nodes[6].numeric.value.i32 == 20);
                CHECK(decoded->nodes[7].role == UASSET_VALUE_ROLE_OVERRIDE_SHADOWED &&
                      decoded->nodes[7].child_count == 0U);
                CHECK(decoded->nodes[8].role == UASSET_VALUE_ROLE_OVERRIDE_ADDED &&
                      decoded->nodes[10].numeric.value.i32 == 3 &&
                      decoded->nodes[11].numeric.value.i32 == 30);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 1, swapped);
            append_i32(value, 7, swapped);
            append_i32(value, 8, swapped);
            const libuasset::TaggedPropertyTag tag =
                enable_override(make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size()));
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_MAP &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_OVERRIDE_RECORD) != 0U &&
                      decoded->nodes[0].child_count == 1U && decoded->nodes[0].value_size == 12U);
                CHECK(decoded->nodes[1].role == UASSET_VALUE_ROLE_OVERRIDE_REPLACED &&
                      decoded->nodes[1].element_count == 1U);
                CHECK(decoded->nodes[3].numeric.value.i32 == 7 &&
                      decoded->nodes[4].numeric.value.i32 == 8);
            }
        }
    }
}

void test_duplicate_diagnostics() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 0, swapped);
            append_i32(value, 2, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 10, swapped);
            append_i32(value, 1, swapped);
            append_i32(value, 11, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(find_diagnostic(*decoded, "Duplicate map key") != nullptr);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 0, swapped);
            append_i32(value, 2, swapped);
            append_i32(value, 4, swapped);
            append_i32(value, 4, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_SET, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(find_diagnostic(*decoded, "Duplicate set element") != nullptr);
            }
        }
        {
            std::vector<std::uint8_t> value;
            std::vector<std::uint8_t> field_value;
            append_i32(field_value, 5, swapped);
            append_modern_tag_bytes(value, swapped, N_FIELD, leaf_type(N_INT), 0U, field_value);
            std::vector<std::uint8_t> second_field_value;
            append_i32(second_field_value, 6, swapped);
            append_modern_tag_bytes(value, swapped, N_FIELD, leaf_type(N_INT), 0U,
                                    second_field_value);
            append_terminator(value, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, struct_type(N_MYSTRUCT, N_MYGAME), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_STRUCT &&
                      decoded->nodes[0].child_count == 2U);
                CHECK(find_diagnostic(*decoded, "Duplicate struct field") != nullptr);
            }
        }
    }
}

void test_malformed_diagnostics() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        {
            std::vector<std::uint8_t> value;
            append_i32(value, -1, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                CHECK(decoded.error().section == "property-container");
                CHECK(decoded.error().path == "container.count");
                CHECK(decoded.error().limit == "minimum=0");
                CHECK(decoded.error().has_offset && decoded.error().no_output);
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 2, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                CHECK(decoded.error().path == "container.count");
                CHECK(decoded.error().limit == "remaining-bytes");
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 0, swapped);
            append_i32(value, 2, swapped);
            value.insert(value.end(), {0x11U, 0x22U, 0x33U});
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                CHECK(decoded.error().path == "container.count");
                CHECK(decoded.error().limit == "remaining-bytes");
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_i32(value, 0, swapped);
            append_i32(value, std::numeric_limits<std::int32_t>::max(), swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, map_type(N_INT, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                CHECK(decoded.error().path == "container.count");
                CHECK(decoded.error().limit.rfind("maximum=", 0U) == 0U);
            }
        }
        {
            std::vector<std::uint8_t> value;
            TypeNode array_without_child;
            array_without_child.name = N_ARRAY;
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, array_without_child, 0U);
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                CHECK(decoded.error().path == "container.type");
                CHECK(decoded.error().limit == "children=1");
            }
        }
        {
            std::vector<std::uint8_t> value;
            append_u32(value, kTwoWord, swapped);
            const libuasset::TaggedPropertyTag tag =
                make_modern_tag(N_VALUE, unary_type(N_OPTIONAL, N_INT), value.size());
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(!decoded.has_value());
            if (!decoded) {
                CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
                CHECK(decoded.error().path == "optional.presence");
                CHECK(decoded.error().limit == "0|1");
            }
        }
    }
}

void test_legacy_container_forms() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        const libuasset::Package package = make_package(names, swapped, kLegacyUe5Version);
        {
            std::vector<std::uint8_t> inner_value;
            append_i32(inner_value, 42, swapped);
            std::vector<std::uint8_t> value;
            append_u32(value, kOneWord, swapped);
            append_name_ref(value, N_FIELD, swapped);
            append_name_ref(value, N_INT, swapped);
            append_i32(value, 4, swapped);
            append_i32(value, 0, swapped);
            value.push_back(0U);
            value.push_back(0U);
            value.insert(value.end(), inner_value.begin(), inner_value.end());
            const libuasset::TaggedPropertyTag tag = make_legacy_tag(
                N_VALUE, N_OPTIONAL, N_INT, static_cast<std::uint32_t>(value.size()));
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_OPTIONAL &&
                      (decoded->nodes[0].flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U &&
                      decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_INT32 &&
                      decoded->nodes[1].numeric.value.i32 == 42);
            }
        }
        {
            std::vector<std::uint8_t> vector_value;
            append_u64(vector_value, kDoubleOneBits, swapped);
            append_u64(vector_value, kDoubleTwoBits, swapped);
            append_u64(vector_value, kDoubleThreeBits, swapped);
            std::vector<std::uint8_t> value;
            append_i32(value, 1, swapped);
            append_legacy_struct_tag(value, swapped, N_FIELD,
                                     static_cast<std::uint32_t>(vector_value.size()), N_VECTOR,
                                     vector_value);
            const libuasset::TaggedPropertyTag tag = make_legacy_tag(
                N_VALUE, N_ARRAY, N_STRUCT, static_cast<std::uint32_t>(value.size()));
            const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                decode(package, tag, value);
            CHECK(decoded.has_value());
            if (decoded) {
                CHECK(decoded->nodes[0].kind == UASSET_VALUE_ARRAY &&
                      decoded->nodes[0].element_count == 1U && decoded->nodes[0].child_count == 1U);
                CHECK(decoded->nodes[1].kind == UASSET_VALUE_STRUCT &&
                      decoded->nodes[1].role == UASSET_VALUE_ROLE_ELEMENT &&
                      decoded->nodes[1].child_count == 3U);
                CHECK(decoded->nodes[2].numeric.value.f64 == 1.0);
                CHECK(decoded->nodes[3].numeric.value.f64 == 2.0);
                CHECK(decoded->nodes[4].numeric.value.f64 == 3.0);
            }
        }
    }
}

} // namespace

int main() {
    test_nested_and_empty_containers();
    test_removal_entries();
    test_override_records();
    test_duplicate_diagnostics();
    test_malformed_diagnostics();
    test_legacy_container_forms();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_value_container_semantics\n");
        return 0;
    }
    std::fprintf(stderr, "%d property container semantics check(s) failed\n", GFailures);
    return 1;
}
