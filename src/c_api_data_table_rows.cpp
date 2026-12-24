#include "libuasset/libuasset_data_table.h"

#include <cstring>
#include <memory>
#include <new>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_schema_internal.h"
#include "c_api_tagged_internal.h"
#include "c_api_values_internal.h"
#include "libuasset/libuasset_object_properties.h"
#include "libuasset/libuasset_schema_match.h"
#include "libuasset/libuasset_values.h"
#include "package.h"
#include "parse_limits.h"
#include "properties.h"
#include "property_values.h"
#include "struct_schema_resolution.h"
#include "versioning.h"

struct lu_data_table_rows {
    struct Row {
        libuasset::NameRef name;
        std::uint64_t stream_offset = 0U;
        std::uint64_t stream_length = 0U;
    };
    std::vector<Row> rows;
    const libuasset::Package* source_package = nullptr;
    std::uint32_t export_index = 0U;
    bool has_row_struct = false;
    bool row_struct_is_null = false;
    std::int32_t row_struct_ref = 0;
    std::uint32_t row_struct_ordinal = 0U;
};

/** Owned decoded fields for one DataTable row and its schema mapping. */
struct lu_data_table_row_values {
    struct Field {
        std::uint32_t schema_node_index = 0U;
        std::uint32_t tag_ordinal = 0U;
        libuasset::DecodedPropertyValue document;
    };
    std::vector<Field> fields;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-table-rows";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr const char* GRowStructPropertyName = "RowStruct";
constexpr std::uint32_t GMaxRows = 1U << 20;
constexpr std::uint64_t GRowNameBytes = 8U;
constexpr std::uint64_t GRowTerminatorBytes = 8U;
constexpr std::uint64_t GMinRowBytes = GRowNameBytes + GRowTerminatorBytes;
constexpr std::uint32_t GRequiredRowMatchFlags = LU_SCHEMA_MATCH_NAME | LU_SCHEMA_MATCH_TYPE |
                                                 LU_SCHEMA_MATCH_TYPE_TREE |
                                                 LU_SCHEMA_MATCH_ARRAY_INDEX;
constexpr std::size_t GMaxNestedStructValidationDepth = 64U;
constexpr const char* GStructPropertyTypeName = "StructProperty";

/** Returns true for object-reference value kinds accepted for RowStruct. */
bool is_row_struct_reference_kind(std::uint32_t kind) {
    return kind == LU_VALUE_OBJECT_REF || kind == LU_VALUE_CLASS_REF ||
           kind == LU_VALUE_INTERFACE_REF || kind == LU_VALUE_WEAK_OBJECT_REF ||
           kind == LU_VALUE_LAZY_OBJECT_REF;
}

/** Decodes the optional top-level RowStruct tagged object reference. */
lu_status decode_row_struct_property(const lu_package* package, const libuasset::Package& source,
                                     const lu_object_property_frame& frame,
                                     lu_tagged_property_list* list, lu_data_table_rows& out,
                                     lu_error* error) {
    const std::uint32_t count = lu_tagged_property_list_count(list);
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        lu_tagged_property_info info;
        std::memset(&info, 0, sizeof(info));
        if (lu_tagged_property_list_get(list, ordinal, &info, nullptr) != LU_OK) {
            continue;
        }
        const ValueResult<std::string> name =
            libuasset::resolve_name_ref(source, {info.name.index, info.name.number});
        if (!name || *name != GRowStructPropertyName) {
            continue;
        }
        lu_property_value* value = nullptr;
        const lu_status decoded =
            lu_package_decode_property_value(package, &frame.stream, ordinal, &value, error);
        if (decoded != LU_OK) {
            return decoded;
        }
        lu_value_node_info node;
        std::memset(&node, 0, sizeof(node));
        const lu_status node_status = lu_property_value_get_node(value, 0U, &node, error);
        if (node_status != LU_OK) {
            lu_property_value_release(value);
            return node_status;
        }
        const bool is_reference =
            is_row_struct_reference_kind(node.kind) && node.has_package_index != 0U;
        lu_property_value_release(value);
        if (!is_reference) {
            return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                "DataTable RowStruct property is not an object reference",
                                GSection);
        }
        out.has_row_struct = true;
        out.row_struct_is_null = node.package_index == 0;
        out.row_struct_ref = node.package_index;
        out.row_struct_ordinal = ordinal;
        return LU_OK;
    }
    return LU_OK;
}

/** Validates that rows belong to package and row_index addresses a decoded row. */
lu_status validate_row_request(const lu_package* package, const lu_data_table_rows* rows,
                               uint32_t row_index, lu_error* error) {
    if (rows->source_package != &package->package ||
        rows->export_index >= package->package.exports.entries().size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Row table does not belong to the supplied package", GSection);
    }
    if (row_index >= rows->rows.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Row index is outside the row table",
                            GSection);
    }
    return LU_OK;
}

/** Context for recursively validating nested tagged struct streams against resolved schemas. */
struct NestedValidationContext {
    /** Package handle supplying payload bytes, names and versions. */
    const lu_package* package = nullptr;
    /** Root RowStruct schema list. */
    const lu_schema_list* root_schema = nullptr;
    /** Resolution graph owning nested schemas and bindings. */
    const libuasset::StructSchemaResolution* resolution = nullptr;
    /** Local export index of the root RowStruct schema. */
    std::uint32_t root_export_index = 0U;
};

/** Finds the nested struct binding for one schema node index. */
const libuasset::NestedStructBinding*
find_nested_binding(const std::vector<libuasset::NestedStructBinding>& bindings,
                    std::uint32_t schema_node_index) {
    for (const libuasset::NestedStructBinding& binding : bindings) {
        if (binding.schema_node_index == schema_node_index) {
            return &binding;
        }
    }
    return nullptr;
}

/** Finds one resolved nested struct schema entry by its local export index. */
const libuasset::ResolvedNestedStructSchema*
find_nested_struct_schema(const libuasset::StructSchemaResolution& resolution,
                          std::uint32_t export_index) {
    for (const libuasset::ResolvedNestedStructSchema& entry : resolution.nested_structs) {
        if (entry.export_index == export_index) {
            return &entry;
        }
    }
    return nullptr;
}

/** Selects the schema view and bindings for one resolved nested target export. */
lu_status prepare_nested_target(const NestedValidationContext& context, std::uint32_t target_export,
                                lu_schema_list& owned_wrapper, const lu_schema_list*& out_schema,
                                const std::vector<libuasset::NestedStructBinding>*& out_bindings,
                                lu_error* error) {
    if (context.resolution == nullptr) {
        return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                            "Resolved schema context is required for nested struct validation",
                            GSection);
    }
    if (target_export == context.root_export_index) {
        if (context.root_schema == nullptr) {
            return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                                "Resolved root schema is required for nested struct validation",
                                GSection);
        }
        out_schema = context.root_schema;
        out_bindings = &context.resolution->nested_bindings;
        return LU_OK;
    }
    const libuasset::ResolvedNestedStructSchema* found =
        find_nested_struct_schema(*context.resolution, target_export);
    if (found == nullptr) {
        return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                            "Resolved RowStruct schema is missing a nested struct schema target",
                            GSection);
    }
    owned_wrapper.nodes = found->schema.nodes;
    out_schema = &owned_wrapper;
    out_bindings = &found->nested_bindings;
    return LU_OK;
}

/** Returns true when a nested StructProperty value is a tagged stream with a resolved schema. */
bool nested_struct_validation_applicable(const libuasset::TaggedPropertyTag& tag,
                                         const libuasset::DecodedValueNode* decoded_node) {
    if (tag.skipped_serialize || !tag.has_value_bytes ||
        tag.has_binary_or_native_serialize) {
        return false;
    }
    if (decoded_node == nullptr) {
        return true;
    }
    if ((decoded_node->flags & LU_VALUE_FLAG_BINARY_OR_NATIVE) != 0U) {
        return false;
    }
    return decoded_node->kind == LU_VALUE_STRUCT || decoded_node->kind == LU_VALUE_UNKNOWN;
}

/** Recursively matches and validates one nested tagged struct stream against its schema. */
lu_status validate_nested_tagged_stream(
    const NestedValidationContext& context, const lu_schema_list* schema,
    const std::vector<libuasset::NestedStructBinding>* bindings,
    const lu_tagged_stream_range& range,
    const std::vector<libuasset::DecodedValueNode>* decoded_nodes,
    std::uint32_t decoded_parent_index, std::size_t depth, lu_error* error) {
    if (depth > GMaxNestedStructValidationDepth) {
        return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                            "DataTable nested struct schema validation exceeds the depth limit",
                            GSection);
    }
    lu_schema_match_report* raw_report = nullptr;
    const lu_status match_status = lu_package_match_schema_properties(
        context.package, schema, &range, &raw_report, error);
    if (match_status != LU_OK) {
        return match_status;
    }
    std::unique_ptr<lu_schema_match_report, decltype(&lu_schema_match_report_release)> report(
        raw_report, lu_schema_match_report_release);

    const libuasset::ValueResult<libuasset::c_api_detail::ParsedTaggedExport> parsed =
        libuasset::c_api_detail::parse_tagged_export(context.package->package, range);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    const std::vector<libuasset::TaggedPropertyTag>& tags = parsed->stream.properties;
    if (tags.empty() || !tags.back().terminator) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Nested struct value stream has no None terminator", GSection);
    }
    const std::size_t property_count = tags.size() - 1U;
    if (lu_schema_match_report_tag_count(report.get()) != property_count) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "Nested struct schema match report is incomplete", GSection);
    }
    std::set<std::pair<std::uint32_t, std::int32_t>> seen_fields;
    std::uint32_t decoded_child = LU_VALUE_NO_INDEX;
    if (decoded_nodes != nullptr && decoded_parent_index < decoded_nodes->size()) {
        decoded_child = (*decoded_nodes)[decoded_parent_index].first_child;
    }
    for (std::size_t index = 0U; index < property_count; ++index) {
        lu_schema_match_tag_info match_info;
        std::memset(&match_info, 0, sizeof(match_info));
        const lu_status tag_status = lu_schema_match_report_get_tag(
            report.get(), static_cast<std::uint32_t>(index), &match_info, error);
        if (tag_status != LU_OK) {
            return tag_status;
        }
        if (match_info.schema_node_index == LU_SCHEMA_NO_INDEX ||
            (match_info.match_flags & GRequiredRowMatchFlags) != GRequiredRowMatchFlags ||
            match_info.schema_node_index >= schema->nodes.size()) {
            const std::string message = "Nested struct field at ordinal " +
                                        std::to_string(index) +
                                        " does not match the resolved nested schema";
            return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED, message.c_str(), GSection);
        }
        const std::int32_t effective_index =
            match_info.has_array_index ? match_info.array_index : 0;
        if (effective_index < 0 ||
            !seen_fields.emplace(match_info.schema_node_index, effective_index).second) {
            return tagged_error(
                error, LU_ERROR_SCHEMA_UNRESOLVED,
                "Nested struct has duplicate or invalid static-array field identity", GSection);
        }
        const lu_schema_node_info& schema_info =
            schema->nodes[match_info.schema_node_index].info;
        const libuasset::TaggedPropertyTag& tag = tags[index];
        const libuasset::DecodedValueNode* decoded_node = nullptr;
        std::uint32_t decoded_node_index = LU_VALUE_NO_INDEX;
        if (decoded_nodes != nullptr && decoded_child != LU_VALUE_NO_INDEX &&
            decoded_child < decoded_nodes->size()) {
            decoded_node_index = decoded_child;
            decoded_node = &(*decoded_nodes)[decoded_child];
        }
        if (schema_info.property_kind ==
                static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_STRUCT) &&
            tag.root_type_name == GStructPropertyTypeName) {
            if (nested_struct_validation_applicable(tag, decoded_node)) {
                if (bindings == nullptr) {
                    return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                                        "Nested struct schema bindings are unavailable", GSection);
                }
                const libuasset::NestedStructBinding* binding =
                    find_nested_binding(*bindings, match_info.schema_node_index);
                if (binding == nullptr) {
                    return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                                        "Nested StructProperty schema node has no binding",
                                        GSection);
                }
                lu_schema_list target_wrapper;
                const lu_schema_list* target_schema = nullptr;
                const std::vector<libuasset::NestedStructBinding>* target_bindings = nullptr;
                const lu_status target_status = prepare_nested_target(
                    context, binding->target_export_index, target_wrapper, target_schema,
                    target_bindings, error);
                if (target_status != LU_OK) {
                    return target_status;
                }
                if (tag.value_offset >
                    static_cast<std::uint64_t>(UINT64_MAX) - range.offset) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "Nested struct value range overflows its stream",
                                        GSection);
                }
                const lu_tagged_stream_range nested_range{
                    range.offset + tag.value_offset, tag.value_size, range.export_index, 0U};
                const lu_status nested_status = validate_nested_tagged_stream(
                    context, target_schema, target_bindings, nested_range, decoded_nodes,
                    decoded_node_index, depth + 1U, error);
                if (nested_status != LU_OK) {
                    return nested_status;
                }
            }
        }
        if (decoded_nodes != nullptr && decoded_child != LU_VALUE_NO_INDEX &&
            decoded_child < decoded_nodes->size()) {
            decoded_child = (*decoded_nodes)[decoded_child].next_sibling;
        } else {
            decoded_child = LU_VALUE_NO_INDEX;
        }
    }
    return LU_OK;
}

/** Decodes one validated row using an already-resolved schema list. */
lu_status decode_row_values_with_schema(const lu_package* package, const lu_data_table_rows* rows,
                                        uint32_t row_index, const lu_schema_list* row_struct_schema,
                                        const libuasset::StructSchemaResolution* resolved,
                                        lu_data_table_row_values** out_values, lu_error* error) {
    const libuasset::Package& source = package->package;
    std::span<const std::uint8_t> payload;
    if (!source.get_export_payload(rows->export_index, payload)) {
        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE, "Export payload is unavailable",
                            GSection);
    }
    const lu_data_table_rows::Row& row = rows->rows[row_index];
    if (row.stream_offset > payload.size() ||
        row.stream_length > payload.size() - row.stream_offset) {
        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                            "DataTable row stream exceeds export payload", GSection);
    }
    const lu_tagged_stream_range range{row.stream_offset, row.stream_length, rows->export_index,
                                       0U};
    lu_schema_match_report* raw_report = nullptr;
    const lu_status match_status =
        lu_package_match_schema_properties(package, row_struct_schema, &range, &raw_report, error);
    if (match_status != LU_OK) {
        return match_status;
    }
    std::unique_ptr<lu_schema_match_report, decltype(&lu_schema_match_report_release)> report(
        raw_report, lu_schema_match_report_release);

    const ValueResult<libuasset::c_api_detail::ParsedTaggedExport> parsed =
        libuasset::c_api_detail::parse_tagged_export(source, range);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    const std::vector<libuasset::TaggedPropertyTag>& tags = parsed->stream.properties;
    if (tags.empty() || !tags.back().terminator) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "DataTable row stream has no None terminator", GSection);
    }
    const std::size_t property_count = tags.size() - 1U;
    if (lu_schema_match_report_tag_count(report.get()) != property_count) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "DataTable row schema match report is incomplete", GSection);
    }
    std::vector<std::uint32_t> schema_nodes(property_count, 0U);
    std::set<std::pair<std::uint32_t, std::int32_t>> seen_fields;
    for (std::size_t index = 0U; index < property_count; ++index) {
        lu_schema_match_tag_info match_info;
        std::memset(&match_info, 0, sizeof(match_info));
        const lu_status tag_status = lu_schema_match_report_get_tag(
            report.get(), static_cast<std::uint32_t>(index), &match_info, error);
        if (tag_status != LU_OK) {
            return tag_status;
        }
        if (match_info.schema_node_index == LU_SCHEMA_NO_INDEX ||
            match_info.schema_node_index >= row_struct_schema->nodes.size() ||
            (match_info.match_flags & GRequiredRowMatchFlags) != GRequiredRowMatchFlags) {
            const std::string message = "DataTable row field at ordinal " + std::to_string(index) +
                                        " does not match the supplied RowStruct schema";
            return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED, message.c_str(), GSection);
        }
        const std::int32_t effective_index =
            match_info.has_array_index ? match_info.array_index : 0;
        if (effective_index < 0 ||
            !seen_fields.emplace(match_info.schema_node_index, effective_index).second) {
            return tagged_error(
                error, LU_ERROR_SCHEMA_UNRESOLVED,
                "DataTable row has duplicate or invalid static-array field identity", GSection);
        }
        schema_nodes[index] = match_info.schema_node_index;
    }
    const std::span<const std::uint8_t> row_bytes = payload.subspan(
        static_cast<std::size_t>(row.stream_offset), static_cast<std::size_t>(row.stream_length));
    std::unique_ptr<lu_data_table_row_values> values = std::make_unique<lu_data_table_row_values>();
    values->fields.reserve(property_count);
    for (std::size_t index = 0U; index < property_count; ++index) {
        const libuasset::TaggedPropertyTag& tag = tags[index];
        std::span<const std::uint8_t> value_bytes;
        if (tag.has_value_bytes) {
            if (tag.value_offset > row_bytes.size() ||
                tag.value_size > row_bytes.size() - tag.value_offset) {
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "DataTable row field value exceeds its stream", GSection);
            }
            value_bytes = row_bytes.subspan(static_cast<std::size_t>(tag.value_offset),
                                            static_cast<std::size_t>(tag.value_size));
        }
        ValueResult<libuasset::DecodedPropertyValue> decoded =
            libuasset::decode_tagged_property_value(source, tag, value_bytes, source.limits);
        if (!decoded) {
            return set_error(error, decoded.error());
        }
        lu_data_table_row_values::Field field;
        field.schema_node_index = schema_nodes[index];
        field.tag_ordinal = static_cast<std::uint32_t>(index);
        field.document = std::move(*decoded);
        values->fields.push_back(std::move(field));
    }
    if (resolved != nullptr) {
        NestedValidationContext context;
        context.package = package;
        context.root_schema = row_struct_schema;
        context.resolution = resolved;
        context.root_export_index = resolved->export_index;
        for (std::size_t index = 0U; index < property_count; ++index) {
            const std::uint32_t schema_node = schema_nodes[index];
            if (schema_node >= row_struct_schema->nodes.size()) {
                return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                                    "Resolved RowStruct field schema node is out of range",
                                    GSection);
            }
            const lu_schema_node_info& schema_info = row_struct_schema->nodes[schema_node].info;
            const libuasset::TaggedPropertyTag& tag = tags[index];
            if (schema_info.property_kind !=
                    static_cast<std::uint32_t>(LU_SCHEMA_PROPERTY_STRUCT) ||
                tag.root_type_name != GStructPropertyTypeName) {
                continue;
            }
            const libuasset::DecodedPropertyValue& document = values->fields[index].document;
            if (document.nodes.empty()) {
                continue;
            }
            const libuasset::DecodedValueNode* root_node = &document.nodes[0];
            if (!nested_struct_validation_applicable(tag, root_node)) {
                continue;
            }
            const libuasset::NestedStructBinding* binding =
                find_nested_binding(resolved->nested_bindings, schema_node);
            if (binding == nullptr) {
                return tagged_error(
                    error, LU_ERROR_SCHEMA_UNRESOLVED,
                    "Resolved RowStruct StructProperty has no nested schema binding", GSection);
            }
            lu_schema_list target_wrapper;
            const lu_schema_list* target_schema = nullptr;
            const std::vector<libuasset::NestedStructBinding>* target_bindings = nullptr;
            const lu_status target_status = prepare_nested_target(
                context, binding->target_export_index, target_wrapper, target_schema,
                target_bindings, error);
            if (target_status != LU_OK) {
                return target_status;
            }
            if (tag.value_offset > static_cast<std::uint64_t>(UINT64_MAX) - range.offset) {
                return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                    "Nested struct value range overflows its stream", GSection);
            }
            const lu_tagged_stream_range nested_range{
                range.offset + tag.value_offset, tag.value_size, range.export_index, 0U};
            const lu_status nested_status = validate_nested_tagged_stream(
                context, target_schema, target_bindings, nested_range, &document.nodes, 0U, 1U,
                error);
            if (nested_status != LU_OK) {
                return nested_status;
            }
        }
    }
    *out_values = values.release();
    return LU_OK;
}

} // namespace

lu_status lu_package_decode_data_table_rows(const lu_package* package, uint32_t export_index,
                                            lu_data_table_rows** out_rows, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_rows == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            const libuasset::Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GDataTableClassPath) {
                return tagged_error(error, LU_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.DataTable", GSection);
            }
            lu_object_property_frame frame;
            std::memset(&frame, 0, sizeof(frame));
            lu_tagged_property_list* list = nullptr;
            const lu_status discovery = lu_package_read_export_properties(
                const_cast<lu_package*>(package), export_index, &frame, &list, error);
            if (discovery != LU_OK) {
                return discovery;
            }
            lu_data_table_rows decoded;
            decoded.source_package = &source;
            decoded.export_index = export_index;
            const lu_status struct_status =
                decode_row_struct_property(package, source, frame, list, decoded, error);
            lu_tagged_property_list_release(list);
            if (struct_status != LU_OK) {
                return struct_status;
            }
            std::span<const std::uint8_t> payload;
            if (!source.get_export_payload(export_index, payload)) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Export payload is unavailable", GSection);
            }
            if (frame.native_tail_offset > payload.size() ||
                payload.size() - frame.native_tail_offset < 4U) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable Data section header is truncated", GSection);
            }
            libuasset::BinaryReader reader(payload, source.byte_swapped);
            libuasset::Status seek = reader.seek(frame.native_tail_offset);
            std::int32_t num_rows = 0;
            const libuasset::Status row_count_status = reader.read_i32(num_rows);
            const std::uint64_t configured_rows =
                libuasset::effective_max_entries(source.limits, static_cast<std::size_t>(GMaxRows));
            if (!seek || !row_count_status || num_rows < 0 ||
                static_cast<std::uint64_t>(num_rows) > configured_rows) {
                return set_error(error, libuasset::bounded_limit_error(
                                            libuasset::ErrorCategory::malformed_structure,
                                            "DataTable NumRows is invalid or truncated", GSection,
                                            "data_table.num_rows", configured_rows));
            }
            const std::uint64_t minimum_row_bytes =
                static_cast<std::uint64_t>(num_rows) * GMinRowBytes;
            if (minimum_row_bytes > reader.remaining()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable row array is truncated", GSection);
            }
            const libuasset::VersionView versions(source.summary.versions,
                                                  source.summary.custom_versions);
            decoded.rows.reserve(static_cast<std::size_t>(num_rows));
            std::size_t offset = static_cast<std::size_t>(reader.position());
            for (std::int32_t index = 0; index < num_rows; ++index) {
                if (payload.size() - offset < 8U) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "DataTable row name is truncated", GSection);
                }
                libuasset::BinaryReader name_reader(payload.subspan(offset, 8U),
                                                    source.byte_swapped);
                libuasset::NameRef row_name;
                if (!name_reader.read_name_ref(row_name)) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "DataTable row name is truncated", GSection);
                }
                const libuasset::Status name_status =
                    source.names.validate_reference(row_name, source.limits);
                if (!name_status) {
                    return set_error(error, name_status.error());
                }
                offset += 8U;
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> stream =
                    libuasset::parse_tagged_property_stream(
                        payload.subspan(offset), false, versions, source.names, source.limits,
                        diagnostics, source.byte_swapped, false);
                if (!stream) {
                    return set_error(error, stream.error());
                }
                if (stream->consumed_size == 0U ||
                    stream->consumed_size > payload.size() - offset) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "DataTable row tagged stream has invalid extent", GSection);
                }
                lu_data_table_rows::Row row;
                row.name = row_name;
                row.stream_offset = static_cast<std::uint64_t>(offset);
                row.stream_length = stream->consumed_size;
                decoded.rows.push_back(row);
                offset += static_cast<std::size_t>(stream->consumed_size);
            }
            if (offset != payload.size()) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable has trailing bytes after the last row", GSection);
            }
            lu_data_table_rows* handle = new lu_data_table_rows(std::move(decoded));
            *out_rows = handle;
            return LU_OK;
        },
        GSection, "Unexpected DataTable rows decode failure");
}

lu_status
lu_package_decode_data_table_row_values(const lu_package* package, const lu_data_table_rows* rows,
                                        uint32_t row_index, const lu_schema_list* row_struct_schema,
                                        lu_data_table_row_values** out_values, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || rows == nullptr || row_struct_schema == nullptr ||
                out_values == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, rows, row schema and output are required", GSection);
            }
            const lu_status request = validate_row_request(package, rows, row_index, error);
            if (request != LU_OK) {
                return request;
            }
            return decode_row_values_with_schema(package, rows, row_index, row_struct_schema,
                                                 nullptr, out_values, error);
        },
        GSection, "Unexpected DataTable row value decode failure");
}

lu_status lu_package_decode_data_table_row_values_resolved(const lu_package* package,
                                                           const lu_data_table_rows* rows,
                                                           uint32_t row_index,
                                                           lu_data_table_row_values** out_values,
                                                           lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || rows == nullptr || out_values == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package, rows and output are required", GSection);
            }
            const lu_status request = validate_row_request(package, rows, row_index, error);
            if (request != LU_OK) {
                return request;
            }
            if (!rows->has_row_struct) {
                return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                                    "DataTable has no RowStruct property", GSection);
            }
            if (rows->row_struct_is_null) {
                return tagged_error(error, LU_ERROR_SCHEMA_UNRESOLVED,
                                    "DataTable RowStruct reference is null", GSection);
            }
            libuasset::StructSchemaResolution resolution =
                libuasset::resolve_local_script_struct_schema(package->package,
                                                              rows->row_struct_ref);
            if (resolution.status != libuasset::StructSchemaResolutionStatus::resolved) {
                return set_error(error, resolution.error);
            }
            lu_schema_list local_schema;
            local_schema.nodes = std::move(resolution.schema.nodes);
            return decode_row_values_with_schema(package, rows, row_index, &local_schema,
                                                 &resolution, out_values, error);
        },
        GSection, "Unexpected DataTable resolved row value decode failure");
}

uint32_t lu_data_table_row_values_count(const lu_data_table_row_values* values) {
    if (values == nullptr || values->fields.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(values->fields.size());
}

lu_status lu_data_table_row_values_get(const lu_data_table_row_values* values, uint32_t index,
                                       uint32_t* out_schema_node_index, uint32_t* out_tag_ordinal,
                                       lu_property_value** out_value, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (values == nullptr || out_schema_node_index == nullptr ||
                out_tag_ordinal == nullptr || out_value == nullptr ||
                index >= values->fields.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Row values, field index and outputs are required", GSection);
            }
            const lu_data_table_row_values::Field& field = values->fields[index];
            std::unique_ptr<lu_property_value> result = std::make_unique<lu_property_value>();
            result->document = field.document;
            *out_schema_node_index = field.schema_node_index;
            *out_tag_ordinal = field.tag_ordinal;
            *out_value = result.release();
            return LU_OK;
        },
        GSection, "Unexpected DataTable row field read failure");
}

void lu_data_table_row_values_release(lu_data_table_row_values* values) {
    delete values;
}

uint32_t lu_data_table_rows_count(const lu_data_table_rows* rows) {
    return rows == nullptr ? 0U : static_cast<uint32_t>(rows->rows.size());
}

lu_status lu_data_table_rows_get(const lu_data_table_rows* rows, uint32_t index,
                                 lu_name_ref* out_name, uint64_t* out_stream_offset,
                                 uint64_t* out_stream_length, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (rows == nullptr || out_name == nullptr || out_stream_offset == nullptr ||
                out_stream_length == nullptr || index >= rows->rows.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Rows, index and outputs are required", GSection);
            }
            const lu_data_table_rows::Row& row = rows->rows[index];
            out_name->index = row.name.index;
            out_name->number = row.name.number;
            *out_stream_offset = row.stream_offset;
            *out_stream_length = row.stream_length;
            return LU_OK;
        },
        GSection, "Unexpected DataTable row read failure");
}

lu_status lu_data_table_rows_get_row_struct(const lu_data_table_rows* rows,
                                            lu_data_table_row_struct_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (rows == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Rows and output are required", GSection);
            }
            lu_data_table_row_struct_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.has_property = rows->has_row_struct ? 1U : 0U;
            result.is_null = rows->row_struct_is_null ? 1U : 0U;
            result.package_index = rows->row_struct_is_null ? 0 : rows->row_struct_ref;
            result.property_ordinal = rows->row_struct_ordinal;
            *out = result;
            return LU_OK;
        },
        GSection, "Unexpected DataTable row struct read failure");
}

void lu_data_table_rows_release(lu_data_table_rows* rows) {
    delete rows;
}
