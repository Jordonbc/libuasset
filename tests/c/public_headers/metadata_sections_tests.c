#include <libuasset/libuasset_metadata_sections.h>

int main(void) {
    lu_soft_path_decoded* out_key = NULL;
    const lu_status status = lu_package_get_metadata_object_key(NULL, 0U, out_key, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT ? 0 : 1;
}
