// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/animation_sequence_bounds.h>

int main(void) {
    uasset_anim_compressed_bounds_info bounds = {0};
    bounds.struct_size = (uint32_t)sizeof(bounds);
    uasset_anim_sequence_compressed_bounds_info sequence = {0};
    sequence.struct_size = (uint32_t)sizeof(sequence);
    const uasset_status status = uasset_anim_compressed_inspect_bounds(0U, 0, 0U, 0U, 0U, 0, 0);
    return bounds.struct_size == sizeof(bounds) && sequence.struct_size == sizeof(sequence) &&
                   status == UASSET_ERROR_INVALID_ARGUMENT &&
                   UASSET_ANIM_COMPRESSED_BOUNDS_OPAQUE_TAIL_PRESENT != 0U &&
                   UASSET_ANIM_COMPRESSED_BOUNDS_BULK_INLINE_PAYLOAD == (1U << 2)
               ? 0
               : 1;
}
