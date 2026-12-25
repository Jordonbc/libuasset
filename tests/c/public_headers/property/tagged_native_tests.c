#include <libuasset/advanced/property/tagged_native.h>

int main(void) {
    lu_tagged_stream_range range = {0};
    lu_float_struct_value value = {0};
    value.kind = LU_FLOAT_STRUCT_VECTOR;
    return range.length == 0U && value.kind == LU_FLOAT_STRUCT_VECTOR ? 0 : 1;
}
