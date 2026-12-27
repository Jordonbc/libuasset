// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/animation_blueprint.h>

int main(void) {
    uasset_animation_blueprint_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    return info.struct_size == sizeof(info) &&
                   UASSET_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS == 2U
               ? 0
               : 1;
}
