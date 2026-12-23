#include <libuasset/libuasset_validation_policy.h>

int main(void) {
    lu_open_options open_options = {0};
    lu_write_options write_options = {0};
    return open_options.validation_mode == LU_VALIDATION_MODE_LENIENT &&
                   write_options.verify_after_write == 0U
               ? 0
               : 1;
}
