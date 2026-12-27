// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/data_table.h>
#include <libuasset/advanced/schema/external_schema.h>

int main(void) {
    uasset_external_schema_context_limits limits = {0};
    limits.struct_size = (uint32_t)sizeof(limits);
    uasset_external_schema_context* context = NULL;
    uasset_error error = {0};
    if (uasset_external_schema_context_create(&limits, &context, &error) != UASSET_OK ||
        context == NULL) {
        return 1;
    }
    const uint32_t package_count = uasset_external_schema_context_package_count(context);
    const uasset_status add_status =
        uasset_external_schema_context_add_package(context, NULL, NULL, NULL);
    const uasset_status decode_status =
        uasset_package_decode_data_table_row_values_resolved_with_context(NULL, NULL, 0U, context,
                                                                          NULL, NULL);
    const uasset_status remove_status =
        uasset_external_schema_context_remove_package(context, NULL, NULL);
    const uasset_status clear_status = uasset_external_schema_context_clear(context, NULL);
    uasset_external_schema_context_release(context);
    uasset_external_schema_context_release(NULL);
    return package_count == 0U && add_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   decode_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   remove_status == UASSET_ERROR_INVALID_ARGUMENT && clear_status == UASSET_OK &&
                   sizeof(uasset_external_schema_context_limits) != 0U
               ? 0
               : 1;
}
