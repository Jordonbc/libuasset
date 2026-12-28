// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/world/world_class_ancestry.h>

int main(void) {
    uasset_class_ancestry_info info = {0};
    const uasset_status status =
        uasset_package_resolve_class_ancestry(NULL, 0, "/Script/Engine.Actor", NULL, &info, NULL);
    const uasset_status export_status = uasset_package_resolve_export_class_ancestry(
        NULL, 0U, "/Script/Engine.Actor", NULL, &info, NULL);
    const int state_ok =
        UASSET_CLASS_ANCESTRY_CONFIRMED_COMPATIBLE !=
            UASSET_CLASS_ANCESTRY_CONFIRMED_INCOMPATIBLE &&
        UASSET_CLASS_ANCESTRY_UNRESOLVED != UASSET_CLASS_ANCESTRY_UNSUPPORTED &&
        UASSET_CLASS_ANCESTRY_REASON_BASE_MATCH != UASSET_CLASS_ANCESTRY_REASON_CHAIN_ROOT;
    return status == UASSET_ERROR_INVALID_ARGUMENT &&
                   export_status == UASSET_ERROR_INVALID_ARGUMENT && info.struct_size == 0U &&
                   state_ok
               ? 0
               : 1;
}
