#include <libuasset/advanced/assets/static_mesh_reader.h>

int main(void) {
    lu_static_mesh_native_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    const lu_status status = lu_static_mesh_native_validate_uncooked(&info, NULL);
    return status == LU_OK && info.struct_size == sizeof(info) ? 0 : 1;
}
