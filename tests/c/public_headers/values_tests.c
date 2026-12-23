#include <libuasset/libuasset_values.h>

static lu_status unused_resolver(void* user_data, const char* enum_path,
                                 const lu_enum_schema** out_schema, lu_error* error) {
    (void)user_data;
    (void)enum_path;
    (void)out_schema;
    (void)error;
    return LU_ERROR_SCHEMA_UNRESOLVED;
}

int main(void) {
    lu_value_decode_options options = {0};
    options.struct_size = (uint32_t)sizeof(options);
    options.enum_resolver = unused_resolver;
    const lu_status status = lu_package_decode_property_value_with_options(
        NULL, NULL, 0U, &options, NULL, NULL);
    const lu_status export_status = lu_package_decode_export_property_value_with_options(
        NULL, 0U, 0U, &options, NULL, NULL);
    return LU_VALUE_FLAG_ENUM_RESOLVED == (1U << 10) && options.enum_resolver == unused_resolver &&
                   status == LU_ERROR_INVALID_ARGUMENT &&
                   export_status == LU_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
