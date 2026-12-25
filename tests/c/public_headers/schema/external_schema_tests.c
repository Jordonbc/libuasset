#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/schema/external_schema.h>

int main(void) {
    lu_external_schema_context_limits limits = {0};
    limits.struct_size = (uint32_t)sizeof(limits);
    lu_external_schema_context* context = NULL;
    lu_error error = {0};
    if (lu_external_schema_context_create(&limits, &context, &error) != LU_OK || context == NULL) {
        return 1;
    }
    const uint32_t package_count = lu_external_schema_context_package_count(context);
    const lu_status add_status = lu_external_schema_context_add_package(context, NULL, NULL, NULL);
    const lu_status decode_status = lu_package_decode_data_table_row_values_resolved_with_context(
        NULL, NULL, 0U, context, NULL, NULL);
    const lu_status remove_status = lu_external_schema_context_remove_package(context, NULL, NULL);
    const lu_status clear_status = lu_external_schema_context_clear(context, NULL);
    lu_external_schema_context_release(context);
    lu_external_schema_context_release(NULL);
    return package_count == 0U && add_status == LU_ERROR_INVALID_ARGUMENT &&
                   decode_status == LU_ERROR_INVALID_ARGUMENT &&
                   remove_status == LU_ERROR_INVALID_ARGUMENT && clear_status == LU_OK &&
                   sizeof(lu_external_schema_context_limits) != 0U
               ? 0
               : 1;
}
