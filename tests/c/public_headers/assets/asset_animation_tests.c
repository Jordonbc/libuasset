#include <libuasset/advanced/assets/asset_animation.h>

int main(void) {
    const uint32_t storage = LU_CURVE_NAME_STORAGE_DDC_FSTRING;
    lu_anim_compressed_header_info header = {0};
    header.struct_size = (uint32_t)sizeof(header);
    lu_anim_compressed_data_release(NULL);
    return (storage == 1U && lu_anim_compressed_data_track_count(NULL) == 0U &&
            header.struct_size == sizeof(header))
               ? 0
               : 1;
}
