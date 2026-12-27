// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/capabilities.h>

int main(void) {
    uasset_capabilities capabilities = {0};
    const uint32_t version = uasset_abi_version();
    const char* version_string = uasset_abi_version_string();
    const uasset_status status = uasset_library_get_capabilities(NULL, NULL);
    return version == UASSET_ABI_VERSION && version_string != NULL &&
                   status == UASSET_ERROR_INVALID_ARGUMENT && capabilities.struct_size == 0U
               ? 0
               : 1;
}
