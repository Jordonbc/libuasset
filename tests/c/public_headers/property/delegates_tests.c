// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/delegates.h>

int main(void) {
    uasset_delegate_payload_hook hook = {0};
    hook.struct_size = (uint32_t)sizeof(hook);
    uasset_delegate_list_value* list = NULL;
    uasset_delegate_list_release(list);
    return hook.struct_size == (uint32_t)sizeof(hook) && list == NULL ? 0 : 1;
}
