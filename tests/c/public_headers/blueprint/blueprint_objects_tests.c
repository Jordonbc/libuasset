#include <libuasset/advanced/blueprint/blueprint_objects.h>

int main(void) {
    lu_blueprint_object* object = NULL;
    lu_blueprint_variable* variable = NULL;
    lu_blueprint_tag_info tag = {0};
    lu_blueprint_guid_entry guid_entry = {0};
    lu_blueprint_object_release(object);
    lu_blueprint_variable_release(variable);
    lu_blueprint_tag_info_release(&tag);
    lu_blueprint_guid_entry_release(&guid_entry);
    return 0;
}
