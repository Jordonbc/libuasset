// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_authoring.h>

int main(void) {
    uasset_object_payload_authoring_desc desc = {0};
    desc.struct_size = sizeof desc;
    (void)uasset_package_author_object_payload;
    return desc.struct_size == sizeof desc ? 0 : 1;
}
