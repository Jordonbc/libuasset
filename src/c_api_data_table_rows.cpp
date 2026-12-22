#include <libuasset/libuasset_asset_types.h>

#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "binary_io.h"
#include "c_api_internal.h"
#include "c_api_tagged_internal.h"
#include "libuasset/libuasset_object_properties.h"
#include "package.h"
#include "properties.h"
#include "versioning.h"

struct lu_data_table_rows {
    struct Row {
        libuasset::NameRef name;
        std::uint64_t stream_offset = 0U;
        std::uint64_t stream_length = 0U;
    };
    std::vector<Row> rows;
};

namespace {

using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-table-rows";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr std::uint32_t GMaxRows = 1U << 20;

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
            lu_tagged_property_list_release(list);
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
            if (!seek || !row_count_status || num_rows < 0 ||
                static_cast<std::uint32_t>(num_rows) > GMaxRows) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "DataTable NumRows is invalid or truncated", GSection);
            }
            const libuasset::VersionView versions(source.summary.versions,
                                                  source.summary.custom_versions);
            lu_data_table_rows decoded;
            decoded.rows.reserve(static_cast<std::size_t>(num_rows));
            std::size_t offset = static_cast<std::size_t>(reader.position());
            for (std::int32_t index = 0; index < num_rows; ++index) {
                if (payload.size() - offset < 8U) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "DataTable row name is truncated", GSection);
                }
                libuasset::BinaryReader name_reader(
                    payload.subspan(offset, 8U), source.byte_swapped);
                libuasset::NameRef row_name;
                if (!name_reader.read_name_ref(row_name)) {
                    return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                        "DataTable row name is truncated", GSection);
                }
                const libuasset::Status name_status =
                    source.names.validate_reference(row_name, libuasset::ParseLimits{});
                if (!name_status) {
                    return set_error(error, name_status.error());
                }
                offset += 8U;
                libuasset::Diagnostics diagnostics;
                ValueResult<libuasset::TaggedPropertyStream> stream =
                    libuasset::parse_tagged_property_stream(
                        payload.subspan(offset), false, versions, source.names,
                        libuasset::ParseLimits{}, diagnostics, source.byte_swapped, false);
                if (!stream) {
                    return set_error(error, stream.error());
                }
                if (stream->consumed_size == 0U ||
                    stream->consumed_size > payload.size() - offset) {
                    return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                                        "DataTable row tagged stream has invalid extent",
                                        GSection);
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

void lu_data_table_rows_release(lu_data_table_rows* rows) {
    delete rows;
}
