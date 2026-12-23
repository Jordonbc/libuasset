#include <libuasset/libuasset_value_convert.h>

int main(void) {
    lu_conversion_diagnostic_info info = {0};
    lu_value_type_desc destination = {0};
    const lu_status status =
        lu_property_value_get_conversion_diagnostic(NULL, 0U, &info, NULL, NULL);
    (void)status;
    return info.struct_size == 0U && destination.struct_size == 0U ? 0 : 1;
}
