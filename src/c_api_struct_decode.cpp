#include "libuasset/libuasset_struct_decode.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "c_api_values_internal.h"
#include "property_values.h"
#include "property_values_detail.h"

namespace {

using libuasset::BinaryReader;
using libuasset::DecodedPropertyValue;
using libuasset::DecodedValueNode;
using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::ParseLimits;
using libuasset::PropertyTypeSpec;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::value_detail::build_property_type_spec;
using libuasset::value_detail::DecodeState;
using libuasset::value_detail::decode_typed_value;
using libuasset::value_detail::parse_value_type_descriptor;
using libuasset::value_detail::struct_type_name;
using libuasset::value_detail::validate_decoded_value;

constexpr const char* GSection = "struct-decode";
constexpr std::uint64_t GMaxStreamBytes = 16U << 20;
constexpr std::uint32_t GMaxSchemaFields = 4096U;
constexpr std::uint32_t GMaxFieldArrayDim = 4096U;
constexpr std::size_t GMaxFieldNameBytes = 256U;
constexpr std::size_t GMaxSchemaDepth = 32U;
constexpr std::uint64_t GValueNodeBudget = 65536U;
constexpr std::string_view GStructPropertyName = "StructProperty";
constexpr std::size_t GFieldValueDepth = 1U;

struct FieldSchema {
    std::string name;
    PropertyTypeSpec type;
    std::uint32_t array_dim = 1U;
    std::vector<FieldSchema> nested;
};

/** Validates and copies one field name. */
bool read_field_name(const char* text, std::string& out) {
    if (text == nullptr) {
        return false;
    }
    out.clear();
    for (std::size_t index = 0; index <= GMaxFieldNameBytes; ++index) {
        const char value = text[index];
        if (value == '\0') {
            return !out.empty();
        }
        out.push_back(value);
    }
    return false;
}

/** Recursively parses caller field descriptors with bounds checks. */
Status parse_field_list(const lu_struct_field_desc* fields, std::uint32_t field_count,
                        std::size_t depth, std::uint64_t& total_values,
                        std::vector<FieldSchema>& out) {
    if (depth > GMaxSchemaDepth) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Immutable struct schema is too deep", GSection));
    }
    if (field_count > GMaxSchemaFields) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Immutable struct schema has too many fields",
            GSection));
    }
    if (field_count != 0U && fields == nullptr) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Immutable struct schema fields are NULL",
            GSection));
    }
    out.resize(field_count);
    for (std::uint32_t index = 0; index < field_count; ++index) {
        const lu_struct_field_desc& descriptor = fields[index];
        if (descriptor.struct_size != 0U &&
            descriptor.struct_size < sizeof(lu_struct_field_desc)) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument,
                "lu_struct_field_desc.struct_size is too small", GSection));
        }
        if (descriptor.array_dim == 0U || descriptor.array_dim > GMaxFieldArrayDim) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument,
                "Immutable struct field array_dim is out of range", GSection));
        }
        total_values += descriptor.array_dim;
        if (total_values > GValueNodeBudget) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument,
                "Immutable struct schema exceeds the node budget", GSection));
        }
        if (!read_field_name(descriptor.field_name, out[index].name)) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument, "Immutable struct field name is invalid",
                GSection));
        }
        if (descriptor.type == nullptr) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument, "Immutable struct field type is NULL",
                GSection));
        }
        const ValueResult<PropertyTypeSpec> type =
            parse_value_type_descriptor(descriptor.type);
        if (!type) {
            return std::unexpected(type.error());
        }
        out[index].type = *type;
        out[index].array_dim = descriptor.array_dim;
        if (descriptor.nested_field_count != 0U) {
            if (descriptor.nested_fields == nullptr) {
                return std::unexpected(libuasset::make_error(
                    ErrorCategory::invalid_argument,
                    "Immutable struct nested_fields is NULL", GSection));
            }
            if (out[index].type.name != GStructPropertyName) {
                return std::unexpected(libuasset::make_error(
                    ErrorCategory::invalid_argument,
                    "Nested immutable fields require a StructProperty type", GSection));
            }
            const Status nested =
                parse_field_list(descriptor.nested_fields, descriptor.nested_field_count,
                                 depth + 1U, total_values, out[index].nested);
            if (!nested) {
                return nested;
            }
        } else if (descriptor.nested_fields != nullptr) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument,
                "Immutable struct nested_fields is set with zero count", GSection));
        }
    }
    return {};
}

/** Decodes one untagged field list into parent_node. */
Status decode_field_list(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                         const std::vector<FieldSchema>& fields, std::uint32_t parent_node,
                         std::uint32_t role, std::size_t depth) {
    if (depth > libuasset::GValueMaxDepth) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::malformed_property,
            "Immutable struct schema nesting exceeds the depth limit", GSection));
    }
    for (const FieldSchema& field : fields) {
        for (std::uint32_t element = 0; element < field.array_dim; ++element) {
            std::uint32_t child_index = LU_VALUE_NO_INDEX;
            if (!field.nested.empty()) {
                const std::uint64_t start = base_offset + reader.position();
                std::string struct_name;
                if (!struct_type_name(field.type, struct_name)) {
                    return std::unexpected(libuasset::make_error(
                        ErrorCategory::schema_unresolved,
                        "Nested immutable struct field lacks a struct type identity", GSection,
                        start));
                }
                const ValueResult<std::uint32_t> node =
                    state.create_node(parent_node, LU_VALUE_STRUCT, role,
                                      LU_VALUE_FLAG_BINARY_OR_NATIVE);
                if (!node) {
                    return std::unexpected(node.error());
                }
                child_index = *node;
                DecodedValueNode& child = state.doc.nodes[child_index];
                Status status =
                    state.set_text(child.property_name_text, field.name);
                if (!status) {
                    return status;
                }
                status = state.set_text(child.name_text, struct_name);
                if (!status) {
                    return status;
                }
                status = state.set_type_text(child_index,
                                             libuasset::value_detail::render_property_type(
                                                 field.type));
                if (!status) {
                    return status;
                }
                const Status nested =
                    decode_field_list(state, reader, base_offset, field.nested, child_index,
                                      LU_VALUE_ROLE_FIELD, depth + 1U);
                if (!nested) {
                    return nested;
                }
                state.finish_value(child_index, start,
                                   base_offset + reader.position() - start);
            } else {
                const ValueResult<std::uint32_t> child =
                    decode_typed_value(state, reader, base_offset, field.type, parent_node, role,
                                       depth, true, nullptr);
                if (!child) {
                    return std::unexpected(child.error());
                }
                child_index = *child;
                const Status named =
                    state.set_text(state.doc.nodes[child_index].property_name_text, field.name);
                if (!named) {
                    return named;
                }
            }
            if (field.array_dim > 1U) {
                state.doc.nodes[child_index].has_array_index = true;
                state.doc.nodes[child_index].array_index = static_cast<std::int32_t>(element);
            }
            state.attach_child(parent_node, child_index);
        }
    }
    return {};
}

/** Shared decoder for both explicit field lists and schema-list adapters. */
lu_status decode_immutable_common(const lu_package* package,
                                  const lu_tagged_stream_range* range,
                                  uint32_t property_ordinal,
                                  const std::vector<FieldSchema>& schema,
                                  lu_property_value** out_value, lu_error* error) {
    if (package == nullptr || range == nullptr || out_value == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range and output are required", GSection);
    }
    if (range->length > GMaxStreamBytes) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged stream exceeds the bounded decode stream size", GSection);
    }
    const ValueResult<ParsedTaggedExport> parsed =
        parse_tagged_export(package->package, *range);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream", GSection);
    }
    const TaggedPropertyTag& tag = tags[property_ordinal];
    if (tag.root_type_name != GStructPropertyName) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Selected property is not a StructProperty", GSection);
    }
    if (tag.skipped_serialize) {
        ValueResult<DecodedPropertyValue> skipped =
            libuasset::decode_tagged_property_value(package->package, tag, {}, ParseLimits{});
        if (!skipped) {
            return set_error(error, skipped.error());
        }
        std::unique_ptr<lu_property_value> result =
            std::make_unique<lu_property_value>();
        result->document = std::move(*skipped);
        *out_value = result.release();
        return LU_OK;
    }
    if (!tag.has_value_bytes) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "StructProperty tag has no value bytes", GSection);
    }
    const std::uint64_t value_offset =
        static_cast<std::uint64_t>(range->offset) + tag.value_offset;
    if (value_offset > parsed->payload.size() ||
        tag.value_size > parsed->payload.size() - value_offset) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Selected property value exceeds its export payload", GSection);
    }
    const std::span<const std::uint8_t> value_bytes =
        parsed->payload.subspan(static_cast<std::size_t>(value_offset),
                                static_cast<std::size_t>(tag.value_size));
    const ValueResult<PropertyTypeSpec> stored =
        build_property_type_spec(package->package, tag);
    if (!stored) {
        return set_error(error, stored.error());
    }
    DecodeState state(package->package, ParseLimits{});
    state.doc.byte_swapped = package->package.byte_swapped;
    state.doc.value_bytes.assign(value_bytes.begin(), value_bytes.end());
    const ValueResult<std::uint32_t> root_index =
        state.create_node(LU_VALUE_NO_INDEX, LU_VALUE_STRUCT, LU_VALUE_ROLE_ROOT,
                          LU_VALUE_FLAG_BINARY_OR_NATIVE);
    if (!root_index) {
        return set_error(error, root_index.error());
    }
    const std::uint32_t root = *root_index;
    const Status metadata = state.apply_tag_metadata(root, tag, *stored, true);
    if (!metadata) {
        return set_error(error, metadata.error());
    }
    std::string struct_name;
    if (struct_type_name(*stored, struct_name)) {
        const Status named = state.set_text(state.doc.nodes[root].name_text, struct_name);
        if (!named) {
            return set_error(error, named.error());
        }
    }
    BinaryReader reader(value_bytes, package->package.byte_swapped);
    const Status decoded =
        decode_field_list(state, reader, 0U, schema, root, LU_VALUE_ROLE_FIELD,
                          GFieldValueDepth);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    if (!reader.at_end()) {
        return tagged_error(
            error, LU_ERROR_MALFORMED_PROPERTY,
            "Immutable struct schema did not consume its exact value Size", GSection);
    }
    state.finish_value(root, 0U, value_bytes.size());
    validate_decoded_value(state, root);
    state.doc.diagnostics = state.diagnostics.items();
    std::unique_ptr<lu_property_value> result = std::make_unique<lu_property_value>();
    result->document = std::move(state.doc);
    *out_value = result.release();
    return LU_OK;
}

/** Maps a schema property kind to its tagged-property type name. */
const char* schema_type_name(std::uint32_t kind) noexcept {
    struct Entry {
        std::uint32_t kind;
        const char* name;
    };
    static constexpr Entry GEntries[] = {
        {LU_SCHEMA_PROPERTY_INT8, "Int8Property"},
        {LU_SCHEMA_PROPERTY_INT16, "Int16Property"},
        {LU_SCHEMA_PROPERTY_INT32, "IntProperty"},
        {LU_SCHEMA_PROPERTY_INT64, "Int64Property"},
        {LU_SCHEMA_PROPERTY_UINT16, "UInt16Property"},
        {LU_SCHEMA_PROPERTY_UINT32, "UInt32Property"},
        {LU_SCHEMA_PROPERTY_UINT64, "UInt64Property"},
        {LU_SCHEMA_PROPERTY_FLOAT, "FloatProperty"},
        {LU_SCHEMA_PROPERTY_DOUBLE, "DoubleProperty"},
        {LU_SCHEMA_PROPERTY_BOOL, "BoolProperty"},
        {LU_SCHEMA_PROPERTY_BYTE, "ByteProperty"},
        {LU_SCHEMA_PROPERTY_ENUM, "EnumProperty"},
        {LU_SCHEMA_PROPERTY_NAME, "NameProperty"},
        {LU_SCHEMA_PROPERTY_STR, "StrProperty"},
        {LU_SCHEMA_PROPERTY_UTF8STR, "Utf8StrProperty"},
        {LU_SCHEMA_PROPERTY_ANSISTR, "AnsiStrProperty"},
        {LU_SCHEMA_PROPERTY_TEXT, "TextProperty"},
        {LU_SCHEMA_PROPERTY_OBJECT, "ObjectProperty"},
        {LU_SCHEMA_PROPERTY_WEAK_OBJECT, "WeakObjectProperty"},
        {LU_SCHEMA_PROPERTY_LAZY_OBJECT, "LazyObjectProperty"},
        {LU_SCHEMA_PROPERTY_INTERFACE, "InterfaceProperty"},
        {LU_SCHEMA_PROPERTY_CLASS, "ClassProperty"},
        {LU_SCHEMA_PROPERTY_SOFT_OBJECT, "SoftObjectProperty"},
        {LU_SCHEMA_PROPERTY_SOFT_CLASS, "SoftClassProperty"},
        {LU_SCHEMA_PROPERTY_STRUCT, "StructProperty"},
        {LU_SCHEMA_PROPERTY_ARRAY, "ArrayProperty"},
        {LU_SCHEMA_PROPERTY_SET, "SetProperty"},
        {LU_SCHEMA_PROPERTY_OPTIONAL, "OptionalProperty"},
        {LU_SCHEMA_PROPERTY_MAP, "MapProperty"},
        {LU_SCHEMA_PROPERTY_DELEGATE, "DelegateProperty"},
        {LU_SCHEMA_PROPERTY_MULTICAST_INLINE_DELEGATE, "MulticastInlineDelegateProperty"},
        {LU_SCHEMA_PROPERTY_MULTICAST_SPARSE_DELEGATE, "MulticastSparseDelegateProperty"},
        {LU_SCHEMA_PROPERTY_FIELDPATH, "FieldPathProperty"},
        {LU_SCHEMA_PROPERTY_VERSE_CLASS, "VerseClassProperty"},
        {LU_SCHEMA_PROPERTY_VERSE_STRING, "VerseStringProperty"},
        {LU_SCHEMA_PROPERTY_VERSE_DYNAMIC, "VerseDynamicProperty"},
        {LU_SCHEMA_PROPERTY_VERSE_CELL, "VCellProperty"},
        {LU_SCHEMA_PROPERTY_VERSE_VALUE, "VValueProperty"},
        {LU_SCHEMA_PROPERTY_VERSE_REST_VALUE, "VRestValueProperty"}};
    for (const Entry& entry : GEntries) {
        if (entry.kind == kind) {
            return entry.name;
        }
    }
    return nullptr;
}

/** Fetches one schema list node record through the public schema API. */
Status get_schema_node(const lu_schema_list* schema, std::uint32_t index,
                       lu_schema_node_info& out) {
    lu_error error{};
    const lu_status status = lu_schema_list_get_node(schema, index, &out, &error);
    if (status != LU_OK) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::malformed_property, error.message[0] != '\0' ? error.message
                                                                        : "Schema node lookup failed",
            "struct-schema"));
    }
    return {};
}

/** Splits a resolved object path into package/owner text and leaf struct name. */
Status split_object_path(const Package& package, std::int32_t object_ref,
                         std::string& owner, std::string& leaf) {
    if (object_ref == 0) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved, "Struct/enum schema object reference is null",
            "struct-schema"));
    }
    const ValueResult<std::string> path = resolve_object_path(package, object_ref, {});
    if (!path) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved, "Struct/enum schema object path is unresolved",
            "struct-schema"));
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
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved, "Struct/enum schema object path has no leaf name",
            "struct-schema"));
    }
    return {};
}

/** Recursively converts one schema node into a property type descriptor. */
Status build_type_from_schema_node(const Package& package, const lu_schema_list* schema,
                                   const lu_schema_node_info& info, std::size_t depth,
                                   std::uint32_t& node_budget, PropertyTypeSpec& out) {
    if (depth > GMaxSchemaDepth) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved, "Schema type tree nesting exceeds its bound",
            "struct-schema"));
    }
    if (++node_budget > GMaxSchemaFields) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved, "Schema type tree has too many nodes",
            "struct-schema"));
    }
    const char* type_name = schema_type_name(info.property_kind);
    if (type_name == nullptr) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::schema_unresolved, "Schema field property kind is unresolved",
            "struct-schema"));
    }
    out.name = type_name;
    out.legacy = false;
    if (out.name == "ArrayProperty" || out.name == "SetProperty" ||
        out.name == "OptionalProperty") {
        bool found = false;
        std::uint32_t child = info.first_child;
        while (child != LU_SCHEMA_NO_INDEX) {
            lu_schema_node_info child_info;
            const Status fetched = get_schema_node(schema, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info.role == LU_SCHEMA_ROLE_INNER) {
                PropertyTypeSpec inner;
                const Status built = build_type_from_schema_node(
                    package, schema, child_info, depth + 1U, node_budget, inner);
                if (!built) {
                    return built;
                }
                out.children.push_back(std::move(inner));
                found = true;
            }
            child = child_info.next_sibling;
        }
        if (!found || out.children.size() != 1U) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Container schema is missing its Inner field",
                "struct-schema"));
        }
        return {};
    }
    if (out.name == "MapProperty") {
        bool has_key = false;
        bool has_value = false;
        PropertyTypeSpec key;
        PropertyTypeSpec value;
        std::uint32_t child = info.first_child;
        while (child != LU_SCHEMA_NO_INDEX) {
            lu_schema_node_info child_info;
            const Status fetched = get_schema_node(schema, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info.role == LU_SCHEMA_ROLE_KEY) {
                const Status built = build_type_from_schema_node(
                    package, schema, child_info, depth + 1U, node_budget, key);
                if (!built) {
                    return built;
                }
                has_key = true;
            } else if (child_info.role == LU_SCHEMA_ROLE_VALUE) {
                const Status built = build_type_from_schema_node(
                    package, schema, child_info, depth + 1U, node_budget, value);
                if (!built) {
                    return built;
                }
                has_value = true;
            }
            child = child_info.next_sibling;
        }
        if (!has_key || !has_value) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Map schema lacks Key or Value field",
                "struct-schema"));
        }
        out.children.push_back(std::move(key));
        out.children.push_back(std::move(value));
        return {};
    }
    if (out.name == "EnumProperty") {
        std::string owner;
        std::string enum_leaf;
        if (info.has_object_ref && info.object_ref != 0) {
            const Status split = split_object_path(package, info.object_ref, owner, enum_leaf);
            if (!split) {
                return split;
            }
        } else {
            enum_leaf = "Enum";
        }
        bool found_underlying = false;
        PropertyTypeSpec underlying;
        std::uint32_t child = info.first_child;
        while (child != LU_SCHEMA_NO_INDEX) {
            lu_schema_node_info child_info;
            const Status fetched = get_schema_node(schema, child, child_info);
            if (!fetched) {
                return fetched;
            }
            if (child_info.role == LU_SCHEMA_ROLE_UNDERLYING) {
                const Status built = build_type_from_schema_node(
                    package, schema, child_info, depth + 1U, node_budget, underlying);
                if (!built) {
                    return built;
                }
                found_underlying = true;
            }
            child = child_info.next_sibling;
        }
        if (!found_underlying) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Enum schema lacks UnderlyingProp field",
                "struct-schema"));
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
            const Status split = split_object_path(package, info.object_ref, owner, enum_leaf);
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
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "StructProperty schema lacks a struct reference",
                "struct-schema"));
        }
        const Status split = split_object_path(package, info.object_ref, owner, struct_leaf);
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
    while (child != LU_SCHEMA_NO_INDEX) {
        lu_schema_node_info child_info;
        const Status fetched = get_schema_node(schema, child, child_info);
        if (!fetched) {
            return fetched;
        }
        if (child_info.kind != LU_SCHEMA_METADATA && child_info.role != LU_SCHEMA_ROLE_METADATA) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Leaf schema field has unexpected child nodes",
                "struct-schema"));
        }
        child = child_info.next_sibling;
    }
    return {};
}

/** Builds immutable field descriptors from a decoded schema-list root node. */
Status build_fields_from_schema(const Package& package, const lu_schema_list* schema,
                                std::uint32_t struct_node_index,
                                std::vector<FieldSchema>& out) {
    lu_schema_node_info root_info;
    const Status root_fetched = get_schema_node(schema, struct_node_index, root_info);
    if (!root_fetched) {
        return root_fetched;
    }
    if (root_info.kind != LU_SCHEMA_ROOT) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument,
            "Descriptor schema node must be the schema list ROOT node", "struct-schema"));
    }
    std::uint32_t node_budget = 0U;
    std::uint64_t total_values = 0U;
    std::uint32_t child = root_info.first_child;
    while (child != LU_SCHEMA_NO_INDEX) {
        lu_schema_node_info child_info;
        const Status fetched = get_schema_node(schema, child, child_info);
        if (!fetched) {
            return fetched;
        }
        if (child_info.kind == LU_SCHEMA_METADATA ||
            child_info.role == LU_SCHEMA_ROLE_METADATA) {
            child = child_info.next_sibling;
            continue;
        }
        if (child_info.kind != LU_SCHEMA_FIELD || child_info.role != LU_SCHEMA_ROLE_PROPERTY) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument,
                "Schema root contains a non-property child node", "struct-schema"));
        }
        if (out.size() >= GMaxSchemaFields) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument, "Schema has too many top-level fields",
                "struct-schema"));
        }
        if (child_info.array_dim <= 0 ||
            static_cast<std::uint32_t>(child_info.array_dim) > GMaxFieldArrayDim) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Schema field ArrayDim is out of range",
                "struct-schema"));
        }
        FieldSchema field;
        const NameRef field_name{child_info.name.index, child_info.name.number};
        const ValueResult<std::string> text = package.names.resolve_utf8(field_name);
        if (!text) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::schema_unresolved, "Schema field name is unresolved",
                "struct-schema"));
        }
        field.name = *text;
        field.array_dim = static_cast<std::uint32_t>(child_info.array_dim);
        total_values += field.array_dim;
        if (total_values > GValueNodeBudget) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument, "Schema expands beyond the node budget",
                "struct-schema"));
        }
        const Status built = build_type_from_schema_node(
            package, schema, child_info, 0U, node_budget, field.type);
        if (!built) {
            return built;
        }
        out.push_back(std::move(field));
        child = child_info.next_sibling;
    }
    return {};
}

} // namespace

lu_status lu_package_decode_immutable_struct_value(const lu_package* package,
                                                    const lu_tagged_stream_range* range,
                                                    uint32_t property_ordinal,
                                                    const lu_struct_field_desc* fields,
                                                    uint32_t field_count,
                                                    lu_property_value** out_value,
                                                    lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            std::vector<FieldSchema> schema;
            std::uint64_t total_values = 0U;
            const Status parsed_fields =
                parse_field_list(fields, field_count, 0U, total_values, schema);
            if (!parsed_fields) {
                return set_error(error, parsed_fields.error());
            }
            return decode_immutable_common(package, range, property_ordinal, schema, out_value,
                                           error);
        },
        GSection, "Unexpected immutable struct decode failure");
}

lu_status lu_package_decode_immutable_struct_value_from_schema(
    const lu_package* package, const lu_schema_list* schema, uint32_t struct_node_index,
    const lu_tagged_stream_range* range, uint32_t property_ordinal,
    lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || schema == nullptr || range == nullptr ||
                out_value == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, schema, range and output are required", GSection);
            }
            std::vector<FieldSchema> fields;
            const Status built =
                build_fields_from_schema(package->package, schema, struct_node_index, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return decode_immutable_common(package, range, property_ordinal, fields, out_value,
                                           error);
        },
        GSection, "Unexpected schema-driven immutable struct decode failure");
}
