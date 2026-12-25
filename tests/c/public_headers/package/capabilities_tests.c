#include <libuasset/advanced/package/capabilities.h>

int main(void) {
    lu_capabilities capabilities = {0};
    const uint32_t version = lu_abi_version();
    const char* version_string = lu_abi_version_string();
    const lu_status status = lu_library_get_capabilities(NULL, NULL);
    return version == LU_ABI_VERSION && version_string != NULL &&
                   status == LU_ERROR_INVALID_ARGUMENT && capabilities.struct_size == 0U
               ? 0
               : 1;
}
