#ifndef LIBUASSET_ADVANCED_PROPERTY_CDO_PROPERTIES_H
#define LIBUASSET_ADVANCED_PROPERTY_CDO_PROPERTIES_H

#include <libuasset/advanced/objects/object_payload.h>
#include <libuasset/advanced/property/property_delta.h>
#include <libuasset/advanced/schema/schema.h>
#include <libuasset/libuasset.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Resolves the logical property set of a class default object (CDO) export.
 *
 * Targets only exports carrying the documented class-default-object object
 * flag; other exports are rejected with LU_ERROR_INVALID_ARGUMENT. The CDO
 * body is framed as an object payload without a lazy-object GUID marker: its
 * authoritative script-serialization range must contain a valid
 * None-terminated tagged stream, and any opaque prefix or trailing native
 * bytes (including sparse-class-data bytes) are left untouched and are not
 * interpreted. The tagged stream is matched against caller-supplied schema
 * and field/default context with the same property-delta rules as
 * lu_package_resolve_property_delta: omitted fields become defaults only when
 * exact default bytes are supplied, skipped tags require usable default bytes,
 * and unresolved fields are reported without fabricating engine defaults.
 * Save-context classification and eligibility diagnostics are exposed through
 * the delta result. The package is read-only; no export payload byte is
 * modified. On failure *out_result is unchanged. Release the result with
 * lu_property_delta_result_release. error may be NULL.
 */
LU_API lu_status lu_package_resolve_cdo_properties(const lu_package* package, uint32_t export_index,
                                                   const lu_schema_list* schema,
                                                   const lu_property_delta_context* context,
                                                   lu_property_delta_result** out_result,
                                                   lu_error* error);

/**
 * Copies the validated CDO payload framing record for one export.
 *
 * Requires the export to carry the class-default-object flag. On success
 * out_info reports opaque prefix/script/native-tail boundaries in export
 * payload coordinates; uninterpreted bytes remain accessible through the
 * ordinary export-payload and object-payload byte views. Non-CDO exports
 * return LU_ERROR_INVALID_ARGUMENT, malformed CDO frames return their framing
 * error, and unsupported framing returns LU_ERROR_UNSUPPORTED_OPERATION. On
 * failure out_info is unchanged. error may be NULL.
 */
LU_API lu_status lu_package_get_cdo_properties_frame(const lu_package* package,
                                                     uint32_t export_index,
                                                     lu_object_payload_info* out_info,
                                                     lu_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_CDO_PROPERTIES_H */
