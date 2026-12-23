#include <libuasset/libuasset_object_graph.h>
#include <libuasset/libuasset_object_payload.h>

int main(void) {
    lu_object_payload_info info = {0};
    const uint8_t* data = NULL;
    size_t size = 0U;
    uint8_t found = 0U;
    lu_object_payload_release(NULL);
    lu_object_graph_release(NULL);
    (void)info;
    (void)data;
    (void)size;
    (void)found;
    return lu_object_payload_get_prefix_bytes(NULL, &data, &size, NULL) ==
                   LU_ERROR_INVALID_ARGUMENT &&
                   lu_object_graph_get_export_payload_boundaries(NULL, 0U, &info, &found,
                                                                 NULL) ==
                       LU_ERROR_INVALID_ARGUMENT
               ? 0
               : 1;
}
