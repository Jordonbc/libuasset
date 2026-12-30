// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/references.h>

int main(void) {
    uasset_package_reference_coverage_info coverage = {0};
    uasset_package_reference_maps maps = {0};
    const uasset_status scan = uasset_package_scan_references(NULL, &coverage, NULL);
    const uasset_status remap = uasset_package_remap_references(NULL, &maps, NULL);
    const uasset_status refresh = uasset_package_refresh_dependencies(NULL, NULL);
    return scan == UASSET_ERROR_INVALID_ARGUMENT && remap == UASSET_ERROR_INVALID_ARGUMENT &&
                   refresh == UASSET_ERROR_INVALID_ARGUMENT && coverage.struct_size == 0U &&
                   maps.struct_size == 0U
               ? 0
               : 1;
}
