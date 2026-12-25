#include <libuasset/advanced/property/cdo_properties.h>

#include <cstdint>

#include "api/common/c_api_internal.h"
#include "api/common/c_api_tagged_internal.h"
#include "objects/object_payload.h"
#include "package/package_tables.h"

namespace {

constexpr const char* GSection = "cdo-properties";
constexpr std::uint32_t GClassDefaultObjectFlag = 0x00000010U;

using libuasset::Package;
using libuasset::c_api_detail::guard_tagged_operation;
using libuasset::c_api_detail::set_error;
using libuasset::c_api_detail::tagged_error;

/** Validates package/output arguments and that the export carries the CDO flag. */
lu_status require_cdo_export(const lu_package* package, std::uint32_t export_index,
                             lu_error* error) {
    if (package == nullptr) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Package is required", GSection);
    }
    const Package& source = package->package;
    if (export_index >= source.exports.entries().size()) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Export index is out of range",
                            GSection);
    }
    if ((source.exports.entries()[export_index].object_flags & GClassDefaultObjectFlag) == 0U) {
        return tagged_error(error, LU_ERROR_INVALID_ARGUMENT,
                            "Export is not flagged as a class default object", GSection);
    }
    return LU_OK;
}

} // namespace

lu_status lu_package_resolve_cdo_properties(const lu_package* package, uint32_t export_index,
                                            const lu_schema_list* schema,
                                            const lu_property_delta_context* context,
                                            lu_property_delta_result** out_result,
                                            lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_result == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Result output is required",
                                    GSection);
            }
            const lu_status required = require_cdo_export(package, export_index, error);
            if (required != LU_OK) {
                return required;
            }
            return lu_package_resolve_property_delta(package, export_index, schema, context,
                                                     out_result, error);
        },
        GSection, "Unexpected CDO property resolution failure");
}

lu_status lu_package_get_cdo_properties_frame(const lu_package* package, uint32_t export_index,
                                              lu_object_payload_info* out_info, lu_error* error) {
    return guard_tagged_operation(
        error,
        [&]() -> lu_status {
            if (out_info == nullptr) {
                return tagged_error(error, LU_ERROR_INVALID_ARGUMENT, "Info output is required",
                                    GSection);
            }
            const lu_status required = require_cdo_export(package, export_index, error);
            if (required != LU_OK) {
                return required;
            }
            libuasset::ValueResult<libuasset::ObjectPayloadSnapshot> decoded =
                libuasset::decode_object_payload(package->package, export_index);
            if (!decoded) {
                return set_error(error, decoded.error());
            }
            *out_info = decoded->info;
            out_info->struct_size = sizeof(*out_info);
            return LU_OK;
        },
        GSection, "Unexpected CDO payload framing failure");
}
