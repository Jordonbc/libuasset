#include <libuasset/libuasset_value_convert.h>

static lu_status unused_resolver(void* user_data, const char* enum_path,
                                 const lu_enum_schema** out_schema, lu_error* error) {
    (void)user_data;
    (void)enum_path;
    (void)out_schema;
    (void)error;
    return LU_ERROR_SCHEMA_UNRESOLVED;
}

int main(void) {
    lu_conversion_diagnostic_info info = {0};
    lu_value_type_desc destination = {0};
    lu_value_decode_options options = {0};
    options.struct_size = (uint32_t)sizeof(options);
    options.enum_resolver = unused_resolver;
    const lu_status status = lu_property_value_get_conversion_diagnostic(NULL, 0U, &info, NULL,
                                                                         NULL);
    const lu_status decode_status = lu_package_decode_property_value_as_with_options(
        NULL, NULL, 0U, &destination, &options, NULL, NULL);
    return info.struct_size == 0U && destination.struct_size == 0U &&
                   options.enum_resolver == unused_resolver &&
                   status == LU_ERROR_INVALID_ARGUMENT &&
                   decode_status == LU_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
