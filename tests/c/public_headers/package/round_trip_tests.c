// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/round_trip.h>

int main(void) {
    uasset_preservation_level level = UASSET_PRESERVATION_SEMANTIC;
    uint8_t* data = NULL;
    size_t size = 0U;
    const uasset_status status =
        uasset_package_write_memory_with_level(NULL, NULL, &level, &data, &size, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && data == NULL && size == 0U &&
                   UASSET_PRESERVATION_BYTE_IDENTICAL == 0U &&
                   UASSET_PRESERVATION_STRUCTURALLY_PRESERVING == 1U &&
                   UASSET_PRESERVATION_SEMANTIC == 2U
               ? 0
               : 1;
}
