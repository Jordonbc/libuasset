#include <libuasset/advanced/assets/data_table_inspection.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

#include "package/package.h"
#include "package/package_tables.h"
#include "property/values_internal.h"
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>

struct lu_data_table_inspection {
    struct PropertyEntry {
        lu_data_table_property_info info{};
        std::string name_text;
        std::string type_text;
        std::vector<std::uint8_t> raw_value;
        libuasset::DecodedPropertyValue document;
    };
    struct RowEntry {
        lu_data_table_row_info info{};
        std::string name_text;
    };

    lu_data_table_inspection_info info{};
    std::vector<PropertyEntry> properties;
    std::vector<RowEntry> rows;
    std::vector<std::uint8_t> data_section;
};

namespace {

using libuasset::DecodedPropertyValue;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_lu_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-table-inspection";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr const char* GRowStructName = "RowStruct";
constexpr const char* GRowStructPathName = "RowStructPathName";
constexpr const char* GRowStructNameDeprecated = "RowStructName_DEPRECATED";
constexpr std::uint64_t GRawRowNameBytes = 8U;

/** True for object-family package-reference kinds accepted for RowStruct. */
bool is_reference_kind(std::uint32_t kind) noexcept {
    return kind == LU_VALUE_OBJECT_REF || kind == LU_VALUE_CLASS_REF ||
           kind == LU_VALUE_INTERFACE_REF || kind == LU_VALUE_WEAK_OBJECT_REF ||
           kind == LU_VALUE_LAZY_OBJECT_REF;
}

/** Resolves one package name reference to text. */
lu_status resolve_text(const Package& package, libuasset::NameRef reference, std::string& out,
                       lu_error* error) {
    const ValueResult<std::string> resolved = libuasset::resolve_name_ref(package, reference);
    if (!resolved) {
        return set_error(error, resolved.error());
    }
    out = *resolved;
    return LU_OK;
}

/** Copies raw value bytes for one top-level property. */
lu_status copy_property_raw(const lu_tagged_property_info& tag, const std::uint8_t* payload,
                            std::size_t payload_size,
                            lu_data_table_inspection::PropertyEntry& entry,
                            lu_data_table_inspection& report, lu_error* error) {
    if (!tag.has_value_bytes) {
        return LU_OK;
    }
    if (tag.value_offset > payload_size || tag.value_size > payload_size - tag.value_offset) {
        return tagged_error(error, LU_ERROR_MALFORMED_PROPERTY,
                            "DataTable tagged property value exceeds export payload", GSection);
    }
    const std::size_t offset = static_cast<std::size_t>(tag.value_offset);
    const std::size_t size = static_cast<std::size_t>(tag.value_size);
    entry.raw_value.assign(payload + offset, payload + offset + size);
    report.info.flags |= LU_DATA_TABLE_INSPECTION_RAW_PROPERTY_VALUES_PRESERVED;
    return LU_OK;
}

/** Assigns one property's summary metadata, role, raw bytes and decoded value. */
lu_status populate_property(const lu_package* package_handle, const Package& package,
                            const lu_tagged_property_list* list,
                            const lu_tagged_stream_range& stream, const std::uint8_t* payload,
                            std::size_t payload_size, std::uint32_t ordinal,
                            lu_data_table_inspection& report,
                            lu_data_table_inspection::PropertyEntry& entry, lu_error* error) {
    lu_tagged_property_info tag{};
    tag.struct_size = static_cast<std::uint32_t>(sizeof(tag));
    const lu_status tag_status = lu_tagged_property_list_get(list, ordinal, &tag, error);
    if (tag_status != LU_OK) {
        return tag_status;
    }
    lu_data_table_property_info& info = entry.info;
    info.struct_size = static_cast<std::uint32_t>(sizeof(info));
    info.ordinal = ordinal;
    info.name = tag.name;
    info.root_type = tag.root_type;
    info.tag_offset = tag.tag_offset;
    info.tag_size = tag.tag_size;
    info.value_offset = tag.value_offset;
    info.value_size = tag.value_size;
    info.declared_size = tag.declared_size;
    info.array_index = tag.array_index;
    info.has_value_bytes = tag.has_value_bytes;
    info.modern = tag.modern;
    info.flags = tag.flags;
    info.skipped_serialize = tag.skipped_serialize;
    info.binary_or_native_serialize = tag.binary_or_native_serialize;
    info.has_unknown_flags = tag.has_unknown_flags;
    const lu_status name_status =
        resolve_text(package, {tag.name.index, tag.name.number}, entry.name_text, error);
    if (name_status != LU_OK) {
        return name_status;
    }
    const lu_status type_status =
        resolve_text(package, {tag.root_type.index, tag.root_type.number}, entry.type_text, error);
    if (type_status != LU_OK) {
        return type_status;
    }
    const lu_status raw_status =
        copy_property_raw(tag, payload, payload_size, entry, report, error);
    if (raw_status != LU_OK) {
        return raw_status;
    }

    lu_property_value* value = nullptr;
    lu_error decode_error{};
    const lu_status decode_status =
        lu_package_decode_property_value(package_handle, &stream, ordinal, &value, &decode_error);
    info.value_decode_status = static_cast<std::uint32_t>(decode_status);
    if (decode_status == LU_OK && value != nullptr) {
        entry.document = std::move(value->document);
        info.has_decoded_value = 1U;
        lu_property_value_release(value);
    } else if (value != nullptr) {
        lu_property_value_release(value);
    }

    if (entry.name_text == GRowStructName) {
        info.role = LU_DATA_TABLE_PROPERTY_ROW_STRUCT;
        if (report.info.has_row_struct == 0U) {
            report.info.has_row_struct = 1U;
            report.info.row_struct_property_ordinal = ordinal;
            report.info.flags |= LU_DATA_TABLE_INSPECTION_ROW_STRUCT_PRESENT;
            if (info.has_decoded_value != 0U && !entry.document.nodes.empty()) {
                const libuasset::DecodedValueNode& root = entry.document.nodes.front();
                if (is_reference_kind(root.kind) && root.has_package_index) {
                    report.info.row_struct_is_reference = 1U;
                    report.info.flags |= LU_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_REFERENCE;
                    report.info.row_struct_package_index = root.package_index;
                    if (root.package_index == 0) {
                        report.info.row_struct_is_null = 1U;
                        report.info.flags |= LU_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_NULL;
                    }
                }
            }
        }
    } else if (entry.name_text == GRowStructPathName) {
        info.role = LU_DATA_TABLE_PROPERTY_ROW_STRUCT_PATH_NAME;
        if (report.info.has_row_struct_path_name == 0U) {
            report.info.has_row_struct_path_name = 1U;
            report.info.row_struct_path_name_ordinal = ordinal;
            report.info.legacy_gate_unresolved = 1U;
            report.info.flags |= LU_DATA_TABLE_INSPECTION_ROW_STRUCT_PATH_NAME_PRESENT |
                                 LU_DATA_TABLE_INSPECTION_LEGACY_GATE_UNRESOLVED;
        }
    } else if (entry.name_text == GRowStructNameDeprecated) {
        info.role = LU_DATA_TABLE_PROPERTY_ROW_STRUCT_NAME_DEPRECATED;
        if (report.info.has_row_struct_name_deprecated == 0U) {
            report.info.has_row_struct_name_deprecated = 1U;
            report.info.row_struct_name_deprecated_ordinal = ordinal;
            report.info.legacy_gate_unresolved = 1U;
            report.info.flags |= LU_DATA_TABLE_INSPECTION_ROW_STRUCT_NAME_DEPRECATED_PRESENT |
                                 LU_DATA_TABLE_INSPECTION_LEGACY_GATE_UNRESOLVED;
        }
    } else {
        info.role = LU_DATA_TABLE_PROPERTY_UNCLASSIFIED;
    }
    return LU_OK;
}

/** Copies exact custom Data section bytes from the export payload. */
lu_status copy_data_section(const lu_package* package, uint32_t export_index,
                            std::uint64_t data_offset, std::uint64_t data_size,
                            const std::uint8_t* payload, std::size_t payload_size,
                            lu_data_table_inspection& report, lu_error* error) {
    if (data_offset > payload_size || data_size > payload_size - data_offset) {
        return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                            "DataTable Data section exceeds export payload", GSection);
    }
    report.info.num_rows = 0;
    report.info.data_section_offset = data_offset;
    report.info.data_section_size = data_size;
    report.info.data_section_preserved = 1U;
    report.info.flags |= LU_DATA_TABLE_INSPECTION_DATA_SECTION_PRESENT;
    if (data_size > 0U) {
        const std::size_t offset = static_cast<std::size_t>(data_offset);
        const std::size_t size = static_cast<std::size_t>(data_size);
        report.data_section.assign(payload + offset, payload + offset + size);
    }
    (void)package;
    (void)export_index;
    return LU_OK;
}

/** Parses row framing and retains per-row raw byte ranges when valid. */
lu_status inspect_rows(const lu_package* package, const Package& source, uint32_t export_index,
                       lu_data_table_inspection& report, lu_error* error) {
    lu_data_table_rows* rows = nullptr;
    lu_error rows_error{};
    const lu_status rows_status =
        lu_package_decode_data_table_rows(package, export_index, &rows, &rows_error);
    report.info.rows_decode_status = static_cast<std::uint32_t>(rows_status);
    if (rows_status != LU_OK || rows == nullptr) {
        if (rows != nullptr) {
            lu_data_table_rows_release(rows);
        }
        report.info.rows_framing_valid = 0U;
        return LU_OK;
    }
    std::unique_ptr<lu_data_table_rows, decltype(&lu_data_table_rows_release)> guard(
        rows, lu_data_table_rows_release);
    const std::uint32_t count = lu_data_table_rows_count(rows);
    report.rows.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        lu_name_ref name{};
        std::uint64_t stream_offset = 0U;
        std::uint64_t stream_length = 0U;
        const lu_status row_status =
            lu_data_table_rows_get(rows, index, &name, &stream_offset, &stream_length, error);
        if (row_status != LU_OK) {
            return row_status;
        }
        lu_data_table_inspection::RowEntry row;
        row.info.struct_size = static_cast<std::uint32_t>(sizeof(row.info));
        row.info.ordinal = index;
        row.info.name = name;
        row.info.stream_offset = stream_offset;
        row.info.stream_length = stream_length;
        const lu_status name_status =
            resolve_text(source, {name.index, name.number}, row.name_text, error);
        if (name_status != LU_OK) {
            return name_status;
        }
        if (stream_offset < GRawRowNameBytes) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                "DataTable row stream offset precedes its name", GSection);
        }
        const std::uint64_t row_start = stream_offset - GRawRowNameBytes;
        if (report.info.data_section_offset > row_start ||
            row_start - report.info.data_section_offset > report.info.data_section_size) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                "DataTable row bytes lie outside the Data section", GSection);
        }
        const std::uint64_t relative = row_start - report.info.data_section_offset;
        if (stream_length > report.info.data_section_size - relative ||
            GRawRowNameBytes > report.info.data_section_size - relative - stream_length) {
            return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                "DataTable row raw extent exceeds the Data section", GSection);
        }
        row.info.raw_offset = relative;
        row.info.raw_size = GRawRowNameBytes + stream_length;
        report.rows.push_back(std::move(row));
    }
    report.info.row_count = static_cast<std::uint32_t>(report.rows.size());
    report.info.rows_framing_valid = 1U;
    report.info.flags |= LU_DATA_TABLE_INSPECTION_ROWS_FRAMING_VALID;
    if (!report.rows.empty()) {
        report.info.flags |= LU_DATA_TABLE_INSPECTION_ROW_BYTES_PRESERVED;
    }
    return LU_OK;
}

/** Shared DataTable inspection implementation. */
lu_status inspect_impl(const lu_package* package, uint32_t export_index,
                       lu_data_table_inspection** out_report, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Package and inspection output are required", GSection);
            }
            const Package& source = package->package;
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
            lu_object_property_frame frame{};
            frame.struct_size = static_cast<std::uint32_t>(sizeof(frame));
            lu_tagged_property_list* raw_list = nullptr;
            const lu_status discovery = lu_package_read_export_properties(
                const_cast<lu_package*>(package), export_index, &frame, &raw_list, error);
            if (discovery != LU_OK) {
                return discovery;
            }
            std::unique_ptr<lu_tagged_property_list, decltype(&lu_tagged_property_list_release)>
                list_guard(raw_list, lu_tagged_property_list_release);
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            const lu_status payload_status = lu_package_get_export_payload(
                const_cast<lu_package*>(package), export_index, &payload, &payload_size, error);
            if (payload_status != LU_OK) {
                return payload_status;
            }
            std::unique_ptr<lu_data_table_inspection> report =
                std::make_unique<lu_data_table_inspection>();
            report->info.struct_size = static_cast<std::uint32_t>(sizeof(report->info));
            const std::uint32_t property_count = lu_tagged_property_list_count(raw_list);
            report->properties.reserve(property_count);
            for (std::uint32_t ordinal = 0U; ordinal < property_count; ++ordinal) {
                lu_data_table_inspection::PropertyEntry property;
                const lu_status property_status =
                    populate_property(package, source, raw_list, frame.stream, payload,
                                      payload_size, ordinal, *report, property, error);
                if (property_status != LU_OK) {
                    return property_status;
                }
                if (property.info.role == LU_DATA_TABLE_PROPERTY_UNCLASSIFIED) {
                    ++report->info.unclassified_property_count;
                }
                report->properties.push_back(std::move(property));
            }
            report->info.property_count = static_cast<std::uint32_t>(report->properties.size());
            if (report->info.unclassified_property_count != 0U) {
                report->info.flags |= LU_DATA_TABLE_INSPECTION_UNCLASSIFIED_PROPERTIES_PRESENT;
            }

            std::int32_t num_rows = 0;
            std::uint64_t data_offset = 0U;
            std::uint64_t data_size = 0U;
            std::uint8_t data_is_opaque = 0U;
            const lu_status header_status = lu_package_decode_data_table_header(
                package, export_index, &num_rows, &data_offset, &data_size, &data_is_opaque, error);
            if (header_status != LU_OK) {
                return header_status;
            }
            const lu_status section_status =
                copy_data_section(package, export_index, data_offset, data_size, payload,
                                  payload_size, *report, error);
            if (section_status != LU_OK) {
                return section_status;
            }
            report->info.num_rows = num_rows;
            const lu_status rows_status =
                inspect_rows(package, source, export_index, *report, error);
            if (rows_status != LU_OK) {
                return rows_status;
            }
            (void)data_is_opaque;
            *out_report = report.release();
            return LU_OK;
        },
        GSection, "Unexpected DataTable inspection failure");
}

} // namespace

lu_status lu_package_inspect_data_table(const lu_package* package, uint32_t export_index,
                                        lu_data_table_inspection** out_report, lu_error* error) {
    return inspect_impl(package, export_index, out_report, error);
}

lu_status lu_data_table_inspection_get_info(const lu_data_table_inspection* report,
                                            lu_data_table_inspection_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Inspection report and info output are required", GSection);
            }
            *out = report->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected DataTable inspection info read failure");
}

uint32_t lu_data_table_inspection_property_count(const lu_data_table_inspection* report) {
    if (report == nullptr || report->properties.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(report->properties.size());
}

lu_status lu_data_table_inspection_get_property(const lu_data_table_inspection* report,
                                                uint32_t index, lu_data_table_property_info* out,
                                                lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr || index >= report->properties.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Inspection report, property index and output are required",
                                    GSection);
            }
            *out = report->properties[index].info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected DataTable property read failure");
}

lu_status lu_data_table_inspection_get_property_name(const lu_data_table_inspection* report,
                                                     uint32_t index, lu_string* out,
                                                     lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Property name output is required",
                            GSection);
    }
    if (report == nullptr || index >= report->properties.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Inspection report or property index is invalid", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return make_lu_string(report->properties[index].name_text, out, error);
        },
        GSection, "Unexpected DataTable property name copy failure");
}

lu_status lu_data_table_inspection_get_property_type_name(const lu_data_table_inspection* report,
                                                          uint32_t index, lu_string* out,
                                                          lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Property type name output is required", GSection);
    }
    if (report == nullptr || index >= report->properties.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Inspection report or property index is invalid", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            return make_lu_string(report->properties[index].type_text, out, error);
        },
        GSection, "Unexpected DataTable property type name copy failure");
}

lu_status lu_data_table_inspection_get_property_raw_value(const lu_data_table_inspection* report,
                                                          uint32_t index,
                                                          const std::uint8_t** out_data,
                                                          std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr ||
                index >= report->properties.size()) {
                return tagged_error(
                    error, LU_ERROR_INVALID_ARGUMENT,
                    "Inspection report, property index and raw outputs are required", GSection);
            }
            const std::vector<std::uint8_t>& raw = report->properties[index].raw_value;
            *out_data = raw.empty() ? nullptr : raw.data();
            *out_size = raw.size();
            return LU_OK;
        },
        GSection, "Unexpected DataTable property raw value read failure");
}

lu_status lu_data_table_inspection_get_property_value(const lu_data_table_inspection* report,
                                                      uint32_t index, lu_property_value** out_value,
                                                      lu_error* error) {
    if (report == nullptr || out_value == nullptr || index >= report->properties.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Inspection report, property index and value output are required",
                            GSection);
    }
    const lu_data_table_inspection::PropertyEntry& property = report->properties[index];
    if (property.info.has_decoded_value == 0U) {
        const std::uint32_t status = property.info.value_decode_status;
        if (status != static_cast<std::uint32_t>(LU_OK)) {
            return tagged_error(error, static_cast<lu_status>(status),
                                "Property value decoding failed during inspection", GSection);
        }
        return tagged_error(error, LU_ERROR_INTERNAL, "Property value snapshot is unavailable",
                            GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            std::unique_ptr<lu_property_value> value = std::make_unique<lu_property_value>();
            value->document = property.document;
            *out_value = value.release();
            return LU_OK;
        },
        GSection, "Unexpected DataTable property value copy failure");
}

uint32_t lu_data_table_inspection_row_count(const lu_data_table_inspection* report) {
    if (report == nullptr || report->rows.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(report->rows.size());
}

lu_status lu_data_table_inspection_get_row(const lu_data_table_inspection* report, uint32_t index,
                                           lu_data_table_row_info* out, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out == nullptr || index >= report->rows.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Inspection report, row index and output are required",
                                    GSection);
            }
            *out = report->rows[index].info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return LU_OK;
        },
        GSection, "Unexpected DataTable row read failure");
}

lu_status lu_data_table_inspection_get_row_name(const lu_data_table_inspection* report,
                                                uint32_t index, lu_string* out, lu_error* error) {
    if (out == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Row name output is required",
                            GSection);
    }
    if (report == nullptr || index >= report->rows.size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Inspection report or row index is invalid", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> lu_status { return make_lu_string(report->rows[index].name_text, out, error); },
        GSection, "Unexpected DataTable row name copy failure");
}

lu_status lu_data_table_inspection_get_row_raw_bytes(const lu_data_table_inspection* report,
                                                     uint32_t index, const std::uint8_t** out_data,
                                                     std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr ||
                index >= report->rows.size()) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Inspection report, row index and raw outputs are required",
                                    GSection);
            }
            const lu_data_table_row_info& row = report->rows[index].info;
            if (row.raw_offset > report->data_section.size() ||
                row.raw_size > report->data_section.size() - row.raw_offset) {
                return tagged_error(error, LU_ERROR_MALFORMED_STRUCTURE,
                                    "Row raw range exceeds retained Data section", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(row.raw_offset);
            const std::size_t size = static_cast<std::size_t>(row.raw_size);
            *out_data = size == 0U ? nullptr : report->data_section.data() + offset;
            *out_size = size;
            return LU_OK;
        },
        GSection, "Unexpected DataTable row raw bytes read failure");
}

lu_status lu_data_table_inspection_get_data_section_raw(const lu_data_table_inspection* report,
                                                        const std::uint8_t** out_data,
                                                        std::size_t* out_size, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                                    "Inspection report and Data section outputs are required",
                                    GSection);
            }
            *out_data = report->data_section.empty() ? nullptr : report->data_section.data();
            *out_size = report->data_section.size();
            return LU_OK;
        },
        GSection, "Unexpected DataTable Data section read failure");
}

void lu_data_table_inspection_release(lu_data_table_inspection* report) {
    delete report;
}
