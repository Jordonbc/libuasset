// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/tagged_native.h>

int main(void) {
    uasset_tagged_stream_range range = {0};
    uasset_float_struct_value value = {0};
    value.kind = UASSET_FLOAT_STRUCT_VECTOR;
    return range.length == 0U && value.kind == UASSET_FLOAT_STRUCT_VECTOR ? 0 : 1;
}
