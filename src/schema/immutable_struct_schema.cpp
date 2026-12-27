// SPDX-License-Identifier: MPL-2.0

#include "schema/immutable_struct_schema.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/parse_limits.h"

namespace libuasset::immutable_struct {
namespace {

constexpr const char* GSchemaSection = "struct-schema";

/** One schema-node source backed by a borrowed immutable node view. */
struct SchemaSource {
    /** Package supplying names and object paths. */
    const Package& package;
    /** Borrowed decoded schema nodes. */
    schema_detail::SchemaNodeView schema;
    /** Effective maximum schema type nesting depth. */
    std::size_t max_depth = GMaxSchemaDepth;
    /** Effective maximum top-level fields and type-tree nodes. */
    std::size_t max_fields = GMaxSchemaFields;
    /** Effective maximum static array dimension. */
    std::uint64_t max_array_dim = GMaxFieldArrayDim;
    /** Effective maximum expanded schema value count. */
    std::uint64_t max_values = GValueNodeBudget;
};

/** Fetches one schema node descriptor from the borrowed record view. */
Status get_schema_node(const SchemaSource& source, std::uint32_t index,
                       const SchemaNodeDescriptor*& out) {
    if (index >= source.schema.nodes.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_property,
                                          "Invalid schema node index or output", GSchemaSection));
    }
    out = &source.schema.nodes[static_cast<std::size_t>(index)].info;
    return {};
}

/** Maps a schema property kind to its tagged-property type name. */
const char* schema_type_name(std::uint32_t kind) noexcept {
    struct Entry {
        std::uint32_t kind;
        const char* name;
    };
    static constexpr Entry GEntries[] = {
        {GSchemaPropertyInt8, "Int8Property"},
        {GSchemaPropertyInt16, "Int16Property"},
        {GSchemaPropertyInt32, "IntProperty"},
        {GSchemaPropertyInt64, "Int64Property"},
        {GSchemaPropertyUInt16, "UInt16Property"},
        {GSchemaPropertyUInt32, "UInt32Property"},
        {GSchemaPropertyUInt64, "UInt64Property"},
        {GSchemaPropertyFloat, "FloatProperty"},
        {GSchemaPropertyDouble, "DoubleProperty"},
        {GSchemaPropertyBool, "BoolProperty"},
        {GSchemaPropertyByte, "ByteProperty"},
        {GSchemaPropertyEnum, "EnumProperty"},
        {GSchemaPropertyName, "NameProperty"},
        {GSchemaPropertyStr, "StrProperty"},
        {GSchemaPropertyUtf8Str, "Utf8StrProperty"},
        {GSchemaPropertyAnsiStr, "AnsiStrProperty"},
        {GSchemaPropertyText, "TextProperty"},
        {GSchemaPropertyObject, "ObjectProperty"},
        {GSchemaPropertyWeakObject, "WeakObjectProperty"},
        {GSchemaPropertyLazyObject, "LazyObjectProperty"},
        {GSchemaPropertyInterface, "InterfaceProperty"},
        {GSchemaPropertyClass, "ClassProperty"},
        {GSchemaPropertySoftObject, "SoftObjectProperty"},
        {GSchemaPropertySoftClass, "SoftClassProperty"},
        {GSchemaPropertyStruct, "StructProperty"},
        {GSchemaPropertyArray, "ArrayProperty"},
        {GSchemaPropertySet, "SetProperty"},
        {GSchemaPropertyOptional, "OptionalProperty"},
        {GSchemaPropertyMap, "MapProperty"},
        {GSchemaPropertyDelegate, "DelegateProperty"},
        {GSchemaPropertyMulticastInlineDelegate, "MulticastInlineDelegateProperty"},
        {GSchemaPropertyMulticastSparseDelegate, "MulticastSparseDelegateProperty"},
        {GSchemaPropertyFieldPath, "FieldPathProperty"},
        {GSchemaPropertyVerseClass, "VerseClassProperty"},
        {GSchemaPropertyVerseString, "VerseStringProperty"},
        {GSchemaPropertyVerseDynamic, "VerseDynamicProperty"},
        {GSchemaPropertyVerseCell, "VCellProperty"},
        {GSchemaPropertyVerseValue, "VValueProperty"},
        {GSchemaPropertyVerseRestValue, "VRestValueProperty"}};
    for (const Entry& entry : GEntries) {
        if (entry.kind == kind) {
            return entry.name;
        }
    }
    return nullptr;
}

/** Splits a resolved object path into package/owner text and leaf struct name. */
Status split_object_path(const Package& package, std::int32_t object_ref, std::string& owner,
                         std::string& leaf) {
    if (object_ref == 0) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Struct/enum schema object reference is null",
                                          GSchemaSection));
    }
    const ValueResult<std::string> path = resolve_object_path(package, object_ref, {});
    if (!path) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Struct/enum schema object path is unresolved",
                                          GSchemaSection));
    }
    const std::size_t dot = path->find_last_of('.');
    std::string rest = *path;
    owner.clear();
    if (dot != std::string::npos) {
        owner = path->substr(0, dot);
        rest = path->substr(dot + 1U);
    }
    const std::size_t colon = rest.find_last_of(':');
    leaf = colon == std::string::npos ? rest : rest.substr(colon + 1U);
    if (leaf.empty()) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Struct/enum schema object path has no leaf name",
                                          GSchemaSection));
    }
    return {};
}

/** Recursively converts one schema node into a property type descriptor. */
Status build_type_from_schema_node(const SchemaSource& source, const SchemaNodeDescriptor& info,
                                   std::size_t depth, std::uint32_t& node_budget,
                                   PropertyTypeSpec& out) {
    if (depth > source.max_depth) {
        return std::unexpected(bounded_limit_error(
            ErrorCategory::schema_unresolved, "Schema type tree nesting exceeds its bound",
            GSchemaSection, "schema.depth", source.max_depth));
    }
    if (++node_budget > source.max_fields) {
        return std::unexpected(bounded_limit_error(
            ErrorCategory::schema_unresolved, "Schema type tree has too many nodes", GSchemaSection,
            "schema.type_nodes", source.max_fields));
    }
    const char* type_name = schema_type_name(info.property_kind);
    if (type_name == nullptr) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Schema field property kind is unresolved",
                                          GSchemaSection));
    }
    out.name = type_name;
    out.legacy = false;
    if (out.name == "ArrayProperty" || out.name == "SetProperty" ||
        out.name == "OptionalProperty") {
        bool found = false;
        std::uint32_t child = info.first_child;
        while (child != GSchemaNoIndex) {
            const SchemaNodeDescriptor* child_info = nullptr;
            const Status fetched = get_schema_node(source, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info->role == GSchemaRoleInner) {
                PropertyTypeSpec inner;
                const Status built = build_type_from_schema_node(source, *child_info, depth + 1U,
                                                                 node_budget, inner);
                if (!built) {
                    return built;
                }
                out.children.push_back(std::move(inner));
                found = true;
            }
            child = child_info->next_sibling;
        }
        if (!found || out.children.size() != 1U) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Container schema is missing its Inner field",
                                              GSchemaSection));
        }
        return {};
    }
    if (out.name == "MapProperty") {
        bool has_key = false;
        bool has_value = false;
        PropertyTypeSpec key;
        PropertyTypeSpec value;
        std::uint32_t child = info.first_child;
        while (child != GSchemaNoIndex) {
            const SchemaNodeDescriptor* child_info = nullptr;
            const Status fetched = get_schema_node(source, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info->role == GSchemaRoleKey) {
                const Status built =
                    build_type_from_schema_node(source, *child_info, depth + 1U, node_budget, key);
                if (!built) {
                    return built;
                }
                has_key = true;
            } else if (child_info->role == GSchemaRoleValue) {
                const Status built = build_type_from_schema_node(source, *child_info, depth + 1U,
                                                                 node_budget, value);
                if (!built) {
                    return built;
                }
                has_value = true;
            }
            child = child_info->next_sibling;
        }
        if (!has_key || !has_value) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Map schema lacks Key or Value field",
                                              GSchemaSection));
        }
        out.children.push_back(std::move(key));
        out.children.push_back(std::move(value));
        return {};
    }
    if (out.name == "EnumProperty") {
        std::string owner;
        std::string enum_leaf;
        if (info.has_object_ref && info.object_ref != 0) {
            const Status split =
                split_object_path(source.package, info.object_ref, owner, enum_leaf);
            if (!split) {
                return split;
            }
        } else {
            enum_leaf = "Enum";
        }
        bool found_underlying = false;
        PropertyTypeSpec underlying;
        std::uint32_t child = info.first_child;
        while (child != GSchemaNoIndex) {
            const SchemaNodeDescriptor* child_info = nullptr;
            const Status fetched = get_schema_node(source, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info->role == GSchemaRoleUnderlying) {
                const Status built = build_type_from_schema_node(source, *child_info, depth + 1U,
                                                                 node_budget, underlying);
                if (!built) {
                    return built;
                }
                found_underlying = true;
            }
            child = child_info->next_sibling;
        }
        if (!found_underlying) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Enum schema lacks UnderlyingProp field",
                                              GSchemaSection));
        }
        PropertyTypeSpec enum_path;
        enum_path.name = enum_leaf;
        out.children.push_back(std::move(enum_path));
        out.children.push_back(std::move(underlying));
        return {};
    }
    if (out.name == "ByteProperty") {
        if (info.has_object_ref && info.object_ref != 0) {
            std::string owner;
            std::string enum_leaf;
            const Status split =
                split_object_path(source.package, info.object_ref, owner, enum_leaf);
            if (!split) {
                return split;
            }
            PropertyTypeSpec enum_path;
            enum_path.name = enum_leaf;
            out.children.push_back(std::move(enum_path));
        }
        return {};
    }
    if (out.name == "StructProperty") {
        std::string owner;
        std::string struct_leaf;
        if (!info.has_object_ref || info.object_ref == 0) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "StructProperty schema lacks a struct reference",
                                              GSchemaSection));
        }
        const Status split = split_object_path(source.package, info.object_ref, owner, struct_leaf);
        if (!split) {
            return split;
        }
        PropertyTypeSpec struct_node;
        struct_node.name = struct_leaf;
        if (!owner.empty()) {
            PropertyTypeSpec owner_node;
            owner_node.name = owner;
            struct_node.children.push_back(std::move(owner_node));
        }
        out.children.push_back(std::move(struct_node));
        return {};
    }
    std::uint32_t child = info.first_child;
    while (child != GSchemaNoIndex) {
        const SchemaNodeDescriptor* child_info = nullptr;
        const Status fetched = get_schema_node(source, child, child_info);
        if (!fetched) {
            return fetched;
        }
        if (child_info->kind != GSchemaKindMetadata && child_info->role != GSchemaRoleMetadata) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Leaf schema field has unexpected child nodes",
                                              GSchemaSection));
        }
        child = child_info->next_sibling;
    }
    return {};
}

/** Builds immutable field descriptors from a schema root node. */
Status build_fields_from_source(const SchemaSource& source, std::uint32_t struct_node_index,
                                std::vector<FieldSchema>& out) {
    const SchemaNodeDescriptor* root_info = nullptr;
    const Status root_fetched = get_schema_node(source, struct_node_index, root_info);
    if (!root_fetched) {
        return root_fetched;
    }
    if (root_info->kind != GSchemaKindRoot) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Descriptor schema node must be the schema list ROOT node", GSchemaSection));
    }
    std::uint32_t node_budget = 0U;
    std::uint64_t total_values = 0U;
    std::uint32_t child = root_info->first_child;
    while (child != GSchemaNoIndex) {
        const SchemaNodeDescriptor* child_info = nullptr;
        const Status fetched = get_schema_node(source, child, child_info);
        if (!fetched) {
            return fetched;
        }
        if (child_info->kind == GSchemaKindMetadata || child_info->role == GSchemaRoleMetadata) {
            child = child_info->next_sibling;
            continue;
        }
        if (child_info->kind != GSchemaKindField || child_info->role != GSchemaRoleProperty) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Schema root contains a non-property child node",
                                              GSchemaSection));
        }
        if (out.size() >= source.max_fields) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Schema has too many top-level fields",
                GSchemaSection, "schema.fields", source.max_fields));
        }
        if (child_info->array_dim <= 0 ||
            static_cast<std::uint64_t>(child_info->array_dim) > source.max_array_dim) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::schema_unresolved, "Schema field ArrayDim is out of range",
                GSchemaSection, "schema.field.array_dim", source.max_array_dim));
        }
        FieldSchema field;
        const NameRef field_name{child_info->name.index, child_info->name.number};
        const ValueResult<std::string> text = source.package.names.resolve_utf8(field_name);
        if (!text) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Schema field name is unresolved", GSchemaSection));
        }
        field.name = *text;
        field.array_dim = static_cast<std::uint32_t>(child_info->array_dim);
        if (total_values > source.max_values ||
            field.array_dim > source.max_values - total_values) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Schema expands beyond the node budget",
                GSchemaSection, "schema.nodes", source.max_values));
        }
        total_values += field.array_dim;
        const Status built =
            build_type_from_schema_node(source, *child_info, 0U, node_budget, field.type);
        if (!built) {
            return built;
        }
        out.push_back(std::move(field));
        child = child_info->next_sibling;
    }
    return {};
}

} // namespace

/** Builds a source carrying effective package limits for bounded schema expansion. */
SchemaSource make_source(const Package& package, schema_detail::SchemaNodeView schema) {
    SchemaSource source{package, schema};
    const std::size_t configured_depth = effective_max_nesting_depth(package.limits);
    source.max_depth = bounded_limit(configured_depth, GMaxSchemaDepth);
    const std::size_t configured_entries = effective_max_entries(package.limits);
    const std::size_t configured_type_nodes = effective_max_type_tree_nodes(package.limits);
    source.max_fields = bounded_limit(
        configured_entries < configured_type_nodes ? configured_entries : configured_type_nodes,
        GMaxSchemaFields);
    source.max_array_dim = bounded_limit(configured_entries, GMaxFieldArrayDim);
    const std::uint64_t configured_values =
        static_cast<std::uint64_t>(effective_max_value_nodes(package.limits));
    source.max_values = configured_values < GValueNodeBudget ? configured_values : GValueNodeBudget;
    return source;
}

Status build_fields_from_schema(const Package& package, const schema_detail::SchemaNodeView& schema,
                                std::uint32_t struct_node_index, std::vector<FieldSchema>& out) {
    const SchemaSource source = make_source(package, schema);
    return build_fields_from_source(source, struct_node_index, out);
}

} // namespace libuasset::immutable_struct
