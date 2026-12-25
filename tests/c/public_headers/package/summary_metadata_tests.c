#include <libuasset/advanced/package/summary_metadata.h>

#include <stdint.h>
#include <string.h>

int main(void) {
    lu_package_summary_metadata metadata;
    memset(&metadata, 0x5A, sizeof(metadata));
    const lu_package_summary_metadata before = metadata;
    const lu_status status = lu_package_get_summary_metadata(NULL, &metadata, NULL);
    if (status != LU_ERROR_INVALID_ARGUMENT || memcmp(&metadata, &before, sizeof(metadata)) != 0) {
        return 1;
    }
    lu_package_summary_metadata defaults = {0};
    return defaults.struct_size == 0U && defaults.total_header_size == 0 &&
                   defaults.bulk_data_start_offset == 0 && defaults.payload_toc_offset == 0 &&
                   defaults.data_resource_offset == 0
               ? 0
               : 1;
}
