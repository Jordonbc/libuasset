#include <libuasset/libuasset_enum_property.h>

int main(void) {
    lu_stored_enum_value raw = {0};
    const lu_status status =
        lu_package_get_enum_property(NULL, NULL, 0U, &raw, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && raw.kind == 0U &&
                   LU_ENUM_STRONG == 2U
               ? 0
               : 1;
}
