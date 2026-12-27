// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/blueprint/blueprint_objects.h>

int main(void) {
    uasset_blueprint_object* object = NULL;
    uasset_blueprint_variable* variable = NULL;
    uasset_blueprint_tag_info tag = {0};
    uasset_blueprint_guid_entry guid_entry = {0};
    uasset_blueprint_object_release(object);
    uasset_blueprint_variable_release(variable);
    uasset_blueprint_tag_info_release(&tag);
    uasset_blueprint_guid_entry_release(&guid_entry);
    return 0;
}
