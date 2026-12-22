#include <libuasset/libuasset_tagged_bounds.h>

int main(void) {
    lu_tagged_box2d_value value = {0};
    const lu_status status = lu_package_get_tagged_box2d_property(
        NULL, NULL, 0U, &value, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && value.kind == 0U &&
                   LU_TAGGED_BOX2D != LU_TAGGED_BOX2F
               ? 0
               : 1;
}
