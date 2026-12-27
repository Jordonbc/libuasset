// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table_inspection.h>
#include <libuasset/advanced/package/name_types.h>
#include <libuasset/advanced/package/raw.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "api/advanced/property/c_api_values_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"

#include "assets/data_table_rows.h"
#include "package/package.h"
#include "package/package_tables.h"
#include <libuasset/advanced/assets/asset_types.h>
#include <libuasset/advanced/property/object_properties.h>
#include <libuasset/advanced/property/tagged.h>
#include <libuasset/advanced/property/values.h>

struct uasset_data_table_inspection {
    struct PropertyEntry {
        uasset_data_table_property_info info{};
        std::string name_text;
        std::string type_text;
        std::vector<std::uint8_t> raw_value;
        libuasset::DecodedPropertyValue document;
    };
    struct RowEntry {
        uasset_data_table_row_info info{};
        std::string name_text;
    };

    uasset_data_table_inspection_info info{};
    std::vector<PropertyEntry> properties;
    std::vector<RowEntry> rows;
    std::vector<std::uint8_t> data_section;
};

namespace {

using libuasset::DecodedPropertyValue;
using libuasset::Package;
using libuasset::ValueResult;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::make_uasset_string;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

constexpr const char* GSection = "data-table-inspection";
constexpr const char* GDataTableHeaderSection = "asset-types";
constexpr const char* GDataTableClassPath = "/Script/Engine.DataTable";
constexpr const char* GRowStructName = "RowStruct";
constexpr const char* GRowStructPathName = "RowStructPathName";
constexpr const char* GRowStructNameDeprecated = "RowStructName_DEPRECATED";
constexpr std::uint64_t GRawRowNameBytes = 8U;

/** True for object-family package-reference kinds accepted for RowStruct. */
bool is_reference_kind(std::uint32_t kind) noexcept {
    return kind == UASSET_VALUE_OBJECT_REF || kind == UASSET_VALUE_CLASS_REF ||
           kind == UASSET_VALUE_INTERFACE_REF || kind == UASSET_VALUE_WEAK_OBJECT_REF ||
           kind == UASSET_VALUE_LAZY_OBJECT_REF;
}

/** Resolves one package name reference to text. */
uasset_status resolve_text(const Package& package, libuasset::NameRef reference, std::string& out,
                           uasset_error* error) {
    const ValueResult<std::string> resolved = libuasset::resolve_name_ref(package, reference);
    if (!resolved) {
        return set_error(error, resolved.error());
    }
    out = *resolved;
    return UASSET_OK;
}

/** Copies raw value bytes for one top-level property. */
uasset_status copy_property_raw(const uasset_tagged_property_info& tag, const std::uint8_t* payload,
                                std::size_t payload_size,
                                uasset_data_table_inspection::PropertyEntry& entry,
                                uasset_data_table_inspection& report, uasset_error* error) {
    if (!tag.has_value_bytes) {
        return UASSET_OK;
    }
    if (tag.value_offset > payload_size || tag.value_size > payload_size - tag.value_offset) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "DataTable tagged property value exceeds export payload", GSection);
    }
    const std::size_t offset = static_cast<std::size_t>(tag.value_offset);
    const std::size_t size = static_cast<std::size_t>(tag.value_size);
    entry.raw_value.assign(payload + offset, payload + offset + size);
    report.info.flags |= UASSET_DATA_TABLE_INSPECTION_RAW_PROPERTY_VALUES_PRESERVED;
    return UASSET_OK;
}

/** Assigns one property's summary metadata, role, raw bytes and decoded value. */
uasset_status populate_property(const uasset_package* package_handle, const Package& package,
                                const uasset_tagged_property_list* list,
                                const uasset_tagged_stream_range& stream,
                                const std::uint8_t* payload, std::size_t payload_size,
                                std::uint32_t ordinal, uasset_data_table_inspection& report,
                                uasset_data_table_inspection::PropertyEntry& entry,
                                uasset_error* error) {
    uasset_tagged_property_info tag{};
    tag.struct_size = static_cast<std::uint32_t>(sizeof(tag));
    const uasset_status tag_status = uasset_tagged_property_list_get(list, ordinal, &tag, error);
    if (tag_status != UASSET_OK) {
        return tag_status;
    }
    uasset_data_table_property_info& info = entry.info;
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
    const uasset_status name_status =
        resolve_text(package, {tag.name.index, tag.name.number}, entry.name_text, error);
    if (name_status != UASSET_OK) {
        return name_status;
    }
    const uasset_status type_status =
        resolve_text(package, {tag.root_type.index, tag.root_type.number}, entry.type_text, error);
    if (type_status != UASSET_OK) {
        return type_status;
    }
    const uasset_status raw_status =
        copy_property_raw(tag, payload, payload_size, entry, report, error);
    if (raw_status != UASSET_OK) {
        return raw_status;
    }

    uasset_property_value* value = nullptr;
    uasset_error decode_error{};
    const uasset_status decode_status = uasset_package_decode_property_value(
        package_handle, &stream, ordinal, &value, &decode_error);
    info.value_decode_status = static_cast<std::uint32_t>(decode_status);
    if (decode_status == UASSET_OK && value != nullptr) {
        entry.document = std::move(value->document);
        info.has_decoded_value = 1U;
        uasset_property_value_release(value);
    } else if (value != nullptr) {
        uasset_property_value_release(value);
    }

    if (entry.name_text == GRowStructName) {
        info.role = UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT;
        if (report.info.has_row_struct == 0U) {
            report.info.has_row_struct = 1U;
            report.info.row_struct_property_ordinal = ordinal;
            report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_PRESENT;
            if (info.has_decoded_value != 0U && !entry.document.nodes.empty()) {
                const libuasset::DecodedValueNode& root = entry.document.nodes.front();
                if (is_reference_kind(root.kind) && root.has_package_index) {
                    report.info.row_struct_is_reference = 1U;
                    report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_REFERENCE;
                    report.info.row_struct_package_index = root.package_index;
                    if (root.package_index == 0) {
                        report.info.row_struct_is_null = 1U;
                        report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_IS_NULL;
                    }
                }
            }
        }
    } else if (entry.name_text == GRowStructPathName) {
        info.role = UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT_PATH_NAME;
        if (report.info.has_row_struct_path_name == 0U) {
            report.info.has_row_struct_path_name = 1U;
            report.info.row_struct_path_name_ordinal = ordinal;
            report.info.legacy_gate_unresolved = 1U;
            report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_PATH_NAME_PRESENT |
                                 UASSET_DATA_TABLE_INSPECTION_LEGACY_GATE_UNRESOLVED;
        }
    } else if (entry.name_text == GRowStructNameDeprecated) {
        info.role = UASSET_DATA_TABLE_PROPERTY_ROW_STRUCT_NAME_DEPRECATED;
        if (report.info.has_row_struct_name_deprecated == 0U) {
            report.info.has_row_struct_name_deprecated = 1U;
            report.info.row_struct_name_deprecated_ordinal = ordinal;
            report.info.legacy_gate_unresolved = 1U;
            report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROW_STRUCT_NAME_DEPRECATED_PRESENT |
                                 UASSET_DATA_TABLE_INSPECTION_LEGACY_GATE_UNRESOLVED;
        }
    } else {
        info.role = UASSET_DATA_TABLE_PROPERTY_UNCLASSIFIED;
    }
    return UASSET_OK;
}

/** Copies exact custom Data section bytes from the export payload. */
uasset_status copy_data_section(const uasset_package* package, uint32_t export_index,
                                std::uint64_t data_offset, std::uint64_t data_size,
                                const std::uint8_t* payload, std::size_t payload_size,
                                uasset_data_table_inspection& report, uasset_error* error) {
    if (data_offset > payload_size || data_size > payload_size - data_offset) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                            "DataTable Data section exceeds export payload", GSection);
    }
    report.info.num_rows = 0;
    report.info.data_section_offset = data_offset;
    report.info.data_section_size = data_size;
    report.info.data_section_preserved = 1U;
    report.info.flags |= UASSET_DATA_TABLE_INSPECTION_DATA_SECTION_PRESENT;
    if (data_size > 0U) {
        const std::size_t offset = static_cast<std::size_t>(data_offset);
        const std::size_t size = static_cast<std::size_t>(data_size);
        report.data_section.assign(payload + offset, payload + offset + size);
    }
    (void)package;
    (void)export_index;
    return UASSET_OK;
}

/** Parses row framing and retains per-row raw byte ranges when valid. */
uasset_status inspect_rows(const Package& source, uint32_t export_index,
                           uasset_data_table_inspection& report, uasset_error* error) {
    libuasset::DataTableRowsData decoded;
    uasset_error rows_error{};
    const uasset_status rows_status = guard_tagged_operation(
        &rows_error,
        [&]() -> uasset_status {
            const ValueResult<libuasset::DataTableRowsData> rows =
                libuasset::decode_data_table_rows(source, export_index);
            if (!rows) {
                return set_error(&rows_error, rows.error());
            }
            decoded = std::move(*rows);
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable row framing decode failure");
    report.info.rows_decode_status = static_cast<std::uint32_t>(rows_status);
    if (rows_status != UASSET_OK) {
        report.info.rows_framing_valid = 0U;
        return UASSET_OK;
    }
    const std::uint32_t count = static_cast<std::uint32_t>(decoded.rows.size());
    report.rows.reserve(count);
    for (std::uint32_t index = 0U; index < count; ++index) {
        const libuasset::DataTableRowRange& source_row = decoded.rows[index];
        uasset_name_ref name{};
        name.index = source_row.name.index;
        name.number = source_row.name.number;
        const std::uint64_t stream_offset = source_row.stream_offset;
        const std::uint64_t stream_length = source_row.stream_length;
        uasset_data_table_inspection::RowEntry row;
        row.info.struct_size = static_cast<std::uint32_t>(sizeof(row.info));
        row.info.ordinal = index;
        row.info.name = name;
        row.info.stream_offset = stream_offset;
        row.info.stream_length = stream_length;
        const uasset_status name_status =
            resolve_text(source, {name.index, name.number}, row.name_text, error);
        if (name_status != UASSET_OK) {
            return name_status;
        }
        if (stream_offset < GRawRowNameBytes) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                "DataTable row stream offset precedes its name", GSection);
        }
        const std::uint64_t row_start = stream_offset - GRawRowNameBytes;
        if (report.info.data_section_offset > row_start ||
            row_start - report.info.data_section_offset > report.info.data_section_size) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                "DataTable row bytes lie outside the Data section", GSection);
        }
        const std::uint64_t relative = row_start - report.info.data_section_offset;
        if (stream_length > report.info.data_section_size - relative ||
            GRawRowNameBytes > report.info.data_section_size - relative - stream_length) {
            return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                "DataTable row raw extent exceeds the Data section", GSection);
        }
        row.info.raw_offset = relative;
        row.info.raw_size = GRawRowNameBytes + stream_length;
        report.rows.push_back(std::move(row));
    }
    report.info.row_count = static_cast<std::uint32_t>(report.rows.size());
    report.info.rows_framing_valid = 1U;
    report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROWS_FRAMING_VALID;
    if (!report.rows.empty()) {
        report.info.flags |= UASSET_DATA_TABLE_INSPECTION_ROW_BYTES_PRESERVED;
    }
    return UASSET_OK;
}

/** Shared DataTable inspection implementation. */
uasset_status inspect_impl(const uasset_package* package, uint32_t export_index,
                           uasset_data_table_inspection** out_report, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_report == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and inspection output are required", GSection);
            }
            const Package& source = package->package;
            if (export_index >= source.exports.entries().size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Export index is out of range", GSection);
            }
            const libuasset::ExportEntry& entry = source.exports.entries()[export_index];
            const ValueResult<std::string> class_path =
                libuasset::resolve_object_path(source, entry.class_index, {});
            if (!class_path) {
                return set_error(error, class_path.error());
            }
            if (*class_path != GDataTableClassPath) {
                return tagged_error(error, UASSET_ERROR_UNSUPPORTED_OPERATION,
                                    "Export class is not /Script/Engine.DataTable", GSection);
            }
            uasset_object_property_frame frame{};
            frame.struct_size = static_cast<std::uint32_t>(sizeof(frame));
            uasset_tagged_property_list* raw_list = nullptr;
            const uasset_status discovery = uasset_package_read_export_properties(
                const_cast<uasset_package*>(package), export_index, &frame, &raw_list, error);
            if (discovery != UASSET_OK) {
                return discovery;
            }
            std::unique_ptr<uasset_tagged_property_list,
                            decltype(&uasset_tagged_property_list_release)>
                list_guard(raw_list, uasset_tagged_property_list_release);
            const std::uint8_t* payload = nullptr;
            std::size_t payload_size = 0U;
            const uasset_status payload_status = uasset_package_get_export_payload(
                const_cast<uasset_package*>(package), export_index, &payload, &payload_size, error);
            if (payload_status != UASSET_OK) {
                return payload_status;
            }
            std::unique_ptr<uasset_data_table_inspection> report =
                std::make_unique<uasset_data_table_inspection>();
            report->info.struct_size = static_cast<std::uint32_t>(sizeof(report->info));
            const std::uint32_t property_count = uasset_tagged_property_list_count(raw_list);
            report->properties.reserve(property_count);
            for (std::uint32_t ordinal = 0U; ordinal < property_count; ++ordinal) {
                uasset_data_table_inspection::PropertyEntry property;
                const uasset_status property_status =
                    populate_property(package, source, raw_list, frame.stream, payload,
                                      payload_size, ordinal, *report, property, error);
                if (property_status != UASSET_OK) {
                    return property_status;
                }
                if (property.info.role == UASSET_DATA_TABLE_PROPERTY_UNCLASSIFIED) {
                    ++report->info.unclassified_property_count;
                }
                report->properties.push_back(std::move(property));
            }
            report->info.property_count = static_cast<std::uint32_t>(report->properties.size());
            if (report->info.unclassified_property_count != 0U) {
                report->info.flags |= UASSET_DATA_TABLE_INSPECTION_UNCLASSIFIED_PROPERTIES_PRESENT;
            }

            const ValueResult<libuasset::DataTableHeaderData> header =
                libuasset::decode_data_table_header(source, export_index, GDataTableHeaderSection);
            if (!header) {
                return set_error(error, header.error());
            }
            const std::uint64_t data_offset = header->data_offset;
            const std::uint64_t data_size = header->data_size;
            const uasset_status section_status =
                copy_data_section(package, export_index, data_offset, data_size, payload,
                                  payload_size, *report, error);
            if (section_status != UASSET_OK) {
                return section_status;
            }
            report->info.num_rows = header->num_rows;
            const uasset_status rows_status = inspect_rows(source, export_index, *report, error);
            if (rows_status != UASSET_OK) {
                return rows_status;
            }
            *out_report = report.release();
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable inspection failure");
}

} // namespace

uasset_status uasset_package_decode_data_table_header(const uasset_package* package,
                                                      uint32_t export_index, int32_t* out_num_rows,
                                                      uint64_t* out_data_offset,
                                                      uint64_t* out_data_size,
                                                      uint8_t* out_is_opaque, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || out_num_rows == nullptr || out_data_offset == nullptr ||
                out_data_size == nullptr || out_is_opaque == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Package and outputs are required", GDataTableHeaderSection);
            }
            const Package& source = package->package;
            const ValueResult<libuasset::DataTableHeaderData> header =
                libuasset::decode_data_table_header(source, export_index, GDataTableHeaderSection);
            if (!header) {
                return set_error(error, header.error());
            }
            *out_num_rows = header->num_rows;
            *out_data_offset = header->data_offset;
            *out_data_size = header->data_size;
            *out_is_opaque = 1U;
            return UASSET_OK;
        },
        GDataTableHeaderSection, "Unexpected DataTable header decode failure");
}

uasset_status uasset_package_inspect_data_table(const uasset_package* package,
                                                uint32_t export_index,
                                                uasset_data_table_inspection** out_report,
                                                uasset_error* error) {
    return inspect_impl(package, export_index, out_report, error);
}

uasset_status uasset_data_table_inspection_get_info(const uasset_data_table_inspection* report,
                                                    uasset_data_table_inspection_info* out,
                                                    uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection report and info output are required", GSection);
            }
            *out = report->info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable inspection info read failure");
}

uint32_t uasset_data_table_inspection_property_count(const uasset_data_table_inspection* report) {
    if (report == nullptr || report->properties.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(report->properties.size());
}

uasset_status uasset_data_table_inspection_get_property(const uasset_data_table_inspection* report,
                                                        uint32_t index,
                                                        uasset_data_table_property_info* out,
                                                        uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr || index >= report->properties.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection report, property index and output are required",
                                    GSection);
            }
            *out = report->properties[index].info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable property read failure");
}

uasset_status
uasset_data_table_inspection_get_property_name(const uasset_data_table_inspection* report,
                                               uint32_t index, uasset_string* out,
                                               uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property name output is required", GSection);
    }
    if (report == nullptr || index >= report->properties.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Inspection report or property index is invalid", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return make_uasset_string(report->properties[index].name_text, out, error);
        },
        GSection, "Unexpected DataTable property name copy failure");
}

uasset_status
uasset_data_table_inspection_get_property_type_name(const uasset_data_table_inspection* report,
                                                    uint32_t index, uasset_string* out,
                                                    uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Property type name output is required", GSection);
    }
    if (report == nullptr || index >= report->properties.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Inspection report or property index is invalid", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return make_uasset_string(report->properties[index].type_text, out, error);
        },
        GSection, "Unexpected DataTable property type name copy failure");
}

uasset_status
uasset_data_table_inspection_get_property_raw_value(const uasset_data_table_inspection* report,
                                                    uint32_t index, const std::uint8_t** out_data,
                                                    std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr ||
                index >= report->properties.size()) {
                return tagged_error(
                    error, UASSET_ERROR_INVALID_ARGUMENT,
                    "Inspection report, property index and raw outputs are required", GSection);
            }
            const std::vector<std::uint8_t>& raw = report->properties[index].raw_value;
            *out_data = raw.empty() ? nullptr : raw.data();
            *out_size = raw.size();
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable property raw value read failure");
}

uasset_status
uasset_data_table_inspection_get_property_value(const uasset_data_table_inspection* report,
                                                uint32_t index, uasset_property_value** out_value,
                                                uasset_error* error) {
    if (report == nullptr || out_value == nullptr || index >= report->properties.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Inspection report, property index and value output are required",
                            GSection);
    }
    const uasset_data_table_inspection::PropertyEntry& property = report->properties[index];
    if (property.info.has_decoded_value == 0U) {
        const std::uint32_t status = property.info.value_decode_status;
        if (status != static_cast<std::uint32_t>(UASSET_OK)) {
            return tagged_error(error, static_cast<uasset_status>(status),
                                "Property value decoding failed during inspection", GSection);
        }
        return tagged_error(error, UASSET_ERROR_INTERNAL, "Property value snapshot is unavailable",
                            GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            std::unique_ptr<uasset_property_value> value =
                std::make_unique<uasset_property_value>();
            value->document = property.document;
            *out_value = value.release();
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable property value copy failure");
}

uint32_t uasset_data_table_inspection_row_count(const uasset_data_table_inspection* report) {
    if (report == nullptr || report->rows.size() > UINT32_MAX) {
        return 0U;
    }
    return static_cast<std::uint32_t>(report->rows.size());
}

uasset_status uasset_data_table_inspection_get_row(const uasset_data_table_inspection* report,
                                                   uint32_t index, uasset_data_table_row_info* out,
                                                   uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out == nullptr || index >= report->rows.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection report, row index and output are required",
                                    GSection);
            }
            *out = report->rows[index].info;
            out->struct_size = static_cast<std::uint32_t>(sizeof(*out));
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable row read failure");
}

uasset_status uasset_data_table_inspection_get_row_name(const uasset_data_table_inspection* report,
                                                        uint32_t index, uasset_string* out,
                                                        uasset_error* error) {
    if (out == nullptr) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, "Row name output is required",
                            GSection);
    }
    if (report == nullptr || index >= report->rows.size()) {
        return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                            "Inspection report or row index is invalid", GSection);
    }
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            return make_uasset_string(report->rows[index].name_text, out, error);
        },
        GSection, "Unexpected DataTable row name copy failure");
}

uasset_status
uasset_data_table_inspection_get_row_raw_bytes(const uasset_data_table_inspection* report,
                                               uint32_t index, const std::uint8_t** out_data,
                                               std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr ||
                index >= report->rows.size()) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection report, row index and raw outputs are required",
                                    GSection);
            }
            const uasset_data_table_row_info& row = report->rows[index].info;
            if (row.raw_offset > report->data_section.size() ||
                row.raw_size > report->data_section.size() - row.raw_offset) {
                return tagged_error(error, UASSET_ERROR_MALFORMED_STRUCTURE,
                                    "Row raw range exceeds retained Data section", GSection);
            }
            const std::size_t offset = static_cast<std::size_t>(row.raw_offset);
            const std::size_t size = static_cast<std::size_t>(row.raw_size);
            *out_data = size == 0U ? nullptr : report->data_section.data() + offset;
            *out_size = size;
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable row raw bytes read failure");
}

uasset_status
uasset_data_table_inspection_get_data_section_raw(const uasset_data_table_inspection* report,
                                                  const std::uint8_t** out_data,
                                                  std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (report == nullptr || out_data == nullptr || out_size == nullptr) {
                return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT,
                                    "Inspection report and Data section outputs are required",
                                    GSection);
            }
            *out_data = report->data_section.empty() ? nullptr : report->data_section.data();
            *out_size = report->data_section.size();
            return UASSET_OK;
        },
        GSection, "Unexpected DataTable Data section read failure");
}

void uasset_data_table_inspection_release(uasset_data_table_inspection* report) {
    delete report;
}
