// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/property/native_structs.h>

int main(void) {
    uasset_native_struct_selection_info info = {0};
    uasset_native_struct_format format = {0};
    uasset_native_struct_options options = {0};
    uasset_native_struct_entry entry = {0};
    uasset_native_struct_value value = {0};
    uasset_native_struct* decoded = NULL;
    info.struct_size = (uint32_t)sizeof(info);
    format.struct_size = (uint32_t)sizeof(format);
    options.struct_size = (uint32_t)sizeof(options);
    entry.struct_size = (uint32_t)sizeof(entry);
    value.struct_size = (uint32_t)sizeof(value);
    const uasset_status select_status =
        uasset_native_struct_select("FInstancedStruct", &info, NULL);
    const uasset_status decode_status = uasset_native_struct_decode(NULL, NULL, 0U, &decoded, NULL);
    uasset_native_struct_release(NULL);
    return select_status == UASSET_OK && info.struct_size == sizeof(info) &&
                   info.kind == UASSET_NATIVE_STRUCT_INSTANCED_STRUCT &&
                   decode_status == UASSET_ERROR_INVALID_ARGUMENT && decoded == NULL &&
                   format.struct_size == sizeof(format) && options.struct_size == sizeof(options) &&
                   entry.struct_size == sizeof(entry) && value.struct_size == sizeof(value) &&
                   UASSET_NATIVE_STRUCT_FIELD_PATH == 45U &&
                   UASSET_NATIVE_STRUCT_PER_PLATFORM_FRAME_RATE == 46U &&
                   UASSET_NATIVE_STRUCT_SOFT_OBJECT_PATH == 47U &&
                   UASSET_NATIVE_STRUCT_SOFT_CLASS_PATH == 48U
               ? 0
               : 1;
}
