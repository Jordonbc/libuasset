#include <libuasset/libuasset.h>

#include <stdio.h>
#include <string.h>

int main(void) {
const char* project = lu_project_name();
const char* version = lu_version_string();
const char* status = lu_status_name(LU_OK);
if (project == NULL || strcmp(project, "libuasset") != 0 ||
version == NULL || version[0] == '\0' || status == NULL ||
strcmp(status, "ok") != 0) {
fprintf(stderr, "invalid library identity\n");
return 1;
}
lu_error error;
lu_error_clear(&error);
lu_package* package = lu_package_create(&error);
if (package == NULL) {
fprintf(stderr, "package create failed: %s\n", error.message);
return 1;
}
lu_package_release(package);
return 0;
}
