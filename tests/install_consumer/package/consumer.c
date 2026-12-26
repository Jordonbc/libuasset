#include <libuasset/libuasset.h>

#include <stdio.h>
#include <string.h>

int main(void) {
const char* project = uasset_project_name();
const char* version = uasset_version_string();
const char* status = uasset_status_name(UASSET_OK);
if (project == NULL || strcmp(project, "libuasset") != 0 ||
version == NULL || version[0] == '\0' || status == NULL ||
strcmp(status, "ok") != 0) {
fprintf(stderr, "invalid library identity\n");
return 1;
}
uasset_error error;
uasset_error_clear(&error);
uasset_package* package = uasset_package_create(&error);
if (package == NULL) {
fprintf(stderr, "package create failed: %s\n", error.message);
return 1;
}
uasset_package_release(package);
return 0;
}
