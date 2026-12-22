#include <libuasset/libuasset_texture_readers.h>

int main(void) {
    const uint8_t flags[2] = {0U, 0U};
    lu_texture_native_info info = {0};
    size_t consumed = 0U;
    const lu_status status =
        lu_texture_native_decode(0U, flags, sizeof(flags), &info, &consumed, NULL);
    return status == LU_OK && consumed == sizeof(flags) &&
                   info.struct_size == sizeof(info) && info.opaque_tail_size == 0U
               ? 0
               : 1;
}
