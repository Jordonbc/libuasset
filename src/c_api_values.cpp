#include "libuasset/libuasset_values.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <span>

#include "c_api_internal.h"
#include "c_api_object_frame_internal.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_object_properties.h"
#include "property_values.h"

/** Owned immutable decoded property value snapshot. */
struct lu_property_value {
    libuasset::DecodedPropertyValue document;
};

namespace {

using libuasset::DecodedValueNode;
using libuasset::Error;
using libuasset::ErrorCategory;
using libuasset::ParseLimits;
using libuasset::TaggedPropertyTag;
using libuasset::ValueResult;
using libuasset::c_api_detail::FramedTaggedExport;
using libuasset::c_api_detail::ParsedTaggedExport;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::parse_tagged_export;
using libuasset::c_api_detail::read_bounded_uobject_frame;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;
using libuasset::c_api_detail::tagged_value_stream_limit_error;

constexpr const char* GSection = "property-value";
constexpr std::size_t GMaxStreamBytes = 16U << 20;

/** Copies one owned text span into a newly allocated lu_string. */
lu_status copy_text(const libuasset::DecodedPropertyValue& document,
                    const libuasset::ValueTextSpan& span, lu_string* out, lu_error* error) {
    if (span.offset > document.text_pool.size() ||
        span.length > document.text_pool.size() - span.offset) {
        return tagged_error(error, LU_ERROR_INTERNAL, "Decoded text span is out of range", GSection);
    }
    const std::string text(document.text_pool.data() + span.offset, span.length);
    return libuasset::c_api_detail::make_lu_string(text, out, error);
}

/** Validates common node lookup arguments and returns the indexed node. */
lu_status lookup_node(const lu_property_value* value, uint32_t node_index,
                      const DecodedValueNode*& out, lu_error* error) {
    if (value == nullptr || node_index >= value->document.nodes.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Decoded value or node index is invalid", GSection);
    }
    out = &value->document.nodes[node_index];
    return LU_OK;
}

/** Fills the public node information record from the internal node. */
void fill_node_info(const DecodedValueNode& node, lu_value_node_info& info) noexcept {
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
    info.numeric = node.numeric;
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

/** Create the canonical owned snapshot from an already validated tag stream. */
lu_status decode_preparsed_value(const libuasset::Package& package, const ParsedTaggedExport& parsed,
                                std::uint64_t stream_offset, std::uint32_t property_ordinal,
                                lu_property_value** out_value, lu_error* error) {
    const std::vector<TaggedPropertyTag>& tags = parsed.stream.properties;
    if (property_ordinal >= tags.size() || tags[property_ordinal].terminator) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Property ordinal is outside the tagged stream", GSection);
    }
    const TaggedPropertyTag& tag = tags[property_ordinal];
    std::span<const std::uint8_t> value_bytes;
    if (tag.has_value_bytes) {
        const std::uint64_t value_offset = stream_offset + tag.value_offset;
        if (value_offset > parsed.payload.size() ||
            tag.value_size > parsed.payload.size() - value_offset) {
            return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                "Selected property value exceeds its export payload",
                                GSection);
        }
        value_bytes = parsed.payload.subspan(static_cast<std::size_t>(value_offset),
                                              static_cast<std::size_t>(tag.value_size));
    }
    ValueResult<libuasset::DecodedPropertyValue> decoded =
        libuasset::decode_tagged_property_value(package, tag, value_bytes, ParseLimits{});
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    std::unique_ptr<lu_property_value> result = std::make_unique<lu_property_value>();
    result->document = std::move(*decoded);
    *out_value = result.release();
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_property_value(const lu_package* package,
                                           const lu_tagged_stream_range* range,
                                           uint32_t property_ordinal,
                                           lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || range == nullptr || out_value == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, tagged range and output are required", GSection);
            }
            if (range->length > GMaxStreamBytes) {
                return tagged_value_stream_limit_error(error);
            }
            const ValueResult<ParsedTaggedExport> parsed =
                parse_tagged_export(package->package, *range);
            if (!parsed) {
                return set_error(error, parsed.error());
            }
            return decode_preparsed_value(package->package, *parsed, range->offset,
                                          property_ordinal, out_value, error);
        },
        GSection, "Unexpected property value decoding failure");
}

lu_status lu_package_decode_export_property_value(lu_package* package, uint32_t export_index,
                                                  uint32_t property_ordinal,
                                                  lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_value == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            FramedTaggedExport framed;
            const lu_status discovered = read_bounded_uobject_frame(
                package->package, export_index, GMaxStreamBytes, framed, error);
            if (discovered != LU_OK) {
                return discovered;
            }
            return decode_preparsed_value(package->package, framed.parsed, framed.frame.stream.offset,
                                          property_ordinal, out_value, error);
        },
        GSection, "Unexpected export property decode failure");
}

uint32_t lu_property_value_node_count(const lu_property_value* value) {
    if (value == nullptr || value->document.nodes.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<uint32_t>(value->document.nodes.size());
}

lu_status lu_property_value_get_node(const lu_property_value* value, uint32_t node_index,
                                     lu_value_node_info* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Node output is required", GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    fill_node_info(*node, *out);
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_property_value_get_wire(const lu_property_value* value, uint32_t node_index,
                                     lu_value_wire_view* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Wire view output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    const std::vector<std::uint8_t>& bytes = value->document.value_bytes;
    if (node->value_offset > bytes.size() || node->value_size > bytes.size() - node->value_offset) {
        return tagged_error(error, LU_ERROR_INTERNAL, "Decoded node wire range is invalid",
                            GSection);
    }
    const std::uint8_t* data = node->value_size == 0U
                                   ? nullptr
                                   : bytes.data() + static_cast<std::size_t>(node->value_offset);
    *out = {data, static_cast<std::size_t>(node->value_size),
            static_cast<std::uint8_t>(value->document.byte_swapped ? 1U : 0U), {0, 0, 0}};
    if (error != nullptr) {
        lu_error_clear(error);
    }
    return LU_OK;
}

lu_status lu_property_value_get_property_name(const lu_property_value* value, uint32_t node_index,
                                              lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return copy_text(value->document, node->property_name_text, out, error);
        },
        GSection, "Unexpected text copy failure");
}

lu_status lu_property_value_get_type_name(const lu_property_value* value, uint32_t node_index,
                                          lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return copy_text(value->document, node->type_text, out, error); },
        GSection, "Unexpected text copy failure");
}

lu_status lu_property_value_get_name_text(const lu_property_value* value, uint32_t node_index,
                                          lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return copy_text(value->document, node->name_text, out, error); },
        GSection, "Unexpected text copy failure");
}

lu_status lu_property_value_get_reference_path(const lu_property_value* value,
                                               uint32_t node_index, lu_string* out,
                                               lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return copy_text(value->document, node->reference_path, out, error);
        },
        GSection, "Unexpected text copy failure");
}

lu_status lu_property_value_get_sub_path(const lu_property_value* value, uint32_t node_index,
                                         lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "String output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return copy_text(value->document, node->sub_path, out, error); },
        GSection, "Unexpected text copy failure");
}

lu_status lu_property_value_get_fstring(const lu_property_value* value, uint32_t node_index,
                                        lu_fstring_value** out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "FString output is required",
                            GSection);
    }
    const DecodedValueNode* node = nullptr;
    const lu_status status = lookup_node(value, node_index, node, error);
    if (status != LU_OK) {
        return status;
    }
    if (node->kind != LU_VALUE_FSTRING) {
        return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                            "Value node is not an FString", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            const std::vector<std::uint8_t>& bytes = value->document.value_bytes;
            if (node->value_offset > bytes.size() ||
                node->value_size > bytes.size() - node->value_offset) {
                return tagged_error(error, LU_ERROR_INTERNAL,
                                    "Decoded FString wire range is invalid", GSection);
            }
            const std::uint8_t* data = bytes.data() + static_cast<std::size_t>(node->value_offset);
            return lu_fstring_decode(value->document.byte_swapped ? 1U : 0U, data,
                                     static_cast<std::size_t>(node->value_size), out, error);
        },
        GSection, "Unexpected FString decode failure");
}

void lu_property_value_release(lu_property_value* value) { delete value; }
