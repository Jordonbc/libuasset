// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/property_types.h>

int main(void) {
    uasset_property_type_name_info info = {0};
    const uasset_status status = uasset_property_type_classify_name("IntProperty", &info, NULL);
    return status == UASSET_OK && info.struct_size == sizeof(info) &&
                   info.encoding == UASSET_PROPERTY_TYPE_ENCODING_INT32 &&
                   info.is_tag_type_name == 1U
               ? 0
               : 1;
}
