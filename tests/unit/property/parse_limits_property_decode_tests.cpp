// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "property/property_container_layout.h"
#include "property/property_values_detail.h"
#include "support/property/property_value_semantics_fixture.h"
#include <libuasset/advanced/property/value_convert.h>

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

std::vector<std::uint8_t> make_array_values(bool swapped, std::int32_t count) {
    std::vector<std::uint8_t> value;
    append_i32(value, count, swapped);
    for (std::int32_t index = 0; index < count; ++index) {
        append_i32(value, index + 1, swapped);
    }
    return value;
}

void test_limits_defaults_and_node_budget() {
    const libuasset::ParseLimits defaults{};
    CHECK(defaults.max_value_nodes == 65536U);
    CHECK(defaults.max_value_depth == 64U);
    CHECK(defaults.max_value_nodes == libuasset::GValueMaxNodes);
    CHECK(defaults.max_value_depth == libuasset::GValueMaxDepth);

    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        const std::vector<std::uint8_t> value = make_array_values(swapped, 2);

        const libuasset::TaggedPropertyTag tag =
            make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size());
        libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
            libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->nodes.size() == 3U);
            CHECK(decoded->nodes[0].kind == libuasset::GValueKindArray &&
                  decoded->nodes[0].element_count == 2U);
        }

        package.limits.max_value_nodes = 2U;
        decoded = libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == libuasset::ErrorCategory::unsupported_operation);
        }
    }
}

void test_value_depth_limit() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        TypeNode nested = unary_type(N_ARRAY, N_ARRAY);
        nested.children[0].children.push_back(leaf_type(N_INT));
        std::vector<std::uint8_t> value;
        append_i32(value, 1, swapped);
        append_i32(value, 1, swapped);
        append_i32(value, 9, swapped);
        const libuasset::TaggedPropertyTag tag = make_modern_tag(N_VALUE, nested, value.size());

        package.limits.max_value_depth = 1U;
        libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
            libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
        }

        package.limits.max_value_depth = 2U;
        decoded = libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(decoded->nodes.size() == 3U);
        }
    }
}

void test_container_element_limit() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        const std::vector<std::uint8_t> value = make_array_values(swapped, 2);
        const libuasset::TaggedPropertyTag tag =
            make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size());

        package.limits.max_container_elements = 1U;
        libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
            libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(!decoded.has_value());
        if (!decoded) {
            CHECK(decoded.error().category == libuasset::ErrorCategory::malformed_property);
        }

        package.limits.max_container_elements = 2U;
        decoded = libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(decoded.has_value());
    }
}

void test_validation_depth_uses_configured_limit() {
    const libuasset::NameTable names = make_names();
    libuasset::Package package = make_package(names, false, kModernUe5Version);
    const std::vector<std::uint8_t> value = make_array_values(false, 1);
    const libuasset::TaggedPropertyTag tag =
        make_modern_tag(N_VALUE, unary_type(N_ARRAY, N_INT), value.size());
    package.limits.max_value_depth = 1U;
    const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
        libuasset::decode_tagged_property_value(package, tag, value, package.limits);
    CHECK(decoded.has_value());

    package.limits.max_value_depth = 0U;
    const libuasset::ValueResult<libuasset::DecodedPropertyValue> rejected =
        libuasset::decode_tagged_property_value(package, tag, value, package.limits);
    CHECK(!rejected.has_value());
    if (!rejected) {
        CHECK(rejected.error().category == libuasset::ErrorCategory::malformed_property);
    }

    package.limits.max_value_depth = std::numeric_limits<std::size_t>::max();
    const libuasset::ValueResult<libuasset::DecodedPropertyValue> clamped =
        libuasset::decode_tagged_property_value(package, tag, value, package.limits);
    CHECK(clamped.has_value());
    TypeNode deeply_nested = leaf_type(N_INT);
    for (std::size_t index = 0U; index < libuasset::GAbsoluteMaxValueDepth + 1U; ++index) {
        TypeNode wrapper;
        wrapper.name = N_ARRAY;
        wrapper.children.push_back(std::move(deeply_nested));
        deeply_nested = std::move(wrapper);
    }
    std::vector<std::uint8_t> deep_value;
    for (std::size_t index = 0U; index < libuasset::GAbsoluteMaxValueDepth + 2U; ++index) {
        append_i32(deep_value, 1, false);
    }
    const libuasset::TaggedPropertyTag deep_tag =
        make_modern_tag(N_VALUE, deeply_nested, deep_value.size());
    const libuasset::ValueResult<libuasset::DecodedPropertyValue> deep =
        libuasset::decode_tagged_property_value(package, deep_tag, deep_value, package.limits);
    CHECK(!deep.has_value());
    if (!deep) {
        CHECK(deep.error().category == libuasset::ErrorCategory::malformed_property);
    }
}

void append_name_entry(libuasset::NameTable& names, const char* text) {
    libuasset::NameEntry entry;
    entry.name = libuasset::FString::from_ascii(text);
    names.entries().push_back(std::move(entry));
}

std::string name_text(const libuasset::NameTable& names, std::uint32_t index) {
    const libuasset::NameEntry* entry = names.get(static_cast<std::int32_t>(index));
    return entry != nullptr ? entry->name.to_utf8() : std::string();
}

libuasset::PropertyTypeSpec descriptor_from_type(const libuasset::NameTable& names,
                                                 const TypeNode& type) {
    libuasset::PropertyTypeSpec result;
    result.name = name_text(names, type.name);
    for (const TypeNode& child : type.children) {
        result.children.push_back(descriptor_from_type(names, child));
    }
    return result;
}

libuasset::TypeNameNode type_name_node_from(const libuasset::NameTable& names,
                                            const TypeNode& type) {
    libuasset::TypeNameNode node;
    node.name = libuasset::NameRef{static_cast<std::int32_t>(type.name), 0};
    node.inner_count = static_cast<std::int32_t>(type.children.size());
    node.name_text = name_text(names, type.name);
    for (const TypeNode& child : type.children) {
        node.children.push_back(type_name_node_from(names, child));
    }
    return node;
}

libuasset::TaggedPropertyTag custom_modern_tag(const libuasset::NameTable& names,
                                               std::uint32_t property_name, const TypeNode& type,
                                               std::uint32_t size) {
    libuasset::TaggedPropertyTag tag;
    tag.name = libuasset::NameRef{static_cast<std::int32_t>(property_name), 0};
    tag.name_text = name_text(names, property_name);
    tag.modern = true;
    tag.root_type_name = name_text(names, type.name);
    tag.type_tree.push_back(type_name_node_from(names, type));
    tag.size = static_cast<std::int32_t>(size);
    tag.has_value_bytes = true;
    tag.value_size = size;
    return tag;
}

void test_qualified_enum_container_depth_decode_and_conversion() {
    for (const bool swapped : {false, true}) {
        libuasset::NameTable names = make_names();
        const std::uint32_t enum_property_name = N_COUNT;
        const std::uint32_t enum_path_name = N_COUNT + 1U;
        const std::uint32_t enum_member_name = N_COUNT + 2U;
        append_name_entry(names, "EnumProperty");
        append_name_entry(names, "/Script/Test.EState");
        append_name_entry(names, "EState::Running");

        TypeNode enum_type;
        enum_type.name = enum_property_name;
        enum_type.children.push_back(leaf_type(enum_path_name));
        enum_type.children.push_back(leaf_type(N_INT));
        TypeNode map_node;
        map_node.name = N_MAP;
        map_node.children.push_back(enum_type);
        map_node.children.push_back(enum_type);
        TypeNode array_node;
        array_node.name = N_ARRAY;
        array_node.children.push_back(enum_type);

        for (const bool use_map : {false, true}) {
            libuasset::Package package = make_package(names, swapped, kModernUe5Version);
            package.limits.max_value_depth = 1U;
            const TypeNode& type = use_map ? map_node : array_node;
            std::vector<std::uint8_t> value;
            if (use_map) {
                append_i32(value, 0, swapped);
                append_i32(value, 1, swapped);
                append_name_ref(value, enum_member_name, swapped);
                append_name_ref(value, enum_member_name, swapped);
            } else {
                append_i32(value, 1, swapped);
                append_name_ref(value, enum_member_name, swapped);
            }
            const libuasset::TaggedPropertyTag tag =
                custom_modern_tag(names, N_VALUE, type, static_cast<std::uint32_t>(value.size()));
            libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
                libuasset::decode_tagged_property_value(package, tag, value, package.limits);
            CHECK(decoded.has_value());
            if (!decoded) {
                continue;
            }
            const libuasset::PropertyTypeSpec spec = descriptor_from_type(names, type);
            libuasset::Diagnostics diagnostics;
            const libuasset::Status converted = libuasset::value_detail::convert_decoded_value(
                package, *decoded, spec, spec, libuasset::EnumSchemaResolver{}, diagnostics);
            CHECK(converted.has_value());
        }
    }
}

libuasset::TypeNameNode schema_type(const char* name,
                                    std::vector<libuasset::TypeNameNode> children = {}) {
    libuasset::TypeNameNode node;
    node.name_text = name;
    node.inner_count = static_cast<std::int32_t>(children.size());
    node.children = std::move(children);
    return node;
}

void test_container_layout_value_depth_limit() {
    libuasset::TypeNameNode schema = schema_type(
        "OptionalProperty", {schema_type("ArrayProperty", {schema_type("IntProperty")})});
    std::vector<std::uint8_t> value;
    append_i32(value, 1, false);
    append_i32(value, 1, false);
    append_i32(value, 7, false);

    libuasset::Package package = make_package(make_names(), false, kModernUe5Version);
    package.limits.max_value_depth = 1U;
    libuasset::ValueResult<libuasset::ContainerLayout> layout =
        libuasset::read_container_layout(schema, value, false, &package);
    CHECK(!layout.has_value());
    if (!layout) {
        CHECK(layout.error().category == libuasset::ErrorCategory::malformed_property);
    }
    package.limits.max_value_depth = 2U;
    layout = libuasset::read_container_layout(schema, value, false, &package);
    CHECK(layout.has_value());
    if (layout) {
        CHECK(layout->nodes.size() == 3U);
    }

    const libuasset::TypeNameNode array_schema =
        schema_type("ArrayProperty", {schema_type("IntProperty")});
    for (const bool swapped : {false, true}) {
        std::vector<std::uint8_t> array_value;
        append_i32(array_value, 2, swapped);
        append_i32(array_value, 5, swapped);
        append_i32(array_value, 6, swapped);
        package.limits = libuasset::ParseLimits{};
        package.limits.max_container_elements = 1U;
        libuasset::ValueResult<libuasset::ContainerLayout> bounded =
            libuasset::read_container_layout(array_schema, array_value, swapped, &package);
        CHECK(!bounded.has_value());
        if (!bounded) {
            CHECK(bounded.error().category == libuasset::ErrorCategory::malformed_property);
        }
        package.limits.max_container_elements = 2U;
        bounded = libuasset::read_container_layout(array_schema, array_value, swapped, &package);
        CHECK(bounded.has_value());
    }
}

void test_semantic_validation_synthetic_container_depth() {
    const libuasset::NameTable names = make_names();
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_package(names, swapped, kModernUe5Version);
        package.limits.max_value_depth = 3U;
        TypeNode grandchild;
        grandchild.name = N_MAP;
        grandchild.children.push_back(leaf_type(N_INT));
        grandchild.children.push_back(leaf_type(N_INT));
        TypeNode middle;
        middle.name = N_MAP;
        middle.children.push_back(leaf_type(N_INT));
        middle.children.push_back(grandchild);
        TypeNode root;
        root.name = N_MAP;
        root.children.push_back(leaf_type(N_INT));
        root.children.push_back(middle);

        std::vector<std::uint8_t> value;
        append_i32(value, 0, swapped);
        append_i32(value, 1, swapped);
        append_i32(value, 1, swapped);
        append_i32(value, 0, swapped);
        append_i32(value, 1, swapped);
        append_i32(value, 2, swapped);
        append_i32(value, 0, swapped);
        append_i32(value, 2, swapped);
        append_i32(value, 5, swapped);
        append_i32(value, 10, swapped);
        append_i32(value, 5, swapped);
        append_i32(value, 11, swapped);
        const libuasset::TaggedPropertyTag tag = make_modern_tag(N_VALUE, root, value.size());
        const libuasset::ValueResult<libuasset::DecodedPropertyValue> decoded =
            libuasset::decode_tagged_property_value(package, tag, value, package.limits);
        CHECK(decoded.has_value());
        if (decoded) {
            CHECK(find_diagnostic(*decoded, "Duplicate map key") != nullptr);
        }
    }
}

bool has_diagnostic(const libuasset::Diagnostics& diagnostics, std::string_view fragment) {
    for (const libuasset::Diagnostic& diagnostic : diagnostics.items()) {
        if (diagnostic.message.find(fragment) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void populate_synthetic_map_chain(libuasset::DecodedPropertyValue& document, std::size_t pairs) {
    document.nodes.reserve(pairs + 5U);
    for (std::size_t index = 0U; index < pairs; ++index) {
        libuasset::DecodedValueNode node;
        node.kind = libuasset::GValueKindMapPair;
        node.role = libuasset::GValueRoleMapEntry;
        node.first_child = static_cast<std::uint32_t>(index + 1U);
        node.child_count = 1U;
        document.nodes.push_back(node);
    }
    const std::uint32_t map_index = static_cast<std::uint32_t>(pairs);
    const std::uint32_t first_pair = map_index + 1U;
    const std::uint32_t second_pair = map_index + 2U;
    const std::uint32_t first_key = map_index + 3U;
    const std::uint32_t second_key = map_index + 4U;
    libuasset::DecodedValueNode map_node;
    map_node.kind = libuasset::GValueKindMap;
    map_node.role = libuasset::GValueRoleRoot;
    map_node.first_child = first_pair;
    map_node.child_count = 2U;
    document.nodes.push_back(map_node);
    libuasset::DecodedValueNode pair1;
    pair1.kind = libuasset::GValueKindMapPair;
    pair1.role = libuasset::GValueRoleMapEntry;
    pair1.first_child = first_key;
    pair1.next_sibling = second_pair;
    pair1.child_count = 1U;
    document.nodes.push_back(pair1);
    libuasset::DecodedValueNode pair2;
    pair2.kind = libuasset::GValueKindMapPair;
    pair2.role = libuasset::GValueRoleMapEntry;
    pair2.first_child = second_key;
    pair2.child_count = 1U;
    document.nodes.push_back(pair2);
    for (std::size_t count = 0U; count < 2U; ++count) {
        libuasset::DecodedValueNode key;
        key.kind = libuasset::GValueKindInt32;
        key.role = libuasset::GValueRoleMapKey;
        key.numeric.kind = libuasset::NumericKind::int32;
        key.numeric.value.i32 = 7;
        document.nodes.push_back(key);
    }
}

void test_validation_physical_depth_ceiling() {
    for (const bool swapped : {false, true}) {
        libuasset::Package package = make_package(make_names(), swapped, kModernUe5Version);
        {
            libuasset::value_detail::DecodeState state(package, package.limits);
            populate_synthetic_map_chain(state.doc, 10U);
            libuasset::value_detail::validate_decoded_value(state, 0U);
            CHECK(has_diagnostic(state.diagnostics, "Duplicate map key"));
        }
        {
            libuasset::value_detail::DecodeState state(package, package.limits);
            populate_synthetic_map_chain(
                state.doc, libuasset::value_detail::GValueValidationPhysicalDepth + 5U);
            libuasset::value_detail::validate_decoded_value(state, 0U);
            CHECK(!has_diagnostic(state.diagnostics, "Duplicate map key"));
        }
    }
}

void test_schema_type_descriptor_limits() {
    libuasset::ParseLimits limits;
    limits.max_nesting_depth = 1U;
    uasset_value_type_desc root{};
    uasset_value_type_desc child{};
    uasset_value_type_desc leaf{};
    root.struct_size = sizeof(root);
    root.type_name = "ArrayProperty";
    root.child_count = 1U;
    root.children = &child;
    child.struct_size = sizeof(child);
    child.type_name = "ArrayProperty";
    child.child_count = 1U;
    child.children = &leaf;
    leaf.struct_size = sizeof(leaf);
    leaf.type_name = "IntProperty";
    libuasset::ValueResult<libuasset::PropertyTypeSpec> parsed =
        libuasset::c_api_detail::parse_public_value_type_descriptor(&root, limits);
    CHECK(!parsed.has_value());
    if (!parsed) {
        CHECK(parsed.error().category == libuasset::ErrorCategory::invalid_argument);
    }
    limits.max_nesting_depth = 2U;
    parsed = libuasset::c_api_detail::parse_public_value_type_descriptor(&root, limits);
    CHECK(parsed.has_value());

    uasset_value_type_desc enum_path{};
    uasset_value_type_desc enum_underlying{};
    uasset_value_type_desc enum_children[2] = {enum_path, enum_underlying};
    uasset_value_type_desc enum_root{};
    enum_path.struct_size = sizeof(enum_path);
    enum_path.type_name = "/Script/Test.EState";
    enum_underlying.struct_size = sizeof(enum_underlying);
    enum_underlying.type_name = "IntProperty";
    enum_root.struct_size = sizeof(enum_root);
    enum_root.type_name = "EnumProperty";
    enum_root.child_count = 2U;
    enum_root.children = enum_children;
    enum_children[0] = enum_path;
    enum_children[1] = enum_underlying;
    limits.max_nesting_depth = libuasset::GDefaultMaxNestingDepth;
    limits.max_type_tree_nodes = libuasset::GDefaultMaxTypeTreeNodes;
    limits.max_value_nodes = 1U;
    parsed = libuasset::c_api_detail::parse_public_value_type_descriptor(&enum_root, limits);
    CHECK(parsed.has_value());
    limits.max_value_nodes = libuasset::GDefaultMaxValueNodes;
    limits.max_type_tree_nodes = 2U;
    parsed = libuasset::c_api_detail::parse_public_value_type_descriptor(&enum_root, limits);
    CHECK(!parsed.has_value());
    if (!parsed) {
        CHECK(parsed.error().category == libuasset::ErrorCategory::invalid_argument);
    }
}

} // namespace

int main() {
    test_limits_defaults_and_node_budget();
    test_value_depth_limit();
    test_container_element_limit();
    test_validation_depth_uses_configured_limit();
    test_qualified_enum_container_depth_decode_and_conversion();
    test_container_layout_value_depth_limit();
    test_semantic_validation_synthetic_container_depth();
    test_validation_physical_depth_ceiling();
    test_schema_type_descriptor_limits();
    return GFailures == 0 ? 0 : 1;
}
