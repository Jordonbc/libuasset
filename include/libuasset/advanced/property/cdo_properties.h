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
 * flag; other exports are rejected with UASSET_ERROR_INVALID_ARGUMENT. The CDO
 * body is framed as an object payload without a lazy-object GUID marker: its
 * authoritative script-serialization range must contain a valid
 * None-terminated tagged stream, and any opaque prefix or trailing native
 * bytes (including sparse-class-data bytes) are left untouched and are not
 * interpreted. The tagged stream is matched against caller-supplied schema
 * and field/default context with the same property-delta rules as
 * uasset_package_resolve_property_delta: omitted fields become defaults only when
 * exact default bytes are supplied, skipped tags require usable default bytes,
 * and unresolved fields are reported without fabricating engine defaults.
 * Save-context classification and eligibility diagnostics are exposed through
 * the delta result. The package is read-only; no export payload byte is
 * modified. On failure *out_result is unchanged. Release the result with
 * uasset_property_delta_result_release. error may be NULL.
 */
UASSET_API uasset_status uasset_package_resolve_cdo_properties(const uasset_package* package, uint32_t export_index,
                                                   const uasset_schema_list* schema,
                                                   const uasset_property_delta_context* context,
                                                   uasset_property_delta_result** out_result,
                                                   uasset_error* error);

/**
 * Copies the validated CDO payload framing record for one export.
 *
 * Requires the export to carry the class-default-object flag. On success
 * out_info reports opaque prefix/script/native-tail boundaries in export
 * payload coordinates; uninterpreted bytes remain accessible through the
 * ordinary export-payload and object-payload byte views. Non-CDO exports
 * return UASSET_ERROR_INVALID_ARGUMENT, malformed CDO frames return their framing
 * error, and unsupported framing returns UASSET_ERROR_UNSUPPORTED_OPERATION. On
 * failure out_info is unchanged. error may be NULL.
 */
UASSET_API uasset_status uasset_package_get_cdo_properties_frame(const uasset_package* package,
                                                     uint32_t export_index,
                                                     uasset_object_payload_info* out_info,
                                                     uasset_error* error);

#ifdef __cplusplus
}
#endif
#endif /* LIBUASSET_ADVANCED_PROPERTY_CDO_PROPERTIES_H */
