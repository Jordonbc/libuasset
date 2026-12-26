#include "schema/immutable_struct_schema.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/parse_limits.h"

namespace libuasset::immutable_struct {
namespace {

constexpr const char* GSchemaSection = "struct-schema";

/** One schema-node provider backed by either public schema representation. */
struct SchemaSource {
    /** Package supplying names and object paths. */
    const Package& package;
    /** Standalone decoded schema list when non-null. */
    const uasset_schema_list* list = nullptr;
    /** Native object snapshot schema when list is null. */
    const uasset_native_object* native = nullptr;
    /** Effective maximum schema type nesting depth. */
    std::size_t max_depth = GMaxSchemaDepth;
    /** Effective maximum top-level fields and type-tree nodes. */
    std::size_t max_fields = GMaxSchemaFields;
    /** Effective maximum static array dimension. */
    std::uint64_t max_array_dim = GMaxFieldArrayDim;
    /** Effective maximum expanded schema value count. */
    std::uint64_t max_values = GValueNodeBudget;
};

/** Fetches one schema node through the active public provider. */
Status get_schema_node(const SchemaSource& source, std::uint32_t index, uasset_schema_node_info& out) {
    uasset_error error{};
    uasset_status status = UASSET_ERROR_INVALID_ARGUMENT;
    if (source.list != nullptr) {
        status = uasset_schema_list_get_node(source.list, index, &out, &error);
    } else if (source.native != nullptr) {
        status = uasset_native_object_get_schema_node(source.native, index, &out, &error);
    }
    if (status != UASSET_OK) {
        return std::unexpected(
            make_error(ErrorCategory::malformed_property,
                       error.message[0] != '\0' ? error.message : "Schema node lookup failed",
                       GSchemaSection));
    }
    return {};
}

/** Maps a schema property kind to its tagged-property type name. */
const char* schema_type_name(std::uint32_t kind) noexcept {
    struct Entry {
        std::uint32_t kind;
        const char* name;
    };
    static constexpr Entry GEntries[] = {
        {UASSET_SCHEMA_PROPERTY_INT8, "Int8Property"},
        {UASSET_SCHEMA_PROPERTY_INT16, "Int16Property"},
        {UASSET_SCHEMA_PROPERTY_INT32, "IntProperty"},
        {UASSET_SCHEMA_PROPERTY_INT64, "Int64Property"},
        {UASSET_SCHEMA_PROPERTY_UINT16, "UInt16Property"},
        {UASSET_SCHEMA_PROPERTY_UINT32, "UInt32Property"},
        {UASSET_SCHEMA_PROPERTY_UINT64, "UInt64Property"},
        {UASSET_SCHEMA_PROPERTY_FLOAT, "FloatProperty"},
        {UASSET_SCHEMA_PROPERTY_DOUBLE, "DoubleProperty"},
        {UASSET_SCHEMA_PROPERTY_BOOL, "BoolProperty"},
        {UASSET_SCHEMA_PROPERTY_BYTE, "ByteProperty"},
        {UASSET_SCHEMA_PROPERTY_ENUM, "EnumProperty"},
        {UASSET_SCHEMA_PROPERTY_NAME, "NameProperty"},
        {UASSET_SCHEMA_PROPERTY_STR, "StrProperty"},
        {UASSET_SCHEMA_PROPERTY_UTF8STR, "Utf8StrProperty"},
        {UASSET_SCHEMA_PROPERTY_ANSISTR, "AnsiStrProperty"},
        {UASSET_SCHEMA_PROPERTY_TEXT, "TextProperty"},
        {UASSET_SCHEMA_PROPERTY_OBJECT, "ObjectProperty"},
        {UASSET_SCHEMA_PROPERTY_WEAK_OBJECT, "WeakObjectProperty"},
        {UASSET_SCHEMA_PROPERTY_LAZY_OBJECT, "LazyObjectProperty"},
        {UASSET_SCHEMA_PROPERTY_INTERFACE, "InterfaceProperty"},
        {UASSET_SCHEMA_PROPERTY_CLASS, "ClassProperty"},
        {UASSET_SCHEMA_PROPERTY_SOFT_OBJECT, "SoftObjectProperty"},
        {UASSET_SCHEMA_PROPERTY_SOFT_CLASS, "SoftClassProperty"},
        {UASSET_SCHEMA_PROPERTY_STRUCT, "StructProperty"},
        {UASSET_SCHEMA_PROPERTY_ARRAY, "ArrayProperty"},
        {UASSET_SCHEMA_PROPERTY_SET, "SetProperty"},
        {UASSET_SCHEMA_PROPERTY_OPTIONAL, "OptionalProperty"},
        {UASSET_SCHEMA_PROPERTY_MAP, "MapProperty"},
        {UASSET_SCHEMA_PROPERTY_DELEGATE, "DelegateProperty"},
        {UASSET_SCHEMA_PROPERTY_MULTICAST_INLINE_DELEGATE, "MulticastInlineDelegateProperty"},
        {UASSET_SCHEMA_PROPERTY_MULTICAST_SPARSE_DELEGATE, "MulticastSparseDelegateProperty"},
        {UASSET_SCHEMA_PROPERTY_FIELDPATH, "FieldPathProperty"},
        {UASSET_SCHEMA_PROPERTY_VERSE_CLASS, "VerseClassProperty"},
        {UASSET_SCHEMA_PROPERTY_VERSE_STRING, "VerseStringProperty"},
        {UASSET_SCHEMA_PROPERTY_VERSE_DYNAMIC, "VerseDynamicProperty"},
        {UASSET_SCHEMA_PROPERTY_VERSE_CELL, "VCellProperty"},
        {UASSET_SCHEMA_PROPERTY_VERSE_VALUE, "VValueProperty"},
        {UASSET_SCHEMA_PROPERTY_VERSE_REST_VALUE, "VRestValueProperty"}};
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
Status build_type_from_schema_node(const SchemaSource& source, const uasset_schema_node_info& info,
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
        while (child != UASSET_SCHEMA_NO_INDEX) {
            uasset_schema_node_info child_info;
            const Status fetched = get_schema_node(source, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info.role == UASSET_SCHEMA_ROLE_INNER) {
                PropertyTypeSpec inner;
                const Status built =
                    build_type_from_schema_node(source, child_info, depth + 1U, node_budget, inner);
                if (!built) {
                    return built;
                }
                out.children.push_back(std::move(inner));
                found = true;
            }
            child = child_info.next_sibling;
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
        while (child != UASSET_SCHEMA_NO_INDEX) {
            uasset_schema_node_info child_info;
            const Status fetched = get_schema_node(source, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info.role == UASSET_SCHEMA_ROLE_KEY) {
                const Status built =
                    build_type_from_schema_node(source, child_info, depth + 1U, node_budget, key);
                if (!built) {
                    return built;
                }
                has_key = true;
            } else if (child_info.role == UASSET_SCHEMA_ROLE_VALUE) {
                const Status built =
                    build_type_from_schema_node(source, child_info, depth + 1U, node_budget, value);
                if (!built) {
                    return built;
                }
                has_value = true;
            }
            child = child_info.next_sibling;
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
        while (child != UASSET_SCHEMA_NO_INDEX) {
            uasset_schema_node_info child_info;
            const Status fetched = get_schema_node(source, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info.role == UASSET_SCHEMA_ROLE_UNDERLYING) {
                const Status built = build_type_from_schema_node(source, child_info, depth + 1U,
                                                                 node_budget, underlying);
                if (!built) {
                    return built;
                }
                found_underlying = true;
            }
            child = child_info.next_sibling;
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
    while (child != UASSET_SCHEMA_NO_INDEX) {
        uasset_schema_node_info child_info;
        const Status fetched = get_schema_node(source, child, child_info);
        if (!fetched) {
            return fetched;
        }
        if (child_info.kind != UASSET_SCHEMA_METADATA && child_info.role != UASSET_SCHEMA_ROLE_METADATA) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Leaf schema field has unexpected child nodes",
                                              GSchemaSection));
        }
        child = child_info.next_sibling;
    }
    return {};
}

/** Builds immutable field descriptors from a schema root node. */
Status build_fields_from_source(const SchemaSource& source, std::uint32_t struct_node_index,
                                std::vector<FieldSchema>& out) {
    uasset_schema_node_info root_info;
    const Status root_fetched = get_schema_node(source, struct_node_index, root_info);
    if (!root_fetched) {
        return root_fetched;
    }
    if (root_info.kind != UASSET_SCHEMA_ROOT) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "Descriptor schema node must be the schema list ROOT node", GSchemaSection));
    }
    std::uint32_t node_budget = 0U;
    std::uint64_t total_values = 0U;
    std::uint32_t child = root_info.first_child;
    while (child != UASSET_SCHEMA_NO_INDEX) {
        uasset_schema_node_info child_info;
        const Status fetched = get_schema_node(source, child, child_info);
        if (!fetched) {
            return fetched;
        }
        if (child_info.kind == UASSET_SCHEMA_METADATA || child_info.role == UASSET_SCHEMA_ROLE_METADATA) {
            child = child_info.next_sibling;
            continue;
        }
        if (child_info.kind != UASSET_SCHEMA_FIELD || child_info.role != UASSET_SCHEMA_ROLE_PROPERTY) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Schema root contains a non-property child node",
                                              GSchemaSection));
        }
        if (out.size() >= source.max_fields) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Schema has too many top-level fields",
                GSchemaSection, "schema.fields", source.max_fields));
        }
        if (child_info.array_dim <= 0 ||
            static_cast<std::uint64_t>(child_info.array_dim) > source.max_array_dim) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::schema_unresolved, "Schema field ArrayDim is out of range",
                GSchemaSection, "schema.field.array_dim", source.max_array_dim));
        }
        FieldSchema field;
        const NameRef field_name{child_info.name.index, child_info.name.number};
        const ValueResult<std::string> text = source.package.names.resolve_utf8(field_name);
        if (!text) {
            return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                              "Schema field name is unresolved", GSchemaSection));
        }
        field.name = *text;
        field.array_dim = static_cast<std::uint32_t>(child_info.array_dim);
        if (total_values > source.max_values ||
            field.array_dim > source.max_values - total_values) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Schema expands beyond the node budget",
                GSchemaSection, "schema.nodes", source.max_values));
        }
        total_values += field.array_dim;
        const Status built =
            build_type_from_schema_node(source, child_info, 0U, node_budget, field.type);
        if (!built) {
            return built;
        }
        out.push_back(std::move(field));
        child = child_info.next_sibling;
    }
    return {};
}

} // namespace

/** Builds a source carrying effective package limits for bounded schema expansion. */
SchemaSource make_source(const Package& package, const uasset_schema_list* schema,
                         const uasset_native_object* native) {
    SchemaSource source{package, schema, native};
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

Status build_fields_from_schema(const Package& package, const uasset_schema_list* schema,
                                std::uint32_t struct_node_index, std::vector<FieldSchema>& out) {
    const SchemaSource source = make_source(package, schema, nullptr);
    return build_fields_from_source(source, struct_node_index, out);
}

Status build_fields_from_native_schema(const Package& package,
                                       const uasset_native_object* schema_object,
                                       std::uint32_t struct_node_index,
                                       std::vector<FieldSchema>& out) {
    const SchemaSource source = make_source(package, nullptr, schema_object);
    return build_fields_from_source(source, struct_node_index, out);
}

} // namespace libuasset::immutable_struct
