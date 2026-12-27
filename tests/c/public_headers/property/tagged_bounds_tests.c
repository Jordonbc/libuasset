// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/tagged_bounds.h>

int main(void) {
    uasset_tagged_box2d_value value = {0};
    const uasset_status status =
        uasset_package_get_tagged_box2d_property(NULL, NULL, 0U, &value, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && value.kind == 0U &&
                   UASSET_TAGGED_BOX2D != UASSET_TAGGED_BOX2F
               ? 0
               : 1;
}
