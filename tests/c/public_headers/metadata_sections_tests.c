#include <libuasset/libuasset_metadata_sections.h>

int main(void) {
    lu_soft_path_decoded* out_key = NULL;
    const lu_status status = lu_package_get_metadata_object_key(NULL, 0U, out_key, NULL);
    lu_offset_table_range_info range = {0};
    range.struct_size = (uint32_t)sizeof(range);
    return status == LU_ERROR_INVALID_ARGUMENT &&
                   lu_package_offset_table_range_count(NULL) == 0U &&
                   range.struct_size == sizeof(range)
               ? 0
               : 1;
}
