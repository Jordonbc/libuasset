#include <libuasset/libuasset_umg.h>

int main(void) {
    lu_umg_widget_tree_info info = {0};
    info.struct_size = (uint32_t)sizeof(info);
    lu_umg_widget_tree_release(NULL);
    return info.struct_size == sizeof(info) &&
                   LU_UMG_WIDGET_HOLDER_UNKNOWN == 0U
               ? 0
               : 1;
}
