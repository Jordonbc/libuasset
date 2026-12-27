// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/package/metadata_views.h>

int main(void) {
    uasset_fstring_view view = {0};
    const uasset_status status = uasset_package_get_name_view(NULL, 0U, &view, NULL);
    return status == UASSET_ERROR_INVALID_ARGUMENT && view.form == 0U && view.units == 0U ? 0 : 1;
}
