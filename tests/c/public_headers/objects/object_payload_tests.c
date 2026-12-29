// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_payload.h>

int main(void) {
    uasset_object_payload* payload = NULL;
    uasset_reflected_property_rule rule;
    uasset_object_payload_compose_desc desc;
    rule.flags = 0U;
    desc.struct_size = sizeof desc;
    (void)rule;
    (void)desc;
    uasset_object_payload_release(payload);
    (void)uasset_package_encode_object_payload;
    (void)uasset_package_encode_reflected_property_stream;
    return 0;
}
