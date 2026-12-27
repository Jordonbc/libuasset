// SPDX-License-Identifier: MPL-2.0

#include "support/property/property_value_fixture.h"

#include <stdio.h>

static int GFailures;
#define CHECK(expression)                                                                          \
    do {                                                                                           \
        if (!(expression)) {                                                                       \
            fprintf(stderr, "line %d: %s\n", __LINE__, #expression);                               \
            ++GFailures;                                                                           \
        }                                                                                          \
    } while (0)

enum property_vector_name {
    N_INT = PV_FIRST,
    N_BOOL,
    N_ARRAY,
    N_SET,
    N_MAP,
    N_OPTIONAL,
    N_STRUCT,
    N_NAME,
    N_UINT32,
    N_CLASS,
    N_ASSETOBJ,
    N_SOFT,
    N_PLANE4F,
    N_SPHERE3F,
    N_RAY3F,
    N_FRAMERATE,
    N_TIMECODE,
    N_TOPLEVEL,
    N_PKGNAME,
    N_ASSETNAME,
    N_V0,
    N_V1,
    N_V2,
    N_V3,
    N_V4,
    N_V5,
    N_V6,
    N_V7,
    N_V8,
    N_V9,
    N_V10,
    N_VCLASS,
    N_VASSETOBJ,
    N_VPLANE,
    N_VSPHERE,
    N_VRAY,
    N_VFRAMERATE,
    N_VTIMECODE,
    N_VTOPLEVEL,
    N_NUM,
    N_DEN,
    N_HOURS,
    N_MINUTES,
    N_SECONDS,
    N_FRAMES,
    N_DROP,
    N_VECTOR3D,
    N_FVECTOR3D,
    N_VV3D,
    N_VFV3D
};

static const char* const GNames[] = {"IntProperty",
                                     "BoolProperty",
                                     "ArrayProperty",
                                     "SetProperty",
                                     "MapProperty",
                                     "OptionalProperty",
                                     "StructProperty",
                                     "NameProperty",
                                     "UInt32Property",
                                     "ClassProperty",
                                     "AssetObjectProperty",
                                     "SoftObjectProperty",
                                     "Plane4f",
                                     "Sphere3f",
                                     "Ray3f",
                                     "FrameRate",
                                     "Timecode",
                                     "TopLevelAssetPath",
                                     "PackageName",
                                     "AssetName",
                                     "EmptyIntArray",
                                     "IntArray12",
                                     "BoolArray",
                                     "EmptyIntSet",
                                     "IntSet7",
                                     "EmptyIntMap",
                                     "ReplaceEmptyIntMap",
                                     "IntBoolMap",
                                     "UnsetOptionalInt",
                                     "SetOptionalInt",
                                     "SetOptionalBool",
                                     "VClass",
                                     "VAssetObj",
                                     "VPlane",
                                     "VSphere",
                                     "VRay",
                                     "VFrameRate",
                                     "VTimecode",
                                     "VTopLevel",
                                     "Numerator",
                                     "Denominator",
                                     "Hours",
                                     "Minutes",
                                     "Seconds",
                                     "Frames",
                                     "bDropFrame",
                                     "Vector3d",
                                     "FVector3d",
                                     "VV3D",
                                     "VFV3D"};

static uasset_value_node_info node_at(const uasset_property_value* value, uint32_t index) {
    uasset_value_node_info info;
    memset(&info, 0, sizeof(info));
    CHECK(uasset_property_value_get_node(value, index, &info, NULL) == UASSET_OK);
    return info;
}

static uint32_t child_at(const uasset_property_value* value, uasset_value_node_info parent,
                         uint32_t ordinal) {
    uint32_t child = parent.first_child;
    while (ordinal != 0U && child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info = node_at(value, child);
        child = info.next_sibling;
        --ordinal;
    }
    return child;
}

static uint32_t named_child(const uasset_property_value* value, uasset_value_node_info parent,
                            const char* name) {
    uint32_t child = parent.first_child;
    while (child != UASSET_VALUE_NO_INDEX) {
        uasset_value_node_info info = node_at(value, child);
        uasset_string text = {0};
        if (uasset_property_value_get_property_name(value, child, &text, NULL) == UASSET_OK &&
            text.data != NULL && strcmp(text.data, name) == 0) {
            uasset_string_release(&text);
            return child;
        }
        uasset_string_release(&text);
        child = info.next_sibling;
    }
    return UASSET_VALUE_NO_INDEX;
}

static void test_tv10_exact_semantic_vectors(void) {
    uint8_t payload[2048] = {0};
    size_t n = 0U;
    uint8_t value[64] = {0};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    const pv_type_node bool_type[] = {{N_BOOL, 0U}};
    const pv_type_node array_int_type[] = {{N_ARRAY, 1U}, {N_INT, 0U}};
    const pv_type_node array_bool_type[] = {{N_ARRAY, 1U}, {N_BOOL, 0U}};
    const pv_type_node set_type[] = {{N_SET, 1U}, {N_INT, 0U}};
    const pv_type_node map_ii_type[] = {{N_MAP, 2U}, {N_INT, 0U}, {N_INT, 0U}};
    const pv_type_node map_ib_type[] = {{N_MAP, 2U}, {N_INT, 0U}, {N_BOOL, 0U}};
    const pv_type_node opt_int_type[] = {{N_OPTIONAL, 1U}, {N_INT, 0U}};
    const pv_type_node opt_bool_type[] = {{N_OPTIONAL, 1U}, {N_BOOL, 0U}};

    n = pv_tag(payload, n, N_V0, array_int_type, 2U, 0U, value, 4U);
    memcpy(value, "\x02\0\0\0\x01\0\0\0\x02\0\0\0", 12U);
    n = pv_tag(payload, n, N_V1, array_int_type, 2U, 0U, value, 12U);
    memcpy(value, "\x02\0\0\0\x01\x00", 6U);
    n = pv_tag(payload, n, N_V2, array_bool_type, 2U, 0U, value, 6U);
    memset(value, 0, sizeof(value));
    n = pv_tag(payload, n, N_V3, set_type, 2U, 0U, value, 8U);
    memcpy(value, "\0\0\0\0\x01\0\0\0\x07\0\0\0", 12U);
    n = pv_tag(payload, n, N_V4, set_type, 2U, 0U, value, 12U);
    memset(value, 0, sizeof(value));
    n = pv_tag(payload, n, N_V5, map_ii_type, 3U, 0U, value, 8U);
    memcpy(value, "\xFF\xFF\xFF\xFF\0\0\0\0", 8U);
    n = pv_tag(payload, n, N_V6, map_ii_type, 3U, 0U, value, 8U);
    memcpy(value, "\0\0\0\0\x01\0\0\0\x01\0\0\0\x01", 13U);
    n = pv_tag(payload, n, N_V7, map_ib_type, 3U, 0U, value, 13U);
    memset(value, 0, sizeof(value));
    n = pv_tag(payload, n, N_V8, opt_int_type, 2U, 0U, value, 4U);
    memcpy(value, "\x01\0\0\0\x2A\0\0\0", 8U);
    n = pv_tag(payload, n, N_V9, opt_int_type, 2U, 0U, value, 8U);
    memcpy(value, "\x01\0\0\0\x01", 5U);
    n = pv_tag(payload, n, N_V10, opt_bool_type, 2U, 0U, value, 5U);
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture =
        pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]), payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }
    uasset_property_value* decoded = NULL;
    /* 0: empty int array */
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 0U && info.value_size == 4U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 1: int array [1,2] */
    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 2U &&
              info.child_count == 2U);
        CHECK(node_at(decoded, child_at(decoded, info, 0U)).numeric.value.i32 == 1);
        CHECK(node_at(decoded, child_at(decoded, info, 1U)).numeric.value.i32 == 2);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 2: bool array [true,false] */
    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_ARRAY && info.element_count == 2U && info.value_size == 6U);
        CHECK(node_at(decoded, child_at(decoded, info, 0U)).boolean == 1U);
        CHECK(node_at(decoded, child_at(decoded, info, 1U)).boolean == 0U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 3: empty set */
    CHECK(pv_child(&fixture, 3U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_SET && info.element_count == 0U && info.value_size == 8U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 4: set {7} */
    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_SET && info.element_count == 1U && info.value_size == 12U);
        uasset_value_node_info element = node_at(decoded, child_at(decoded, info, 0U));
        CHECK(element.numeric.value.i32 == 7 && element.role == UASSET_VALUE_ROLE_SET_ELEMENT);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 5: empty map normal */
    CHECK(pv_child(&fixture, 5U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_MAP && info.element_count == 0U && info.value_size == 8U &&
              (info.flags & UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS) == 0U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 6: empty map replace sentinel */
    CHECK(pv_child(&fixture, 6U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_MAP && info.element_count == 0U &&
              (info.flags & UASSET_VALUE_FLAG_MAP_REPLACES_DEFAULTS) != 0U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 7: map {1: true} */
    CHECK(pv_child(&fixture, 7U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_MAP && info.element_count == 1U && info.value_size == 13U);
        uasset_value_node_info pair = node_at(decoded, child_at(decoded, info, 0U));
        CHECK(pair.kind == UASSET_VALUE_MAP_PAIR);
        CHECK(node_at(decoded, child_at(decoded, pair, 0U)).numeric.value.i32 == 1);
        uasset_value_node_info map_value = node_at(decoded, child_at(decoded, pair, 1U));
        CHECK(map_value.kind == UASSET_VALUE_BOOL && map_value.boolean == 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 8: unset optional */
    CHECK(pv_child(&fixture, 8U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
              (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) == 0U && info.child_count == 0U &&
              info.value_size == 4U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 9: optional int 42 */
    CHECK(pv_child(&fixture, 9U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_OPTIONAL &&
              (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U && info.child_count == 1U &&
              info.value_size == 8U);
        CHECK(node_at(decoded, child_at(decoded, info, 0U)).numeric.value.i32 == 42);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    /* 10: optional bool true */
    CHECK(pv_child(&fixture, 10U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_OPTIONAL && info.value_size == 5U &&
              (info.flags & UASSET_VALUE_FLAG_OPTIONAL_PRESENT) != 0U);
        uasset_value_node_info child = node_at(decoded, child_at(decoded, info, 0U));
        CHECK(child.kind == UASSET_VALUE_BOOL && child.boolean == 1U);
        uasset_property_value_release(decoded);
    }
    pv_release(&fixture);
}

static void test_aliases_and_tagged_core_structs(void) {
    uint8_t payload[2048] = {0};
    size_t n = 0U;
    uint8_t value[128] = {0};
    const pv_type_node class_type[] = {{N_CLASS, 0U}};
    const pv_type_node asset_obj_type[] = {{N_ASSETOBJ, 0U}};
    const pv_type_node plane_type[] = {{N_STRUCT, 1U}, {N_PLANE4F, 1U}, {PV_CORE, 0U}};
    const pv_type_node vector3d_type[] = {{N_STRUCT, 1U}, {N_VECTOR3D, 1U}, {PV_CORE, 0U}};
    const pv_type_node fvector3d_type[] = {{N_STRUCT, 1U}, {N_FVECTOR3D, 1U}, {PV_CORE, 0U}};
    const pv_type_node sphere_type[] = {{N_STRUCT, 1U}, {N_SPHERE3F, 1U}, {PV_CORE, 0U}};
    const pv_type_node ray_type[] = {{N_STRUCT, 1U}, {N_RAY3F, 1U}, {PV_CORE, 0U}};
    const pv_type_node framerate_type[] = {{N_STRUCT, 1U}, {N_FRAMERATE, 1U}, {PV_CORE, 0U}};
    const pv_type_node timecode_type[] = {{N_STRUCT, 1U}, {N_TIMECODE, 1U}, {PV_CORE, 0U}};
    const pv_type_node toplevel_type[] = {{N_STRUCT, 1U}, {N_TOPLEVEL, 1U}, {PV_CORE, 0U}};
    const pv_type_node uint_type[] = {{N_UINT32, 0U}};
    const pv_type_node int_type[] = {{N_INT, 0U}};
    const pv_type_node bool_type[] = {{N_BOOL, 0U}};
    const pv_type_node name_type[] = {{N_NAME, 0U}};

    (void)pv_word(value, 0U, 1U);
    n = pv_tag(payload, n, N_VCLASS, class_type, 1U, 0U, value, 4U);
    {
        size_t v = pv_name(value, 0U, PV_PACKAGE);
        v = pv_name(value, v, PV_ASSET);
        v = pv_compact(value, v, "Sub", 3U);
        n = pv_tag(payload, n, N_VASSETOBJ, asset_obj_type, 1U, 0U, value, v);
    }
    {
        size_t v = 0U;
        v = pv_float(value, v, 1.0F);
        v = pv_float(value, v, 2.0F);
        v = pv_float(value, v, 3.0F);
        v = pv_float(value, v, 4.0F);
        n = pv_tag(payload, n, N_VPLANE, plane_type, 3U, 0x08U, value, v);
    }
    {
        size_t v = 0U;
        v = pv_float(value, v, 1.5F);
        v = pv_float(value, v, 2.5F);
        v = pv_float(value, v, 3.5F);
        v = pv_float(value, v, 4.5F);
        n = pv_tag(payload, n, N_VSPHERE, sphere_type, 3U, 0x08U, value, v);
    }
    {
        size_t v = 0U;
        v = pv_float(value, v, 1.0F);
        v = pv_float(value, v, 2.0F);
        v = pv_float(value, v, 3.0F);
        v = pv_float(value, v, 4.0F);
        v = pv_float(value, v, 5.0F);
        v = pv_float(value, v, 6.0F);
        v = pv_float(value, v, 7.0F);
        n = pv_tag(payload, n, N_VRAY, ray_type, 3U, 0x08U, value, v);
    }
    {
        uint8_t stream[128] = {0};
        size_t sn = 0U;
        uint8_t field[8] = {0};
        (void)pv_word(field, 0U, 30U);
        sn = pv_tag(stream, sn, N_NUM, uint_type, 1U, 0U, field, 4U);
        (void)pv_word(field, 0U, 1U);
        sn = pv_tag(stream, sn, N_DEN, uint_type, 1U, 0U, field, 4U);
        sn = pv_terminator(stream, sn);
        n = pv_tag(payload, n, N_VFRAMERATE, framerate_type, 3U, 0U, stream, sn);
    }
    {
        uint8_t stream[256] = {0};
        size_t sn = 0U;
        uint8_t field[8] = {0};
        (void)pv_word(field, 0U, 1U);
        sn = pv_tag(stream, sn, N_HOURS, int_type, 1U, 0U, field, 4U);
        (void)pv_word(field, 0U, 2U);
        sn = pv_tag(stream, sn, N_MINUTES, int_type, 1U, 0U, field, 4U);
        (void)pv_word(field, 0U, 3U);
        sn = pv_tag(stream, sn, N_SECONDS, int_type, 1U, 0U, field, 4U);
        (void)pv_word(field, 0U, 4U);
        sn = pv_tag(stream, sn, N_FRAMES, int_type, 1U, 0U, field, 4U);
        sn = pv_tag(stream, sn, N_DROP, bool_type, 1U, 0x10U, NULL, 0U);
        sn = pv_terminator(stream, sn);
        n = pv_tag(payload, n, N_VTIMECODE, timecode_type, 3U, 0U, stream, sn);
    }
    {
        uint8_t stream[128] = {0};
        size_t sn = 0U;
        uint8_t field[8] = {0};
        size_t v = pv_name(field, 0U, PV_PACKAGE);
        sn = pv_tag(stream, sn, N_PKGNAME, name_type, 1U, 0U, field, v);
        v = pv_name(field, 0U, PV_ASSET);
        sn = pv_tag(stream, sn, N_ASSETNAME, name_type, 1U, 0U, field, v);
        sn = pv_terminator(stream, sn);
        n = pv_tag(payload, n, N_VTOPLEVEL, toplevel_type, 3U, 0U, stream, sn);
    }
    {
        size_t v = 0U;
        v = pv_double(value, v, 1.5);
        v = pv_double(value, v, 2.5);
        v = pv_double(value, v, 3.5);
        n = pv_tag(payload, n, N_VV3D, vector3d_type, 3U, 0x08U, value, v);
    }
    {
        size_t v = 0U;
        v = pv_double(value, v, 4.5);
        v = pv_double(value, v, 5.5);
        v = pv_double(value, v, 6.5);
        n = pv_tag(payload, n, N_VFV3D, fvector3d_type, 3U, 0x08U, value, v);
    }
    n = pv_terminator(payload, n);
    const size_t stream_length = n;
    payload[n++] = 0xE5U;
    pv_package fixture =
        pv_make_package(GNames, sizeof(GNames) / sizeof(GNames[0]), payload, n, stream_length);
    CHECK(fixture.package != NULL);
    if (fixture.package == NULL) {
        pv_release(&fixture);
        return;
    }
    uasset_property_value* decoded = NULL;
    CHECK(pv_child(&fixture, 0U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_CLASS_REF && info.has_package_index == 1U &&
              info.package_index == 1);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 1U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_SOFT_OBJECT_REF && info.table_index == -1 &&
              info.has_soft_path_names == 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 2U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.value_size == 16U && info.child_count == 4U);
        uasset_value_node_info component = node_at(decoded, child_at(decoded, info, 3U));
        CHECK(component.kind == UASSET_VALUE_FLOAT && component.numeric.value.f32 == 4.0F);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 3U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.value_size == 16U && info.child_count == 2U);
        uasset_value_node_info component = node_at(decoded, child_at(decoded, info, 1U));
        CHECK(component.kind == UASSET_VALUE_FLOAT && component.numeric.value.f32 == 4.5F);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 4U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.value_size == 28U && info.child_count == 3U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 5U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 2U);
        const uint32_t numerator = named_child(decoded, info, "Numerator");
        CHECK(numerator != UASSET_VALUE_NO_INDEX &&
              node_at(decoded, numerator).numeric.value.u32 == 30U);
        const uint32_t denominator = named_child(decoded, info, "Denominator");
        CHECK(denominator != UASSET_VALUE_NO_INDEX &&
              node_at(decoded, denominator).numeric.value.u32 == 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 6U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 5U);
        const uint32_t drop = named_child(decoded, info, "bDropFrame");
        CHECK(drop != UASSET_VALUE_NO_INDEX);
        uasset_value_node_info drop_info = node_at(decoded, drop);
        CHECK(drop_info.kind == UASSET_VALUE_BOOL && drop_info.boolean == 1U);
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 7U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 2U);
        uasset_string text = {0};
        const uint32_t package_name = named_child(decoded, info, "PackageName");
        CHECK(package_name != UASSET_VALUE_NO_INDEX &&
              uasset_property_value_get_name_text(decoded, package_name, &text, NULL) ==
                  UASSET_OK &&
              pv_text_equals(&text, "Package"));
        const uint32_t asset_name = named_child(decoded, info, "AssetName");
        CHECK(asset_name != UASSET_VALUE_NO_INDEX &&
              uasset_property_value_get_name_text(decoded, asset_name, &text, NULL) == UASSET_OK &&
              pv_text_equals(&text, "Asset"));
        uasset_property_value_release(decoded);
    }
    CHECK(pv_child(&fixture, 8U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 3U && info.value_size == 24U);
        uasset_value_node_info component = node_at(decoded, child_at(decoded, info, 0U));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 1.5);
        component = node_at(decoded, child_at(decoded, info, 1U));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 2.5);
        component = node_at(decoded, child_at(decoded, info, 2U));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 3.5);
        uasset_string name = {0};
        CHECK(uasset_property_value_get_name_text(decoded, 0U, &name, NULL) == UASSET_OK &&
              pv_text_equals(&name, "Vector3d"));
        uasset_property_value_release(decoded);
        decoded = NULL;
    }
    CHECK(pv_child(&fixture, 9U, &decoded) == UASSET_OK && decoded != NULL);
    if (decoded != NULL) {
        uasset_value_node_info info = node_at(decoded, 0U);
        CHECK(info.kind == UASSET_VALUE_STRUCT && info.child_count == 3U && info.value_size == 24U);
        uasset_value_node_info component = node_at(decoded, child_at(decoded, info, 2U));
        CHECK(component.kind == UASSET_VALUE_DOUBLE && component.numeric.value.f64 == 6.5);
        uasset_string name = {0};
        CHECK(uasset_property_value_get_name_text(decoded, 0U, &name, NULL) == UASSET_OK &&
              pv_text_equals(&name, "FVector3d"));
        uasset_property_value_release(decoded);
    }
    pv_release(&fixture);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    test_tv10_exact_semantic_vectors();
    test_aliases_and_tagged_core_structs();
    return GFailures == 0 ? 0 : 1;
}
