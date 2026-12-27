// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/container_semantics.h>

int main(void) {
    uasset_value_type_desc descriptor = {0};
    uasset_property_value* value = NULL;
    descriptor.struct_size = (uint32_t)sizeof(descriptor);
    const uasset_status status = uasset_package_decode_container_value_with_schema(
        NULL, NULL, 0U, &descriptor, &value, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && value == NULL ? 0 : 1;
}
