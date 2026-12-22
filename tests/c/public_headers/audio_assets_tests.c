#include <libuasset/libuasset_audio_assets.h>

int main(void) {
    lu_audio_asset_composition info = {0};
    const lu_status status =
        lu_audio_asset_classify("/Script/Engine.SoundBase", &info, NULL);
    return status == LU_OK && info.struct_size == sizeof(info) &&
                   info.family == LU_ASSET_FAMILY_SOUND_BASE
               ? 0
               : 1;
}
