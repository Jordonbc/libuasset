#include "property_delta_internal.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "c_api_internal.h"
#include "c_api_schema_internal.h"
#include "c_api_tagged_internal.h"
#include "c_api_values_internal.h"
#include "property_values.h"
#include "schema_list.h"

namespace libuasset::property_delta_detail {
namespace {

constexpr const char* GSection = "property-delta";
constexpr std::uint32_t GNoSchemaNode = LU_SCHEMA_NO_INDEX;
constexpr std::size_t GMaxSchemaMatchDepth = 32U;

} // namespace

NameRef from_public(lu_name_ref reference) noexcept {
    NameRef result;
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

lu_name_ref public_name(const NameRef& reference) noexcept {
    lu_name_ref result{};
    result.index = reference.index;
    result.number = reference.number;
    return result;
}

void copy_guid(const Guid& guid, std::uint8_t (&out)[16]) noexcept {
    const std::uint32_t words[4] = {guid.a, guid.b, guid.c, guid.d};
    for (std::size_t word = 0U; word < 4U; ++word) {
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            out[word * 4U + byte] = static_cast<std::uint8_t>(
                (words[word] >> (8U * static_cast<unsigned>(byte))) & 0xFFU);
        }
    }
}

std::string resolve_text(const Package& package, const NameRef& reference) {
    const ValueResult<std::string> text = resolve_name_ref(package, reference);
    return text ? *text : std::string();
}

NameRef tag_root_type(const TaggedPropertyTag& tag) noexcept {
    if (tag.modern && !tag.type_tree.empty()) {
        return tag.type_tree.front().name;
    }
    return tag.legacy_type;
}

std::vector<std::uint32_t> schema_field_children(const lu_schema_list& schema,
                                                 std::uint32_t node_index) {
    std::vector<std::uint32_t> children;
    if (node_index >= schema.nodes.size()) {
        return children;
    }
    std::uint32_t child = schema.nodes[node_index].info.first_child;
    while (child != GNoSchemaNode && child < schema.nodes.size()) {
        if (schema.nodes[child].info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD)) {
            children.push_back(child);
        }
        child = schema.nodes[child].info.next_sibling;
    }
    return children;
}

bool match_schema_type_node(const Package& package, const lu_schema_list& schema,
                            const std::vector<const Package*>* schema_node_packages,
                            std::uint32_t node_index, const TypeNameNode& tag_node,
                            std::size_t depth) {
    if (depth > GMaxSchemaMatchDepth || node_index >= schema.nodes.size()) {
        return false;
    }
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const Package& node_package =
        c_api_detail::schema_package_for_node(schema_node_packages, node_index, package);
    const std::string expected = resolve_text(node_package, from_public(record.info.type_name));
    const std::string stored =
        tag_node.name_text.empty() ? resolve_text(package, tag_node.name) : tag_node.name_text;
    if (record.info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD) && expected != stored) {
        return false;
    }
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    if (children.empty()) {
        return true;
    }
    const std::vector<TypeNameNode>& tag_children = tag_node.children;
    const std::uint32_t kind = record.info.property_kind;
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_ENUM)) {
        for (const TypeNameNode& tag_child : tag_children) {
            for (std::uint32_t child_index : children) {
                if (match_schema_type_node(package, schema, schema_node_packages, child_index,
                                           tag_child, depth + 1U)) {
                    return true;
                }
            }
        }
        return false;
    }
    if (kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP)) {
        return children.size() >= 2U && tag_children.size() >= 2U &&
               match_schema_type_node(package, schema, schema_node_packages, children[0],
                                      tag_children[0], depth + 1U) &&
               match_schema_type_node(package, schema, schema_node_packages, children[1],
                                      tag_children[1], depth + 1U);
    }
    return !tag_children.empty() &&
           match_schema_type_node(package, schema, schema_node_packages, children[0],
                                  tag_children[0], depth + 1U);
}

bool match_schema_tree(const Package& package, const lu_schema_list& schema,
                       const std::vector<const Package*>* schema_node_packages,
                       std::uint32_t node_index, const TaggedPropertyTag& tag) {
    if (node_index >= schema.nodes.size()) {
        return false;
    }
    const SchemaNodeRecord& record = schema.nodes[node_index];
    const Package& node_package =
        c_api_detail::schema_package_for_node(schema_node_packages, node_index, package);
    const NameRef tag_root = tag_root_type(tag);
    const std::string expected_root = resolve_text(node_package, from_public(record.info.type_name));
    const std::string stored_root = resolve_text(package, tag_root);
    if (record.info.kind == static_cast<std::uint32_t>(LU_SCHEMA_FIELD) &&
        expected_root != stored_root) {
        return false;
    }
    if (tag.modern) {
        return !tag.type_tree.empty() && match_schema_type_node(package, schema,
                                                               schema_node_packages, node_index,
                                                               tag.type_tree.front(), 0U);
    }
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    if (!tag.modern) {
        if (children.empty()) {
            return true;
        }
        if (record.info.property_kind == static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_MAP) &&
            tag.has_legacy_value_type && children.size() >= 2U) {
            const Package& key_package = c_api_detail::schema_package_for_node(
                schema_node_packages, children[0], package);
            const Package& value_package = c_api_detail::schema_package_for_node(
                schema_node_packages, children[1], package);
            return resolve_text(key_package,
                                from_public(schema.nodes[children[0]].info.type_name)) ==
                       resolve_text(package, tag.legacy_inner_type) &&
                   resolve_text(value_package,
                                from_public(schema.nodes[children[1]].info.type_name)) ==
                       resolve_text(package, tag.legacy_value_type);
        }
        if (tag.has_legacy_inner_type) {
            const Package& child_package = c_api_detail::schema_package_for_node(
                schema_node_packages, children[0], package);
            return resolve_text(child_package,
                                from_public(schema.nodes[children[0]].info.type_name)) ==
                   resolve_text(package, tag.legacy_inner_type);
        }
        return true;
    }
    return false;
}

TypeNameNode schema_type_node(const Package& package, const lu_schema_list& schema,
                              const std::vector<const Package*>* schema_node_packages,
                              std::uint32_t node_index, std::size_t depth) {
    TypeNameNode node;
    if (node_index >= schema.nodes.size() || depth > GMaxSchemaMatchDepth) {
        return node;
    }
    const Package& node_package =
        c_api_detail::schema_package_for_node(schema_node_packages, node_index, package);
    node.name = from_public(schema.nodes[node_index].info.type_name);
    node.name_text = resolve_text(node_package, node.name);
    const std::vector<std::uint32_t> children = schema_field_children(schema, node_index);
    node.inner_count = static_cast<std::int32_t>(children.size());
    node.children.reserve(children.size());
    for (std::uint32_t child : children) {
        node.children.push_back(
            schema_type_node(package, schema, schema_node_packages, child, depth + 1U));
    }
    return node;
}

lu_status decode_default_value(const Package& package, const lu_property_delta_field& field,
                               const lu_schema_list* schema,
                               const std::vector<const Package*>* schema_node_packages,
                               std::uint32_t schema_node_index, bool has_schema_node,
                               const NameRef& name, const NameRef& root_type,
                               lu_property_value** out_value, lu_error* error) {
    TaggedPropertyTag tag;
    tag.name = name;
    tag.modern = true;
    tag.size = static_cast<std::int32_t>(field.default_value_size);
    tag.value_size = field.default_value_size;
    tag.has_value_bytes = true;
    TypeNameNode root;
    root.name = root_type;
    root.name_text = resolve_text(package, root_type);
    if (has_schema_node && schema != nullptr) {
        root = schema_type_node(package, *schema, schema_node_packages, schema_node_index, 0U);
        if (schema_node_index < schema->nodes.size()) {
            const Package& node_package = c_api_detail::schema_package_for_node(
                schema_node_packages, schema_node_index, package);
            tag.name = from_public(schema->nodes[schema_node_index].info.name);
            tag.name_text = node_package.names.resolve_utf8(tag.name).value_or("");
        }
    } else {
        tag.name_text = resolve_text(package, name);
    }
    root.inner_count = static_cast<std::int32_t>(root.children.size());
    tag.root_type_name = root.name_text;
    tag.type_tree.push_back(std::move(root));
    std::span<const std::uint8_t> bytes;
    if (field.default_value_size != 0U) {
        bytes = std::span<const std::uint8_t>(field.default_value, field.default_value_size);
    }
    if (tag.root_type_name == "BoolProperty") {
        if (field.default_value_size == 0U) {
            tag.bool_true = false;
        } else if (field.default_value_size == 1U && field.default_value != nullptr &&
                   field.default_value[0] <= 1U) {
            tag.bool_true = field.default_value[0] != 0U;
        } else {
            return c_api_detail::tagged_error(
                error, LU_ERROR_INVALID_ARGUMENT,
                "BoolProperty default value must be empty or one 0/1 byte", GSection);
        }
        bytes = {};
    }
    ValueResult<DecodedPropertyValue> decoded =
        decode_tagged_property_value(package, tag, bytes, package.limits);
    if (!decoded) {
        return c_api_detail::set_error(error, decoded.error());
    }
    *out_value = new lu_property_value{std::move(*decoded)};
    return LU_OK;
}

} // namespace libuasset::property_delta_detail
