// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_graph.h>

#include <cstring>
#include <new>
#include <span>
#include <string>
#include <utility>

#include "api/advanced/blueprint/c_api_blueprint_convert.h"
#include "api/advanced/blueprint/c_api_blueprint_format_resolve.h"
#include "api/advanced/blueprint/c_api_blueprint_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "blueprint/blueprint_decode.h"
#include "blueprint/blueprint_reflected.h"
#include "blueprint/blueprint_value_node.h"
#include "package/package_object_class.h"
#include "property/object_property_frame.h"

/** Owned C ABI graph snapshot. */
struct uasset_blueprint_graph {
    /** Generic reflected model for the graph or node. */
    libuasset::blueprint_reflected::ReflectedObject data;
};

namespace {

using libuasset::BlueprintFormat;
using libuasset::DecodedPropertyValue;
using libuasset::Guid;
using libuasset::ValueResult;
using libuasset::blueprint_reflected::ReflectedField;
using libuasset::blueprint_reflected::ReflectedObject;
using libuasset::blueprint_reflected::ReflectedTag;
using libuasset::blueprint_reflected::ReflectedTagState;
using libuasset::c_api_blueprint_detail::copy_string;
using libuasset::c_api_blueprint_detail::fail;
using libuasset::c_api_blueprint_detail::find_public_tag;
using libuasset::c_api_blueprint_detail::store_guid_bytes;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;

constexpr const char* GSection = "blueprint";

/** Decoded document when the tag value decoded successfully. */
const DecodedPropertyValue* decoded_document(const ReflectedTag* record) {
    if (record == nullptr || record->state != ReflectedTagState::decoded ||
        record->document.nodes.empty()) {
        return nullptr;
    }
    return &record->document;
}

/** Extracts an optional scalar reference field. */
std::int32_t optional_ref(const ReflectedObject& object, uint32_t field_id, bool& present) {
    const ReflectedTag* record = find_public_tag(object, field_id);
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return 0;
    }
    const ValueResult<std::int32_t> value =
        libuasset::blueprint_value::node_to_package_index(*document, 0U);
    if (!value) {
        return 0;
    }
    present = true;
    return *value;
}

/** Extracts an optional signed integer field. */
std::int32_t optional_i32(const ReflectedObject& object, uint32_t field_id, bool& present) {
    const ReflectedTag* record = find_public_tag(object, field_id);
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return 0;
    }
    const ValueResult<std::int64_t> value = libuasset::blueprint_value::node_to_i64(*document, 0U);
    if (!value) {
        return 0;
    }
    present = true;
    return static_cast<std::int32_t>(*value);
}

/** Extracts an optional byte field. */
std::uint8_t optional_u8(const ReflectedObject& object, uint32_t field_id, bool& present) {
    const ReflectedTag* record = find_public_tag(object, field_id);
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return 0U;
    }
    const ValueResult<std::uint64_t> value = libuasset::blueprint_value::node_to_u64(*document, 0U);
    if (!value) {
        return 0U;
    }
    present = true;
    return static_cast<std::uint8_t>(*value);
}

/** Extracts an optional boolean field. */
bool optional_bool(const ReflectedObject& object, uint32_t field_id, bool& present) {
    const ReflectedTag* record = find_public_tag(object, field_id);
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return false;
    }
    const ValueResult<bool> value = libuasset::blueprint_value::node_to_bool(*document, 0U);
    if (!value) {
        return false;
    }
    present = true;
    return *value;
}

/** Extracts an optional GUID field. */
Guid optional_guid(const ReflectedObject& object, uint32_t field_id, bool& present) {
    const ReflectedTag* record = find_public_tag(object, field_id);
    const DecodedPropertyValue* document = decoded_document(record);
    present = false;
    if (document == nullptr) {
        return {};
    }
    const ValueResult<Guid> value = libuasset::blueprint_value::node_to_guid(*document, 0U);
    if (!value) {
        return {};
    }
    present = true;
    return *value;
}

/** Counts decoded array elements for a field. */
std::uint32_t array_count(const ReflectedObject& object, uint32_t field_id) {
    const ReflectedTag* record = find_public_tag(object, field_id);
    const DecodedPropertyValue* document = decoded_document(record);
    if (document == nullptr || document->nodes.empty() ||
        document->nodes[0].kind != UASSET_VALUE_ARRAY) {
        return 0U;
    }
    return static_cast<std::uint32_t>(
        libuasset::blueprint_value::child_nodes(*document, 0U).size());
}

/** Fills public tag metadata for a graph tag. */
uasset_status fill_tag_info(const ReflectedObject& object, const ReflectedTag& record,
                            uasset_blueprint_tag_info& target, uasset_error* error) {
    target = {};
    target.struct_size = static_cast<std::uint32_t>(sizeof(target));
    target.matched_field = libuasset::c_api_blueprint_detail::field_to_public(record.field);
    target.decode_state = libuasset::c_api_blueprint_detail::tag_state_to_public(record.state);
    target.name.index = record.tag.name.index;
    target.name.number = record.tag.name.number;
    target.root_type.index = record.tag.legacy_type.index;
    target.root_type.number = record.tag.legacy_type.number;
    target.array_index = record.tag.array_index;
    target.has_array_index = record.tag.has_array_index ? 1U : 0U;
    target.has_property_guid = record.tag.has_property_guid ? 1U : 0U;
    store_guid_bytes(record.tag.property_guid, target.property_guid);
    target.has_guid_mapped_name = record.has_guid_mapped_name ? 1U : 0U;
    target.guid_redirected = record.guid_redirected ? 1U : 0U;
    target.has_value_bytes = record.has_value_bytes ? 1U : 0U;
    target.skipped_serialize = record.skipped_serialize ? 1U : 0U;
    target.modern = record.modern ? 1U : 0U;
    target.flags = record.tag.flags;
    target.tag_offset = object.frame.stream_offset + record.tag.tag_offset;
    target.tag_size = record.tag.tag_size;
    target.value_offset = object.frame.stream_offset + record.tag.value_offset;
    target.value_size = record.tag.value_size;
    const std::string* strings[4] = {&record.stored_name, &record.effective_name,
                                     &record.root_type_name, &record.type_tree_text};
    uasset_string* outputs[4] = {&target.property_name, &target.effective_name,
                                 &target.root_type_name, &target.type_tree_text};
    for (std::size_t index = 0; index < 4U; ++index) {
        const uasset_status status = copy_string(*strings[index], outputs[index], error);
        if (status != UASSET_OK) {
            uasset_blueprint_tag_info_release(&target);
            return status;
        }
    }
    if (record.has_guid_mapped_name) {
        const uasset_status status =
            copy_string(record.guid_mapped_name, &target.guid_mapped_name, error);
        if (status != UASSET_OK) {
            uasset_blueprint_tag_info_release(&target);
            return status;
        }
    }
    return UASSET_OK;
}

} // namespace

uasset_status uasset_blueprint_decode_graph(uasset_package* package, uint32_t export_index,
                                            const uasset_blueprint_format* format,
                                            uasset_blueprint_graph** out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format and output are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            if (export_index >= package->package.exports.entries().size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            const libuasset::ExportEntry& entry = package->package.exports.entries()[export_index];
            const uint32_t object_kind = libuasset::blueprint_reflected::classify_object_path(
                package->package, entry.class_index);
            if (object_kind != libuasset::blueprint_reflected::object_kind::ed_graph &&
                object_kind != libuasset::blueprint_reflected::object_kind::ed_graph_node) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Export class path is not UEdGraph or UEdGraphNode");
            }
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(package->package, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            const ValueResult<libuasset::blueprint_reflected::ReflectedFrame> frame =
                libuasset::c_api_blueprint_detail::read_reflected_frame(package->package,
                                                                        export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            ValueResult<ReflectedObject> reflected =
                libuasset::blueprint_reflected::parse_reflected_object(
                    package->package, export_index, *frame, object_kind, *class_path);
            if (!reflected) {
                return set_error(error, reflected.error());
            }
            try {
                uasset_blueprint_graph* result = new uasset_blueprint_graph();
                result->data = std::move(*reflected);
                *out = result;
                return UASSET_OK;
            } catch (const std::bad_alloc&) {
                return fail(error, UASSET_ERROR_INTERNAL, "Failed to allocate graph snapshot");
            }
        },
        GSection, "Unexpected Blueprint graph decode failure");
}

uasset_status uasset_blueprint_decode_graph_auto(uasset_package* package, uint32_t export_index,
                                                 const uasset_blueprint_format* format_or_null,
                                                 uasset_blueprint_graph** out,
                                                 uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and output are required");
            }
            uasset_blueprint_format resolved{};
            const uasset_status format_status =
                libuasset::c_api_blueprint_detail::resolve_public_blueprint_format(
                    *package, format_or_null, resolved, error);
            if (format_status != UASSET_OK) {
                return format_status;
            }
            return uasset_blueprint_decode_graph(package, export_index, &resolved, out, error);
        },
        GSection, "Unexpected Blueprint graph auto decode failure");
}

uasset_status uasset_blueprint_graph_get_info(const uasset_blueprint_graph* graph,
                                              uasset_blueprint_graph_info* out,
                                              uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            const ReflectedObject& data = graph->data;
            const libuasset::blueprint_reflected::ReflectedFrame& frame = data.frame;
            uasset_blueprint_graph_info info{};
            info.struct_size = static_cast<std::uint32_t>(sizeof(info));
            info.kind = data.kind == libuasset::blueprint_reflected::object_kind::ed_graph
                            ? UASSET_BLUEPRINT_GRAPH_ED_GRAPH
                            : UASSET_BLUEPRINT_GRAPH_ED_GRAPH_NODE;
            info.export_index = data.export_index;
            info.tag_count = static_cast<std::uint32_t>(data.tags.size());
            for (const ReflectedTag& tag : data.tags) {
                if (tag.field == ReflectedField::unknown) {
                    ++info.unknown_field_count;
                }
                if (tag.state == ReflectedTagState::opaque_unsupported) {
                    ++info.opaque_value_count;
                }
            }
            info.node_ref_count = array_count(data, UASSET_BLUEPRINT_FIELD_NODES);
            info.subgraph_ref_count = array_count(data, UASSET_BLUEPRINT_FIELD_SUBGRAPHS);
            info.stream_offset = frame.stream_offset;
            info.stream_length = frame.stream_length;
            info.native_tail_offset = frame.native_tail_offset;
            info.trailing_offset = frame.native_tail_offset;
            info.trailing_size = data.trailing_bytes.size();
            for (std::size_t index = 0; index < 4U; ++index) {
                info.lazy_guid_words[index] = frame.lazy_guid_words[index];
            }
            info.has_lazy_guid_marker = frame.has_lazy_guid_marker;
            info.has_lazy_guid = frame.has_lazy_guid;
            info.is_class_default_object = frame.is_class_default_object;
            info.has_trailing_bytes = !data.trailing_bytes.empty() ? 1U : 0U;
            bool present = false;
            info.schema_ref = optional_ref(data, UASSET_BLUEPRINT_FIELD_SCHEMA, present);
            info.has_schema = present ? 1U : 0U;
            const bool editable = optional_bool(data, UASSET_BLUEPRINT_FIELD_B_EDITABLE, present);
            info.has_editable = present ? 1U : 0U;
            info.editable = editable ? 1U : 0U;
            const bool deletion =
                optional_bool(data, UASSET_BLUEPRINT_FIELD_B_ALLOW_DELETION, present);
            info.has_allow_deletion = present ? 1U : 0U;
            info.allow_deletion = deletion ? 1U : 0U;
            const bool renaming =
                optional_bool(data, UASSET_BLUEPRINT_FIELD_B_ALLOW_RENAMING, present);
            info.has_allow_renaming = present ? 1U : 0U;
            info.allow_renaming = renaming ? 1U : 0U;
            const Guid graph_guid = optional_guid(data, UASSET_BLUEPRINT_FIELD_GRAPH_GUID, present);
            info.has_graph_guid = present ? 1U : 0U;
            if (present) {
                store_guid_bytes(graph_guid, info.graph_guid);
            }
            const Guid interface_guid =
                optional_guid(data, UASSET_BLUEPRINT_FIELD_INTERFACE_GUID, present);
            info.has_interface_guid = present ? 1U : 0U;
            if (present) {
                store_guid_bytes(interface_guid, info.interface_guid);
            }
            info.node_pos_x = optional_i32(data, UASSET_BLUEPRINT_FIELD_NODE_POS_X, present);
            info.has_node_pos_x = present ? 1U : 0U;
            info.node_pos_y = optional_i32(data, UASSET_BLUEPRINT_FIELD_NODE_POS_Y, present);
            info.has_node_pos_y = present ? 1U : 0U;
            info.node_width = optional_i32(data, UASSET_BLUEPRINT_FIELD_NODE_WIDTH, present);
            info.has_node_width = present ? 1U : 0U;
            info.node_height = optional_i32(data, UASSET_BLUEPRINT_FIELD_NODE_HEIGHT, present);
            info.has_node_height = present ? 1U : 0U;
            info.advanced_pin_display =
                optional_u8(data, UASSET_BLUEPRINT_FIELD_ADVANCED_PIN_DISPLAY, present);
            info.has_advanced_pin_display = present ? 1U : 0U;
            info.enabled_state = optional_u8(data, UASSET_BLUEPRINT_FIELD_ENABLED_STATE, present);
            info.has_enabled_state = present ? 1U : 0U;
            info.error_type = optional_i32(data, UASSET_BLUEPRINT_FIELD_ERROR_TYPE, present);
            info.has_error_type = present ? 1U : 0U;
            const Guid node_guid = optional_guid(data, UASSET_BLUEPRINT_FIELD_NODE_GUID, present);
            info.has_node_guid = present ? 1U : 0U;
            if (present) {
                store_guid_bytes(node_guid, info.node_guid);
            }
            *out = info;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph info failure");
}

uasset_status uasset_blueprint_graph_get_class_path(const uasset_blueprint_graph* graph,
                                                    uasset_string* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            uasset_string result{};
            const uasset_status status = copy_string(graph->data.class_path, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph class path failure");
}

uint32_t uasset_blueprint_graph_tag_count(const uasset_blueprint_graph* graph) {
    if (graph == nullptr) {
        return 0U;
    }
    return static_cast<uint32_t>(graph->data.tags.size());
}

uasset_status uasset_blueprint_graph_get_tag(const uasset_blueprint_graph* graph, uint32_t index,
                                             uasset_blueprint_tag_info* out, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out == nullptr ||
                static_cast<std::size_t>(index) >= graph->data.tags.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Graph, tag index or output is invalid");
            }
            uasset_blueprint_tag_info result{};
            const uasset_status status =
                fill_tag_info(graph->data, graph->data.tags[index], result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph tag info failure");
}

uasset_status uasset_blueprint_graph_get_tag_raw(const uasset_blueprint_graph* graph,
                                                 uint32_t index, const uint8_t** out_data,
                                                 size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out_data == nullptr || out_size == nullptr ||
                static_cast<std::size_t>(index) >= graph->data.tags.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Graph, tag index or output is invalid");
            }
            const ReflectedTag& tag = graph->data.tags[index];
            const std::uint64_t end = tag.tag.value_offset + tag.tag.value_size;
            const std::vector<std::uint8_t>& stream = graph->data.stream_bytes;
            if (tag.tag.tag_offset > stream.size() || end > stream.size() ||
                tag.tag.tag_offset > end) {
                return fail(error, UASSET_ERROR_INTERNAL, "Stored tag raw extent is invalid");
            }
            *out_data = stream.data() + static_cast<std::size_t>(tag.tag.tag_offset);
            *out_size = static_cast<size_t>(end - tag.tag.tag_offset);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph tag raw failure");
}

uasset_status uasset_blueprint_graph_get_trailing_bytes(const uasset_blueprint_graph* graph,
                                                        const uint8_t** out_data, size_t* out_size,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            const std::vector<std::uint8_t>& trailing = graph->data.trailing_bytes;
            *out_data = trailing.empty() ? nullptr : trailing.data();
            *out_size = trailing.size();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph trailing bytes failure");
}

uasset_status uasset_blueprint_graph_ref_array_count(const uasset_blueprint_graph* graph,
                                                     uint32_t field_id, uint32_t* out_count,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out_count == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            *out_count = array_count(graph->data, field_id);
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reference array count failure");
}

uasset_status uasset_blueprint_graph_ref_array_get(const uasset_blueprint_graph* graph,
                                                   uint32_t field_id, uint32_t index,
                                                   int32_t* out_ref, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out_ref == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            const ReflectedTag* record = find_public_tag(graph->data, field_id);
            const DecodedPropertyValue* document = decoded_document(record);
            if (document == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Reference array field is not present or decoded");
            }
            const std::vector<std::uint32_t> children =
                libuasset::blueprint_value::child_nodes(*document, 0U);
            if (static_cast<std::size_t>(index) >= children.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Reference array index is out of range");
            }
            const ValueResult<std::int32_t> reference =
                libuasset::blueprint_value::node_to_package_index(*document, children[index]);
            if (!reference) {
                return set_error(error, reference.error());
            }
            *out_ref = *reference;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph reference array failure");
}

uasset_status uasset_blueprint_graph_get_string(const uasset_blueprint_graph* graph,
                                                uint32_t field_id, uasset_string* out,
                                                uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            const ReflectedTag* record = find_public_tag(graph->data, field_id);
            const DecodedPropertyValue* document = decoded_document(record);
            if (document == nullptr) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "String field is not present or decoded");
            }
            const ValueResult<std::string> text =
                libuasset::blueprint_value::node_to_string(*document, 0U);
            if (!text) {
                return set_error(error, text.error());
            }
            uasset_string result{};
            const uasset_status status = copy_string(*text, &result, error);
            if (status != UASSET_OK) {
                return status;
            }
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph string failure");
}

uasset_status uasset_blueprint_graph_get_raw_stream(const uasset_blueprint_graph* graph,
                                                    const uint8_t** out_data, size_t* out_size,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (graph == nullptr || out_data == nullptr || out_size == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Graph and output are required");
            }
            const std::vector<std::uint8_t>& stream = graph->data.stream_bytes;
            *out_data = stream.empty() ? nullptr : stream.data();
            *out_size = stream.size();
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint graph raw stream failure");
}

void uasset_blueprint_graph_release(uasset_blueprint_graph* graph) {
    delete graph;
}

uasset_status uasset_blueprint_decode_node_pins_auto(uasset_package* package, uint32_t export_index,
                                                     const uasset_blueprint_format* format,
                                                     uasset_blueprint_pin_list** out,
                                                     uint64_t* out_pins_offset,
                                                     uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || format == nullptr || out == nullptr ||
                out_pins_offset == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package, format, outputs are required");
            }
            ValueResult<BlueprintFormat> parsed_format =
                libuasset::c_api_blueprint_detail::parse_blueprint_format(*format);
            if (!parsed_format) {
                return set_error(error, parsed_format.error());
            }
            constexpr std::int32_t kEdGraphPinOptimized = 4;
            if (parsed_format->blueprints_object_version < kEdGraphPinOptimized) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Pins array before EdGraphPinOptimized is unsupported");
            }
            const std::vector<libuasset::ExportEntry>& exports = package->package.exports.entries();
            if (export_index >= exports.size()) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT, "Export index is out of range");
            }
            const libuasset::ExportEntry& entry = exports[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(package->package, entry.class_index, {});
            if (!class_path ||
                !libuasset::package_ascii_name_equal(*class_path, "/Script/Engine.EdGraphNode")) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "Automatic Pins discovery requires an exact UEdGraphNode export");
            }
            const ValueResult<libuasset::blueprint_reflected::ReflectedFrame> frame =
                libuasset::c_api_blueprint_detail::read_reflected_frame(package->package,
                                                                        export_index);
            if (!frame) {
                return set_error(error, frame.error());
            }
            if (frame->is_class_default_object) {
                return fail(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                            "CDO bodies do not carry the UEdGraphNode native Pins array");
            }
            std::span<const std::uint8_t> payload;
            if (!package->package.get_export_payload(export_index, payload)) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Export payload is unavailable");
            }
            if (frame->native_tail_offset > payload.size()) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "UEdGraphNode native tail offset exceeds payload");
            }
            const std::uint64_t pins_offset = frame->native_tail_offset;
            if (pins_offset == payload.size()) {
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "UEdGraphNode payload lacks the required native Pins array");
            }
            uasset_blueprint_pin_list* pins = nullptr;
            std::size_t consumed = 0U;
            const uasset_status pins_status = uasset_blueprint_decode_node_pins_explicit(
                package, export_index, pins_offset, format, &pins, &consumed, error);
            if (pins_status != UASSET_OK) {
                return pins_status;
            }
            if (consumed != payload.size() - static_cast<std::size_t>(pins_offset)) {
                uasset_blueprint_pin_list_release(pins);
                return fail(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Native Pins array does not consume the exact native tail");
            }
            *out = pins;
            *out_pins_offset = pins_offset;
            return UASSET_OK;
        },
        GSection, "Unexpected Blueprint node Pins automatic discovery failure");
}

uasset_status uasset_blueprint_decode_node_pins_auto_package(
    uasset_package* package, uint32_t export_index, const uasset_blueprint_format* format_or_null,
    uasset_blueprint_pin_list** out, uint64_t* out_pins_offset, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out == nullptr || out_pins_offset == nullptr) {
                return fail(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Package and outputs are required");
            }
            uasset_blueprint_format resolved{};
            const uasset_status format_status =
                libuasset::c_api_blueprint_detail::resolve_public_blueprint_format(
                    *package, format_or_null, resolved, error);
            if (format_status != UASSET_OK) {
                return format_status;
            }
            return uasset_blueprint_decode_node_pins_auto(package, export_index, &resolved, out,
                                                          out_pins_offset, error);
        },
        GSection, "Unexpected Blueprint node Pins auto package discovery failure");
}
