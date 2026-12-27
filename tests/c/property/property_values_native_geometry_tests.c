// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <math.h>
#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum native_geometry_name {
    N_STRUCT = PV_FIRST,
    N_DOUBLE,
    N_VECTOR,
    N_PLANE,
    N_TWOVECS,
    N_SPHERE,
    N_RAY,
    N_BOUNDS,
    N_VAL,
    N_ORIGIN,
    N_EXTENT,
    N_RADIUS
};

static const char* const GNames[] = {"StructProperty",
                                     "DoubleProperty",
                                     "Vector",
                                     "Plane",
                                     "TwoVectors",
                                     "Sphere",
                                     "Ray",
                                     "BoxSphereBounds",
                                     "Val",
                                     "Origin",
                                     "BoxExtent",
                                     "SphereRadius"};

static void node_at(const uasset_property_value* value, uint32_t index,
                    uasset_value_node_info* out) {
    memset(out, 0, sizeof(*out));
    CHECK(uasset_property_value_get_node(value, index, out, NULL) == UASSET_OK);
}

static void check_double(const uasset_property_value* value, uint32_t index, double expected) {
    uasset_value_node_info info;
    node_at(value, index, &info);
    CHECK(info.kind == UASSET_VALUE_DOUBLE && info.numeric.kind == UASSET_NUMERIC_DOUBLE);
    CHECK(info.numeric.value.f64 == expected);
}

static uint32_t child_index(const uasset_property_value* value, uasset_value_node_info parent,
                            uint32_t ordinal) {
    uint32_t child = parent.first_child;
    while (ordinal != 0U && child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info;
        node_at(value, child, &info);
        child = info.next_sibling;
        --ordinal;
    }
    return child;
}

static void decode_single_struct(const char* const* names, size_t name_count, uint32_t struct_name,
                                 uint8_t flags, const uint8_t* bytes, size_t size,
                                 uasset_property_value** out) {
    uint8_t payload[1024] = {0};
    const pv_type_node type_nodes[] = {{N_STRUCT, 1U}, {struct_name, 1U}, {PV_CORE, 0U}};
    size_t n = pv_tag(payload, 0U, N_VAL, type_nodes, 3U, flags, bytes, size);
    n = pv_terminator(payload, n);
    pv_package fixture = pv_make_package(names, name_count, payload, n, n);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        return;
    }
    CHECK(pv_child(&fixture, 0U, out) == UASSET_OK);
    pv_release(&fixture);
}

static void check_vector_children(const uasset_property_value* value, uint32_t index, double x,
                                  double y, double z) {
    uasset_value_node_info info;
    node_at(value, index, &info);
    CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 3U);
    check_double(value, child_index(value, info, 0U), x);
    check_double(value, child_index(value, info, 1U), y);
    check_double(value, child_index(value, info, 2U), z);
}

static void test_plane(void) {
    uint8_t bytes[32] = {0};
    size_t size = 0U;
    size = pv_double(bytes, size, 1.0);
    size = pv_double(bytes, size, 2.0);
    size = pv_double(bytes, size, 3.0);
    size = pv_double(bytes, size, 4.0);
    uasset_property_value* value = NULL;
    decode_single_struct(GNames, sizeof GNames / sizeof GNames[0], N_PLANE, 0x08U, bytes, size,
                         &value);
    CHECK(value != NULL);
    if (value == NULL)
        return;
    uasset_value_node_info root;
    node_at(value, 0U, &root);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 4U && root.value_size == size);
    check_double(value, child_index(value, root, 0U), 1.0);
    check_double(value, child_index(value, root, 1U), 2.0);
    check_double(value, child_index(value, root, 2U), 3.0);
    check_double(value, child_index(value, root, 3U), 4.0);
    uasset_property_value_release(value);
}

static void test_two_vectors(void) {
    uint8_t bytes[48] = {0};
    size_t size = 0U;
    size = pv_double(bytes, size, 1.0);
    size = pv_double(bytes, size, 2.0);
    size = pv_double(bytes, size, 3.0);
    size = pv_double(bytes, size, 4.0);
    size = pv_double(bytes, size, 5.0);
    size = pv_double(bytes, size, 6.0);
    uasset_property_value* value = NULL;
    decode_single_struct(GNames, sizeof GNames / sizeof GNames[0], N_TWOVECS, 0x08U, bytes, size,
                         &value);
    CHECK(value != NULL);
    if (value == NULL)
        return;
    uasset_value_node_info root;
    node_at(value, 0U, &root);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 2U && root.value_size == size);
    check_vector_children(value, child_index(value, root, 0U), 1.0, 2.0, 3.0);
    check_vector_children(value, child_index(value, root, 1U), 4.0, 5.0, 6.0);
    uasset_property_value_release(value);
}

static void test_sphere(void) {
    uint8_t bytes[32] = {0};
    size_t size = 0U;
    size = pv_double(bytes, size, 1.0);
    size = pv_double(bytes, size, 2.0);
    size = pv_double(bytes, size, 3.0);
    size = pv_double(bytes, size, 4.0);
    uasset_property_value* value = NULL;
    decode_single_struct(GNames, sizeof GNames / sizeof GNames[0], N_SPHERE, 0x08U, bytes, size,
                         &value);
    CHECK(value != NULL);
    if (value == NULL)
        return;
    uasset_value_node_info root;
    node_at(value, 0U, &root);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 2U && root.value_size == size);
    check_vector_children(value, child_index(value, root, 0U), 1.0, 2.0, 3.0);
    check_double(value, child_index(value, root, 1U), 4.0);
    uasset_property_value_release(value);
}

static void test_ray(void) {
    uint8_t bytes[56] = {0};
    size_t size = 0U;
    size = pv_double(bytes, size, 1.0);
    size = pv_double(bytes, size, 2.0);
    size = pv_double(bytes, size, 3.0);
    size = pv_double(bytes, size, 4.0);
    size = pv_double(bytes, size, 5.0);
    size = pv_double(bytes, size, 6.0);
    size = pv_double(bytes, size, 7.0);
    uasset_property_value* value = NULL;
    decode_single_struct(GNames, sizeof GNames / sizeof GNames[0], N_RAY, 0x08U, bytes, size,
                         &value);
    CHECK(value != NULL);
    if (value == NULL)
        return;
    uasset_value_node_info root;
    node_at(value, 0U, &root);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U && root.value_size == size);
    check_vector_children(value, child_index(value, root, 0U), 1.0, 2.0, 3.0);
    check_vector_children(value, child_index(value, root, 1U), 4.0, 5.0, 6.0);
    check_double(value, child_index(value, root, 2U), 7.0);
    uasset_property_value_release(value);
}

static void test_box_sphere_bounds_tagged(void) {
    const pv_type_node vector_type[] = {{N_STRUCT, 1U}, {N_VECTOR, 1U}, {PV_CORE, 0U}};
    const pv_type_node double_type[] = {{N_DOUBLE, 0U}};
    uint8_t vector_bytes[24] = {0};
    size_t vector_size = 0U;
    vector_size = pv_double(vector_bytes, vector_size, 1.0);
    vector_size = pv_double(vector_bytes, vector_size, 2.0);
    vector_size = pv_double(vector_bytes, vector_size, 3.0);
    uint8_t second_bytes[24] = {0};
    size_t second_size = 0U;
    second_size = pv_double(second_bytes, second_size, 4.0);
    second_size = pv_double(second_bytes, second_size, 5.0);
    second_size = pv_double(second_bytes, second_size, 6.0);
    uint8_t radius_bytes[8] = {0};
    const size_t radius_size = pv_double(radius_bytes, 0U, 7.0);
    uint8_t stream[512] = {0};
    size_t n = 0U;
    n = pv_tag(stream, n, N_ORIGIN, vector_type, 3U, 0x08U, vector_bytes, vector_size);
    n = pv_tag(stream, n, N_EXTENT, vector_type, 3U, 0x08U, second_bytes, second_size);
    n = pv_tag(stream, n, N_RADIUS, double_type, 1U, 0U, radius_bytes, radius_size);
    n = pv_terminator(stream, n);
    uasset_property_value* value = NULL;
    decode_single_struct(GNames, sizeof GNames / sizeof GNames[0], N_BOUNDS, 0U, stream, n, &value);
    CHECK(value != NULL);
    if (value == NULL)
        return;
    uasset_value_node_info root;
    node_at(value, 0U, &root);
    CHECK(root.kind == UASSET_VALUE_STRUCT && root.child_count == 3U && root.value_size == n);
    check_vector_children(value, child_index(value, root, 0U), 1.0, 2.0, 3.0);
    check_vector_children(value, child_index(value, root, 1U), 4.0, 5.0, 6.0);
    check_double(value, child_index(value, root, 2U), 7.0);
    uasset_property_value_release(value);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_plane();
    test_two_vectors();
    test_sphere();
    test_ray();
    test_box_sphere_bounds_tagged();
    return GFailures == 0 ? 0 : 1;
}
