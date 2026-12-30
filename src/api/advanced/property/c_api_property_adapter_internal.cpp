// SPDX-License-Identifier: MPL-2.0

#include "api/advanced/property/c_api_property_adapter_internal.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_hook_error.h"
#include "core/parse_limits.h"
#include "property/property_mutation_internal.h"
#include "schema/immutable_struct_schema.h"

namespace libuasset::c_api_detail {

namespace {

using immutable_struct::FieldSchema;
using immutable_struct::GMaxFieldArrayDim;
using immutable_struct::GMaxSchemaDepth;
using immutable_struct::GMaxSchemaFields;
using immutable_struct::GValueNodeBudget;

/** Builds a recursive type-name tree node from a preorder node array. */
Status build_type_node(const uasset_property_type_node* nodes, std::size_t count,
                       std::size_t& cursor, std::size_t depth, std::size_t& total,
                       const char* section, TypeNameNode& out) {
    if (depth > GPropertyDescriptorMaxDepth || cursor >= count || total >= count ||
        total >= GPropertyDescriptorMaxNodes) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid preorder property type-name nodes", section));
    }
    const uasset_property_type_node& input = nodes[cursor];
    if (input.inner_count < 0) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Negative type-name InnerCount", section));
    }
    out.name = to_name_ref(input.name);
    out.inner_count = input.inner_count;
    ++cursor;
    ++total;
    if (static_cast<std::size_t>(input.inner_count) > count - cursor) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Type-name node InnerCount exceeds node array", section));
    }
    out.children.reserve(static_cast<std::size_t>(input.inner_count));
    for (std::int32_t index = 0; index < input.inner_count; ++index) {
        TypeNameNode child;
        const Status status =
            build_type_node(nodes, count, cursor, depth + 1U, total, section, child);
        if (!status) {
            return status;
        }
        out.children.push_back(std::move(child));
    }
    return {};
}

/** True when any byte of a 16-byte GUID buffer is nonzero. */
bool guid_bytes_nonzero(const std::uint8_t bytes[16]) noexcept {
    bool nonzero = false;
    for (std::size_t index = 0U; index < 16U; ++index) {
        nonzero |= bytes[index] != 0U;
    }
    return nonzero;
}

/** Validates and copies one bounded immutable field name. */
Status read_field_name(const char* text, const char* section, std::string& out) {
    if (text == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Immutable struct field name is invalid", section));
    }
    out.clear();
    for (std::size_t index = 0U; index <= GPropertyFieldNameMaxBytes; ++index) {
        const char value = text[index];
        if (value == '\0') {
            if (out.empty()) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Immutable struct field name is invalid",
                                                  section));
            }
            return {};
        }
        out.push_back(value);
    }
    return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                      "Immutable struct field name is invalid", section));
}

/** Checks whether an operation requires a supplied mutation value. */
bool operation_requires_value(std::uint32_t operation) noexcept {
    return operation == UASSET_PROPERTY_MUTATION_REPLACE ||
           operation == UASSET_PROPERTY_MUTATION_INSERT ||
           operation == UASSET_PROPERTY_MUTATION_OPTIONAL_SET;
}

} // namespace

Guid to_guid(const std::uint8_t bytes[16]) noexcept {
    std::uint32_t words[GPropertyGuidWordCount] = {0U, 0U, 0U, 0U};
    for (std::size_t word = 0U; word < GPropertyGuidWordCount; ++word) {
        std::uint32_t value = 0U;
        for (std::size_t byte = 0U; byte < 4U; ++byte) {
            value |= static_cast<std::uint32_t>(bytes[word * 4U + byte])
                     << static_cast<std::uint32_t>(8U * byte);
        }
        words[word] = value;
    }
    return Guid{words[0], words[1], words[2], words[3]};
}

bool name_ref_zero(const uasset_name_ref& ref) noexcept {
    return ref.index == 0 && ref.number == 0;
}

NameRef to_name_ref(const uasset_name_ref& ref) noexcept {
    return NameRef{ref.index, ref.number};
}

Status build_type_tree(const uasset_property_type_node* nodes, std::size_t count,
                       const char* section, TypeNameNode& out) {
    if (nodes == nullptr || count == 0U || count > GPropertyDescriptorMaxNodes) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property type-name nodes are required", section));
    }
    std::size_t cursor = 0U;
    std::size_t total = 0U;
    const Status status = build_type_node(nodes, count, cursor, 0U, total, section, out);
    if (!status) {
        return status;
    }
    if (cursor != count) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Type-name node array has trailing nodes", section));
    }
    return {};
}

Status convert_tag_descriptor(const uasset_property_tag_desc* input, const char* section,
                              PropertyTagDescriptor& out) {
    if (input == nullptr || input->struct_size != sizeof(uasset_property_tag_desc)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Invalid property tag descriptor", section));
    }
    out.name = to_name_ref(input->name);
    if (input->type_node_count > 0U) {
        const Status tree =
            build_type_tree(input->type_nodes, input->type_node_count, section, out.type_tree);
        if (!tree) {
            return tree;
        }
    } else if (input->type_nodes != nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Type-name node pointer without node count", section));
    }
    if ((input->flags & GPropertyTagUnknownFlags) != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Unknown modern property tag flags", section));
    }
    out.flags = input->flags;
    out.legacy_type = to_name_ref(input->legacy_type);
    if (input->has_legacy_struct_name != 0U) {
        out.legacy_struct_name = to_name_ref(input->legacy_struct_name);
    } else if (!name_ref_zero(input->legacy_struct_name)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy struct name without presence flag", section));
    }
    if (input->has_legacy_inner_type != 0U) {
        out.legacy_inner_type = to_name_ref(input->legacy_inner_type);
    } else if (!name_ref_zero(input->legacy_inner_type)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy inner type without presence flag", section));
    }
    if (input->has_legacy_value_type != 0U) {
        out.legacy_value_type = to_name_ref(input->legacy_value_type);
    } else if (!name_ref_zero(input->legacy_value_type)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy value type without presence flag", section));
    }
    if (input->has_legacy_enum_name != 0U) {
        out.legacy_enum_name = to_name_ref(input->legacy_enum_name);
    } else if (!name_ref_zero(input->legacy_enum_name)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy enum name without presence flag", section));
    }
    if (input->has_legacy_struct_guid != 0U) {
        out.legacy_struct_guid = to_guid(input->legacy_struct_guid);
    } else if (guid_bytes_nonzero(input->legacy_struct_guid)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Legacy struct GUID without presence flag", section));
    }
    out.has_array_index = input->has_array_index != 0U;
    out.array_index = input->array_index;
    out.has_property_guid = input->has_property_guid != 0U;
    if (out.has_property_guid) {
        out.property_guid = to_guid(input->property_guid);
    } else if (guid_bytes_nonzero(input->property_guid)) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property Guid bytes without presence flag", section));
    }
    out.has_extensions = input->has_extensions != 0U;
    out.extension_mask = input->extension_mask;
    out.overridden_property_operation = input->overridden_property_operation;
    out.experimental_overridable_logic = input->experimental_overridable_logic != 0U;
    out.experimental_external_objects = input->experimental_external_objects != 0U;
    out.binary_or_native_serialize = input->binary_or_native_serialize != 0U;
    out.bool_true = input->bool_true != 0U;
    out.skipped_serialize = input->skipped_serialize != 0U;
    return {};
}

Status parse_public_field_list(const uasset_struct_field_desc* fields, std::uint32_t field_count,
                               std::size_t depth, std::uint64_t& list_values,
                               const ParseLimits& limits, const char* section,
                               std::vector<FieldSchema>& out) {
    list_values = 0U;
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GMaxSchemaDepth ? configured_depth : GMaxSchemaDepth;
    const std::uint64_t configured_nodes =
        static_cast<std::uint64_t>(effective_max_value_nodes(limits));
    const std::uint64_t max_nodes =
        configured_nodes < GValueNodeBudget ? configured_nodes : GValueNodeBudget;
    const std::size_t configured_fields =
        bounded_limit(effective_max_entries(limits), GMaxSchemaFields);
    const std::size_t max_fields =
        bounded_limit(effective_max_type_tree_nodes(limits), configured_fields);
    const std::size_t max_array_dim =
        bounded_limit(effective_max_entries(limits), GMaxFieldArrayDim);
    if (depth > max_depth) {
        return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                   "Immutable struct schema is too deep", section,
                                                   "schema.depth", max_depth));
    }
    if (field_count > max_fields) {
        return std::unexpected(bounded_limit_error(ErrorCategory::invalid_argument,
                                                   "Immutable struct schema has too many fields",
                                                   section, "schema.fields", max_fields));
    }
    if (field_count != 0U && fields == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Immutable struct schema fields are NULL", section));
    }
    out.resize(field_count);
    const std::byte* field_base = reinterpret_cast<const std::byte*>(fields);
    std::size_t field_stride = 0U;
    for (std::uint32_t index = 0U; index < field_count; ++index) {
        uasset_struct_field_desc descriptor{};
        const Status read = read_public_record(field_base, index, field_stride,
                                               "uasset_struct_field_desc", descriptor);
        if (!read) {
            return read;
        }
        if (descriptor.reserved != 0U) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "uasset_struct_field_desc.reserved must be zero",
                                              section));
        }
        if (descriptor.array_dim == 0U || descriptor.array_dim > max_array_dim) {
            return std::unexpected(bounded_limit_error(
                ErrorCategory::invalid_argument, "Immutable struct field array_dim is out of range",
                section, "schema.field.array_dim", max_array_dim));
        }
        const Status named = read_field_name(descriptor.field_name, section, out[index].name);
        if (!named) {
            return named;
        }
        if (descriptor.type == nullptr) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Immutable struct field type is NULL", section));
        }
        const ValueResult<PropertyTypeSpec> type =
            parse_public_value_type_descriptor(descriptor.type, limits);
        if (!type) {
            return std::unexpected(type.error());
        }
        out[index].type = *type;
        out[index].array_dim = descriptor.array_dim;
        std::uint64_t per_element = 1U;
        if (descriptor.nested_field_count != 0U) {
            if (descriptor.nested_fields == nullptr) {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Immutable struct nested_fields is NULL",
                                                  section));
            }
            if (out[index].type.name != "StructProperty") {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument,
                               "Nested immutable fields require a StructProperty type", section));
            }
            std::uint64_t nested_values = 0U;
            const Status nested = parse_public_field_list(
                descriptor.nested_fields, descriptor.nested_field_count, depth + 1U, nested_values,
                limits, section, out[index].nested);
            if (!nested) {
                return nested;
            }
            per_element = nested_values;
        } else if (descriptor.nested_fields != nullptr) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Immutable struct nested_fields is set with zero "
                                              "count",
                                              section));
        }
        out[index].nested_values = per_element;
        const std::uint64_t dimension = descriptor.array_dim;
        if (per_element > max_nodes / dimension ||
            per_element * dimension > max_nodes - list_values) {
            return std::unexpected(
                bounded_limit_error(ErrorCategory::invalid_argument,
                                    "Immutable struct schema expands beyond the node budget",
                                    section, "schema.nodes", max_nodes));
        }
        list_values += per_element * dimension;
    }
    return {};
}

Status copy_required_text(const char* text, const char* message, const char* section,
                          std::string& out) {
    if (text == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument, message, section));
    }
    out.assign(text);
    return {};
}

Status translate_public_mutation_value(const uasset_property_mutation_value* source,
                                       const char* section, PropertyMutationValue& out,
                                       std::size_t depth) {
    if (source == nullptr) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Mutation value is NULL", section));
    }
    if (depth > property_mutation_detail::GMaxMutationPathDepth) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Mutation value nesting exceeds the depth limit",
                                          section));
    }
    const std::byte* base = reinterpret_cast<const std::byte*>(source);
    std::size_t stride = 0U;
    uasset_property_mutation_value record{};
    const Status read =
        read_public_record(base, 0U, stride, "uasset_property_mutation_value", record);
    if (!read) {
        return read;
    }
    if (record.reserved0 != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_property_mutation_value.reserved0 must be zero",
                                          section));
    }
    if (record.boolean > 1U || record.reference_is_null > 1U || record.field_path_has_owner > 1U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Mutation value flag bytes must be 0 or 1", section));
    }
    if (record.bytes_size != 0U && record.bytes == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Mutation raw bytes pointer is NULL with nonzero size",
                                          section));
    }
    out = PropertyMutationValue{};
    switch (record.kind) {
    case UASSET_PROPERTY_MUTATION_VALUE_BOOLEAN:
        out.kind = PropertyMutationValueKind::boolean;
        out.boolean = record.boolean != 0U;
        break;
    case UASSET_PROPERTY_MUTATION_VALUE_SIGNED_INTEGER:
        out.kind = PropertyMutationValueKind::signed_integer;
        out.signed_integer = record.signed_integer;
        break;
    case UASSET_PROPERTY_MUTATION_VALUE_UNSIGNED_INTEGER:
        out.kind = PropertyMutationValueKind::unsigned_integer;
        out.unsigned_integer = record.unsigned_integer;
        break;
    case UASSET_PROPERTY_MUTATION_VALUE_FLOATING_POINT:
        out.kind = PropertyMutationValueKind::floating_point;
        out.floating_point = record.floating_point;
        out.float_bits = static_cast<float>(record.floating_point);
        break;
    case UASSET_PROPERTY_MUTATION_VALUE_STRING: {
        out.kind = PropertyMutationValueKind::string;
        const Status text = copy_required_text(record.text, "String mutation requires UTF-8 text",
                                               section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_UTF8_STRING: {
        out.kind = PropertyMutationValueKind::utf8_string;
        const Status text = copy_required_text(record.text, "UTF-8 string mutation requires text",
                                               section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_ANSI_STRING: {
        out.kind = PropertyMutationValueKind::ansi_string;
        const Status text = copy_required_text(record.text, "ANSI string mutation requires text",
                                               section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_NAME: {
        out.kind = PropertyMutationValueKind::name;
        const Status text =
            copy_required_text(record.text, "Name mutation requires text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_ENUM_NAME: {
        out.kind = PropertyMutationValueKind::enum_name;
        const Status text = copy_required_text(
            record.text, "Enum mutation requires entry name text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_REFERENCE: {
        out.kind = PropertyMutationValueKind::reference;
        out.reference_is_null = record.reference_is_null != 0U;
        if (!out.reference_is_null) {
            const Status text = copy_required_text(
                record.text, "Reference mutation requires canonical path text", section, out.text);
            if (!text) {
                return text;
            }
        } else if (record.text != nullptr) {
            out.text = record.text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_SOFT_REFERENCE: {
        out.kind = PropertyMutationValueKind::soft_reference;
        out.reference_is_null = record.reference_is_null != 0U;
        if (!out.reference_is_null) {
            const Status text = copy_required_text(
                record.text, "Soft reference mutation requires rendered path text", section,
                out.text);
            if (!text) {
                return text;
            }
        } else if (record.text != nullptr) {
            out.text = record.text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_TEXT: {
        out.kind = PropertyMutationValueKind::text;
        const Status text = copy_required_text(record.text, "Text mutation requires source text",
                                               section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_TEXT_NONE:
        out.kind = PropertyMutationValueKind::text_none;
        if (record.text != nullptr) {
            out.text = record.text;
        }
        break;
    case UASSET_PROPERTY_MUTATION_VALUE_TEXT_STRING_TABLE: {
        out.kind = PropertyMutationValueKind::text_string_table;
        const Status table = copy_required_text(record.text_table_name,
                                                "String-table text mutation requires table name",
                                                section, out.text_table_name);
        if (!table) {
            return table;
        }
        const Status key = copy_required_text(record.text_table_key,
                                              "String-table text mutation requires table key",
                                              section, out.text_table_key);
        if (!key) {
            return key;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_FUNCTION: {
        out.kind = PropertyMutationValueKind::delegate_function;
        const Status text = copy_required_text(
            record.text, "Delegate mutation requires object:function text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_DELEGATE_UNBOUND:
        out.kind = PropertyMutationValueKind::delegate_unbound;
        break;
    case UASSET_PROPERTY_MUTATION_VALUE_FIELD_PATH: {
        out.kind = PropertyMutationValueKind::field_path;
        const Status text = copy_required_text(
            record.text, "Field-path mutation requires segment text", section, out.text);
        if (!text) {
            return text;
        }
        out.field_path_has_owner = record.field_path_has_owner != 0U;
        out.field_path_owner = record.field_path_owner;
        break;
    }
    case UASSET_PROPERTY_MUTATION_VALUE_RAW_BYTES:
        out.kind = PropertyMutationValueKind::raw_bytes;
        if (!supported_byte_count(record.bytes_size)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Mutation raw bytes size exceeds supported bounds",
                                              section));
        }
        if (record.bytes_size != 0U) {
            out.bytes.assign(record.bytes, record.bytes + record.bytes_size);
        }
        break;
    default:
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property mutation value kind is invalid", section));
    }
    if (record.map_key != nullptr) {
        std::shared_ptr<PropertyMutationValue> key = std::make_shared<PropertyMutationValue>();
        const Status translated =
            translate_public_mutation_value(record.map_key, section, *key, depth + 1U);
        if (!translated) {
            return translated;
        }
        out.map_key = std::move(key);
    }
    if (record.map_value != nullptr) {
        std::shared_ptr<PropertyMutationValue> value = std::make_shared<PropertyMutationValue>();
        const Status translated =
            translate_public_mutation_value(record.map_value, section, *value, depth + 1U);
        if (!translated) {
            return translated;
        }
        out.map_value = std::move(value);
    }
    return {};
}

Status translate_public_path(const uasset_property_path_segment* source, std::size_t count,
                             const char* section, PropertyPath& out) {
    if (source == nullptr || count == 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property mutation path must not be empty", section));
    }
    if (count > property_mutation_detail::GMaxMutationPathDepth) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property mutation path exceeds the depth limit",
                                          section));
    }
    out.clear();
    out.reserve(count);
    const std::byte* base = reinterpret_cast<const std::byte*>(source);
    std::size_t stride = 0U;
    for (std::size_t index = 0U; index < count; ++index) {
        uasset_property_path_segment record{};
        const Status read =
            read_public_record(base, index, stride, "uasset_property_path_segment", record);
        if (!read) {
            return read;
        }
        if (record.reserved[0] != 0U || record.reserved[1] != 0U || record.reserved[2] != 0U) {
            return std::unexpected(
                make_error(ErrorCategory::invalid_argument,
                           "uasset_property_path_segment reserved bytes must be zero", section));
        }
        if (record.has_property_guid > 1U) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "uasset_property_path_segment.has_property_guid must be 0 or 1", section));
        }
        PropertyPathSegment segment;
        switch (record.kind) {
        case UASSET_PROPERTY_PATH_SEGMENT_FIELD:
            if (record.field_name == nullptr || record.field_name[0] == '\0') {
                return std::unexpected(
                    make_error(ErrorCategory::invalid_argument,
                               "Field path segment requires a non-empty field name", section));
            }
            segment.kind = PropertyPathSegment::Kind::field;
            segment.name = record.field_name;
            break;
        case UASSET_PROPERTY_PATH_SEGMENT_CONTAINER_ELEMENT:
            segment.kind = PropertyPathSegment::Kind::container_element;
            break;
        case UASSET_PROPERTY_PATH_SEGMENT_MAP_KEY:
            segment.kind = PropertyPathSegment::Kind::map_key;
            break;
        case UASSET_PROPERTY_PATH_SEGMENT_MAP_VALUE:
            segment.kind = PropertyPathSegment::Kind::map_value;
            break;
        case UASSET_PROPERTY_PATH_SEGMENT_OPTIONAL_VALUE:
            segment.kind = PropertyPathSegment::Kind::optional_value;
            break;
        default:
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Property path segment kind is invalid", section));
        }
        segment.array_index = record.array_index;
        segment.index = record.index;
        segment.name_number = record.name_number;
        if (record.has_property_guid != 0U) {
            segment.property_guid = to_guid(record.property_guid);
        }
        out.push_back(std::move(segment));
    }
    return {};
}

Status translate_public_operation(std::uint32_t operation, const char* section,
                                  PropertyEditOperation& out) {
    switch (operation) {
    case UASSET_PROPERTY_MUTATION_REPLACE:
        out = PropertyEditOperation::replace;
        return {};
    case UASSET_PROPERTY_MUTATION_INSERT:
        out = PropertyEditOperation::insert;
        return {};
    case UASSET_PROPERTY_MUTATION_REMOVE:
        out = PropertyEditOperation::remove;
        return {};
    case UASSET_PROPERTY_MUTATION_OPTIONAL_SET:
        out = PropertyEditOperation::optional_set;
        return {};
    case UASSET_PROPERTY_MUTATION_OPTIONAL_UNSET:
        out = PropertyEditOperation::optional_unset;
        return {};
    default:
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property mutation operation is invalid", section));
    }
}

ValueResult<std::optional<EnumSchemaDefinition>>
public_enum_schema_lookup(void* user_data, std::string_view enum_path, std::uint64_t offset,
                          const char* section, const ParseLimits& limits) {
    PublicEnumSchemaResolver* state = static_cast<PublicEnumSchemaResolver*>(user_data);
    const std::string path_text(enum_path);
    const uasset_enum_schema* schema = nullptr;
    uasset_error public_error{};
    const uasset_status status =
        state->callback(state->user_data, path_text.c_str(), &schema, &public_error);
    if (status != UASSET_OK) {
        return std::unexpected(hook_error_from_status(status, public_error, section, offset));
    }
    if (schema == nullptr) {
        return std::optional<EnumSchemaDefinition>{};
    }
    ValueResult<EnumSchemaDefinition> adapted = adapt_enum_schema(*schema, limits, section);
    if (!adapted) {
        return std::unexpected(adapted.error());
    }
    return std::optional<EnumSchemaDefinition>(std::move(*adapted));
}

Status translate_public_mutation_context(const Package& package,
                                         const uasset_property_mutation_context* source,
                                         const char* section, PublicEnumSchemaResolver& enum_state,
                                         PropertyMutation& out) {
    if (source == nullptr) {
        return {};
    }
    const std::byte* base = reinterpret_cast<const std::byte*>(source);
    std::size_t stride = 0U;
    uasset_property_mutation_context record{};
    const Status read =
        read_public_record(base, 0U, stride, "uasset_property_mutation_context", record);
    if (!read) {
        return read;
    }
    if (record.reserved0 != 0U || record.reserved1 != 0U) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument,
                       "uasset_property_mutation_context reserved fields must be zero", section));
    }
    if (record.enum_resolver != nullptr) {
        enum_state.user_data = record.enum_user_data;
        enum_state.callback = record.enum_resolver;
        out.enum_resolver.user_data = &enum_state;
        out.enum_resolver.callback = &public_enum_schema_lookup;
    }
    if (record.immutable_fields == nullptr) {
        if (record.immutable_field_count != 0U) {
            return std::unexpected(make_error(
                ErrorCategory::invalid_argument,
                "Immutable struct field count requires a non-NULL field array", section));
        }
        if (record.immutable_struct_name != nullptr && record.immutable_struct_name[0] != '\0') {
            out.immutable_struct_name = record.immutable_struct_name;
        }
        return {};
    }
    if (record.immutable_struct_name == nullptr || record.immutable_struct_name[0] == '\0') {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Immutable struct schema requires a non-empty struct "
                                          "identity",
                                          section));
    }
    if (record.immutable_field_count == 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Immutable struct schema requires at least one field",
                                          section));
    }
    std::vector<FieldSchema> fields;
    std::uint64_t expanded = 0U;
    const Status parsed =
        parse_public_field_list(record.immutable_fields, record.immutable_field_count, 0U, expanded,
                                package.limits, section, fields);
    if (!parsed) {
        return parsed;
    }
    out.immutable_fields = std::make_shared<const std::vector<FieldSchema>>(std::move(fields));
    out.immutable_struct_name = record.immutable_struct_name;
    return {};
}

Status translate_public_mutation_request(const uasset_property_mutation& request,
                                         const char* section, PropertyMutation& out) {
    const std::byte* base = reinterpret_cast<const std::byte*>(&request);
    std::size_t stride = 0U;
    uasset_property_mutation record{};
    const Status read = read_public_record(base, 0U, stride, "uasset_property_mutation", record);
    if (!read) {
        return read;
    }
    if (record.reserved != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_property_mutation.reserved must be zero",
                                          section));
    }
    const Status operation = translate_public_operation(record.operation, section, out.operation);
    if (!operation) {
        return operation;
    }
    const Status path = translate_public_path(record.path, record.path_count, section, out.path);
    if (!path) {
        return path;
    }
    if (record.value == nullptr) {
        if (operation_requires_value(record.operation)) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Mutation operation requires a value", section));
        }
    } else {
        const Status value = translate_public_mutation_value(record.value, section, out.value, 0U);
        if (!value) {
            return value;
        }
    }
    if (record.insert_tag != nullptr) {
        PropertyTagDescriptor descriptor;
        const Status converted = convert_tag_descriptor(record.insert_tag, section, descriptor);
        if (!converted) {
            return converted;
        }
        out.field_descriptor = std::move(descriptor);
    }
    return {};
}

/** Translates one public simple edit value record recursively. */
Status translate_public_edit_value(const uasset_edit_value* source, const char* section,
                                   PropertyMutationValue& out, std::size_t depth) {
    if (source == nullptr) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Mutation value must be non-NULL", section));
    }
    if (depth > property_mutation_detail::GMaxMutationPathDepth) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Mutation value nesting exceeds the depth limit",
                                          section));
    }
    const std::byte* base = reinterpret_cast<const std::byte*>(source);
    std::size_t stride = 0U;
    uasset_edit_value record{};
    const Status read = read_public_record(base, 0U, stride, "uasset_edit_value", record);
    if (!read) {
        return read;
    }
    if (record.reserved[0] != 0U || record.reserved[1] != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_edit_value reserved padding must be zero",
                                          section));
    }
    if (record.boolean > 1U || record.reference_is_null > 1U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_edit_value flag bytes must be 0 or 1", section));
    }
    out = PropertyMutationValue{};
    switch (record.kind) {
    case UASSET_EDIT_VALUE_BOOL:
        out.kind = PropertyMutationValueKind::boolean;
        out.boolean = record.boolean != 0U;
        break;
    case UASSET_EDIT_VALUE_INTEGER:
        out.kind = PropertyMutationValueKind::signed_integer;
        out.signed_integer = record.integer;
        break;
    case UASSET_EDIT_VALUE_UNSIGNED:
        out.kind = PropertyMutationValueKind::unsigned_integer;
        out.unsigned_integer = record.unsigned_integer;
        break;
    case UASSET_EDIT_VALUE_FLOAT:
        out.kind = PropertyMutationValueKind::floating_point;
        out.floating_point = record.floating_point;
        out.float_bits = static_cast<float>(record.floating_point);
        break;
    case UASSET_EDIT_VALUE_STRING: {
        out.kind = PropertyMutationValueKind::string;
        const Status text =
            copy_required_text(record.text, "String value requires UTF-8 text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_UTF8_STRING: {
        out.kind = PropertyMutationValueKind::utf8_string;
        const Status text =
            copy_required_text(record.text, "UTF-8 string value requires text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_ANSI_STRING: {
        out.kind = PropertyMutationValueKind::ansi_string;
        const Status text =
            copy_required_text(record.text, "ANSI string value requires text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_NAME: {
        out.kind = PropertyMutationValueKind::name;
        const Status text =
            copy_required_text(record.text, "Name value requires text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_ENUM: {
        out.kind = PropertyMutationValueKind::enum_name;
        const Status text =
            copy_required_text(record.text, "Enum value requires entry text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_REFERENCE: {
        out.kind = PropertyMutationValueKind::reference;
        out.reference_is_null = record.reference_is_null != 0U;
        if (!out.reference_is_null) {
            const Status text = copy_required_text(
                record.text, "Reference value requires canonical path text", section, out.text);
            if (!text) {
                return text;
            }
        } else if (record.text != nullptr) {
            out.text = record.text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_SOFT_REFERENCE: {
        out.kind = PropertyMutationValueKind::soft_reference;
        out.reference_is_null = record.reference_is_null != 0U;
        if (!out.reference_is_null) {
            const Status text = copy_required_text(
                record.text, "Soft reference value requires path text", section, out.text);
            if (!text) {
                return text;
            }
        } else if (record.text != nullptr) {
            out.text = record.text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_TEXT: {
        out.kind = PropertyMutationValueKind::text;
        const Status text =
            copy_required_text(record.text, "Text value requires source text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_TEXT_NONE:
        out.kind = PropertyMutationValueKind::text_none;
        if (record.text != nullptr) {
            out.text = record.text;
        }
        break;
    case UASSET_EDIT_VALUE_DELEGATE_FUNCTION: {
        out.kind = PropertyMutationValueKind::delegate_function;
        const Status text = copy_required_text(
            record.text, "Delegate value requires object:function text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    case UASSET_EDIT_VALUE_DELEGATE_UNBOUND:
        out.kind = PropertyMutationValueKind::delegate_unbound;
        break;
    case UASSET_EDIT_VALUE_FIELD_PATH: {
        out.kind = PropertyMutationValueKind::field_path;
        const Status text = copy_required_text(
            record.text, "Field path value requires segment text", section, out.text);
        if (!text) {
            return text;
        }
        break;
    }
    default:
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_edit_value.kind is invalid", section));
    }
    if (record.map_key != nullptr) {
        std::shared_ptr<PropertyMutationValue> key = std::make_shared<PropertyMutationValue>();
        const Status translated =
            translate_public_edit_value(record.map_key, section, *key, depth + 1U);
        if (!translated) {
            return translated;
        }
        out.map_key = std::move(key);
    }
    if (record.map_value != nullptr) {
        std::shared_ptr<PropertyMutationValue> value = std::make_shared<PropertyMutationValue>();
        const Status translated =
            translate_public_edit_value(record.map_value, section, *value, depth + 1U);
        if (!translated) {
            return translated;
        }
        out.map_value = std::move(value);
    }
    return {};
}

/** True when text is the conventional None sentinel entry name. */
bool is_none_entry_text(std::string_view text) noexcept {
    return text == "None";
}

/** True when a rejected literal would still resolve as a flags bitfield. */
bool bitfield_would_accept(const std::vector<EnumSchemaMember>& members,
                           std::string_view literal) noexcept {
    if (literal.find('|') == std::string_view::npos) {
        return false;
    }
    std::size_t start = 0U;
    std::size_t parts = 0U;
    while (true) {
        const std::size_t separator = literal.find('|', start);
        const std::string_view part = separator == std::string_view::npos
                                          ? literal.substr(start)
                                          : literal.substr(start, separator - start);
        if (part.empty()) {
            return false;
        }
        bool found = false;
        for (const EnumSchemaMember& member : members) {
            if (part == member.name) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
        ++parts;
        if (separator == std::string_view::npos) {
            break;
        }
        start = separator + 1U;
    }
    return parts > 1U;
}

/**
 * Builds a per-enum-type membership schema from the candidate literals in one
 * simple value tree. Only literals the caller approves for enum_path become
 * members; rejected literals never authorize a leaf, including None.
 */
ValueResult<std::optional<EnumSchemaDefinition>>
simple_enum_schema_lookup(void* user_data, std::string_view enum_path, std::uint64_t offset,
                          const char* section, const ParseLimits&) {
    const SimpleEnumResolverState* state = static_cast<const SimpleEnumResolverState*>(user_data);
    if (state->callback == nullptr) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Enum schema resolver callback is NULL", section));
    }
    const std::string path_text(enum_path);
    if (path_text.empty()) {
        return std::unexpected(make_error(ErrorCategory::schema_unresolved,
                                          "Enum mutation requires a resolved enum type path",
                                          section));
    }
    EnumSchemaDefinition definition;
    definition.storage_width = 8U;
    definition.is_flags = false;
    bool approved = false;
    bool approved_none = false;
    std::vector<std::pair<std::string, Error>> rejected;
    Error rejection = make_error(ErrorCategory::schema_unresolved,
                                 "Enum schema resolver rejected every requested entry", section);
    for (const std::string& entry : state->entries) {
        bool duplicate = false;
        for (const EnumSchemaMember& member : definition.members) {
            if (entry == member.name) {
                duplicate = true;
                break;
            }
        }
        bool seen_rejected = false;
        for (const std::pair<std::string, Error>& prior : rejected) {
            if (entry == prior.first) {
                seen_rejected = true;
                break;
            }
        }
        if (duplicate || seen_rejected) {
            continue;
        }
        uasset_error local{};
        const uasset_status status =
            state->callback(state->user_data, path_text.c_str(), entry.c_str(), &local);
        if (status == UASSET_OK) {
            definition.members.push_back(EnumSchemaMember{entry.c_str(), 0});
            approved = true;
            approved_none = approved_none || is_none_entry_text(entry);
            continue;
        }
        rejection = hook_error_from_status(status, local, section, offset);
        rejected.emplace_back(entry, rejection);
    }
    if (!approved) {
        return std::unexpected(rejection);
    }
    /* None resolves as an accepted sentinel only for flags schemas; enable that
     * only when the callback explicitly approved the None literal for this type. */
    definition.is_flags = approved_none;
    if (definition.is_flags) {
        for (const std::pair<std::string, Error>& rejected_entry : rejected) {
            if (bitfield_would_accept(definition.members, rejected_entry.first)) {
                return std::unexpected(rejected_entry.second);
            }
        }
    }
    return std::optional<EnumSchemaDefinition>(std::move(definition));
}

void attach_simple_enum_resolver(SimpleEnumResolverState& state, uasset_edit_enum_resolver callback,
                                 void* user_data, std::vector<std::string> entries,
                                 EnumSchemaResolver& out) {
    state.callback = callback;
    state.user_data = user_data;
    state.entries = std::move(entries);
    out.user_data = &state;
    out.callback = &simple_enum_schema_lookup;
}

Status translate_simple_property_request(const uasset_edit_property_request& request,
                                         const char* section, PropertyMutation& out) {
    const std::byte* base = reinterpret_cast<const std::byte*>(&request);
    std::size_t stride = 0U;
    uasset_edit_property_request record{};
    const Status read =
        read_public_record(base, 0U, stride, "uasset_edit_property_request", record);
    if (!read) {
        return read;
    }
    if (record.reserved != 0U) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_edit_property_request.reserved must be zero",
                                          section));
    }
    switch (record.operation) {
    case UASSET_EDIT_REPLACE:
        out.operation = PropertyEditOperation::replace;
        break;
    case UASSET_EDIT_INSERT:
        out.operation = PropertyEditOperation::insert;
        break;
    case UASSET_EDIT_REMOVE:
        out.operation = PropertyEditOperation::remove;
        break;
    case UASSET_EDIT_OPTIONAL_SET:
        out.operation = PropertyEditOperation::optional_set;
        break;
    case UASSET_EDIT_OPTIONAL_UNSET:
        out.operation = PropertyEditOperation::optional_unset;
        break;
    default:
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "uasset_edit_property_request.operation is invalid",
                                          section));
    }
    if (record.path == nullptr || record.path_count == 0U ||
        record.path_count > property_mutation_detail::GMaxMutationPathDepth) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "Property mutation path is invalid", section));
    }
    out.path.clear();
    out.path.reserve(record.path_count);
    const std::byte* path_base = reinterpret_cast<const std::byte*>(record.path);
    std::size_t path_stride = 0U;
    for (std::size_t index = 0U; index < record.path_count; ++index) {
        uasset_edit_path_step step{};
        const Status step_read =
            read_public_record(path_base, index, path_stride, "uasset_edit_path_step", step);
        if (!step_read) {
            return step_read;
        }
        if (step.reserved != 0U) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "uasset_edit_path_step.reserved must be zero",
                                              section));
        }
        PropertyPathSegment converted;
        switch (step.kind) {
        case UASSET_EDIT_PATH_FIELD:
            if (step.name == nullptr || step.name[0] == '\0') {
                return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                                  "Field path step requires a non-empty name",
                                                  section));
            }
            converted.kind = PropertyPathSegment::Kind::field;
            converted.name = step.name;
            converted.array_index = step.array_index;
            break;
        case UASSET_EDIT_PATH_ELEMENT:
            converted.kind = PropertyPathSegment::Kind::container_element;
            converted.index = step.index;
            break;
        case UASSET_EDIT_PATH_MAP_KEY:
            converted.kind = PropertyPathSegment::Kind::map_key;
            converted.index = step.index;
            break;
        case UASSET_EDIT_PATH_MAP_VALUE:
            converted.kind = PropertyPathSegment::Kind::map_value;
            converted.index = step.index;
            break;
        case UASSET_EDIT_PATH_OPTIONAL_VALUE:
            converted.kind = PropertyPathSegment::Kind::optional_value;
            converted.index = step.index;
            break;
        default:
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "uasset_edit_path_step.kind is invalid", section));
        }
        out.path.push_back(std::move(converted));
    }
    if (record.value == nullptr) {
        if (record.operation == UASSET_EDIT_REPLACE || record.operation == UASSET_EDIT_INSERT ||
            record.operation == UASSET_EDIT_OPTIONAL_SET) {
            return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                              "Property mutation operation requires a value",
                                              section));
        }
    } else {
        const Status value = translate_public_edit_value(record.value, section, out.value, 0U);
        if (!value) {
            return value;
        }
    }
    return {};
}

} // namespace libuasset::c_api_detail
