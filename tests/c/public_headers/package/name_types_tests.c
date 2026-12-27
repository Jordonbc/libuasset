// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/name_types.h>

int main(void) {
    uasset_name_ref reference = {0};
    reference.index = 1;
    reference.number = 2;
    return reference.index == 1 && reference.number == 2 ? 0 : 1;
}
