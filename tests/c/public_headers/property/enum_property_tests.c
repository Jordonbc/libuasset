// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/enum_property.h>

int main(void) {
    uasset_stored_enum_value raw = {0};
    const uasset_status status = uasset_package_get_enum_property(NULL, NULL, 0U, &raw, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && raw.kind == 0U && UASSET_ENUM_STRONG == 2U
               ? 0
               : 1;
}
