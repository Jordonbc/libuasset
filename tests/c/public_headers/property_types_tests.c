#include <libuasset/libuasset_property_types.h>

int main(void) {
    lu_property_type_name_info info = {0};
    const lu_status status =
        lu_property_type_classify_name("IntProperty", &info, NULL);
    return status == LU_OK && info.struct_size == sizeof(info) &&
                   info.encoding == LU_PROPERTY_TYPE_ENCODING_INT32 &&
                   info.is_tag_type_name == 1U
               ? 0
               : 1;
}
