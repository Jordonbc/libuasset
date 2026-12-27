// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/struct_decode.h>

int main(void) {
    uasset_struct_field_desc field = {0};
    field.array_dim = 1U;
    return field.array_dim == 1U && sizeof(field) > 0U ? 0 : 1;
}
