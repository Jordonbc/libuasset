// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/package/name_types.h>

#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/advanced/schema/c_api_schema_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/data_table_rows.h"
#include "schema/external_schema_context.h"
#include "schema/schema_array_match.h"
#include "schema/struct_schema_resolution.h"

struct uasset_data_table_rows {
    libuasset::DataTableRowsData data;
    const libuasset::Package* source_package = nullptr;
    std::uint32_t export_index = 0U;
};

/** Owned decoded fields for one DataTable row and its schema mapping. */
struct uasset_data_table_row_values {
    std::vector<libuasset::DataTableRowField> fields;
};

namespace {

using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-table-rows";

/** Maps a public failure status back to its internal error category. */
libuasset::ErrorCategory category_from_status(uasset_status status) noexcept {
    switch (status) {
    case UASSET_ERROR_INVALID_ARGUMENT:
        return libuasset::ErrorCategory::invalid_argument;
    case UASSET_ERROR_IO:
        return libuasset::ErrorCategory::io_error;
    case UASSET_ERROR_UNSUPPORTED_VERSION:
        return libuasset::ErrorCategory::unsupported_version;
    case UASSET_ERROR_UNSUPPORTED_COOKED:
        return libuasset::ErrorCategory::unsupported_cooked;
    case UASSET_ERROR_UNSUPPORTED_SEGMENT:
        return libuasset::ErrorCategory::unsupported_segment;
    case UASSET_ERROR_UNSUPPORTED_UNVERSIONED:
        return libuasset::ErrorCategory::unsupported_unversioned;
    case UASSET_ERROR_UNSUPPORTED_CONTAINER:
        return libuasset::ErrorCategory::unsupported_container;
    case UASSET_ERROR_UNSUPPORTED_TEXT_FORMAT:
        return libuasset::ErrorCategory::unsupported_text_format;
    case UASSET_ERROR_UNSUPPORTED_COMPRESSION:
        return libuasset::ErrorCategory::unsupported_compression;
    case UASSET_ERROR_MALFORMED_STRUCTURE:
        return libuasset::ErrorCategory::malformed_structure;
    case UASSET_ERROR_MALFORMED_PROPERTY:
        return libuasset::ErrorCategory::malformed_property;
    case UASSET_ERROR_SCHEMA_UNRESOLVED:
        return libuasset::ErrorCategory::schema_unresolved;
    case UASSET_ERROR_HASH_MISMATCH:
        return libuasset::ErrorCategory::hash_mismatch;
    case UASSET_ERROR_PRESERVATION:
        return libuasset::ErrorCategory::preservation;
    case UASSET_ERROR_UNSUPPORTED_OPERATION:
        return libuasset::ErrorCategory::unsupported_operation;
    default:
        return libuasset::ErrorCategory::internal_error;
    }
}

/** Converts one public error snapshot back into an internal error. */
libuasset::Error error_from_public(uasset_status status, const uasset_error& source) {
    libuasset::Error error;
    error.category = category_from_status(status);
    error.message = source.message;
    error.section = source.section;
    if (source.has_offset != 0U) {
        error.offset = source.offset;
        error.has_offset = true;
    }
    error.path = source.path;
    error.limit = source.limit;
    error.no_output = source.no_output != 0U;
    return error;
}

/** Translates public schema match flags into private row-service match bits. */
std::uint32_t translate_match_flags(std::uint32_t public_flags) noexcept {
    std::uint32_t flags = 0U;
    if ((public_flags & UASSET_SCHEMA_MATCH_NAME) != 0U) {
        flags |= libuasset::GDataTableSchemaMatchName;
    }
    if ((public_flags & UASSET_SCHEMA_MATCH_TYPE) != 0U) {
        flags |= libuasset::GDataTableSchemaMatchType;
    }
    if ((public_flags & UASSET_SCHEMA_MATCH_ARRAY_INDEX) != 0U) {
        flags |= libuasset::GSchemaArrayIndexMatchFlag;
    }
    if ((public_flags & UASSET_SCHEMA_MATCH_TYPE_TREE) != 0U) {
        flags |= libuasset::GDataTableSchemaMatchTypeTree;
    }
    return flags;
}

/** Bridges the shared schema matcher into the private row service's neutral result. */
libuasset::Status
match_data_table_schema(void* context, const libuasset::Package& payload_package,
                        libuasset::schema_detail::SchemaNodeView schema,
                        const std::vector<const libuasset::Package*>* schema_node_packages,
                        libuasset::PropertyStreamRange range,
                        std::vector<libuasset::DataTableSchemaMatch>& out_matches) {
    const uasset_package* package = static_cast<const uasset_package*>(context);
    if (package == nullptr || &package->package != &payload_package) {
        return std::unexpected(libuasset::make_error(
            libuasset::ErrorCategory::invalid_argument,
            "Data table schema matcher package does not match payload", GSection));
    }
    const uasset_tagged_stream_range public_range{range.offset, range.length, range.export_index,
                                                  range.class_stream};
    uasset_schema_match_report* raw_report = nullptr;
    uasset_error match_error{};
    const uasset_status status =
        libuasset::c_api_detail::match_schema_properties_with_schema_packages(
            package, schema, schema_node_packages, &public_range, nullptr, 0U, &raw_report,
            &match_error);
    if (status != UASSET_OK) {
        return std::unexpected(error_from_public(status, match_error));
    }
    std::unique_ptr<uasset_schema_match_report, decltype(&uasset_schema_match_report_release)>
        report(raw_report, uasset_schema_match_report_release);
    const std::uint32_t count = uasset_schema_match_report_tag_count(report.get());
    out_matches.assign(count, libuasset::DataTableSchemaMatch{});
    for (std::uint32_t ordinal = 0U; ordinal < count; ++ordinal) {
        uasset_schema_match_tag_info info;
        std::memset(&info, 0, sizeof(info));
        const uasset_status tag_status =
            uasset_schema_match_report_get_tag(report.get(), ordinal, &info, &match_error);
        if (tag_status != UASSET_OK) {
            return std::unexpected(error_from_public(tag_status, match_error));
        }
        libuasset::DataTableSchemaMatch& match = out_matches[ordinal];
        match.schema_node_index = info.schema_node_index;
        match.match_flags = translate_match_flags(info.match_flags);
        match.array_index = info.array_index;
        match.has_array_index = info.has_array_index != 0U;
    }
    return {};
}

/** Validates that rows belong to package and row_index addresses a decoded row. */
uasset_status validate_row_request(const uasset_package* package,
                                   const uasset_data_table_rows* rows, uint32_t row_index,
                                   uasset_error* error) {
    if (rows->source_package != &package->package ||
        rows->export_index >= package->package.exports.entries().size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Row table does not belong to the supplied package", GSection);
    }
    if (row_index >= rows->data.rows.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Row index is outside the row table", GSection);
    }
    return UASSET_OK;
}

/** Decodes one validated row using an already-resolved schema list. */
uasset_status
decode_row_values_with_schema(const uasset_package* package, const uasset_data_table_rows* rows,
                              uint32_t row_index,
                              std::span<const libuasset::SchemaNodeRecord> schema_nodes,
                              const libuasset::StructSchemaResolution* resolved,
                              uasset_data_table_row_values** out_values, uasset_error* error) {
    libuasset::ValueResult<std::vector<libuasset::DataTableRowField>> decoded =
        libuasset::decode_data_table_row_fields(package->package, rows->data, row_index,
                                                schema_nodes, resolved, &match_data_table_schema,
                                                const_cast<uasset_package*>(package));
    if (!decoded) {
        return set_error(error, decoded.error());
    }
    std::unique_ptr<uasset_data_table_row_values> values =
        std::make_unique<uasset_data_table_row_values>();
    values->fields = std::move(*decoded);
    *out_values = values.release();
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_decode_data_table_rows(const uasset_package* package,
                                                    uint32_t export_index,
                                                    uasset_data_table_rows** out_rows,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_rows == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and output are required", GSection);
            }
            libuasset::ValueResult<libuasset::DataTableRowsData> decoded =
                libuasset::decode_data_table_rows(package->package, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            std::unique_ptr<uasset_data_table_rows> handle =
                std::make_unique<uasset_data_table_rows>();
            handle->data = std::move(*decoded);
            handle->source_package = &package->package;
            handle->export_index = export_index;
            *out_rows = handle.release();
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable rows decode failure");
}

uasset_status uasset_package_decode_data_table_row_values(
    const uasset_package* package, const uasset_data_table_rows* rows, uint32_t row_index,
    const uasset_schema_list* row_struct_schema, uasset_data_table_row_values** out_values,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || rows == nullptr || row_struct_schema == nullptr ||
                out_values == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, rows, row schema and output are required", GSection);
            }
            const uasset_status request = validate_row_request(package, rows, row_index, error);
            if (request != UASSET_OK) {
                return request;
            }
            return decode_row_values_with_schema(package, rows, row_index, row_struct_schema->nodes,
                                                 nullptr, out_values, error);
        },
        GSection, "Unexpected DataTable row value decode failure");
}

uasset_status uasset_package_decode_data_table_row_values_resolved(
    const uasset_package* package, const uasset_data_table_rows* rows, uint32_t row_index,
    uasset_data_table_row_values** out_values, uasset_error* error) {
    return uasset_package_decode_data_table_row_values_resolved_with_context(
        package, rows, row_index, nullptr, out_values, error);
}

uasset_status uasset_package_decode_data_table_row_values_resolved_with_context(
    const uasset_package* package, const uasset_data_table_rows* rows, uint32_t row_index,
    uasset_external_schema_context* context, uasset_data_table_row_values** out_values,
    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || rows == nullptr || out_values == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package, rows and output are required", GSection);
            }
            const uasset_status request = validate_row_request(package, rows, row_index, error);
            if (request != UASSET_OK) {
                return request;
            }
            if (!rows->data.has_row_struct) {
                return tagged_error(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                    "DataTable has no RowStruct property", GSection);
            }
            if (rows->data.row_struct_is_null) {
                return tagged_error(error, UASSET_ERROR_SCHEMA_UNRESOLVED,
                                    "DataTable RowStruct reference is null", GSection);
            }
            libuasset::StructSchemaResolution local_resolution;
            std::shared_ptr<const libuasset::StructSchemaResolution> cached_resolution;
            const libuasset::StructSchemaResolution* resolution = nullptr;
            if (context == nullptr) {
                local_resolution = libuasset::resolve_local_script_struct_schema(
                    package->package, rows->data.row_struct_ref);
                resolution = &local_resolution;
            } else {
                cached_resolution = libuasset::external_schema_detail::resolve_or_cache(
                    *context, package->package, rows->data.row_struct_ref);
                resolution = cached_resolution.get();
            }
            if (resolution->status != libuasset::StructSchemaResolutionStatus::resolved) {
                return set_error(error, resolution->error);
            }
            return decode_row_values_with_schema(package, rows, row_index, resolution->schema.nodes,
                                                 resolution, out_values, error);
        },
        GSection, "Unexpected DataTable resolved row value decode failure");
}

uint32_t uasset_data_table_row_values_count(const uasset_data_table_row_values* values) {
    if (values == nullptr || values->fields.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(values->fields.size());
}

uasset_status uasset_data_table_row_values_get(const uasset_data_table_row_values* values,
                                               uint32_t index, uint32_t* out_schema_node_index,
                                               uint32_t* out_tag_ordinal,
                                               uasset_property_value** out_value,
                                               uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (values == nullptr || out_schema_node_index == nullptr ||
                out_tag_ordinal == nullptr || out_value == nullptr ||
                index >= values->fields.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Row values, field index and outputs are required", GSection);
            }
            const libuasset::DataTableRowField& field = values->fields[index];
            std::unique_ptr<uasset_property_value> result =
                std::make_unique<uasset_property_value>();
            result->document = field.document;
            *out_schema_node_index = field.schema_node_index;
            *out_tag_ordinal = field.tag_ordinal;
            *out_value = result.release();
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable row field read failure");
}

void uasset_data_table_row_values_release(uasset_data_table_row_values* values) {
    delete values;
}

uint32_t uasset_data_table_rows_count(const uasset_data_table_rows* rows) {
    return rows == nullptr ? 0U : static_cast<uint32_t>(rows->data.rows.size());
}

uasset_status uasset_data_table_rows_get(const uasset_data_table_rows* rows, uint32_t index,
                                         uasset_name_ref* out_name, uint64_t* out_stream_offset,
                                         uint64_t* out_stream_length, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (rows == nullptr || out_name == nullptr || out_stream_offset == nullptr ||
                out_stream_length == nullptr || index >= rows->data.rows.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Rows, index and outputs are required", GSection);
            }
            const libuasset::DataTableRowRange& row = rows->data.rows[index];
            out_name->index = row.name.index;
            out_name->number = row.name.number;
            *out_stream_offset = row.stream_offset;
            *out_stream_length = row.stream_length;
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable row read failure");
}

uasset_status uasset_data_table_rows_get_row_struct(const uasset_data_table_rows* rows,
                                                    uasset_data_table_row_struct_info* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (rows == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Rows and output are required", GSection);
            }
            uasset_data_table_row_struct_info result;
            std::memset(&result, 0, sizeof(result));
            result.struct_size = sizeof(result);
            result.has_property = rows->data.has_row_struct ? 1U : 0U;
            result.is_null = rows->data.row_struct_is_null ? 1U : 0U;
            result.package_index = rows->data.row_struct_is_null ? 0 : rows->data.row_struct_ref;
            result.property_ordinal = rows->data.row_struct_ordinal;
            *out = result;
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable row struct read failure");
}

void uasset_data_table_rows_release(uasset_data_table_rows* rows) {
    delete rows;
}
