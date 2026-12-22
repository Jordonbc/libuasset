#include <libuasset/libuasset_string_validation.h>

int main(void) {
    const uint8_t empty[4] = {0U, 0U, 0U, 0U};
    lu_string_wire_validation_info info = {0};
    size_t consumed = 0U;
    const lu_status status =
        lu_fstring_validate_wire(0U, empty, sizeof(empty), 0U, &info, &consumed, NULL);
    return status == LU_OK && consumed == sizeof(empty) &&
                   info.struct_size == sizeof(info) &&
                   info.kind == LU_STRING_WIRE_FSTRING_EMPTY
               ? 0
               : 1;
}
