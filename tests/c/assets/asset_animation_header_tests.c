// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/asset_animation.h>
#include <libuasset/advanced/assets/asset_types.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    const uasset_curve_name_storage storage = UASSET_CURVE_NAME_STORAGE_DDC_FSTRING;
    uasset_anim_compressed_header_info header;
    memset(&header, 0, sizeof(header));
    header.struct_size = (uint32_t)sizeof(header);
    uasset_anim_sequence_compressed_info sequence;
    memset(&sequence, 0, sizeof(sequence));
    sequence.struct_size = (uint32_t)sizeof(sequence);
    uasset_anim_track_skeleton_pair pair;
    memset(&pair, 0, sizeof(pair));
    pair.track_index = 4;
    pair.bone_tree_index = 7;

    if ((int)storage != 1 || header.struct_size != (uint32_t)sizeof(header) ||
        sequence.struct_size != (uint32_t)sizeof(sequence)) {
        return 1;
    }
    if (uasset_anim_compressed_header_decode(0U, NULL, 0U, 0U, 0U, NULL, NULL, NULL) !=
        UASSET_ERROR_INVALID_ARGUMENT) {
        fprintf(stderr, "animation header decode symbol mismatch\n");
        return 1;
    }
    if (uasset_package_decode_anim_sequence_compressed(NULL, 0U, 0U, 0U, NULL, NULL, NULL) !=
        UASSET_ERROR_INVALID_ARGUMENT) {
        fprintf(stderr, "anim sequence decode symbol mismatch\n");
        return 1;
    }
    return pair.track_index == 4 && pair.bone_tree_index == 7 ? 0 : 1;
}
