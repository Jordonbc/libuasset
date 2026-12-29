// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint.h>

int main(void) {
    uasset_blueprint_pin_type_desc pin_type;
    uasset_blueprint_pin_desc pin;
    uasset_blueprint_pin_array_entry entry;
    pin_type.struct_size = sizeof pin_type;
    pin.struct_size = sizeof pin;
    entry.is_null = 1U;
    (void)pin_type;
    (void)pin;
    (void)entry;
    (void)uasset_blueprint_encode_terminal_type;
    (void)uasset_blueprint_encode_pin_type;
    (void)uasset_blueprint_encode_pin_ref;
    (void)uasset_blueprint_encode_pin_ref_array;
    (void)uasset_blueprint_encode_pin;
    (void)uasset_blueprint_encode_pin_array;
    return 0;
}
