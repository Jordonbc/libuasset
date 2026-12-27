// SPDX-License-Identifier: MPL-2.0

#include "support/package/golden_packages.h"
#include "support/property/property_value_vector_fixture.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using namespace property_value_vectors;

void test_f3_f4_semantic_values() {
    // F3: 145-byte object-reference export payload, script range 0..125.
    {
        std::vector<std::uint8_t> payload;
        put_u8(payload, 0x00U);
        put_tag(payload, 40U, {{41U, 0U}}, {0x01, 0x00, 0x00, 0x00});
        put_tag(payload, 42U, {{41U, 0U}}, {0xFF, 0xFF, 0xFF, 0xFF});
        put_tag(payload, 43U, {{41U, 0U}}, {0x00, 0x00, 0x00, 0x00});
        put_tag(payload, 44U, {{45U, 0U}}, {0x01, 0x00, 0x00, 0x00});
        put_terminator(payload);
        A1_CHECK(payload.size() == 125U);
        put_i32(payload, 1);
        const std::uint8_t guid[16] = {0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55,
                                       0xCC, 0xBB, 0xAA, 0x99, 0x00, 0xFF, 0xEE, 0xDD};
        payload.insert(payload.end(), guid, guid + 16);
        A1_CHECK(payload.size() == 145U);
        Fixture fixture = make_fixture(payload, 125U, 1U,
                                       {{40, "Ref"},
                                        {41, "ObjectProperty"},
                                        {42, "Imp"},
                                        {43, "Null"},
                                        {44, "Lazy"},
                                        {45, "LazyObjectProperty"}});
        uasset_property_value* value = nullptr;
        A1_CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_OBJECT_REF && root.package_index == 1);
            uasset_string path{};
            A1_CHECK(uasset_property_value_get_reference_path(value, 0U, &path, nullptr) ==
                     UASSET_OK);
            A1_CHECK(text_equals(path, "Asset"));
            uasset_property_value_release(value);
            value = nullptr;
        }
        A1_CHECK(decode_ordinal(fixture, 1U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_OBJECT_REF && root.package_index == -1);
            uasset_string path{};
            A1_CHECK(uasset_property_value_get_reference_path(value, 0U, &path, nullptr) ==
                     UASSET_OK);
            A1_CHECK(text_equals(path, "/Script/CoreUObject"));
            uasset_property_value_release(value);
            value = nullptr;
        }
        A1_CHECK(decode_ordinal(fixture, 2U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_OBJECT_REF && root.package_index == 0);
            uasset_property_value_release(value);
            value = nullptr;
        }
        A1_CHECK(decode_ordinal(fixture, 3U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_LAZY_OBJECT_REF && root.package_index == 1);
            uasset_property_value_release(value);
        }
        release_fixture(fixture);
    }
    // F4: 253-byte nested tagged-properties struct stream.
    {
        std::vector<std::uint8_t> stream;
        std::vector<std::uint8_t> nested;
        put_tag(nested, 20U, {{21U, 0U}}, {0x05, 0x00, 0x00, 0x00});
        put_terminator(nested);
        A1_CHECK(nested.size() == 37U);
        put_tag(stream, 22U, {{23U, 1U}, {30U, 1U}, {31U, 0U}}, nested);
        put_tag(stream, 24U, {{25U, 1U}, {21U, 0U}}, {0x02, 0, 0, 0, 0x01, 0, 0, 0, 0x02, 0, 0, 0});
        put_tag(stream, 26U, {{27U, 2U}, {21U, 0U}, {21U, 0U}},
                {0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0});
        put_tag(stream, 28U, {{29U, 1U}, {21U, 0U}}, {1, 0, 0, 0, 42, 0, 0, 0});
        put_terminator(stream);
        A1_CHECK(stream.size() == 253U);
        Fixture fixture = make_fixture(stream, stream.size(), 0U,
                                       {{20, "A"},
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
        uasset_property_value* value = nullptr;
        A1_CHECK(decode_ordinal(fixture, 0U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 1U);
            uasset_value_node_info field{};
            A1_CHECK(node_info(value, root.first_child, field));
            A1_CHECK(field.kind == UASSET_VALUE_INT32 && field.numeric.value.i32 == 5);
            A1_CHECK(property_text_equals(value, root.first_child, "A"));
            uasset_property_value_release(value);
            value = nullptr;
        }
        A1_CHECK(decode_ordinal(fixture, 1U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_ARRAY && root.child_count == 2U);
            uasset_value_node_info first{};
            uasset_value_node_info second{};
            A1_CHECK(node_info(value, root.first_child, first));
            A1_CHECK(node_info(value, first.next_sibling, second));
            A1_CHECK(first.kind == UASSET_VALUE_INT32 && first.numeric.value.i32 == 1);
            A1_CHECK(second.kind == UASSET_VALUE_INT32 && second.numeric.value.i32 == 2);
            uasset_property_value_release(value);
            value = nullptr;
        }
        A1_CHECK(decode_ordinal(fixture, 2U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_MAP && root.child_count == 1U);
            uasset_value_node_info pair{};
            A1_CHECK(node_info(value, root.first_child, pair));
            uasset_value_node_info key{};
            uasset_value_node_info map_value{};
            A1_CHECK(node_info(value, pair.first_child, key));
            A1_CHECK(node_info(value, key.next_sibling, map_value));
            A1_CHECK(key.kind == UASSET_VALUE_INT32 && key.numeric.value.i32 == 1);
            A1_CHECK(map_value.kind == UASSET_VALUE_INT32 && map_value.numeric.value.i32 == 2);
            uasset_property_value_release(value);
            value = nullptr;
        }
        A1_CHECK(decode_ordinal(fixture, 3U, &value) == UASSET_OK && value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_OPTIONAL && root.child_count == 1U &&
                     (root.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U);
            uasset_value_node_info optional_value{};
            A1_CHECK(node_info(value, root.first_child, optional_value));
            A1_CHECK(optional_value.kind == UASSET_VALUE_INT32 &&
                     optional_value.numeric.value.i32 == 42);
            uasset_property_value_release(value);
        }
        release_fixture(fixture);
    }
}

void test_f6_public_semantic_values() {
    const std::vector<std::uint8_t> base = test_fixtures::build_f6_base_package();
    uasset_package* package =
        uasset_package_open_memory(base.data(), base.size(), nullptr, nullptr);
    A1_CHECK(package != nullptr);
    if (package != nullptr) {
        uasset_property_value* value = nullptr;
        uasset_error error{};
        A1_CHECK(uasset_package_decode_export_property_value(package, 0U, 0U, &value, &error) ==
                     UASSET_OK &&
                 value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_FSTRING);
            A1_CHECK(property_text_equals(value, 0U, "Zeta"));
            A1_CHECK(string_equals(value, 0U, "Hi"));
            uasset_property_value_release(value);
        }
        uasset_package_release(package);
    }
    const std::vector<std::uint8_t> mod_b = test_fixtures::build_f6_mod_b_package(base);
    uasset_package* modified =
        uasset_package_open_memory(mod_b.data(), mod_b.size(), nullptr, nullptr);
    A1_CHECK(modified != nullptr);
    if (modified != nullptr) {
        uasset_property_value* value = nullptr;
        uasset_error error{};
        A1_CHECK(uasset_package_decode_export_property_value(modified, 0U, 0U, &value, &error) ==
                     UASSET_OK &&
                 value != nullptr);
        if (value != nullptr) {
            uasset_value_node_info root{};
            A1_CHECK(node_info(value, 0U, root));
            A1_CHECK(root.kind == UASSET_VALUE_FSTRING);
            A1_CHECK(string_equals(value, 0U, "Hello"));
            uasset_property_value_release(value);
        }
        uasset_package_release(modified);
    }
}

} // namespace

int main() {
    test_f3_f4_semantic_values();
    test_f6_public_semantic_values();
    if (GFailures == 0) {
        std::printf("[PASS] unit.property_value_example_vectors\n");
        return 0;
    }
    std::fprintf(stderr, "%d property value example vector check(s) failed\n", GFailures);
    return 1;
}
