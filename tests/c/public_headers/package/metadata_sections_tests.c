// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_sections.h>

int main(void) {
    uasset_soft_path_decoded out_key = {0};
    const uasset_status status = uasset_package_get_metadata_object_key(NULL, 0U, &out_key, NULL);
    uasset_soft_path_decoded_release(&out_key);
    uasset_offset_table_range_info range = {0};
    range.struct_size = (uint32_t)sizeof(range);
    uasset_name_ref name = {0};
    const uasset_status soft_name_status =
        uasset_package_get_soft_package_reference(NULL, 0U, &name, NULL);
    uasset_string path = {0};
    const uasset_status soft_path_status =
        uasset_package_get_soft_object_path(NULL, 0U, &path, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT &&
                   soft_name_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   soft_path_status == UASSET_ERROR_INVALID_ARGUMENT &&
                   uasset_package_depends_export_count(NULL) == 0U &&
                   uasset_package_depends_count(NULL, 0U, NULL) == 0U &&
                   uasset_package_soft_package_reference_count(NULL) == 0U &&
                   uasset_package_soft_object_path_count(NULL) == 0U &&
                   uasset_package_offset_table_range_count(NULL) == 0U &&
                   range.struct_size == sizeof(range)
               ? 0
               : 1;
}
