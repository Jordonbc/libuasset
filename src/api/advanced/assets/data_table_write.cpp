#include <libuasset/advanced/assets/data_table.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include "api/advanced/assets/c_api_asset_payload_write_internal.h"
#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "assets/asset_payload_write.h"
#include "core/parse_limits.h"
#include "core/versioning.h"
#include "format/binary_io.h"
#include "package/package_tables.h"
#include "property/properties.h"

using namespace libuasset;
using namespace libuasset::c_api_detail;
using namespace libuasset::asset_write_detail;

namespace {

constexpr const char* GSection = "data-table-write";

uasset_status invalid(uasset_error* error, const char* message) {
    return tagged_error(error, UASSET_ERROR_INVALID_ARGUMENT, message, GSection);
}

/** Rejects non-zero reserved descriptor padding. */
bool reserved_zero(const std::uint8_t* reserved, std::size_t count) noexcept {
    for (std::size_t index = 0U; index < count; ++index) {
        if (reserved[index] != 0U)
            return false;
    }
    return true;
}

/** Validates one pre-encoded RowStruct tagged stream and its exact extent. */
uasset_status validate_encoded_row_stream(const Package& package,
                                          std::span<const std::uint8_t> bytes,
                                          uasset_error* error) {
    if (bytes.empty()) {
        return invalid(error, "Encoded DataTable row stream is empty");
    }
    Diagnostics diagnostics;
    const VersionView versions(package.summary.versions, package.summary.custom_versions);
    const ValueResult<TaggedPropertyStream> parsed =
        parse_tagged_property_stream(bytes, false, versions, package.names, package.limits,
                                     diagnostics, package.byte_swapped, false);
    if (!parsed) {
        return set_error(error, parsed.error());
    }
    if (parsed->consumed_size != bytes.size()) {
        return tagged_error(error, UASSET_ERROR_MALFORMED_PROPERTY,
                            "Encoded DataTable row stream has trailing bytes", GSection);
    }
    return UASSET_OK;
}

/** Encodes one row value through the shared tagged struct writer. */
uasset_status encode_generated_row_value(const uasset_package* package, const NameRef& none_name,
                                         const uasset_data_table_row_write_desc& row,
                                         uint8_t** out_data, std::size_t* out_size,
                                         uasset_error* error) {
    if (row.field_count != 0U && row.fields == nullptr) {
        return invalid(error, "DataTable row field descriptions are missing");
    }
    return uasset_package_encode_tagged_struct_value(package, {none_name.index, none_name.number},
                                                     row.fields, row.field_count, out_data,
                                                     out_size, error);
}

/** Validates one row descriptor and appends its exact FName + value bytes. */
uasset_status append_row(const uasset_package* package, const Package& source,
                         const NameRef& none_name, const uasset_data_table_row_write_desc& row,
                         BinaryWriter& writer, uasset_error* error) {
    if (row.struct_size != sizeof(uasset_data_table_row_write_desc) ||
        !reserved_zero(row.reserved, sizeof(row.reserved)) || row.has_encoded_value > 1U) {
        return invalid(error, "Invalid DataTable row descriptor size or flags");
    }
    const NameRef name{row.row_name.index, row.row_name.number};
    if (!source.names.validate_reference(name, source.limits)) {
        return invalid(error, "DataTable row name is outside the package name table");
    }
    writer.write_name_ref(name);
    if (row.has_encoded_value != 0U) {
        if (row.fields != nullptr || row.field_count != 0U) {
            return invalid(error, "Encoded DataTable row cannot also supply generated fields");
        }
        if (row.encoded_value == nullptr || row.encoded_size == 0U) {
            return invalid(error, "Encoded DataTable row bytes are missing");
        }
        const std::span<const std::uint8_t> bytes(row.encoded_value, row.encoded_size);
        const uasset_status valid = validate_encoded_row_stream(source, bytes, error);
        if (valid != UASSET_OK) {
            return valid;
        }
        writer.write_bytes(bytes);
        return UASSET_OK;
    }
    if (row.encoded_value != nullptr || row.encoded_size != 0U) {
        return invalid(error, "Generated DataTable row cannot also supply encoded bytes");
    }
    std::uint8_t* raw = nullptr;
    std::size_t raw_size = 0U;
    const uasset_status encoded =
        encode_generated_row_value(package, none_name, row, &raw, &raw_size, error);
    if (encoded != UASSET_OK) {
        return encoded;
    }
    const std::unique_ptr<std::uint8_t, decltype(&uasset_buffer_release)> owner(
        raw, uasset_buffer_release);
    if (raw == nullptr || raw_size == 0U) {
        return tagged_error(error, UASSET_ERROR_INTERNAL,
                            "Tagged struct writer returned an empty row stream", GSection);
    }
    writer.write_bytes(std::span<const std::uint8_t>(raw, raw_size));
    return UASSET_OK;
}

} // namespace

uasset_status uasset_package_encode_data_table_payload(const uasset_package* package,
                                                       const uasset_data_table_payload_desc* desc,
                                                       std::uint8_t** out_data,
                                                       std::size_t* out_size, uasset_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> uasset_status {
            if (package == nullptr || desc == nullptr || out_data == nullptr ||
                out_size == nullptr) {
                return invalid(error, "Package, DataTable description and outputs are required");
            }
            if (desc->struct_size != sizeof(uasset_data_table_payload_desc) ||
                !reserved_zero(desc->reserved, sizeof(desc->reserved))) {
                return invalid(error, "Invalid DataTable payload descriptor size or padding");
            }
            if (desc->is_class_default_object > 1U || desc->has_lazy_guid > 1U) {
                return invalid(error, "DataTable payload flags must be 0 or 1");
            }
            const uasset_status marker = validate_lazy_marker_fields(
                desc->is_class_default_object, desc->has_lazy_guid, desc->lazy_guid_words, error);
            if (marker != UASSET_OK) {
                return marker;
            }
            if (desc->row_count != 0U && desc->rows == nullptr) {
                return invalid(error, "DataTable rows are missing");
            }
            if (desc->row_count > package->package.limits.max_container_elements ||
                desc->row_count > std::numeric_limits<std::int32_t>::max()) {
                return invalid(error, "DataTable row count exceeds configured limits");
            }
            const Package& source = package->package;
            const Status package_status = require_versioned_editor_package(source);
            if (!package_status) {
                return set_error(error, package_status.error());
            }
            NameRef none_name{};
            const Status none_status = find_none_reference(source, none_name);
            if (!none_status) {
                return set_error(error, none_status.error());
            }
            BinaryWriter row_writer(source.byte_swapped);
            row_writer.write_i32(static_cast<std::int32_t>(desc->row_count));
            for (std::size_t index = 0U; index < desc->row_count; ++index) {
                const uasset_status appended =
                    append_row(package, source, none_name, desc->rows[index], row_writer, error);
                if (appended != UASSET_OK) {
                    return appended;
                }
            }
            const bool include_marker = desc->is_class_default_object == 0U;
            const std::span<const std::uint8_t> data_section = row_writer.view();
            return compose_asset_object_payload(package, desc->stream, include_marker,
                                                desc->has_lazy_guid != 0U, desc->lazy_guid_words,
                                                nullptr, 0U, data_section.data(),
                                                data_section.size(), out_data, out_size, error);
        },
        GSection, "Unexpected DataTable payload encode error");
}
