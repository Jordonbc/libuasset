// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/ftext.h>

int main(void) {
    uasset_ftext_decode_gates gates = {0};
    gates.struct_size = (uint32_t)sizeof(gates);
    return gates.struct_size == (uint32_t)sizeof(gates) && UASSET_FTEXT_GATE_PRESENT == 2U ? 0 : 1;
}
