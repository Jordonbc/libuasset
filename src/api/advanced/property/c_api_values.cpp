// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/values.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_hook_error.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_numeric_internal.h"
#include "api/common/c_api_tagged_internal.h"

#include "property/property_values.h"
#include "property/property_values_detail.h"
#include "schema/enum_schema.h"
#include <libuasset/advanced/property/object_properties.h>

namespace {

using libuasset::DecodedValueNode;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ParseLimits;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "property-value";
constexpr std::size_t GMaxStreamBytes = 16U << 20;

static_assert(libuasset::GValueKindBool == UASSET_VALUE_BOOL);
static_assert(libuasset::GValueKindSet == UASSET_VALUE_SET);
static_assert(libuasset::GValueKindMap == UASSET_VALUE_MAP);
static_assert(libuasset::GValueKindMapPair == UASSET_VALUE_MAP_PAIR);
static_assert(libuasset::GValueRoleSetElement == UASSET_VALUE_ROLE_SET_ELEMENT);
static_assert(libuasset::GValueRoleMapEntry == UASSET_VALUE_ROLE_MAP_ENTRY);
static_assert(libuasset::GValueNoIndex == UASSET_VALUE_NO_INDEX);
static_assert(libuasset::GValueFlagConverted == UASSET_VALUE_FLAG_CONVERTED);
static_assert(libuasset::GValueFlagEnumResolved == UASSET_VALUE_FLAG_ENUM_RESOLVED);
static_assert(libuasset::GValueStringFormAnsi == UASSET_VALUE_STRING_FORM_ANSI);
static_assert(libuasset::GValueStringFormUtf16 == UASSET_VALUE_STRING_FORM_UTF16);
static_assert(libuasset::GValueStringFormUtf8 == UASSET_VALUE_STRING_FORM_UTF8);

/** Copies one owned text span into a newly allocated uasset_string. */
uasset_status copy_text(const libuasset::DecodedPropertyValue& document,
                        const libuasset::ValueTextSpan& span, uasset_string* out,
                        uasset_error* error) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return tagged_error(error, UASSET_ERROR_INTERNAL, "Decoded text span is out of range",
                            GSection);
    }
    const std::string text(document.text_pool.data() + span.offset, span.length);
    return libuasset::c_api_detail::make_uasset_string(text, out, error);
}

/** Validates common node lookup arguments and returns the indexed node. */
uasset_status lookup_node(const uasset_property_value* value, uint32_t node_index,
                          const DecodedValueNode*& out, uasset_error* error) {
    if (value == nullptr || node_index >= value->document.nodes.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Decoded value or node index is invalid", GSection);
    }
    out = &value->document.nodes[node_index];
    return UASSET_OK;
}

/** Fills the public node information record from the internal node. */
void fill_node_info(const DecodedValueNode& node, uasset_value_node_info& info) noexcept {
    info = {};
    info.struct_size = sizeof(info);
    info.kind = node.kind;
    info.role = node.role;
    info.flags = node.flags;
    info.parent_index = node.parent_index;
    info.first_child = node.first_child;
    info.next_sibling = node.next_sibling;
    info.child_count = node.child_count;
    info.value_offset = node.value_offset;
    info.value_size = node.value_size;
    info.payload_offset = node.payload_offset;
    info.payload_size = node.payload_size;
    info.element_count = node.element_count;
    info.property_name = {node.property_name.index, node.property_name.number};
    info.name_ref = {node.name_ref.index, node.name_ref.number};
    info.array_index = node.has_array_index ? node.array_index : 0;
    std::memcpy(info.property_guid, node.property_guid, sizeof(info.property_guid));
    info.table_index = node.table_index;
    info.package_index = node.package_index;
    info.numeric = libuasset::c_api_detail::public_numeric_value(node.numeric);
    info.byte_value = node.byte_value;
    info.boolean = node.boolean;
    info.text_flags = node.text_flags;
    info.text_history = node.text_history;
    info.string_form = node.string_form;
    info.string_swapped = node.string_swapped;
    info.string_units = node.string_units;
    info.has_property_name = node.has_property_name ? 1U : 0U;
    info.has_name_ref = node.has_name_ref ? 1U : 0U;
    info.has_array_index = node.has_array_index ? 1U : 0U;
    info.has_property_guid = node.has_property_guid ? 1U : 0U;
    info.has_package_index = node.has_package_index ? 1U : 0U;
    info.has_text_history = node.has_text_history ? 1U : 0U;
    info.has_soft_path_names = node.has_soft_path_names ? 1U : 0U;
    info.modern_tag = node.modern_tag;
    info.raw_tag_flags = node.raw_tag_flags;
    info.has_tag_extensions = node.has_tag_extensions;
    info.extension_mask = node.extension_mask;
    info.has_overridable_information = node.has_overridable_information;
    info.overridden_property_operation = node.overridden_property_operation;
    info.experimental_overridable_logic = node.experimental_overridable_logic;
    info.has_external_objects = node.has_external_objects;
    info.experimental_external_objects = node.experimental_external_objects;
    info.soft_package_name = {node.soft_package_name.index, node.soft_package_name.number};
    info.soft_asset_name = {node.soft_asset_name.index, node.soft_asset_name.number};
}

/** Decodes one property value using already parsed options inside a guard. */
uasset_status decode_property_value(const uasset_package* package,
                                    const uasset_tagged_stream_range* range,
                                    uint32_t property_ordinal,
                                    const uasset_value_decode_options* options,
                                    uasset_property_value** out_value, uasset_error* error) {
    if (package == nullptr || range == nullptr || out_value == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, tagged range and output are required", GSection);
    }
    if (range->length > GMaxStreamBytes) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Tagged stream exceeds the bounded decode stream size", GSection);
    }
    libuasset::c_api_detail::PublicEnumSchemaResolver resolver_state;
    libuasset::EnumSchemaResolver resolver;
    const uasset_status option_status =
        parse_value_decode_options(options, resolver_state, resolver, error);
    if (option_status != UASSET_OK) {
        return option_status;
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
    std::span<const std::uint8_t> value_bytes;
    if (tag.has_value_bytes) {
        const std::uint64_t value_offset =
            static_cast<std::uint64_t>(range->offset) + tag.value_offset;
        if (value_offset > parsed->payload.size() ||
            tag.value_size > parsed->payload.size() - value_offset) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                                "Selected property value exceeds its export payload", GSection);
        }
        value_bytes = parsed->payload.subspan(static_cast<std::size_t>(value_offset),
                                              static_cast<std::size_t>(tag.value_size));
    }
    ValueResult<libuasset::DecodedPropertyValue> decoded =
        libuasset::decode_tagged_property_value_with_resolver(package->package, tag, value_bytes,
                                                              package->package.limits, resolver);
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    std::unique_ptr<uasset_property_value> result = std::make_unique<uasset_property_value>();
    result->document = std::move(*decoded);
    *out_value = result.release();
    return UASSET_OK;
}

} // namespace

namespace libuasset::c_api_detail {
namespace {

constexpr const char* GDescriptorSection = "property-type-descriptor";
constexpr std::size_t GMaxDescriptorDepth = 32U;
constexpr std::size_t GMaxDescriptorNodes = 4096U;
constexpr std::size_t GMaxTypeNameBytes = 256U;
constexpr std::uint32_t GMaxDescriptorChildren = 8U;

Error invalid_descriptor(const char* message) {
    return make_error(ErrorCategory::invalid_argument, message, GDescriptorSection);
}

Error invalid_enum_schema(const char* message, const char* section) {
    return make_error(ErrorCategory::invalid_argument, message, section == nullptr ? "" : section);
}

bool adapt_type_name(const char* text, std::string_view& out) {
    if (text == nullptr) {
        return false;
    }
    for (std::size_t index = 0U; index <= GMaxTypeNameBytes; ++index) {
        const char value = text[index];
        if (value == '\0') {
            if (index == 0U) {
                return false;
            }
            out = std::string_view(text, index);
            return true;
        }
    }
    return false;
}

/** Reads one compatible versioned type descriptor from a contiguous array. */
Status read_descriptor_record(const std::byte* base, std::uint32_t index, std::size_t& stride,
                              uasset_value_type_desc& out) {
    if (index != 0U &&
        stride > (std::numeric_limits<std::size_t>::max)() / static_cast<std::size_t>(index)) {
        return std::unexpected(
            invalid_descriptor("uasset_value_type_desc.struct_size is inconsistent"));
    }
    const std::byte* element = base + (index == 0U ? 0U : stride * static_cast<std::size_t>(index));
    std::uint32_t raw_size = 0U;
    std::memcpy(&raw_size, element, sizeof(raw_size));
    if (raw_size != 0U && raw_size < sizeof(uasset_value_type_desc)) {
        return std::unexpected(
            invalid_descriptor("uasset_value_type_desc.struct_size is too small"));
    }
    const std::size_t normalized = raw_size == 0U ? sizeof(uasset_value_type_desc) : raw_size;
    if (index == 0U) {
        stride = normalized;
    } else if (normalized != stride) {
        return std::unexpected(
            invalid_descriptor("uasset_value_type_desc.struct_size is inconsistent"));
    }
    std::memcpy(&out, element, sizeof(uasset_value_type_desc));
    return {};
}

Status adapt_descriptor_node(const uasset_value_type_desc& descriptor, std::size_t depth,
                             std::size_t& node_count, const ParseLimits& limits,
                             value_detail::ValueTypeDescriptor& out) {
    if (descriptor.reserved[0] != 0U || descriptor.reserved[1] != 0U ||
        descriptor.reserved[2] != 0U) {
        return std::unexpected(invalid_descriptor("uasset_value_type_desc.reserved must be zero"));
    }
    const std::size_t configured_depth = effective_max_nesting_depth(limits);
    const std::size_t max_depth =
        configured_depth < GMaxDescriptorDepth ? configured_depth : GMaxDescriptorDepth;
    const std::size_t configured_nodes = effective_max_type_tree_nodes(limits);
    const std::size_t max_nodes =
        configured_nodes < GMaxDescriptorNodes ? configured_nodes : GMaxDescriptorNodes;
    if (depth > max_depth) {
        return std::unexpected(invalid_descriptor("Destination type descriptor is too deep"));
    }
    if (node_count >= max_nodes) {
        return std::unexpected(
            invalid_descriptor("Destination type descriptor has too many nodes"));
    }
    ++node_count;
    if (!adapt_type_name(descriptor.type_name, out.type_name)) {
        return std::unexpected(invalid_descriptor("Destination type name is invalid"));
    }
    out.legacy = descriptor.legacy != 0U;
    if (descriptor.child_count > GMaxDescriptorChildren) {
        return std::unexpected(invalid_descriptor("Destination type has too many children"));
    }
    if (descriptor.child_count != 0U && descriptor.children == nullptr) {
        return std::unexpected(invalid_descriptor("Destination type children are NULL"));
    }
    out.children.resize(descriptor.child_count);
    const std::byte* child_base = reinterpret_cast<const std::byte*>(descriptor.children);
    std::size_t child_stride = 0U;
    for (std::uint32_t index = 0U; index < descriptor.child_count; ++index) {
        uasset_value_type_desc child_descriptor{};
        const Status read =
            read_descriptor_record(child_base, index, child_stride, child_descriptor);
        if (!read) {
            return read;
        }
        const Status child = adapt_descriptor_node(child_descriptor, depth + 1U, node_count, limits,
                                                   out.children[index]);
        if (!child) {
            return child;
        }
    }
    return {};
}

} // namespace

ValueResult<EnumSchemaDefinition> adapt_enum_schema(const uasset_enum_schema& schema,
                                                    const ParseLimits& limits,
                                                    const char* section) {
    if (schema.struct_size != 0U && schema.struct_size < sizeof(uasset_enum_schema)) {
        return std::unexpected(
            invalid_enum_schema("uasset_enum_schema.struct_size is too small", section));
    }
    if (schema.reserved[0] != 0U || schema.reserved[1] != 0U || schema.reserved[2] != 0U ||
        schema.reserved2[0] != 0U || schema.reserved2[1] != 0U) {
        return std::unexpected(
            invalid_enum_schema("uasset_enum_schema reserved bytes must be zero", section));
    }
    if (schema.is_flags > 1U) {
        return std::unexpected(
            invalid_enum_schema("uasset_enum_schema.is_flags must be 0 or 1", section));
    }
    if (schema.underlying_unsigned > 1U) {
        return std::unexpected(
            invalid_enum_schema("uasset_enum_schema.underlying_unsigned must be 0 or 1", section));
    }
    const std::uint32_t storage_width =
        schema.underlying_width == 0U ? 8U : schema.underlying_width;
    if (storage_width != 1U && storage_width != 2U && storage_width != 4U && storage_width != 8U) {
        return std::unexpected(invalid_enum_schema(
            "uasset_enum_schema.underlying_width must be 0, 1, 2, 4 or 8", section));
    }
    if (schema.members == nullptr || schema.member_count == 0U) {
        return std::unexpected(
            invalid_enum_schema("Enum schema requires at least one member", section));
    }
    if (schema.member_count > effective_max_entries(limits, GMaxEnumSchemaMembers)) {
        return std::unexpected(
            invalid_enum_schema("Enum schema member count exceeds configured bounds", section));
    }
    EnumSchemaDefinition definition;
    definition.storage_width = storage_width;
    definition.is_flags = schema.is_flags != 0U;
    definition.storage_unsigned = schema.underlying_unsigned != 0U;
    definition.members.reserve(schema.member_count);
    for (std::uint32_t index = 0U; index < schema.member_count; ++index) {
        definition.members.push_back(
            EnumSchemaMember{schema.members[index].name, schema.members[index].value});
    }
    return definition;
}

ValueResult<PropertyTypeSpec>
parse_public_value_type_descriptor(const uasset_value_type_desc* descriptor,
                                   const ParseLimits& limits) {
    if (descriptor == nullptr) {
        return std::unexpected(invalid_descriptor("Destination type descriptor is NULL"));
    }
    std::size_t root_stride = 0U;
    uasset_value_type_desc root{};
    const Status root_read = read_descriptor_record(reinterpret_cast<const std::byte*>(descriptor),
                                                    0U, root_stride, root);
    if (!root_read) {
        return std::unexpected(root_read.error());
    }
    value_detail::ValueTypeDescriptor adapted;
    std::size_t nodes = 0U;
    const Status status = adapt_descriptor_node(root, 0U, nodes, limits, adapted);
    if (!status) {
        return std::unexpected(status.error());
    }
    return value_detail::parse_value_type_descriptor(adapted, limits);
}

} // namespace libuasset::c_api_detail

namespace {

libuasset::ValueResult<std::optional<libuasset::EnumSchemaDefinition>>
public_enum_schema_lookup(void* user_data, std::string_view enum_path, std::uint64_t offset,
                          const char* section, const libuasset::ParseLimits& limits) {
    auto* state = static_cast<libuasset::c_api_detail::PublicEnumSchemaResolver*>(user_data);
    const std::string path_text(enum_path);
    const uasset_enum_schema* schema = nullptr;
    uasset_error public_error{};
    const uasset_status status =
        state->callback(state->user_data, path_text.c_str(), &schema, &public_error);
    if (status != UASSET_OK) {
        return std::unexpected(
            libuasset::c_api_detail::hook_error_from_status(status, public_error, section, offset));
    }
    if (schema == nullptr) {
        return std::optional<libuasset::EnumSchemaDefinition>{};
    }
    libuasset::ValueResult<libuasset::EnumSchemaDefinition> adapted =
        libuasset::c_api_detail::adapt_enum_schema(*schema, limits, section);
    if (!adapted) {
        return std::unexpected(adapted.error());
    }
    return std::optional<libuasset::EnumSchemaDefinition>(std::move(*adapted));
}

} // namespace

uasset_status parse_value_decode_options(const uasset_value_decode_options* source,
                                         libuasset::c_api_detail::PublicEnumSchemaResolver& state,
                                         libuasset::EnumSchemaResolver& resolver,
                                         uasset_error* error) {
    resolver = libuasset::EnumSchemaResolver{};
    state = {};
    if (source == nullptr) {
        return UASSET_OK;
    }
    if (source->struct_size != 0U && source->struct_size < sizeof(uasset_value_decode_options)) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_value_decode_options.struct_size is too small", GSection);
    }
    if (source->reserved != 0U) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "uasset_value_decode_options.reserved must be zero", GSection);
    }
    if (source->enum_resolver != nullptr) {
        state.user_data = source->user_data;
        state.callback = source->enum_resolver;
        resolver.user_data = &state;
        resolver.callback = &public_enum_schema_lookup;
    }
    return UASSET_OK;
}

uasset_status uasset_package_decode_property_value(const uasset_package* package,
                                                   const uasset_tagged_stream_range* range,
                                                   uint32_t property_ordinal,
                                                   uasset_property_value** out_value,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_property_value(package, range, property_ordinal, nullptr, out_value,
                                         error);
        },
        GSection, "Unexpected property value decoding failure");
}

uasset_status uasset_package_decode_property_value_with_options(
    const uasset_package* package, const uasset_tagged_stream_range* range,
    uint32_t property_ordinal, const uasset_value_decode_options* options,
    uasset_property_value** out_value, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return decode_property_value(package, range, property_ordinal, options, out_value,
                                         error);
        },
        GSection, "Unexpected property value decoding failure");
}

uasset_status uasset_package_decode_export_property_value(uasset_package* package,
                                                          uint32_t export_index,
                                                          uint32_t property_ordinal,
                                                          uasset_property_value** out_value,
                                                          uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            uasset_status discovered =
                uasset_package_read_export_properties(package, export_index, &frame, &list, error);
            if (discovered != UASSET_OK) {
                return discovered;
            }
            uasset_tagged_property_list_release(list);
            return uasset_package_decode_property_value(package, &frame.stream, property_ordinal,
                                                        out_value, error);
        },
        GSection, "Unexpected export property decode failure");
}

uasset_status uasset_package_decode_export_property_value_with_options(
    uasset_package* package, uint32_t export_index, uint32_t property_ordinal,
    const uasset_value_decode_options* options, uasset_property_value** out_value,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_value == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            libuasset::c_api_detail::PublicEnumSchemaResolver resolver_state;
            libuasset::EnumSchemaResolver resolver;
            const uasset_status option_status =
                parse_value_decode_options(options, resolver_state, resolver, error);
            if (option_status != UASSET_OK) {
                return option_status;
            }
            uasset_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            uasset_tagged_property_list* list = nullptr;
            uasset_status discovered =
                uasset_package_read_export_properties(package, export_index, &frame, &list, error);
            if (discovered != UASSET_OK) {
                return discovered;
            }
            uasset_tagged_property_list_release(list);
            return uasset_package_decode_property_value_with_options(
                package, &frame.stream, property_ordinal, options, out_value, error);
        },
        GSection, "Unexpected export property decode failure");
}

uint32_t uasset_property_value_node_count(const uasset_property_value* value) {
    if (value == nullptr || value->document.nodes.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(value->document.nodes.size());
}

uasset_status uasset_property_value_get_node(const uasset_property_value* value,
                                             uint32_t node_index, uasset_value_node_info* out,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Node output is required",
                                    GSection);
            }
            const DecodedValueNode* node = nullptr;
            const uasset_status status = lookup_node(value, node_index, node, error);
            if (status != UASSET_OK) {
                return status;
            }
            fill_node_info(*node, *out);
            return UASSET_OK;
        },
        GSection, "Unexpected property value node read failure");
}

uasset_status uasset_property_value_get_wire(const uasset_property_value* value,
                                             uint32_t node_index, uasset_value_wire_view* out,
                                             uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Wire view output is required", GSection);
            }
            const DecodedValueNode* node = nullptr;
            const uasset_status status = lookup_node(value, node_index, node, error);
            if (status != UASSET_OK) {
                return status;
            }
            const std::vector<std::uint8_t>& bytes = value->document.value_bytes;
            if (node->value_offset > bytes.size() ||
                node->value_size > bytes.size() - node->value_offset) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Decoded node wire range is invalid", GSection);
            }
            const std::uint8_t* data =
                node->value_size == 0U
                    ? nullptr
                    : bytes.data() + static_cast<std::size_t>(node->value_offset);
            *out = {data,
                    static_cast<std::size_t>(node->value_size),
                    static_cast<std::uint8_t>(value->document.byte_swapped ? 1U : 0U),
                    {0, 0, 0}};
            return UASSET_OK;
        },
        GSection, "Unexpected property value wire view read failure");
}

uasset_status uasset_property_value_get_property_name(const uasset_property_value* value,
                                                      uint32_t node_index, uasset_string* out,
                                                      uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return copy_text(value->document, node->property_name_text, out, error);
        },
        GSection, "Unexpected text copy failure");
}

uasset_status uasset_property_value_get_type_name(const uasset_property_value* value,
                                                  uint32_t node_index, uasset_string* out,
                                                  uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return copy_text(value->document, node->type_text, out, error); },
        GSection, "Unexpected text copy failure");
}

uasset_status uasset_property_value_get_name_text(const uasset_property_value* value,
                                                  uint32_t node_index, uasset_string* out,
                                                  uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return copy_text(value->document, node->name_text, out, error); },
        GSection, "Unexpected text copy failure");
}

uasset_status uasset_property_value_get_reference_path(const uasset_property_value* value,
                                                       uint32_t node_index, uasset_string* out,
                                                       uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return copy_text(value->document, node->reference_path, out, error);
        },
        GSection, "Unexpected text copy failure");
}

uasset_status uasset_property_value_get_sub_path(const uasset_property_value* value,
                                                 uint32_t node_index, uasset_string* out,
                                                 uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status { return copy_text(value->document, node->sub_path, out, error); },
        GSection, "Unexpected text copy failure");
}

uasset_status uasset_property_value_get_string(const uasset_property_value* value,
                                               uint32_t node_index, uasset_string* out,
                                               uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (node->kind != libuasset::GValueKindFstring &&
        node->kind != libuasset::GValueKindUtf8String &&
        node->kind != libuasset::GValueKindAnsiString) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Value node is not a string node", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return copy_text(value->document, node->string_text, out, error);
        },
        GSection, "Unexpected string copy failure");
}

uasset_status uasset_property_value_get_struct_identity(const uasset_property_value* value,
                                                        uint32_t node_index,
                                                        uasset_value_struct_identity* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Struct identity output is required", GSection);
            }
            const DecodedValueNode* node = nullptr;
            const uasset_status status = lookup_node(value, node_index, node, error);
            if (status != UASSET_OK) {
                return status;
            }
            if (node->kind != libuasset::GValueKindStruct &&
                node->kind != libuasset::GValueKindText) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Value node is not a struct node", GSection);
            }
            uasset_value_struct_identity info{};
            info.struct_size = sizeof(info);
            info.has_legacy_struct_guid = node->has_legacy_struct_guid ? 1U : 0U;
            std::memcpy(info.legacy_struct_guid, node->legacy_struct_guid,
                        sizeof(info.legacy_struct_guid));
            info.has_type_tree_guid = node->has_type_tree_struct_guid ? 1U : 0U;
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected property value struct identity read failure");
}

uasset_status uasset_property_value_get_struct_type_guid_name(const uasset_property_value* value,
                                                              uint32_t node_index,
                                                              uasset_string* out,
                                                              uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Struct GUID name output is required", GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (node->kind != libuasset::GValueKindStruct && node->kind != libuasset::GValueKindText) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Value node is not a struct node", GSection);
    }
    if (!node->has_type_tree_struct_guid) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Struct type tree has no GUID child", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return copy_text(value->document, node->type_tree_struct_guid_text, out, error);
        },
        GSection, "Unexpected struct GUID text copy failure");
}

uint32_t uasset_property_value_diagnostic_count(const uasset_property_value* value) {
    if (value == nullptr || value->document.diagnostics.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(value->document.diagnostics.size());
}

uasset_status uasset_property_value_get_diagnostic(const uasset_property_value* value,
                                                   uint32_t index, uasset_severity* out_severity,
                                                   uasset_string* out_message,
                                                   uasset_error* error) {
    if (out_severity == nullptr || out_message == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Diagnostic severity and message outputs are required", GSection);
    }
    if (value == nullptr || index >= value->document.diagnostics.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Diagnostic index is invalid",
                            GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const libuasset::Diagnostic& diagnostic = value->document.diagnostics[index];
            uasset_severity severity = UASSET_SEVERITY_INFO;
            switch (diagnostic.severity) {
            case libuasset::Severity::info:
                severity = UASSET_SEVERITY_INFO;
                break;
            case libuasset::Severity::warning:
                severity = UASSET_SEVERITY_WARNING;
                break;
            case libuasset::Severity::error:
                severity = UASSET_SEVERITY_ERROR;
                break;
            }
            const uasset_status status =
                libuasset::c_api_detail::make_uasset_string(diagnostic.message, out_message, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out_severity = severity;
            return UASSET_OK;
        },
        GSection, "Unexpected diagnostic copy failure");
}

uasset_status uasset_property_value_get_fstring(const uasset_property_value* value,
                                                uint32_t node_index, uasset_fstring_value** out,
                                                uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "FString output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const uasset_status status = lookup_node(value, node_index, node, error);
    if (status != UASSET_OK) {
        return status;
    }
    if (node->kind != libuasset::GValueKindFstring ||
        (node->flags & libuasset::GValueFlagConverted) != 0U) {
        return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Value node is not an unconverted FString", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            const std::vector<std::uint8_t>& bytes = value->document.value_bytes;
            if (node->value_offset > bytes.size() ||
                node->value_size > bytes.size() - node->value_offset) {
                return tagged_error(error, UASSET_ERROR_INTERNAL,
                                    "Decoded FString wire range is invalid", GSection);
            }
            const std::uint8_t* data = bytes.data() + static_cast<std::size_t>(node->value_offset);
            return uasset_fstring_decode(value->document.byte_swapped ? 1U : 0U, data,
                                         static_cast<std::size_t>(node->value_size), out, error);
        },
        GSection, "Unexpected FString decode failure");
}

void uasset_property_value_release(uasset_property_value* value) {
    delete value;
}
