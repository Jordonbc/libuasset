// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "core/error.h"
#include "format/binary_types.h"
#include "property/properties.h"
#include "property/property_values.h"
#include "property/typed_property_access.h"
#include "schema/schema_list.h"
#include "schema/schema_node_view.h"
#include "schema/struct_schema_resolution.h"

namespace libuasset {

struct Package;

/** Decoded DataTable custom Data section header. */
struct DataTableHeaderData {
    /** Stored NumRows value. */
    std::int32_t num_rows = 0;
    /** Export payload offset of the custom Data section. */
    std::uint64_t data_offset = 0U;
    /** Byte length of the custom Data section. */
    std::uint64_t data_size = 0U;
};

/** One decoded DataTable row name and its exact tagged stream extent. */
struct DataTableRowRange {
    /** Row name FName reference validated against the package name table. */
    NameRef name;
    /** Offset of the row tagged stream inside the export payload. */
    std::uint64_t stream_offset = 0U;
    /** Byte length of the row tagged stream including its None terminator. */
    std::uint64_t stream_length = 0U;
};

/** One encoded DataTable row name and tagged stream for Data section framing. */
struct DataTableEncodedRow {
    /** Row name FName reference already validated against the package name table. */
    NameRef name;
    /** Exact encoded tagged stream bytes including its None terminator. */
    std::span<const std::uint8_t> stream;
};

/** Decoded DataTable rows plus the optional top-level RowStruct reference. */
struct DataTableRowsData {
    /** Export index whose payload contains the decoded rows. */
    std::uint32_t export_index = 0U;
    /** Row ranges in stored order. */
    std::vector<DataTableRowRange> rows;
    /** Nonzero when a top-level RowStruct property was present. */
    bool has_row_struct = false;
    /** True when the RowStruct reference package index was zero. */
    bool row_struct_is_null = false;
    /** Raw RowStruct package index, zero when null or absent. */
    std::int32_t row_struct_ref = 0;
    /** Tagged stream ordinal of the RowStruct property. */
    std::uint32_t row_struct_ordinal = 0U;
};

/** One decoded row field and its resolved top-level schema node index. */
struct DataTableRowField {
    /** Matching top-level schema node index in the RowStruct schema list. */
    std::uint32_t schema_node_index = 0U;
    /** Stored row tag ordinal. */
    std::uint32_t tag_ordinal = 0U;
    /** Decoded value document for the stored field. */
    DecodedPropertyValue document;
};

/** Private DataTable schema match bits; the adapter translates public C ABI flags. */
inline constexpr std::uint32_t GDataTableSchemaMatchName = 1U << 0;
inline constexpr std::uint32_t GDataTableSchemaMatchType = 1U << 1;
inline constexpr std::uint32_t GDataTableSchemaMatchTypeTree = 1U << 3;

/** One matched schema tag record passed from the adapter schema matcher. */
struct DataTableSchemaMatch {
    /** Matching top-level schema node index, or GSchemaNoIndex. */
    std::uint32_t schema_node_index = GSchemaNoIndex;
    /** Required match criteria bitmask. */
    std::uint32_t match_flags = 0U;
    /** Effective stored or default static ArrayIndex. */
    std::int32_t array_index = 0;
    /** True when the tag stored an ArrayIndex field. */
    bool has_array_index = false;
};

/** Adapter-supplied matcher bridging a tagged stream to the shared schema matcher. */
using DataTableSchemaMatcher = Status (*)(void* context, const Package& payload_package,
                                          schema_detail::SchemaNodeView schema,
                                          const std::vector<const Package*>* schema_node_packages,
                                          PropertyStreamRange range,
                                          std::vector<DataTableSchemaMatch>& out_matches);

/** Decodes a UDataTable custom Data section header. */
ValueResult<DataTableHeaderData> decode_data_table_header(const Package& package,
                                                          std::uint32_t export_index,
                                                          const char* section = "data-table-rows");

/** Encodes NumRows plus each row's FName and tagged stream in package byte order. */
ValueResult<std::vector<std::uint8_t>>
encode_data_table_rows(bool byte_swapped, std::span<const DataTableEncodedRow> rows,
                       const char* section = "data-table-rows");

/** Decodes a UDataTable export's RowStruct reference and tagged row framing. */
ValueResult<DataTableRowsData> decode_data_table_rows(const Package& package,
                                                      std::uint32_t export_index);

/**
 * Decodes one validated row stream against a schema and an optional resolution graph.
 *
 * schema_nodes are the top-level RowStruct schema nodes. resolution may be null for
 * caller-supplied schemas, in which case nested struct validation is skipped exactly as
 * before. Every stored tag must match a top-level schema field.
 */
ValueResult<std::vector<DataTableRowField>> decode_data_table_row_fields(
    const Package& package, const DataTableRowsData& rows, std::uint32_t row_index,
    std::span<const SchemaNodeRecord> schema_nodes, const StructSchemaResolution* resolution,
    DataTableSchemaMatcher matcher, void* matcher_context);

} // namespace libuasset
