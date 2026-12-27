// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/value_convert.h>

static uasset_status unused_resolver(void* user_data, const char* enum_path,
                                     const uasset_enum_schema** out_schema, uasset_error* error) {
    (void)user_data;
    (void)enum_path;
    (void)out_schema;
    (void)error;
    return UASSET_ERROR_SCHEMA_UNRESOLVED;
}

int main(void) {
    uasset_conversion_diagnostic_info info = {0};
    uasset_value_type_desc destination = {0};
    uasset_value_decode_options options = {0};
    options.struct_size = (uint32_t)sizeof(options);
    options.enum_resolver = unused_resolver;
    const uasset_status status =
        uasset_property_value_get_conversion_diagnostic(NULL, 0U, &info, NULL, NULL);
    const uasset_status decode_status = uasset_package_decode_property_value_as_with_options(
        NULL, NULL, 0U, &destination, &options, NULL, NULL);
    return info.struct_size == 0U && destination.struct_size == 0U &&
                   options.enum_resolver == unused_resolver &&
                   status == UASSET_ERROR_INVALID_ARGUMENT &&
                   decode_status == UASSET_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
