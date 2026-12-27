// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/binary_primitives.h>

int main(void) {
    const uint8_t packed[2] = {0x59U, 0x04U};
    uint32_t value = 0U;
    size_t consumed = 0U;
    const uasset_status status =
        uasset_packed_u32_decode(packed, sizeof(packed), &value, &consumed, NULL);
    return status == UASSET_OK && value == 300U && consumed == sizeof(packed) ? 0 : 1;
}
