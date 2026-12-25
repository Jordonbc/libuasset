#include <libuasset/advanced/package/export_prefix.h>

int main(void) {
    lu_export_prefix_info info = {0};
    const lu_status status = lu_package_detect_export_property_prefix(NULL, 0U, &info, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && info.struct_size == 0U ? 0 : 1;
}
