#include <libuasset/libuasset_summary_metadata.h>

int main(void) {
    lu_package_summary_metadata metadata = {0};
    const lu_status status = lu_package_get_summary_metadata(NULL, &metadata, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && metadata.struct_size == 0U ? 0 : 1;
}
