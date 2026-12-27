// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/assets/audio_assets.h>

int main(void) {
    uasset_audio_asset_composition info = {0};
    const uasset_status status =
        uasset_audio_asset_classify("/Script/Engine.SoundBase", &info, NULL);
    return status == UASSET_OK && info.struct_size == sizeof(info) &&
                   info.family == UASSET_ASSET_FAMILY_SOUND_BASE
               ? 0
               : 1;
}
