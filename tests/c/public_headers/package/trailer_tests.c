// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/trailer.h>

int main(void) {
    uasset_trailer_payload_entry_info info;
    info.struct_size = sizeof info;
    (void)info;
    (void)uasset_package_get_trailer_payload_entry;
    (void)uasset_package_find_trailer_payload_by_id;
    (void)uasset_package_validate_trailer_payloads;
    return 0;
}
