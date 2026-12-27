// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/schema/class_resolution.h>

int main(void) {
    uasset_resolved_class_schema* schema = NULL;
    uasset_error error = {0};
    const uasset_status resolve_status =
        uasset_package_resolve_class_schema(NULL, 0, NULL, &schema, &error);
    const uasset_status info_status = uasset_resolved_class_schema_get_info(NULL, NULL, &error);
    uasset_resolved_class_schema_release(schema);
    uasset_resolved_class_schema_release(NULL);

    uasset_class_property_resolution_request request = {0};
    request.struct_size = (uint32_t)sizeof(request);
    uasset_property_delta_result* result = NULL;
    const uasset_status property_status =
        uasset_package_resolve_class_properties(NULL, &request, &result, &error);

    return resolve_status == UASSET_ERROR_INVALID_ARGUMENT && schema == NULL &&
                   info_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   property_status == UASSET_ERROR_INVALID_ARGUMENT && result == NULL &&
                   uasset_resolved_class_schema_field_count(NULL) == 0U &&
                   uasset_resolved_class_schema_schema_node_count(NULL) == 0U &&
                   uasset_resolved_class_schema_nested_struct_count(NULL) == 0U &&
                   sizeof(uasset_resolved_class_schema_info) != 0U &&
                   sizeof(uasset_resolved_class_field_info) != 0U &&
                   sizeof(uasset_class_property_resolution_request) != 0U
               ? 0
               : 1;
}
