#include <libuasset/libuasset_data_layers.h>

int main(void) {
    uint32_t state = 99U;
    const lu_status status = lu_data_layer_runtime_state_from_cvar(0, &state, NULL);
    return status == LU_OK && state == LU_DATA_LAYER_RUNTIME_UNLOADED ? 0 : 1;
}
