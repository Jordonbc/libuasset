#include <libuasset/advanced/property/compact_string.h>

int main(void) {
    uint32_t encoding = 0U;
    uint8_t* bytes = NULL;
    size_t size = 0U;
    const lu_status status =
        lu_package_get_compact_string_property(NULL, NULL, 0U, &encoding, &bytes, &size, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && bytes == NULL && size == 0U ? 0 : 1;
}
