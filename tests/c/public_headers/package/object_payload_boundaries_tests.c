// SPDX-License-Identifier: MPL-2.0

#include <libuasset/advanced/objects/object_graph.h>
#include <libuasset/advanced/objects/object_payload.h>

int main(void) {
    uasset_object_payload_info info = {0};
    const uint8_t* data = NULL;
    size_t size = 0U;
    uint8_t found = 0U;
    uasset_object_payload_release(NULL);
    uasset_object_graph_release(NULL);
    (void)info;
    (void)data;
    (void)size;
    (void)found;
    return uasset_object_payload_get_prefix_bytes(NULL, &data, &size, NULL) ==
                       UASSET_ERROR_INVALID_ARGUMENT &&
                   uasset_object_graph_get_export_payload_boundaries(
                       NULL, 0U, &info, &found, NULL) == UASSET_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
