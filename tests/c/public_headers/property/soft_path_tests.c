// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/soft_path.h>

int main(void) {
    uasset_soft_path_value value;
    value.table_index = -1;
    (void)value;
    (void)uasset_package_decode_soft_path_value;
    (void)uasset_package_get_soft_path_property;
    (void)uasset_package_set_soft_path_property_index;
    (void)uasset_package_set_soft_path_property_inline;
    (void)uasset_package_clear_soft_path_property_to_null;
    (void)uasset_package_encode_soft_path_value;
    return 0;
}
