// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_native.h>

int main(void) {
    uasset_anim_compressed_data_info compressed = {0};
    uasset_anim_compressed_sequence_info sequence = {0};
    compressed.struct_size = (uint32_t)sizeof(compressed);
    sequence.struct_size = (uint32_t)sizeof(sequence);
    return compressed.struct_size == sizeof(compressed) && sequence.struct_size == sizeof(sequence)
               ? 0
               : 1;
}
