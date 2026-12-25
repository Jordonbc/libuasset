#include <libuasset/advanced/property/container_values.h>

int main(void) {
    lu_value_type_desc descriptor = {0};
    lu_property_value* value = NULL;
    descriptor.struct_size = (uint32_t)sizeof(descriptor);
    const lu_status status =
        lu_package_decode_container_value_with_schema(NULL, NULL, 0U, &descriptor, &value, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && value == NULL ? 0 : 1;
}
