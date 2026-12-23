#include <libuasset/libuasset_animation_blueprint.h>

int main(void) {
    lu_animation_blueprint_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    return info.struct_size == sizeof(info) &&
                   LU_ANIMATION_BLUEPRINT_VARIANT_GENERATED_CLASS == 2U
               ? 0
               : 1;
}
