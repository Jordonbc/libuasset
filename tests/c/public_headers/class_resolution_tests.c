#include <libuasset/libuasset_class_resolution.h>

int main(void) {
    lu_resolved_class_schema* schema = NULL;
    lu_error error = {0};
    const lu_status resolve_status =
        lu_package_resolve_class_schema(NULL, 0, NULL, &schema, &error);
    const lu_status info_status =
        lu_resolved_class_schema_get_info(NULL, NULL, &error);
    lu_resolved_class_schema_release(schema);
    lu_resolved_class_schema_release(NULL);

    lu_class_property_resolution_request request = {0};
    request.struct_size = (uint32_t)sizeof(request);
    lu_property_delta_result* result = NULL;
    const lu_status property_status =
        lu_package_resolve_class_properties(NULL, &request, &result, &error);

    return resolve_status == LU_ERROR_INVALID_ARGUMENT && schema == NULL &&
                   info_status == LU_ERROR_INVALID_ARGUMENT &&
                   property_status == LU_ERROR_INVALID_ARGUMENT && result == NULL &&
                   lu_resolved_class_schema_field_count(NULL) == 0U &&
                   lu_resolved_class_schema_schema_node_count(NULL) == 0U &&
                   lu_resolved_class_schema_nested_struct_count(NULL) == 0U &&
                   sizeof(lu_resolved_class_schema_info) != 0U &&
                   sizeof(lu_resolved_class_field_info) != 0U &&
                   sizeof(lu_class_property_resolution_request) != 0U
               ? 0
               : 1;
}
