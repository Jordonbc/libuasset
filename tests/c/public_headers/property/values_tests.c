// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/values.h>

static uasset_status unused_resolver(void* user_data, const char* enum_path,
                                     const uasset_enum_schema** out_schema, uasset_error* error) {
    (void)user_data;
    (void)enum_path;
    (void)out_schema;
    (void)error;
    return UASSET_ERROR_SCHEMA_UNRESOLVED;
}

int main(void) {
    uasset_value_decode_options options = {0};
    options.struct_size = (uint32_t)sizeof(options);
    options.enum_resolver = unused_resolver;
    const uasset_status status =
        uasset_package_decode_property_value_with_options(NULL, NULL, 0U, &options, NULL, NULL);
    const uasset_status export_status = uasset_package_decode_export_property_value_with_options(
        NULL, 0U, 0U, &options, NULL, NULL);
    return UASSET_VALUE_FLAG_ENUM_RESOLVED == (1U << 10) &&
                   options.enum_resolver == unused_resolver &&
                   status == UASSET_ERROR_INVALID_ARGUMENT &&
                   export_status == UASSET_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
