// SPDX-License-Identifier: MPL-2.0

#include "assets/data_table_rows.h"

#include <cstring>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "assets/data_table_nested_validation.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "format/serialization_archive.h"
#include "package/package.h"
#include "property/object_property_frame.h"
#include "property/properties.h"
#include "schema/schema_array_match.h"

namespace libuasset {
namespace {

using data_table_nested_detail::find_nested_binding;
using data_table_nested_detail::NestedValidationContext;
using data_table_nested_detail::prepare_nested_target;
using libuasset::LoadArchive;
using libuasset::SaveArchive;
using libuasset::SerializationContext;
using schema_detail::SchemaNodeView;

constexpr const char* GSection = "data-table-rows";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr const char* GRowStructPropertyName = "RowStruct";
constexpr std::uint32_t GMaxRows = 1U << 20;
constexpr std::uint64_t GRowNameBytes = 8U;
constexpr std::uint64_t GMinRowBytes = GRowNameBytes + 8U;
constexpr std::size_t GMaxStreamBytes = 16U << 20;
constexpr std::uint32_t GRequiredRowMatchFlags =
    GDataTableSchemaMatchName | GDataTableSchemaMatchType | GDataTableSchemaMatchTypeTree |
    GSchemaArrayIndexMatchFlag;
constexpr const char* GStructPropertyTypeName = "StructProperty";

/** Builds a schema-unresolved error attributed to the DataTable row section. */
std::unexpected<Error> schema_error(std::string message) {
    return std::unexpected(
        make_error(ErrorCategory::schema_unresolved, std::move(message), GSection));
}

/** Builds a malformed-property error attributed to the DataTable row section. */
std::unexpected<Error> property_error(const char* message) {
    return std::unexpected(make_error(ErrorCategory::malformed_property, message, GSection));
}

/** Builds a malformed-structure error attributed to the DataTable row section. */
std::unexpected<Error> structure_error(const char* message) {
    return std::unexpected(make_error(ErrorCategory::malformed_structure, message, GSection));
}

/** Returns true for object-reference value kinds accepted for RowStruct. */
bool is_row_struct_reference_kind(std::uint32_t kind) {
    return kind == GValueKindObjectRef || kind == GValueKindClassRef ||
           kind == GValueKindInterfaceRef || kind == GValueKindWeakObjectRef ||
           kind == GValueKindLazyObjectRef;
}

/** Returns true when a nested StructProperty value is a tagged stream with a resolved schema. */
bool nested_struct_validation_applicable(const TaggedPropertyTag& tag,
                                         const DecodedValueNode* decoded_node) {
    if (tag.skipped_serialize || !tag.has_value_bytes || tag.has_binary_or_native_serialize) {
        return false;
    }
    if (decoded_node == nullptr) {
        return true;
    }
    if ((decoded_node->flags & GValueFlagBinaryOrNative) != 0U) {
        return false;
    }
    return decoded_node->kind == GValueKindStruct || decoded_node->kind == GValueKindUnknown;
}

/** Decodes one row field value from its stored value bytes. */
ValueResult<DecodedPropertyValue> decode_row_field_value(const Package& source,
                                                         const TaggedPropertyTag& tag,
                                                         std::span<const std::uint8_t> row_bytes) {
    std::span<const std::uint8_t> value_bytes;
    if (tag.has_value_bytes) {
        if (tag.value_offset > row_bytes.size() ||
            tag.value_size > row_bytes.size() - tag.value_offset) {
            return property_error("DataTable row field value exceeds its stream");
        }
        value_bytes = row_bytes.subspan(static_cast<std::size_t>(tag.value_offset),
                                        static_cast<std::size_t>(tag.value_size));
    }
    return decode_tagged_property_value(source, tag, value_bytes, source.limits);
}

/**
 * Matches stored row tags against a schema and validates required match flags.
 *
 * @param schema Tagged schema nodes.
 * @param property_count Number of non-terminating stored tags.
 * @param nested Selects nested-validation diagnostics for this stream.
 */
ValueResult<std::vector<DataTableSchemaMatch>> match_row_schema_fields(
    const Package& payload_package, std::size_t property_count, const SchemaNodeView& schema,
    const std::vector<const Package*>* schema_node_packages, PropertyStreamRange range, bool nested,
    DataTableSchemaMatcher matcher, void* matcher_context) {
    if (matcher == nullptr) {
        return schema_error("DataTable schema matcher is unavailable");
    }
    std::vector<DataTableSchemaMatch> matches;
    const Status matched =
        matcher(matcher_context, payload_package, schema, schema_node_packages, range, matches);
    if (!matched) {
        return std::unexpected(matched.error());
    }
    if (matches.size() != property_count) {
        return schema_error(nested ? "Nested struct schema match report is incomplete"
                                   : "DataTable row schema match report is incomplete");
    }
    std::set<std::pair<std::uint32_t, std::int32_t>> seen_fields;
    for (std::size_t index = 0U; index < property_count; ++index) {
        const DataTableSchemaMatch& match = matches[index];
        if (match.schema_node_index == GSchemaNoIndex ||
            match.schema_node_index >= schema.nodes.size() ||
            (match.match_flags & GRequiredRowMatchFlags) != GRequiredRowMatchFlags) {
            return schema_error(nested ? "Nested struct field at ordinal " + std::to_string(index) +
                                             " does not match the resolved nested schema"
                                       : "DataTable row field at ordinal " + std::to_string(index) +
                                             " does not match the supplied RowStruct schema");
        }
        const std::int32_t effective_index = match.has_array_index ? match.array_index : 0;
        if (effective_index < 0 ||
            !seen_fields.emplace(match.schema_node_index, effective_index).second) {
            return schema_error(
                nested ? "Nested struct has duplicate or invalid static-array field identity"
                       : "DataTable row has duplicate or invalid static-array field identity");
        }
    }
    return matches;
}

/** Recursively matches and validates one nested tagged struct stream against its schema. */
Status validate_nested_tagged_stream(
    const Package& payload_package, const NestedValidationContext& context,
    const SchemaNodeView& schema, const std::vector<const Package*>* schema_packages,
    const std::vector<NestedStructBinding>* bindings, PropertyStreamRange range,
    const std::vector<DecodedValueNode>* decoded_nodes, std::uint32_t decoded_parent_index,
    std::size_t depth, DataTableSchemaMatcher matcher, void* matcher_context) {
    if (depth > context.max_nested_depth) {
        return schema_error("DataTable nested struct schema validation exceeds the depth limit");
    }
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(payload_package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (tags.empty() || !tags.back().terminator) {
        return property_error("Nested struct value stream has no None terminator");
    }
    const std::size_t property_count = tags.size() - 1U;
    const ValueResult<std::vector<DataTableSchemaMatch>> matched =
        match_row_schema_fields(payload_package, property_count, schema, schema_packages, range,
                                true, matcher, matcher_context);
    if (!matched) {
        return std::unexpected(matched.error());
    }
    std::uint32_t decoded_child = GValueNoIndex;
    if (decoded_nodes != nullptr && decoded_parent_index < decoded_nodes->size()) {
        decoded_child = (*decoded_nodes)[decoded_parent_index].first_child;
    }
    for (std::size_t index = 0U; index < property_count; ++index) {
        const std::uint32_t schema_node = (*matched)[index].schema_node_index;
        const SchemaNodeDescriptor& schema_info = schema.nodes[schema_node].info;
        const TaggedPropertyTag& tag = tags[index];
        const DecodedValueNode* decoded_node = nullptr;
        std::uint32_t decoded_node_index = GValueNoIndex;
        if (decoded_nodes != nullptr && decoded_child != GValueNoIndex &&
            decoded_child < decoded_nodes->size()) {
            decoded_node_index = decoded_child;
            decoded_node = &(*decoded_nodes)[decoded_child];
        }
        if (schema_info.property_kind == GSchemaPropertyStruct &&
            tag.root_type_name == GStructPropertyTypeName &&
            nested_struct_validation_applicable(tag, decoded_node)) {
            if (bindings == nullptr) {
                return schema_error("Nested struct schema bindings are unavailable");
            }
            const NestedStructBinding* binding = find_nested_binding(*bindings, schema_node);
            if (binding == nullptr) {
                return schema_error("Nested StructProperty schema node has no binding");
            }
            std::vector<SchemaNodeRecord> target_nodes;
            SchemaNodeView target_schema;
            const std::vector<const Package*>* target_schema_packages = nullptr;
            const std::vector<NestedStructBinding>* target_bindings = nullptr;
            const Status target_status = prepare_nested_target(
                context, binding->target_package_id, binding->target_export_index, target_nodes,
                target_schema, target_schema_packages, target_bindings);
            if (!target_status) {
                return std::unexpected(target_status.error());
            }
            if (tag.value_offset > static_cast<std::uint64_t>(UINT64_MAX) - range.offset) {
                return property_error("Nested struct value range overflows its stream");
            }
            const PropertyStreamRange nested_range{range.offset + tag.value_offset, tag.value_size,
                                                   range.export_index, 0U};
            const Status nested_status = validate_nested_tagged_stream(
                payload_package, context, target_schema, target_schema_packages, target_bindings,
                nested_range, decoded_nodes, decoded_node_index, depth + 1U, matcher,
                matcher_context);
            if (!nested_status) {
                return nested_status;
            }
        }
        if (decoded_nodes != nullptr && decoded_child != GValueNoIndex &&
            decoded_child < decoded_nodes->size()) {
            decoded_child = (*decoded_nodes)[decoded_child].next_sibling;
        } else {
            decoded_child = GValueNoIndex;
        }
    }
    return {};
}

/** Validates nested StructProperty row fields against the resolved schema graph. */
Status validate_row_nested_structs(const Package& payload_package, const DataTableRowsData& rows,
                                   std::uint32_t row_index, const SchemaNodeView& schema_view,
                                   const StructSchemaResolution& resolved,
                                   const std::vector<DataTableSchemaMatch>& matched,
                                   std::span<const TaggedPropertyTag> tags,
                                   std::span<const DataTableRowField> fields,
                                   DataTableSchemaMatcher matcher, void* matcher_context) {
    const std::uint64_t range_offset = rows.rows[row_index].stream_offset;
    NestedValidationContext context;
    context.root_schema = &schema_view;
    context.root_node_packages = &resolved.node_packages;
    context.resolution = &resolved;
    context.root_export_index = resolved.export_index;
    context.root_package_id = resolved.package_id;
    context.max_nested_depth = resolved.nesting_depth_limit;
    for (std::size_t index = 0U; index < matched.size(); ++index) {
        const std::uint32_t schema_node = matched[index].schema_node_index;
        if (schema_node >= schema_view.nodes.size()) {
            return schema_error("Resolved RowStruct field schema node is out of range");
        }
        const SchemaNodeDescriptor& schema_info = schema_view.nodes[schema_node].info;
        const TaggedPropertyTag& tag = tags[index];
        if (schema_info.property_kind != GSchemaPropertyStruct ||
            tag.root_type_name != GStructPropertyTypeName) {
            continue;
        }
        const DecodedPropertyValue& document = fields[index].document;
        if (document.nodes.empty()) {
            continue;
        }
        const DecodedValueNode* root_node = &document.nodes[0];
        if (!nested_struct_validation_applicable(tag, root_node)) {
            continue;
        }
        const NestedStructBinding* binding =
            find_nested_binding(resolved.nested_bindings, schema_node);
        if (binding == nullptr) {
            return schema_error("Resolved RowStruct StructProperty has no nested schema binding");
        }
        std::vector<SchemaNodeRecord> target_nodes;
        SchemaNodeView target_schema;
        const std::vector<const Package*>* target_schema_packages = nullptr;
        const std::vector<NestedStructBinding>* target_bindings = nullptr;
        const Status target_status = prepare_nested_target(
            context, binding->target_package_id, binding->target_export_index, target_nodes,
            target_schema, target_schema_packages, target_bindings);
        if (!target_status) {
            return std::unexpected(target_status.error());
        }
        if (tag.value_offset > static_cast<std::uint64_t>(UINT64_MAX) - range_offset) {
            return property_error("Nested struct value range overflows its stream");
        }
        const PropertyStreamRange nested_range{range_offset + tag.value_offset, tag.value_size,
                                               rows.export_index, 0U};
        const Status nested_status = validate_nested_tagged_stream(
            payload_package, context, target_schema, target_schema_packages, target_bindings,
            nested_range, &document.nodes, 0U, 1U, matcher, matcher_context);
        if (!nested_status) {
            return nested_status;
        }
    }
    return {};
}

/** Decodes the optional top-level RowStruct tagged object reference. */
Status decode_row_struct_property(const Package& source, const PropertyStreamRange& range,
                                  DataTableRowsData& out) {
    if (range.length > GMaxStreamBytes) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Tagged stream exceeds the bounded decode stream size",
                                          "property-value"));
    }
    const ValueResult<ParsedPropertyStreamView> parsed = parse_property_stream_range(source, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    for (std::size_t ordinal = 0U; ordinal < tags.size(); ++ordinal) {
        const TaggedPropertyTag& tag = tags[ordinal];
        if (tag.terminator) {
            continue;
        }
        const ValueResult<std::string> name = resolve_name_ref(source, tag.name);
        if (!name || *name != GRowStructPropertyName) {
            continue;
        }
        std::span<const std::uint8_t> value_bytes;
        if (tag.has_value_bytes) {
            const std::uint64_t value_offset = range.offset + tag.value_offset;
            if (value_offset > parsed->payload.size() ||
                tag.value_size > parsed->payload.size() - value_offset) {
                return std::unexpected(make_error(
                    ErrorCategory::malformed_property,
                    "Selected property value exceeds its export payload", "property-value"));
            }
            value_bytes = parsed->payload.subspan(static_cast<std::size_t>(value_offset),
                                                  static_cast<std::size_t>(tag.value_size));
        }
        ValueResult<DecodedPropertyValue> decoded =
            decode_tagged_property_value(source, tag, value_bytes, source.limits);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        const DecodedValueNode& node = decoded->nodes.front();
        if (!(is_row_struct_reference_kind(node.kind) && node.has_package_index)) {
            return std::unexpected(
                make_error(ErrorCategory::unsupported_operation,
                           "DataTable RowStruct property is not an object reference", GSection));
        }
        out.has_row_struct = true;
        out.row_struct_is_null = node.package_index == 0;
        out.row_struct_ref = node.package_index;
        out.row_struct_ordinal = static_cast<std::uint32_t>(ordinal);
        return {};
    }
    return {};
}

/** Decodes the Data section header from an already-read export frame and payload. */
ValueResult<DataTableHeaderData>
decode_data_table_header_from_frame(const Package& package, const ObjectPropertyFrameRead& frame,
                                    std::span<const std::uint8_t> payload, const char* section) {
    if (frame.native_tail_offset > payload.size()) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "DataTable native tail offset exceeds payload", section));
    }
    BinaryReader reader(payload, package.byte_swapped);
    LoadArchive archive(reader,
                        SerializationContext(package.summary.versions,
                                             package.summary.custom_versions, package.limits));
    const Status seek = archive.seek(frame.native_tail_offset);
    std::int32_t num_rows = 0;
    const Status row_count_status = archive.i32(num_rows);
    const std::uint64_t configured_rows =
        effective_max_entries(package.limits, static_cast<std::size_t>(GMaxRows));
    if (!seek || !row_count_status || num_rows < 0 ||
        static_cast<std::uint64_t>(num_rows) > configured_rows) {
        return std::unexpected(bounded_limit_error(
            ErrorCategory::malformed_structure, "DataTable NumRows is invalid or truncated",
            section, "data_table.num_rows", configured_rows));
    }
    return DataTableHeaderData{num_rows, frame.native_tail_offset,
                               static_cast<std::uint64_t>(payload.size()) -
                                   frame.native_tail_offset};
}

} // namespace

ValueResult<DataTableHeaderData>
decode_data_table_header(const Package& package, std::uint32_t export_index, const char* section) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", section));
    }
    const ExportEntry& entry = package.exports[export_index];
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    if (*class_path != GDataTableClassPath) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export class is not /Script/Engine.DataTable", section));
    }
    const ValueResult<ObjectPropertyFrameRead> frame =
        read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return std::unexpected(make_error(ErrorCategory::malformed_structure,
                                          "Export payload is unavailable", section));
    }
    return decode_data_table_header_from_frame(package, *frame, payload, section);
}

ValueResult<std::vector<std::uint8_t>>
encode_data_table_rows(bool byte_swapped, std::span<const DataTableEncodedRow> rows,
                       const char* section) {
    if (rows.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return std::unexpected(make_error(ErrorCategory::invalid_argument,
                                          "DataTable row count exceeds supported bounds", section));
    }
    BinaryWriter writer(byte_swapped);
    SaveArchive archive(writer,
                        SerializationContext(libuasset::PackageFileVersion{}, ParseLimits{}));
    Status status = archive.i32(static_cast<std::int32_t>(rows.size()));
    if (!status) {
        return std::unexpected(status.error());
    }
    for (const DataTableEncodedRow& row : rows) {
        status = archive.name_ref(row.name);
        if (!status) {
            return std::unexpected(status.error());
        }
        status = archive.bytes(row.stream);
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return writer.take_bytes();
}

ValueResult<DataTableRowsData> decode_data_table_rows(const Package& package,
                                                      std::uint32_t export_index) {
    if (export_index >= package.exports.size()) {
        return std::unexpected(
            make_error(ErrorCategory::invalid_argument, "Export index is out of range", GSection));
    }
    const ExportEntry& entry = package.exports[export_index];
    const ValueResult<std::string> class_path = resolve_object_path(package, entry.class_index, {});
    if (!class_path) {
        return std::unexpected(class_path.error());
    }
    if (*class_path != GDataTableClassPath) {
        return std::unexpected(make_error(ErrorCategory::unsupported_operation,
                                          "Export class is not /Script/Engine.DataTable",
                                          GSection));
    }
    const ValueResult<ObjectPropertyFrameRead> frame =
        read_export_property_frame(package, export_index);
    if (!frame) {
        return std::unexpected(frame.error());
    }
    DataTableRowsData decoded;
    decoded.export_index = export_index;
    const PropertyStreamRange root_range{frame->stream_offset, frame->stream_length, export_index,
                                         frame->class_stream ? std::uint8_t{1U} : std::uint8_t{0U}};
    const Status struct_status = decode_row_struct_property(package, root_range, decoded);
    if (!struct_status) {
        return std::unexpected(struct_status.error());
    }
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(export_index, payload)) {
        return structure_error("Export payload is unavailable");
    }
    if (frame->native_tail_offset > payload.size() ||
        payload.size() - frame->native_tail_offset < 4U) {
        return structure_error("DataTable Data section header is truncated");
    }
    const ValueResult<DataTableHeaderData> header =
        decode_data_table_header_from_frame(package, *frame, payload, GSection);
    if (!header) {
        return std::unexpected(header.error());
    }
    const std::uint64_t minimum_row_bytes =
        static_cast<std::uint64_t>(header->num_rows) * GMinRowBytes;
    if (minimum_row_bytes > header->data_size - 4U) {
        return structure_error("DataTable row array is truncated");
    }
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    decoded.rows.reserve(static_cast<std::size_t>(header->num_rows));
    std::size_t offset = static_cast<std::size_t>(header->data_offset + 4U);
    for (std::int32_t index = 0; index < header->num_rows; ++index) {
        if (payload.size() - offset < GRowNameBytes) {
            return structure_error("DataTable row name is truncated");
        }
        BinaryReader name_reader(payload.subspan(offset, static_cast<std::size_t>(GRowNameBytes)),
                                 package.byte_swapped);
        LoadArchive name_archive(name_reader, SerializationContext(package.summary.versions,
                                                                   package.summary.custom_versions,
                                                                   package.limits));
        NameRef row_name;
        if (!name_archive.name_ref(row_name)) {
            return structure_error("DataTable row name is truncated");
        }
        const Status name_status = package.names.validate_reference(row_name, package.limits);
        if (!name_status) {
            return std::unexpected(name_status.error());
        }
        offset += static_cast<std::size_t>(GRowNameBytes);
        Diagnostics diagnostics;
        const ValueResult<TaggedPropertyStream> stream =
            parse_tagged_property_stream(payload.subspan(offset), false, versions, package.names,
                                         package.limits, diagnostics, package.byte_swapped, false);
        if (!stream) {
            return std::unexpected(stream.error());
        }
        if (stream->consumed_size == 0U || stream->consumed_size > payload.size() - offset) {
            return property_error("DataTable row tagged stream has invalid extent");
        }
        decoded.rows.push_back(
            DataTableRowRange{row_name, static_cast<std::uint64_t>(offset), stream->consumed_size});
        offset += static_cast<std::size_t>(stream->consumed_size);
    }
    if (offset != payload.size()) {
        return structure_error("DataTable has trailing bytes after the last row");
    }
    return decoded;
}

ValueResult<std::vector<DataTableRowField>> decode_data_table_row_fields(
    const Package& package, const DataTableRowsData& rows, std::uint32_t row_index,
    std::span<const SchemaNodeRecord> schema_nodes, const StructSchemaResolution* resolution,
    DataTableSchemaMatcher matcher, void* matcher_context) {
    const SchemaNodeView schema_view{schema_nodes};
    std::span<const std::uint8_t> payload;
    if (!package.get_export_payload(rows.export_index, payload)) {
        return structure_error("Export payload is unavailable");
    }
    const DataTableRowRange& row = rows.rows[row_index];
    if (row.stream_offset > payload.size() ||
        row.stream_length > payload.size() - row.stream_offset) {
        return structure_error("DataTable row stream exceeds export payload");
    }
    const PropertyStreamRange range{row.stream_offset, row.stream_length, rows.export_index, 0U};
    const ValueResult<ParsedPropertyStreamView> parsed =
        parse_property_stream_range(package, range);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    const std::vector<TaggedPropertyTag>& tags = parsed->stream.properties;
    if (tags.empty() || !tags.back().terminator) {
        return property_error("DataTable row stream has no None terminator");
    }
    const std::size_t property_count = tags.size() - 1U;
    const std::vector<const Package*>* schema_node_packages =
        resolution != nullptr ? &resolution->node_packages : nullptr;
    const ValueResult<std::vector<DataTableSchemaMatch>> matched =
        match_row_schema_fields(package, property_count, schema_view, schema_node_packages, range,
                                false, matcher, matcher_context);
    if (!matched) {
        return std::unexpected(matched.error());
    }
    const std::span<const std::uint8_t> row_bytes = payload.subspan(
        static_cast<std::size_t>(row.stream_offset), static_cast<std::size_t>(row.stream_length));
    std::vector<DataTableRowField> values;
    values.reserve(property_count);
    for (std::size_t index = 0U; index < property_count; ++index) {
        const ValueResult<DecodedPropertyValue> decoded =
            decode_row_field_value(package, tags[index], row_bytes);
        if (!decoded) {
            return std::unexpected(decoded.error());
        }
        values.push_back(DataTableRowField{(*matched)[index].schema_node_index,
                                           static_cast<std::uint32_t>(index), std::move(*decoded)});
    }
    if (resolution != nullptr) {
        const Status nested_status =
            validate_row_nested_structs(package, rows, row_index, schema_view, *resolution,
                                        *matched, tags, values, matcher, matcher_context);
        if (!nested_status) {
            return std::unexpected(nested_status.error());
        }
    }
    return values;
}

} // namespace libuasset
