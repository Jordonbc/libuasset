// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/audio_umg_conformance.h>

int main(void) {
    uasset_audio_flags_info flags = {0};
    uasset_audio_cue_point_desc desc = {0};
    uasset_conformance_gates gates = {0};
    flags.struct_size = (uint32_t)sizeof(flags);
    desc.struct_size = (uint32_t)sizeof(desc);
    gates.struct_size = (uint32_t)sizeof(gates);
    uasset_conformance_cue_points_release(NULL);
    uasset_conformance_chunk_seek_table_release(NULL);
    uasset_conformance_nne_model_data_release(NULL);
    return flags.struct_size == sizeof(flags) && desc.struct_size == sizeof(desc) &&
                   gates.struct_size == sizeof(gates)
               ? 0
               : 1;
}
