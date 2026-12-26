#include <libuasset/libuasset.h>

int main(void) {
    return uasset_project_name() != 0 ? 0 : 1;
}
