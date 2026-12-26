#include <libuasset/advanced/property/struct_decode.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/advanced/objects/c_api_native_object_internal.h"
#include "api/advanced/property/c_api_values_internal.h"
#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "format/binary_io.h"

#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "schema/immutable_struct_export.h"

namespace {

using libuasset::BinaryReader;
using libuasset::DecodedPropertyValue;
using libuasset::DecodedValueNode;
using libuasset::ErrorCategory;
using libuasset::NameRef;
using libuasset::Package;
using libuasset::ParseLimits;
using libuasset::PropertyTypeSpec;
using libuasset::SchemaNodeRecord;
using libuasset::Status;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_public_value_type_descriptor;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::immutable_struct::FieldSchema;
using libuasset::immutable_struct::FieldValue;
using libuasset::schema_detail::SchemaNodeView;
using libuasset::value_detail::build_property_type_spec;
using libuasset::value_detail::decode_typed_value;
using libuasset::value_detail::DecodeState;
using libuasset::value_detail::struct_type_name;
using libuasset::value_detail::validate_decoded_value;

constexpr const char* GSection = "struct-decode";
constexpr const char* GEncodeSection = "struct-encode";
constexpr std::uint64_t GMaxStreamBytes = 16U << 20;
constexpr std::size_t GMaxFieldNameBytes = 256U;
constexpr std::string_view GStructPropertyName = "StructProperty";
constexpr std::size_t GFieldValueDepth = 1U;
using libuasset::immutable_struct::GMaxFieldArrayDim;
using libuasset::immutable_struct::GMaxSchemaDepth;
using libuasset::immutable_struct::GMaxSchemaFields;
using libuasset::immutable_struct::GValueNodeBudget;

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

/** Reads one compatible versioned ABI record from a contiguous record array. */
template <typename Record>
Status read_public_record(const std::byte* base, std::uint32_t index, const char* too_small,
                          const char* mismatch, const char* section, std::size_t& stride,
                          Record& out) {
    if (index != 0U &&
        stride > (std::numeric_limits<std::size_t>::max)() / static_cast<std::size_t>(index)) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument, mismatch, section));
    }
    const std::byte* element = base + (index == 0U ? 0U : stride * static_cast<std::size_t>(index));
    std::uint32_t raw_size = 0U;
    std::memcpy(&raw_size, element, sizeof(raw_size));
    if (raw_size != 0U && raw_size < sizeof(Record)) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument, too_small, section));
    }
    const std::size_t normalized = raw_size == 0U ? sizeof(Record) : raw_size;
    if (index == 0U) {
        stride = normalized;
    } else if (normalized != stride) {
        return std::unexpected(
            libuasset::make_error(ErrorCategory::invalid_argument, mismatch, section));
    }
    std::memcpy(&out, element, sizeof(Record));
    return {};
}

/** Recursively parses caller field descriptors with bottom-up checked expansion. */
Status parse_field_list(const uasset_struct_field_desc* fields, std::uint32_t field_count,
                        std::size_t depth, std::uint64_t& list_values, const ParseLimits& limits,
                        const char* section, std::vector<FieldSchema>& out) {
    list_values = 0U;
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GMaxSchemaDepth ? configured_depth : GMaxSchemaDepth;
    const std::uint64_t configured_nodes =
        static_cast<std::uint64_t>(effective_max_value_nodes(limits));
    const std::uint64_t max_nodes =
        configured_nodes < GValueNodeBudget ? configured_nodes : GValueNodeBudget;
    const std::size_t configured_fields =
        libuasset::bounded_limit(effective_max_entries(limits), GMaxSchemaFields);
    const std::size_t max_fields =
        libuasset::bounded_limit(effective_max_type_tree_nodes(limits), configured_fields);
    const std::size_t max_array_dim =
        libuasset::bounded_limit(effective_max_entries(limits), GMaxFieldArrayDim);
    if (depth > max_depth) {
        return std::unexpected(libuasset::bounded_limit_error(ErrorCategory::invalid_argument,
                                                              "Immutable struct schema is too deep",
                                                              section, "schema.depth", max_depth));
    }
    if (field_count > max_fields) {
        return std::unexpected(libuasset::bounded_limit_error(
            ErrorCategory::invalid_argument, "Immutable struct schema has too many fields", section,
            "schema.fields", max_fields));
    }
    if (field_count != 0U && fields == nullptr) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Immutable struct schema fields are NULL", section));
    }
    out.resize(field_count);
    const std::byte* field_base = reinterpret_cast<const std::byte*>(fields);
    std::size_t field_stride = 0U;
    for (std::uint32_t index = 0; index < field_count; ++index) {
        uasset_struct_field_desc descriptor{};
        const Status read = read_public_record(
            field_base, index, "uasset_struct_field_desc.struct_size is too small",
            "uasset_struct_field_desc.struct_size is inconsistent", section, field_stride,
            descriptor);
        if (!read) {
            return read;
        }
        if (descriptor.reserved != 0U) {
            return std::unexpected(
                libuasset::make_error(ErrorCategory::invalid_argument,
                                      "uasset_struct_field_desc.reserved must be zero", section));
        }
        if (descriptor.array_dim == 0U || descriptor.array_dim > max_array_dim) {
            return std::unexpected(libuasset::bounded_limit_error(
                ErrorCategory::invalid_argument, "Immutable struct field array_dim is out of range",
                section, "schema.field.array_dim", max_array_dim));
        }
        if (!read_field_name(descriptor.field_name, out[index].name)) {
            return std::unexpected(libuasset::make_error(ErrorCategory::invalid_argument,
                                                         "Immutable struct field name is invalid",
                                                         section));
        }
        if (descriptor.type == nullptr) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument, "Immutable struct field type is NULL", section));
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
                return std::unexpected(
                    libuasset::make_error(ErrorCategory::invalid_argument,
                                          "Immutable struct nested_fields is NULL", section));
            }
            if (out[index].type.name != GStructPropertyName) {
                return std::unexpected(libuasset::make_error(
                    ErrorCategory::invalid_argument,
                    "Nested immutable fields require a StructProperty type", section));
            }
            std::uint64_t nested_values = 0U;
            const Status nested =
                parse_field_list(descriptor.nested_fields, descriptor.nested_field_count,
                                 depth + 1U, nested_values, limits, section, out[index].nested);
            if (!nested) {
                return nested;
            }
            per_element = nested_values;
        } else if (descriptor.nested_fields != nullptr) {
            return std::unexpected(libuasset::make_error(
                ErrorCategory::invalid_argument,
                "Immutable struct nested_fields is set with zero count", section));
        }
        out[index].nested_values = per_element;
        const std::uint64_t dimension = descriptor.array_dim;
        if (per_element > max_nodes / dimension ||
            per_element * dimension > max_nodes - list_values) {
            return std::unexpected(libuasset::bounded_limit_error(
                ErrorCategory::invalid_argument,
                "Immutable struct schema expands beyond the node budget", section, "schema.nodes",
                max_nodes));
        }
        list_values += per_element * dimension;
    }
    return {};
}

/** Converts caller field value records into borrowed C-neutral value spans. */
Status parse_field_values(const uasset_struct_field_value* values, std::uint32_t value_count,
                          const std::vector<FieldSchema>& fields, const char* section,
                          std::vector<FieldValue>& out) {
    if (value_count != 0U && values == nullptr) {
        return std::unexpected(libuasset::make_error(
            ErrorCategory::invalid_argument, "Immutable struct field values are NULL", section));
    }
    // Validate schema expansion before reading caller value records, so a count
    // mismatch never walks past the array's provided element count.
    const Status count = libuasset::immutable_struct::validate_immutable_field_value_count(
        fields, static_cast<std::size_t>(value_count));
    if (!count) {
        return std::unexpected(count.error());
    }
    out.clear();
    out.reserve(value_count);
    const std::byte* value_base = reinterpret_cast<const std::byte*>(values);
    std::size_t value_stride = 0U;
    for (std::uint32_t index = 0U; index < value_count; ++index) {
        uasset_struct_field_value value{};
        const Status read = read_public_record(
            value_base, index, "uasset_struct_field_value.struct_size is too small",
            "uasset_struct_field_value.struct_size is inconsistent", section, value_stride, value);
        if (!read) {
            return read;
        }
        if (value.reserved != 0U) {
            return std::unexpected(
                libuasset::make_error(ErrorCategory::invalid_argument,
                                      "uasset_struct_field_value.reserved must be zero", section));
        }
        if (value.data == nullptr && value.size != 0U) {
            return std::unexpected(
                libuasset::make_error(ErrorCategory::invalid_argument,
                                      "Immutable struct field value data is NULL", section));
        }
        out.push_back(FieldValue{std::span<const std::uint8_t>(value.data, value.size)});
    }
    return {};
}

/** Decodes one untagged field list into parent_node. */
Status decode_field_list(DecodeState& state, BinaryReader& reader, std::uint64_t base_offset,
                         const std::vector<FieldSchema>& fields, std::uint32_t parent_node,
                         std::uint32_t role, std::size_t depth) {
    if (depth > effective_max_value_depth(state.limits)) {
        return std::unexpected(libuasset::bounded_limit_error(
            ErrorCategory::malformed_property,
            "Immutable struct schema nesting exceeds the depth limit", GSection,
            "schema.value_depth", effective_max_value_depth(state.limits)));
    }
    for (const FieldSchema& field : fields) {
        for (std::uint32_t element = 0; element < field.array_dim; ++element) {
            std::uint32_t child_index = libuasset::GValueNoIndex;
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
                    state.create_node(parent_node, libuasset::GValueKindStruct, role,
                                      libuasset::GValueFlagBinaryOrNative);
                if (!node) {
                    return std::unexpected(node.error());
                }
                child_index = *node;
                DecodedValueNode& child = state.doc.nodes[child_index];
                Status status = state.set_text(child.property_name_text, field.name);
                if (!status) {
                    return status;
                }
                status = state.set_text(child.name_text, struct_name);
                if (!status) {
                    return status;
                }
                status = state.set_type_text(
                    child_index, libuasset::value_detail::render_property_type(field.type));
                if (!status) {
                    return status;
                }
                status = libuasset::value_detail::apply_struct_type_identity(state, child_index,
                                                                             field.type);
                if (!status) {
                    return status;
                }
                const Status nested =
                    decode_field_list(state, reader, base_offset, field.nested, child_index,
                                      libuasset::GValueRoleField, depth + 1U);
                if (!nested) {
                    return nested;
                }
                state.finish_value(child_index, start, base_offset + reader.position() - start);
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
uasset_status decode_immutable_common(const uasset_package* package,
                                      const uasset_tagged_stream_range* range,
                                      uint32_t property_ordinal,
                                      const std::vector<FieldSchema>& schema,
                                      uasset_property_value** out_value, uasset_error* error) {
    if (package == nullptr || range == nullptr || out_value == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range and output are required", GSection);
    }
    if (range->length > GMaxStreamBytes) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged stream exceeds the bounded decode stream size", GSection);
    }
    const ValueResult<ParsedTaggedExport> parsed = parse_tagged_export(package->package, *range);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream", GSection);
    }
    const TaggedPropertyTag& tag = tags[property_ordinal];
    if (tag.root_type_name != GStructPropertyName) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Selected property is not a StructProperty", GSection);
    }
    if (tag.modern && !tag.has_binary_or_native_serialize) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Modern StructProperty tag is not marked binary/native serialization",
                            GSection);
    }
    if (tag.skipped_serialize) {
        ValueResult<DecodedPropertyValue> skipped = libuasset::decode_tagged_property_value(
            package->package, tag, {}, package->package.limits);
        if (!skipped) {
            return set_error(error, skipped.error());
        }
        std::unique_ptr<uasset_property_value> result = std::make_unique<uasset_property_value>();
        result->document = std::move(*skipped);
        *out_value = result.release();
        return UASSET_OK;
    }
    if (!tag.has_value_bytes) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "StructProperty tag has no value bytes", GSection);
    }
    const std::uint64_t value_offset = static_cast<std::uint64_t>(range->offset) + tag.value_offset;
    if (value_offset > parsed->payload.size() ||
        tag.value_size > parsed->payload.size() - value_offset) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Selected property value exceeds its export payload", GSection);
    }
    const std::span<const std::uint8_t> value_bytes = parsed->payload.subspan(
        static_cast<std::size_t>(value_offset), static_cast<std::size_t>(tag.value_size));
    const ValueResult<PropertyTypeSpec> stored = build_property_type_spec(package->package, tag);
    if (!stored) {
        return set_error(error, stored.error());
    }
    DecodeState state(package->package, package->package.limits);
    state.doc.byte_swapped = package->package.byte_swapped;
    state.doc.value_bytes.assign(value_bytes.begin(), value_bytes.end());
    const ValueResult<std::uint32_t> root_index =
        state.create_node(libuasset::GValueNoIndex, libuasset::GValueKindStruct,
                          libuasset::GValueRoleRoot, libuasset::GValueFlagBinaryOrNative);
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
        const Status identity =
            libuasset::value_detail::apply_struct_type_identity(state, root, *stored);
        if (!identity) {
            return set_error(error, identity.error());
        }
    }
    BinaryReader reader(value_bytes, package->package.byte_swapped);
    const Status decoded = decode_field_list(state, reader, 0U, schema, root,
                                             libuasset::GValueRoleField, GFieldValueDepth);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    if (!reader.at_end()) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Immutable struct schema did not consume its exact value Size",
                            GSection);
    }
    state.finish_value(root, 0U, value_bytes.size());
    validate_decoded_value(state, root);
    state.doc.diagnostics = state.diagnostics.items();
    std::unique_ptr<uasset_property_value> result = std::make_unique<uasset_property_value>();
    result->document = std::move(state.doc);
    *out_value = result.release();
    return UASSET_OK;
}

/** Commits encoded bytes into caller outputs only on success. */
uasset_status commit_encoded(const std::vector<std::uint8_t>& bytes, uint8_t** out_data,
                             size_t* out_size, uasset_error* error) {
    uint8_t* output = static_cast<uint8_t*>(std::malloc(bytes.empty() ? 1U : bytes.size()));
    if (output == nullptr) {
        return tagged_error(error, UASSET_ERROR_INTERNAL, "Failed to allocate struct value bytes",
                            GSection);
    }
    if (!bytes.empty()) {
        std::memcpy(output, bytes.data(), bytes.size());
    }
    *out_data = output;
    *out_size = bytes.size();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_encode_immutable_struct_value(const uasset_package* package,
                                                           const uasset_struct_field_desc* fields,
                                                           uint32_t field_count,
                                                           const uasset_struct_field_value* values,
                                                           uint32_t value_count, uint8_t** out_data,
                                                           size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output pointers are required", GSection);
            }
            std::vector<FieldSchema> schema;
            std::uint64_t total_values = 0U;
            const Status parsed = parse_field_list(fields, field_count, 0U, total_values,
                                                   package->package.limits, GEncodeSection, schema);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            std::vector<FieldValue> field_values;
            const Status converted =
                parse_field_values(values, value_count, schema, GEncodeSection, field_values);
            if (!converted) {
                return set_error(error, converted.error());
            }
            std::vector<std::uint8_t> encoded;
            const Status result = libuasset::immutable_struct::encode_immutable_fields(
                package->package, schema, field_values, encoded);
            if (!result) {
                return set_error(error, result.error());
            }
            return commit_encoded(encoded, out_data, out_size, error);
        },
        GSection, "Unexpected immutable struct encode failure");
}

uasset_status uasset_package_encode_immutable_struct_value_from_schema(
    const uasset_package* package, const uasset_schema_list* schema, uint32_t struct_node_index,
    const uasset_struct_field_value* values, uint32_t value_count, uint8_t** out_data,
    size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, schema and output pointers are required", GSection);
            }
            std::vector<FieldSchema> fields;
            const SchemaNodeView schema_view{schema->nodes};
            const Status built = libuasset::immutable_struct::build_fields_from_schema(
                package->package, schema_view, struct_node_index, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            std::vector<FieldValue> field_values;
            const Status converted =
                parse_field_values(values, value_count, fields, GEncodeSection, field_values);
            if (!converted) {
                return set_error(error, converted.error());
            }
            std::vector<std::uint8_t> encoded;
            const Status result = libuasset::immutable_struct::encode_immutable_fields(
                package->package, fields, field_values, encoded);
            if (!result) {
                return set_error(error, result.error());
            }
            return commit_encoded(encoded, out_data, out_size, error);
        },
        GSection, "Unexpected schema-driven immutable struct encode failure");
}

uasset_status uasset_package_decode_immutable_struct_value(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, const uasset_struct_field_desc* fields, uint32_t field_count,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            std::vector<FieldSchema> schema;
            std::uint64_t total_values = 0U;
            const ParseLimits limits = package != nullptr ? package->package.limits : ParseLimits{};
            const Status parsed_fields =
                parse_field_list(fields, field_count, 0U, total_values, limits, GSection, schema);
            if (!parsed_fields) {
                return set_error(error, parsed_fields.error());
            }
            return decode_immutable_common(package, range, property_ordinal, schema, out_value,
                                           error);
        },
        GSection, "Unexpected immutable struct decode failure");
}

uasset_status uasset_package_decode_immutable_struct_value_from_schema(
    const uasset_package* package, const uasset_schema_list* schema, uint32_t struct_node_index,
    const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema == nullptr || range == nullptr ||
                out_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, schema, range and output are required", GSection);
            }
            std::vector<FieldSchema> fields;
            const SchemaNodeView schema_view{schema->nodes};
            const Status built = libuasset::immutable_struct::build_fields_from_schema(
                package->package, schema_view, struct_node_index, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return decode_immutable_common(package, range, property_ordinal, fields, out_value,
                                           error);
        },
        GSection, "Unexpected schema-driven immutable struct decode failure");
}

uasset_status uasset_package_decode_immutable_struct_value_from_native_schema(
    const uasset_package* package, const uasset_native_object* schema_object,
    const uasset_tagged_stream_range* range, uint32_t property_ordinal,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || schema_object == nullptr || range == nullptr ||
                out_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, native schema, range and output are required",
                                    GSection);
            }
            const libuasset::NativeObjectInfo& info = schema_object->snapshot.info;
            if (info.kind != libuasset::NativeObjectKind::struct_type) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Native schema object is not a UScriptStruct", GSection);
            }
            std::vector<FieldSchema> fields;
            const SchemaNodeView schema_view{schema_object->snapshot.schema.nodes};
            const Status built = libuasset::immutable_struct::build_fields_from_schema(
                package->package, schema_view, 0U, fields);
            if (!built) {
                return set_error(error, built.error());
            }
            return decode_immutable_common(package, range, property_ordinal, fields, out_value,
                                           error);
        },
        GSection, "Unexpected native-schema immutable struct decode failure");
}
