#include <libuasset/advanced/package/metadata_views.h>

int main(void) {
    lu_fstring_view view = {0};
    const lu_status status = lu_package_get_name_view(NULL, 0U, &view, NULL);
    return status == LU_ERROR_INVALID_ARGUMENT && view.form == 0U && view.units == 0U ? 0 : 1;
}
