// SPDX-License-Identifier: MPL-2.0

#include <libuasset/libuasset.h>

int main(void) {
    uasset_open_options open_options = {0};
    uasset_write_options write_options = {0};
    return open_options.validation_mode == UASSET_VALIDATION_MODE_LENIENT &&
                   write_options.verify_after_write == 0U
               ? 0
               : 1;
}
