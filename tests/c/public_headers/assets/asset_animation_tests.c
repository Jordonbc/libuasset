// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_animation.h>

int main(void) {
    const uint32_t storage = UASSET_CURVE_NAME_STORAGE_DDC_FSTRING;
    uasset_anim_compressed_header_info header = {0};
    header.struct_size = (uint32_t)sizeof(header);
    uasset_anim_compressed_data_release(NULL);
    return (storage == 1U && uasset_anim_compressed_data_track_count(NULL) == 0U &&
            header.struct_size == sizeof(header))
               ? 0
               : 1;
}
